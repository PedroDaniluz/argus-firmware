#include <Arduino.h>
#include <WiFi.h>
#include <LittleFS.h>
#include <ESPAsyncWebServer.h>

#include "webui.h"
#include "config.h"
#include "gnss.h"
#include "board.h"
#include "telemetry.h"
#include "lora.h"

static AsyncWebServer     server(80);
static AsyncEventSource   events("/events");
static bool               s_fsOk = false;
static uint32_t           s_last = 0;

// Pagina de socorro: aparece quando o filesystem nao foi enviado. Sem isso o
// AP sobe servindo 404 e parece que o firmware quebrou.
static const char FALLBACK_HTML[] =
    "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<body style='background:#000;color:#fff;font:16px/1.5 system-ui;padding:24px'>"
    "<h1 style='color:#ffcc00'>Filesystem nao enviado</h1>"
    "<p>O firmware subiu, mas <code>data/index.html</code> nao esta no LittleFS.</p>"
    "<p><code>upload</code> envia so o firmware. O filesystem e um passo separado:</p>"
    "<pre style='background:#111;padding:12px;border:1px solid #444'>pio run -t uploadfs</pre>"
    "</body>";

static size_t buildStateJson(char* out, size_t cap) {
    const GnssSnapshot& g = gnssSnapshot();
    const TelemetryStatus& t = telemetryStatus();

    const LoraStatus& lr = loraStatus();

    // JSON montado na mao: campos fixos e poucos, ArduinoJson aqui so somaria
    // dependencia e heap.
    size_t p = snprintf(out, cap,
        "{\"fix\":%s,"
        "\"lat\":%.7f,\"lon\":%.7f,"
        "\"alt\":%.1f,\"spd\":%.2f,"
        "\"cog\":%.1f,\"cogHas\":%s,\"cogFrozen\":%s,"
        "\"sats\":%lu,\"inView\":%lu,\"snr\":%lu,\"hdop\":%.2f,"
        "\"utc\":\"%s\",\"timeValid\":%s,"
        "\"chars\":%lu,\"cks\":%lu,\"sent\":%lu,"
        "\"age\":%lu,\"up\":%lu,"
        "\"tst\":%u,\"tbuf\":%u,\"tcap\":%u,\"tstored\":%lu,\"tdup\":%lu,"
        "\"tdrop\":%lu,\"tcode\":%d,\"trssi\":%d,"
        "\"lup\":%s,\"ltx\":%lu,\"lrx\":%lu,\"lbad\":%lu,\"lrssi\":%d,",
        g.fix ? "true" : "false",
        g.lat, g.lon,
        g.altM, g.speedKmh,
        g.courseDeg, g.courseHas ? "true" : "false", g.courseFrozen ? "true" : "false",
        (unsigned long)g.sats, (unsigned long)g.satsInView, (unsigned long)g.snrMaxDb, g.hdop,
        g.utc, g.timeValid ? "true" : "false",
        (unsigned long)g.chars, (unsigned long)g.cksErr, (unsigned long)g.sentencesOk,
        (unsigned long)g.fixAgeMs, (unsigned long)g.uptimeS,
        (unsigned)t.state, (unsigned)t.buffered, (unsigned)t.capacity,
        (unsigned long)t.stored, (unsigned long)t.duplicates,
        (unsigned long)t.dropped, (int)t.lastCode, (int)t.rssi,
        lr.up ? "true" : "false", (unsigned long)lr.txCount,
        (unsigned long)lr.rxCount, (unsigned long)lr.rxBad, (int)lr.lastRssi);

    // snprintf devolve o tamanho que CABERIA, nao o escrito. Sem este teto,
    // um truncamento faria `cap - p` estourar para um numero gigante e as
    // escritas seguintes passariam do fim do buffer.
    if (p >= cap) return cap - 1;

    // --- contatos ouvidos no radio -----------------------------------------
    // O radar so desenha o que existe: sem pacote, o array vai vazio e a tela
    // mostra SEM CONTATO. Nesta fase todo contato e "ok" ou "perdido" - quem
    // decide alerta e o CPA/TCPA, que ainda nao existe. Nada de inventar
    // gravidade a partir de distancia: esta descartado no SCOPE, com motivo.
    p += snprintf(out + p, cap - p, "\"peers\":[");
    uint8_t n = 0, shown = 0;
    const LoraPeer* peers = loraPeers(&n);
    for (uint8_t i = 0; i < n && p < cap - 128; i++) {
        if (peers[i].node == 0) continue;
        p += snprintf(out + p, cap - p,
            "%s{\"id\":\"trator-%02u\",\"dist\":%.0f,\"brg\":%.0f,\"state\":\"%s\"}",
            shown ? "," : "", (unsigned)peers[i].node,
            peers[i].distM, peers[i].bearingDeg,
            peers[i].stale ? "perdido" : "ok");
        shown++;
    }
    p += snprintf(out + p, cap - p, "]}");
    return p;
}

