#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

#include "telemetry.h"
#include "config.h"
#include "gnss.h"
#include "ca_argus_api.h"

#if !__has_include("secrets.h")
#error "Falta include/secrets.h (nao versionado). Veja a secao Credenciais do README."
#endif
#include "secrets.h"

// ---------------------------------------------------------------------------
//  Amostra compacta.
//  lat/lon em graus x 1e7 como int32: cabe (180.0000000 -> 1,8e9 < 2,1e9),
//  guarda exatamente os 7 decimais do contrato e ocupa metade de um double.
//  float aqui seria errado - float tem ~7 digitos significativos e uma
//  latitude precisa de 9, entao -23.8561170 viraria -23.85612 (uns 3 m).
// ---------------------------------------------------------------------------
struct Sample {
    uint32_t ts;          // epoch UTC do GNSS - chave de idempotencia
    int32_t  lat1e7;
    int32_t  lon1e7;
    float    speedMps;
    float    courseDeg;
    float    hdop;
    uint8_t  sats;
    uint8_t  flags;
};
static const uint8_t F_COURSE = 0x01;   // courseDeg e medicao viva, pode enviar

// Buffer estatico, nao heap: o handshake TLS precisa de ~40 kB de heap
// contiguo, e um buffer de 17 kB alocado dinamicamente fragmentaria justo o
// que o TLS vai pedir. Em .bss ele sai do caminho.
static Sample  s_buf[TELE_BUFFER_SAMPLES];
static uint16_t s_head = 0;      // indice da amostra mais antiga
static uint16_t s_count = 0;
static SemaphoreHandle_t s_lock = nullptr;

static TelemetryStatus s_st = {};
static uint32_t s_lastSampleMs = 0;
static uint32_t s_lastTs       = 0;   // ultimo ts enfileirado (tem que avancar)
static uint32_t s_nextAttempt  = 0;
static uint32_t s_backoffMs    = TELE_BACKOFF_MIN_MS;
static uint32_t s_lastOkMs     = 0;
static uint32_t s_lastStaTry   = 0;

// 50 amostras x ~120 bytes + envelope. Estatico pela mesma razao do buffer.
static char s_json[8192];

// Credencial da rede de descarga resolvida em RUNTIME, nao por #if espalhado
// pelo codigo - mesma regra que o projeto ja usa para PMU e OLED: um binario
// so, que se comporta conforme o que encontra. Com #if, a tarefa de envio nao
// era compilada, ninguem lia o buffer e o otimizador descartava 17 kB de
// escrita morta: o custo de RAM so apareceria no dia em que alguem
// configurasse o Wi-Fi.
#if defined(ARGUS_STA_SSID)
  static const char* kStaSsid = ARGUS_STA_SSID;
  static const char* kStaPass = ARGUS_STA_PASS;
#else
  static const char* kStaSsid = "";
  static const char* kStaPass = "";
#endif
static inline bool staConfigured() { return kStaSsid[0] != '\0'; }

// --------------------------------------------------------------- buffer ---
static inline void lock()   { xSemaphoreTake(s_lock, portMAX_DELAY); }
static inline void unlock() { xSemaphoreGive(s_lock); }

static void push(const Sample& s) {
    lock();
    if (s_count == TELE_BUFFER_SAMPLES) {
        // Cheio: descarta a MAIS ANTIGA. Depois de ~50 min sem enlace, a
        // ultima hora vale mais para o painel do que a primeira.
        s_head = (s_head + 1) % TELE_BUFFER_SAMPLES;
        s_count--;
        s_st.dropped++;
    }
    s_buf[(s_head + s_count) % TELE_BUFFER_SAMPLES] = s;
    s_count++;
    s_st.buffered = s_count;
    unlock();
}

// Remove do inicio tudo que ja foi aceito. Corta por ts e nao por contagem:
// se o buffer encheu DURANTE o envio, a contagem teria descartado amostras
// novas junto com as antigas.
static void dropUpTo(uint32_t ts) {
    lock();
    while (s_count > 0 && s_buf[s_head].ts <= ts) {
        s_head = (s_head + 1) % TELE_BUFFER_SAMPLES;
        s_count--;
    }
    s_st.buffered = s_count;
    unlock();
}

