#include <Arduino.h>
#include <RadioLib.h>

#include "lora.h"
#include "lora_params.h"
#include "pins.h"
#include "config.h"
#include "gnss.h"
#include "geo.h"

// ---------------------------------------------------------------------------
//  O radio muda entre as placas, o resto do arquivo nao. A RadioLib da a mesma
//  API para os dois chips, entao a diferenca cabe nesta declaracao.
//
//    Heltec V3   SX1262, com TCXO alimentado pelo DIO3 e chave de RF no DIO2
//    T-Beam V1.2 SX1276, sem nada disso
// ---------------------------------------------------------------------------
#if defined(ARGUS_BOARD_HELTEC_V3)
static SPIClass spiLora(HSPI);
static SX1262 radio = new Module(PIN_LORA_NSS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, spiLora);
#elif defined(ARGUS_BOARD_TBEAM)
static SPIClass spiLora(VSPI);
static SX1276 radio = new Module(PIN_LORA_NSS, PIN_LORA_DIO0, PIN_LORA_RST, PIN_LORA_DIO1, spiLora);
#endif

static LoraStatus s_st = {};
static LoraPeer   s_peers[PEER_MAX] = {};
static uint32_t   s_peerLastMs[PEER_MAX] = {};
static uint32_t   s_lastTx = 0;
static uint32_t   s_nextTxDelay = LORA_PERIOD_MS;

// Marcado na interrupcao, tratado no loop: dentro da ISR nao se fala em SPI.
static volatile bool s_rxFlag = false;
static void IRAM_ATTR onRadioRx() { s_rxFlag = true; }

// ------------------------------------------------------------------ init ---
void loraBegin() {
    spiLora.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_NSS);

#if defined(ARGUS_BOARD_HELTEC_V3)
    // 1,8 V no TCXO: e o que a placa usa. Com o valor errado o radio nem
    // inicializa, e o codigo de erro nao aponta para o oscilador.
    int st = radio.begin(LORA_FREQ_MHZ, LORA_BW_KHZ, LORA_SF, LORA_CR,
                         LORA_SYNC_WORD, LORA_TX_DBM, LORA_PREAMBLE, 1.8f);
#else
    int st = radio.begin(LORA_FREQ_MHZ, LORA_BW_KHZ, LORA_SF, LORA_CR,
                         LORA_SYNC_WORD, LORA_TX_DBM, LORA_PREAMBLE);
#endif

    if (st != RADIOLIB_ERR_NONE) {
        s_st.up = false;
        s_st.initCode = (int16_t)st;
        Serial.printf("[LORA] !! begin() falhou: %d\n", st);
        Serial.println(F("[LORA]    -3 = SPI/chip nao responde (pinos ou alimentacao)"));
        Serial.println(F("[LORA]    -11/-12 = parametro fora da faixa do modulo (banda!)"));
        return;
    }

#if defined(ARGUS_BOARD_HELTEC_V3)
    // Sem isto o SX1262 transmite para lugar nenhum: no Heltec V3 quem comuta
    // a antena entre TX e RX e o DIO2. O radio responde tudo certo, o log diz
    // que transmitiu, e nao sai nada da placa.
    radio.setDio2AsRfSwitch(true);
#endif

    radio.setPacketReceivedAction(onRadioRx);
    st = radio.startReceive();
    if (st != RADIOLIB_ERR_NONE) {
        Serial.printf("[LORA] !! startReceive() falhou: %d\n", st);
    }

    s_st.up = true;
    Serial.printf("[LORA] no %u | %.1f MHz SF%u BW%.0f CR4/%u sync 0x%02X %d dBm\n",
                  (unsigned)NODE_NUM, LORA_FREQ_MHZ, (unsigned)LORA_SF, LORA_BW_KHZ,
                  (unsigned)LORA_CR, LORA_SYNC_WORD, (int)LORA_TX_DBM);
}

// -------------------------------------------------------------- contatos ---
static LoraPeer* peerSlot(uint8_t node) {
    for (uint8_t i = 0; i < PEER_MAX; i++) {
        if (s_peers[i].node == node) return &s_peers[i];
    }
    // Slot livre, ou o contato mais antigo: com a tabela cheia, quem sumiu ha
    // mais tempo e quem menos importa.
    uint8_t victim = 0;
    for (uint8_t i = 0; i < PEER_MAX; i++) {
        if (s_peers[i].node == 0) { victim = i; break; }
        if (s_peerLastMs[i] < s_peerLastMs[victim]) victim = i;
    }
    s_peers[victim] = LoraPeer{};
    s_peers[victim].node = node;
    return &s_peers[victim];
}

