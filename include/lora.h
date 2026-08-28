#pragma once
#include <stdint.h>

// ============================================================================
//  lora - broadcast de posicao a 1 Hz e tabela de contatos.
//
//  Broadcast puro: sem endereco de destino, sem ACK, sem retransmissao. Cada
//  no grita a propria posicao e escuta a dos outros. Se um pacote se perde, o
//  proximo vem em 1 s - retransmitir posicao velha seria pior que perder.
//
//  Esta fase NAO decide alerta. Todo contato ouvido entra como "ok"; o que
//  decide risco e a geometria de convergencia (CPA/TCPA), que vem em seguida.
//  Alerta por limiar de distancia esta descartado no SCOPE, com motivo.
// ============================================================================

struct LoraPeer {
    uint8_t  node;         // numero do trator (1..254)
    bool     stale;        // sem pacote ha mais de PEER_STALE_MS
    double   lat, lon;
    float    speedMps;
    float    courseDeg;
    bool     courseValid;
    float    distM;        // distancia ate o no local
    float    bearingDeg;   // rumo ABSOLUTO para ele (0 = norte)
    int16_t  rssi;
    int8_t   snr;
    uint32_t ageMs;        // desde o ultimo pacote ouvido
};

struct LoraStatus {
    bool     up;           // radio inicializou
    int16_t  initCode;     // codigo da RadioLib quando up == false
    uint32_t txCount;
    uint32_t rxCount;
    uint32_t rxBad;        // pacotes descartados (magic/versao/tamanho)
    int16_t  lastRssi;
    int8_t   lastSnr;
    uint8_t  peerCount;
};

void loraBegin();
void loraTick();                       // do loop(): transmite e drena o RX

const LoraStatus& loraStatus();
// Contatos frescos primeiro; `count` recebe quantos estao preenchidos.
const LoraPeer* loraPeers(uint8_t* count);
