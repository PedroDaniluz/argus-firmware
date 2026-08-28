#pragma once
#include <stdint.h>

// ============================================================================
//  telemetry - buffer local + descarga oportunista para a argus-webapi.
//
//  NAO e POST por leitura. A fazenda nao tem cobertura celular: o no passa a
//  maior parte da vida sem rota para a internet. O desenho e:
//
//      GNSS -> amostra a cada TELE_PERIOD_S -> buffer em RAM
//                                                 |
//                    quando aparece um enlace conhecido (galpao, sede)
//                                                 v
//                          lotes de ate 50 -> POST -> 202 -> limpa o lote
//
//  A ingestao e idempotente por (device, ts), entao reenviar o mesmo lote
//  depois de uma queda nao duplica nada. Depois de perder o link, replay e o
//  caso NORMAL, nao excecao: `duplicates` alto e sinal de saude, nao de erro.
// ============================================================================

enum TeleState : uint8_t {
    TELE_SEM_UPLINK = 0,   // nenhuma rede de descarga configurada (Fase 1 pura)
    TELE_PROCURANDO,       // configurada, ainda sem associacao
    TELE_OK,               // ultimo lote aceito
    TELE_FALHA,            // falha transitoria, em backoff
    TELE_CHAVE,            // 401 - chave invalida ou revogada
    TELE_CONFIG,           // 403 - deviceCode nao casa com a chave
    TELE_PAYLOAD           // 400 - payload malformado
};

struct TelemetryStatus {
    uint8_t  state;
    bool     staConfigured;
    bool     staConnected;
    int8_t   rssi;
    uint16_t buffered;
    uint16_t capacity;
    uint32_t stored;       // amostras gravadas pelo servidor
    uint32_t duplicates;   // reenviadas e reconhecidas (replay saudavel)
    uint32_t dropped;      // perdidas: buffer cheio, ou lote recusado com 400
    int16_t  lastCode;     // ultimo status HTTP; 0 = nenhum, -1 = erro de transporte
    uint32_t lastOkAgoS;   // segundos desde o ultimo 202; 0 = nunca houve
};

void telemetryBegin();

// Ha rede de descarga configurada? O webui usa isso para decidir entre AP puro
// e AP+STA, antes de telemetryBegin() rodar.
bool telemetryStaConfigured();
void telemetryTick();                        // do loop(): so amostra e enfileira
const TelemetryStatus& telemetryStatus();