static uint16_t take(Sample* out, uint16_t max) {
    lock();
    uint16_t n = s_count < max ? s_count : max;
    for (uint16_t i = 0; i < n; i++) out[i] = s_buf[(s_head + i) % TELE_BUFFER_SAMPLES];
    unlock();
    return n;
}

// ----------------------------------------------------------------- json ---
// Grau formatado por aritmetica inteira: garante exatamente 7 decimais sem
// depender de arredondamento de %f.
static int fmtDeg(char* out, size_t cap, int32_t v) {
    const bool neg = v < 0;
    const uint32_t a = neg ? (uint32_t)(-(int64_t)v) : (uint32_t)v;
    return snprintf(out, cap, "%s%lu.%07lu", neg ? "-" : "",
                    (unsigned long)(a / 10000000UL), (unsigned long)(a % 10000000UL));
}

// Devolve o tamanho e, em `written`, QUANTAS amostras couberam de fato. Sem
// esse retorno, um truncamento faria o codigo limpar do buffer amostras que
// nunca foram enviadas - perda de dado silenciosa. Hoje 50 amostras dao ~5 kB
// em 8 kB, entao nao trunca; mas o dia em que truncar tem que ser seguro.
static size_t buildJson(const Sample* s, uint16_t n, uint16_t* written) {
    size_t p = snprintf(s_json, sizeof(s_json),
                        "{\"deviceCode\":\"%s\",\"samples\":[", DEVICE_CODE);
    uint16_t i = 0;
    for (; i < n && p < sizeof(s_json) - 256; i++) {
        char lat[16], lon[16];
        fmtDeg(lat, sizeof(lat), s[i].lat1e7);
        fmtDeg(lon, sizeof(lon), s[i].lon1e7);

        p += snprintf(s_json + p, sizeof(s_json) - p,
                      "%s{\"ts\":%lu,\"lat\":%s,\"lon\":%s,\"speedMps\":%.2f",
                      i ? "," : "", (unsigned long)s[i].ts, lat, lon, s[i].speedMps);

        // Rumo congelado e valor de trator parado, nao medicao: nao vai.
        if (s[i].flags & F_COURSE) {
            p += snprintf(s_json + p, sizeof(s_json) - p, ",\"courseDeg\":%.1f", s[i].courseDeg);
        }
        p += snprintf(s_json + p, sizeof(s_json) - p,
                      ",\"sats\":%u,\"hdop\":%.2f}", (unsigned)s[i].sats, s[i].hdop);
    }
    p += snprintf(s_json + p, sizeof(s_json) - p, "]}");
    *written = i;
    return p;
}

static uint32_t jsonNum(const String& body, const char* key) {
    int i = body.indexOf(key);
    if (i < 0) return 0;
    i = body.indexOf(':', i);
    return i < 0 ? 0 : (uint32_t)body.substring(i + 1).toInt();
}

// ---------------------------------------------------------------- envio ---
static void backoffGrow() {
    s_backoffMs = s_backoffMs * 2;
    if (s_backoffMs > TELE_BACKOFF_MAX_MS) s_backoffMs = TELE_BACKOFF_MAX_MS;
    s_nextAttempt = millis() + s_backoffMs;
}