static void handlePacket() {
    LoraPosPacket pkt;
    const int st = radio.readData((uint8_t*)&pkt, sizeof(pkt));

    // Rearma o RX sempre, inclusive em erro: um radio que para de escutar por
    // causa de um pacote ruim fica surdo para sempre, sem log nenhum.
    radio.startReceive();

    if (st != RADIOLIB_ERR_NONE) { s_st.rxBad++; return; }

    // Pacote de outra rede, ou de firmware de outra versao: descarta calado,
    // mas conta - rxBad subindo com rxCount parado e sinal de convivio com
    // outra rede na mesma frequencia.
    if (radio.getPacketLength() != sizeof(pkt) ||
        pkt.magic != LORA_MAGIC || pkt.version != LORA_VERSION) {
        s_st.rxBad++;
        return;
    }
    if (pkt.node == NODE_NUM || pkt.node == 0) return;   // eco de si mesmo

    s_st.rxCount++;
    s_st.lastRssi = (int16_t)radio.getRSSI();
    s_st.lastSnr  = (int8_t)radio.getSNR();

    LoraPeer* p = peerSlot(pkt.node);
    p->lat         = pkt.lat1e7 / 10000000.0;
    p->lon         = pkt.lon1e7 / 10000000.0;
    p->speedMps    = pkt.speedCms / 100.0f;
    p->courseValid = (pkt.flags & LORA_FLAG_COURSE) != 0;
    p->courseDeg   = pkt.courseDdeg / 10.0f;
    p->rssi        = s_st.lastRssi;
    p->snr         = s_st.lastSnr;
    p->stale       = false;
    s_peerLastMs[p - s_peers] = millis();
}

// --------------------------------------------------------------- envio ---
static void transmitPosition() {
    const GnssSnapshot& g = gnssSnapshot();

    // Sem fix nao ha o que transmitir. Mandar 0,0 colocaria o trator no Golfo
    // da Guine na tela do vizinho - mesma regra da telemetria.
    if (!g.fix || !g.timeValid) return;

    LoraPosPacket pkt;
    pkt.magic      = LORA_MAGIC;
    pkt.version    = LORA_VERSION;
    pkt.node       = NODE_NUM;
    pkt.flags      = (g.courseHas && !g.courseFrozen) ? LORA_FLAG_COURSE : 0;
    pkt.ts         = g.epoch;
    pkt.lat1e7     = (int32_t)llround(g.lat * 10000000.0);
    pkt.lon1e7     = (int32_t)llround(g.lon * 10000000.0);
    pkt.speedCms   = (uint16_t)(g.speedMps * 100.0f + 0.5f);
    pkt.courseDdeg = (uint16_t)(g.courseDeg * 10.0f + 0.5f);

    const int st = radio.transmit((uint8_t*)&pkt, sizeof(pkt));
    radio.startReceive();          // transmit() sai do modo de escuta

    if (st == RADIOLIB_ERR_NONE) {
        s_st.txCount++;
    } else {
        Serial.printf("[LORA] !! transmit falhou: %d\n", st);
    }
}

// ---------------------------------------------------------------- loop ---
void loraTick() {
    if (!s_st.up) return;

    if (s_rxFlag) {
        s_rxFlag = false;
        handlePacket();
    }

    const uint32_t now = millis();
    if (now - s_lastTx >= s_nextTxDelay) {
        s_lastTx = now;
        // Jitter novo a cada volta: dois nos que subirem no mesmo instante
        // colidiriam para sempre com periodo fixo.
        s_nextTxDelay = LORA_PERIOD_MS + (uint32_t)random(LORA_JITTER_MS);
        transmitPosition();
    }

    // Envelhecimento e geometria: recalculados a cada volta porque a nossa
    // propria posicao muda mesmo quando nao chega pacote novo.
    const GnssSnapshot& g = gnssSnapshot();
    uint8_t alive = 0;
    for (uint8_t i = 0; i < PEER_MAX; i++) {
        if (s_peers[i].node == 0) continue;
        s_peers[i].ageMs = now - s_peerLastMs[i];
        s_peers[i].stale = s_peers[i].ageMs > PEER_STALE_MS;
        if (g.fix) {
            s_peers[i].distM      = (float)geoDistance(g.lat, g.lon, s_peers[i].lat, s_peers[i].lon);
            s_peers[i].bearingDeg = (float)geoBearing(g.lat, g.lon, s_peers[i].lat, s_peers[i].lon);
        }
        alive++;
    }
    s_st.peerCount = alive;
}

const LoraStatus& loraStatus() { return s_st; }

const LoraPeer* loraPeers(uint8_t* count) {
    if (count) *count = PEER_MAX;
    return s_peers;
}