void webBegin() {
    // O AP da cabine e sempre ligado: e por ele que o operador ve a tela, e
    // ele nao pode depender de nada externo. O modo STA so entra quando ha uma
    // rede de descarga configurada em secrets.h - e mesmo assim como adicional,
    // nunca no lugar do AP.
    //
    // Efeito colateral do AP_STA no ESP32: os dois radios compartilham canal,
    // entao ao associar na rede do galpao o AP muda de canal e o celular do
    // operador reconecta sozinho. E o preco de ter os dois no mesmo radio.
    WiFi.mode(telemetryStaConfigured() ? WIFI_AP_STA : WIFI_AP);
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1),
                      IPAddress(192, 168, 4, 1),
                      IPAddress(255, 255, 255, 0));
    WiFi.softAP(AP_SSID, AP_PASSWORD, AP_CHANNEL, /*hidden*/ 0, AP_MAX_CLIENTS);

    // Potencia reduzida: corta o pico de corrente que derruba a placa
    // alimentada so por USB, e ainda sobra alcance para a cabine.
    WiFi.setTxPower(AP_TX_POWER);
    Serial.printf("[WIFI] tx_power=%d (0,25 dBm por unidade)\n", (int)WiFi.getTxPower());

    Serial.printf("[WIFI] AP \"%s\" senha \"%s\" -> http://%s\n",
                  AP_SSID, AP_PASSWORD, WiFi.softAPIP().toString().c_str());

    // --- filesystem ---------------------------------------------------------
    // Sem format-on-fail de proposito: formatar esconderia justamente o erro
    // que precisa ser visto (filesystem nunca enviado).
    s_fsOk = LittleFS.begin(false) && LittleFS.exists("/index.html");
    if (s_fsOk) {
        File f = LittleFS.open("/index.html", "r");
        Serial.printf("[FS] LittleFS ok - index.html %u bytes\n", (unsigned)f.size());
        f.close();
    } else {
        Serial.println(F("[FS] !! index.html ausente no LittleFS."));
        Serial.println(F("[FS]    Rode: pio run -t uploadfs   (upload NAO envia data/)"));
    }

    // --- rotas --------------------------------------------------------------
    if (s_fsOk) {
        server.serveStatic("/", LittleFS, "/")
              .setDefaultFile("index.html")
              .setCacheControl("no-store");
    }
    server.onNotFound([](AsyncWebServerRequest* req) {
        req->send(s_fsOk ? 404 : 200, "text/html", FALLBACK_HTML);
    });

    // --- SSE ----------------------------------------------------------------
    events.onConnect([](AsyncEventSourceClient* client) {
        Serial.println(F("[SSE] cliente conectado"));
        char buf[1280];
        buildStateJson(buf, sizeof(buf));
        client->send(buf, "gnss", millis());   // estado imediato, sem esperar 1 s
    });
    server.addHandler(&events);

    server.begin();
    Serial.println(F("[HTTP] servidor no ar na porta 80"));
}

void webTick() {
    const uint32_t now = millis();
    if (now - s_last < SSE_INTERVAL_MS) return;
    s_last = now;

    if (events.count() == 0) return;   // ninguem ouvindo, nao gasta heap

    char buf[1280];
    buildStateJson(buf, sizeof(buf));
    events.send(buf, "gnss", now);
}