static void flushOnce() {
    static Sample batch[TELE_BATCH_MAX];
    const uint16_t taken = take(batch, TELE_BATCH_MAX);
    if (taken == 0) return;

    uint16_t n = 0;
    const size_t len = buildJson(batch, taken, &n);
    if (n == 0) return;
    const uint32_t lastTs = batch[n - 1].ts;   // so limpa ate onde de fato foi

    // Heap antes/depois: handshake TLS pede ~40 kB. Falta de heap e brownout
    // dao o mesmo sintoma (falha de handshake), e so este log separa os dois.
    const uint32_t heapBefore = ESP.getFreeHeap();

    WiFiClientSecure client;
    client.setCACert(ARGUS_API_CA);       // raiz embutida, nunca setInsecure():
    client.setTimeout(12);                // com setInsecure qualquer um no meio
    client.setHandshakeTimeout(20);       // do caminho captura a X-Device-Key.

    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(12000);
    http.setReuse(false);

    if (!http.begin(client, API_INGEST_URL)) {
        Serial.println(F("[TELE] http.begin falhou (URL invalida?)"));
        s_st.state = TELE_FALHA; s_st.lastCode = -1;
        backoffGrow();
        return;
    }
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Key", ARGUS_DEVICE_KEY);

    const uint32_t t0 = millis();
    const int code = http.POST((uint8_t*)s_json, len);
    String body = (code > 0) ? http.getString() : String();
    http.end();

    const uint32_t heapAfter = ESP.getFreeHeap();
    s_st.lastCode = (int16_t)code;

    Serial.printf("[TELE] POST %u amostras (%u B) -> %d em %lums | heap %lu->%lu\n",
                  n, (unsigned)len, code, (unsigned long)(millis() - t0),
                  (unsigned long)heapBefore, (unsigned long)heapAfter);

    if (code == 202) {
        const uint32_t stored = jsonNum(body, "\"stored\"");
        const uint32_t dups   = jsonNum(body, "\"duplicates\"");
        s_st.stored     += stored;
        s_st.duplicates += dups;
        // stored + duplicates < received e NORMAL: amostra invalida e
        // descartada sem derrubar o lote. Nao e erro, nao e motivo de retry.
        dropUpTo(lastTs);
        s_backoffMs = TELE_BACKOFF_MIN_MS;
        s_nextAttempt = 0;
        s_lastOkMs = millis();
        s_st.state = TELE_OK;
        Serial.printf("[TELE]   %s\n", body.c_str());
        return;
    }

    switch (code) {
        case 400:
            // Permanente para ESTE payload. Retentar e loop infinito com dado
            // que nunca vai entrar - descarta o lote e registra alto.
            Serial.printf("[TELE] !! 400 payload recusado, DESCARTANDO %u amostras: %s\n",
                          n, body.c_str());
            dropUpTo(lastTs);
            s_st.dropped += n;
            s_st.state = TELE_PAYLOAD;
            s_nextAttempt = millis() + TELE_BACKOFF_MIN_MS;
            break;

        case 401:
            // Chave invalida ou revogada. Martelar nao resolve: so resolve
            // alguem trocar a credencial. Backoff longo e sinaliza na UI.
            Serial.println(F("[TELE] !! 401 chave rejeitada. Buffer preservado."));
            Serial.println(F("[TELE]    Gere outra chave no painel e atualize include/secrets.h"));
            s_st.state = TELE_CHAVE;
            s_nextAttempt = millis() + TELE_BACKOFF_AUTH_MS;
            break;

        case 403:
            // deviceCode != prefixo da chave. Erro de configuracao: nao existe
            // tentativa futura que conserte isso sozinha. Para de vez.
            Serial.printf("[TELE] !! 403: DEVICE_CODE \"%s\" nao casa com o prefixo da chave.\n",
                          DEVICE_CODE);
            Serial.println(F("[TELE]    Envio DESLIGADO ate corrigir e reiniciar."));
            s_st.state = TELE_CONFIG;
            break;

        default:
            // 5xx, timeout, sem rota: transitorio. Buffer preservado.
            s_st.state = TELE_FALHA;
            backoffGrow();
            Serial.printf("[TELE]    transitorio, nova tentativa em %lus (buffer %u)\n",
                          (unsigned long)(s_backoffMs / 1000), s_st.buffered);
            break;
    }
}

// ------------------------------------------------------------ enlace STA ---
static void manageSta() {
    if (!staConfigured()) return;

    const bool up = (WiFi.status() == WL_CONNECTED);
    if (up != s_st.staConnected) {
        s_st.staConnected = up;
        if (up) {
            Serial.printf("[TELE] enlace de descarga ativo: %s  ip=%s  rssi=%d dBm\n",
                          kStaSsid, WiFi.localIP().toString().c_str(), WiFi.RSSI());
            s_nextAttempt = 0;              // chegou perto do galpao: descarrega ja
            s_backoffMs = TELE_BACKOFF_MIN_MS;
        } else {
            Serial.println(F("[TELE] enlace de descarga caiu - voltando a bufferizar"));
        }
    }
    if (up) { s_st.rssi = (int8_t)WiFi.RSSI(); return; }

    if (millis() - s_lastStaTry < 30000) return;
    s_lastStaTry = millis();
    WiFi.begin(kStaSsid, kStaPass);
}

