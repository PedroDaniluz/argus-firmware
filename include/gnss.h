#pragma once
#include <stdint.h>

// ============================================================================
//  gnss - leitura do NEO-6M em HardwareSerial + diagnostico.
//
//  HardwareSerial e nao SoftwareSerial: NMEA a 9600 com SoftwareSerial perde
//  caractere sob carga (Wi-Fi/AsyncTCP mexem no scheduler) e o parsing quebra
//  de forma intermitente - o pior tipo de bug para diagnosticar.
// ============================================================================

struct GnssSnapshot {
    // --- posicao (so valida quando fix == true) ----------------------------
    bool     fix;
    double   lat;
    double   lon;
    float    altM;
    float    speedKmh;
    float    speedMps;
    float    hdop;
    uint32_t sats;           // GGA: satelites USADOS na solucao (0 sem fix, por definicao)

    // --- rastreio (independe de fix) ---------------------------------------
    // Estes vem do $GPGSV e sao o que realmente diz se a antena esta ouvindo:
    // sem fix, `sats` acima e sempre 0, mas `satsInView`/`snrMax` nao.
    uint32_t satsInView;
    uint32_t snrMaxDb;       // SNR do melhor satelite, em dB-Hz
    uint8_t  fixQuality;     // GGA campo 6: 0=sem fix, 1=GPS, 2=DGPS

    // --- rumo --------------------------------------------------------------
    bool     courseHas;      // ha rumo para exibir
    bool     courseFrozen;   // o valor exibido esta congelado (trator parado)
    float    courseDeg;

    // --- tempo -------------------------------------------------------------
    // A hora do GNSS e a unica fonte de tempo confiavel do sistema: relogio
    // atomico de satelite, igual em todos os nos, sem deriva e sem depender
    // de rede. E a chave de idempotencia da ingestao e o que valida a
    // validade do certificado TLS. Nunca millis(), nunca RTC, nunca servidor.
    bool     timeValid;
    uint32_t epoch;          // segundos UTC desde 1970; 0 enquanto invalido
    char     utc[24];        // "2026-08-25T14:03:22Z"

    // --- diagnostico -------------------------------------------------------
    uint32_t chars;          // gps.charsProcessed()
    uint32_t cksErr;         // gps.failedChecksum()
    uint32_t sentencesOk;    // gps.passedChecksum()
    uint32_t sentencesFix;   // gps.sentencesWithFix()
    uint32_t fixAgeMs;       // idade da ultima posicao valida
    uint32_t uptimeS;
};

void  gnssBegin();
void  gnssUpdate();                   // chamar a cada loop, sem delay
void  gnssDiagnosticsTick();          // imprime no serial a cada DIAG_INTERVAL_MS
const GnssSnapshot& gnssSnapshot();