// A hora vem do GNSS. Sem ela o TLS rejeita o certificado por validade e o
// erro nao parece ter relacao com hora - por isso a checagem e explicita.
static bool clockReady() {
    return time(nullptr) > 1600000000L;
}

static void teleTask(void*) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));

        manageSta();

        if (s_st.state == TELE_CONFIG) continue;        // 403: nao insiste
        if (!s_st.staConnected) {
            // Sem rede configurada nao e "procurando": e o estado normal da
            // Fase 1, sem rota para a internet. A UI precisa dizer coisas
            // diferentes para "nao tem para onde mandar" e "tem, mas nao acha".
            if (s_st.state != TELE_CHAVE && s_st.state != TELE_PAYLOAD) {
                s_st.state = staConfigured() ? TELE_PROCURANDO : TELE_SEM_UPLINK;
            }
            continue;
        }
        if (s_st.buffered == 0) continue;
        if (millis() < s_nextAttempt) continue;
        if (!clockReady()) continue;

        flushOnce();
    }
}

// ----------------------------------------------------------------- api ---
void telemetryBegin() {
    s_lock = xSemaphoreCreateMutex();
    s_st = TelemetryStatus{};
    s_st.capacity = TELE_BUFFER_SAMPLES;
    s_st.staConfigured = staConfigured();
    s_st.state = staConfigured() ? TELE_PROCURANDO : TELE_SEM_UPLINK;

    Serial.printf("[TELE] buffer %u amostras (%u B) | 1 amostra/%lus | lote <= %u\n",
                  (unsigned)TELE_BUFFER_SAMPLES, (unsigned)sizeof(s_buf),
                  (unsigned long)TELE_PERIOD_S, (unsigned)TELE_BATCH_MAX);

    if (staConfigured()) {
        Serial.printf("[TELE] rede de descarga: %s\n", kStaSsid);
        WiFi.setAutoReconnect(true);
        WiFi.begin(kStaSsid, kStaPass);
        s_lastStaTry = millis();
    } else {
        // Estado normal da Fase 1: sem rota para a internet. O buffer acumula
        // e a UI diz isso - nao ha erro nenhum aqui.
        Serial.println(F("[TELE] sem rede de descarga em secrets.h: so bufferiza."));
    }

    // Tarefa propria porque o POST bloqueia: o handshake TLS custa segundos, e
    // segurar o loop() por 3 s perde NMEA (a UART enche) e congela o push SSE,
    // que na tela aparece exatamente como "a placa travou". Nucleo 0, longe do
    // loop(). Criada sempre, mesmo sem rede: assim o consumo de RAM do no e o
    // mesmo nos dois casos, medido no build e nao descoberto em campo.
    xTaskCreatePinnedToCore(teleTask, "tele", 10240, nullptr, 1, nullptr, 0);
}

bool telemetryStaConfigured() { return staConfigured(); }

void telemetryTick() {
    const GnssSnapshot& g = gnssSnapshot();

    // Sem fix ou sem hora nao existe amostra. Mandar 0,0 seria pior que nao
    // mandar: a coordenada esta dentro da faixa valida, o backend aceita, e o
    // painel passa a desenhar a maquina no Golfo da Guine. Sem amostra, o
    // painel mostra "sem fix", que e a verdade.
    if (!g.fix || !g.timeValid || g.epoch == 0) return;

    const uint32_t now = millis();
    if (s_lastSampleMs != 0 && now - s_lastSampleMs < TELE_PERIOD_S * 1000UL) return;
    if (g.epoch <= s_lastTs) return;    // ts tem que avancar: ele e a chave

    Sample s;
    s.ts        = g.epoch;
    s.lat1e7    = (int32_t)llround(g.lat * 10000000.0);
    s.lon1e7    = (int32_t)llround(g.lon * 10000000.0);
    s.speedMps  = g.speedMps;
    s.courseDeg = g.courseDeg;
    s.hdop      = g.hdop;
    s.sats      = (uint8_t)(g.sats > 255 ? 255 : g.sats);
    s.flags     = (g.courseHas && !g.courseFrozen) ? F_COURSE : 0;

    push(s);
    s_lastSampleMs = now;
    s_lastTs       = g.epoch;
}

const TelemetryStatus& telemetryStatus() {
    s_st.lastOkAgoS = s_lastOkMs ? (millis() - s_lastOkMs) / 1000 : 0;
    return s_st;
}
