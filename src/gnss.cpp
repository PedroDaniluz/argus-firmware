#include <Arduino.h>
#include <TinyGPSPlus.h>

#include "gnss.h"
#include "pins.h"
#include "config.h"
#include "heading_hold.h"

static TinyGPSPlus  gps;
static HardwareSerial gpsSerial(GPS_UART_NUM);
static HeadingHold  heading(COG_FREEZE_MPS);
static GnssSnapshot snap;

// --- campos NMEA que o TinyGPSPlus nao expoe -------------------------------
// gps.satellites.value() vem do $GPGGA e conta satelites USADOS na solucao:
// sem fix ele e 0 por definicao, mesmo com o receptor rastreando meio ceu.
// O que diz se a antena esta ouvindo e o $GPGSV: satelites em vista e SNR.
static TinyGPSCustom gsvInView;      // GSV campo 3
static TinyGPSCustom gsvSnr[4];      // GSV campos 7, 11, 15, 19 (ate 4 sats por sentenca)
static TinyGPSCustom ggaQuality;     // GGA campo 6

static uint32_t s_lastDiag   = 0;
static uint32_t s_bootMs     = 0;
static bool     s_everFixed  = false;
static bool     s_warnedMute = false;
static uint32_t s_snrMax     = 0;    // maximo observado desde o ultimo log

void gnssBegin() {
    snap = GnssSnapshot{};
    strcpy(snap.utc, "--");
    s_bootMs = millis();

    gsvInView.begin(gps, "GPGSV", 3);
    for (int i = 0; i < 4; i++) gsvSnr[i].begin(gps, "GPGSV", 7 + 4 * i);
    ggaQuality.begin(gps, "GPGGA", 6);

    gpsSerial.begin(GPS_BAUD, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);

    Serial.printf("[GNSS] HardwareSerial%d @ %lu 8N1  RX=GPIO%d  TX=GPIO%d\n",
                  GPS_UART_NUM, (unsigned long)GPS_BAUD, PIN_GPS_RX, PIN_GPS_TX);
}

static void buildUtc() {
    if (gps.date.isValid() && gps.time.isValid() && gps.date.year() > 2000) {
        snprintf(snap.utc, sizeof(snap.utc), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                 gps.date.year(), gps.date.month(), gps.date.day(),
                 gps.time.hour(), gps.time.minute(), gps.time.second());
        snap.timeValid = true;
    } else {
        strcpy(snap.utc, "--");
        snap.timeValid = false;
    }
}

void gnssUpdate() {
    while (gpsSerial.available() > 0) {
        gps.encode(gpsSerial.read());
    }

    // --- diagnostico (sempre valido, mesmo sem fix) -------------------------
    snap.chars        = gps.charsProcessed();
    snap.cksErr       = gps.failedChecksum();
    snap.sentencesOk  = gps.passedChecksum();
    snap.sentencesFix = gps.sentencesWithFix();
    snap.sats         = gps.satellites.isValid() ? gps.satellites.value() : 0;
    snap.uptimeS      = (millis() - s_bootMs) / 1000;

    // Rastreio: sobe mesmo sem fix, e e o que separa "buscando" de "surdo".
    if (gsvInView.isUpdated())  snap.satsInView = (uint32_t)atoi(gsvInView.value());
    if (ggaQuality.isUpdated()) snap.fixQuality = (uint8_t)atoi(ggaQuality.value());
    for (int i = 0; i < 4; i++) {
        if (!gsvSnr[i].isUpdated()) continue;
        uint32_t snr = (uint32_t)atoi(gsvSnr[i].value());   // campo vazio => 0
        if (snr > s_snrMax) s_snrMax = snr;
    }

    // --- posicao ------------------------------------------------------------
    const bool locOk = gps.location.isValid() && gps.location.age() < FIX_STALE_MS;
    snap.fixAgeMs = gps.location.isValid() ? gps.location.age() : 0;
    snap.fix      = locOk;

    if (locOk) {
        snap.lat = gps.location.lat();
        snap.lon = gps.location.lng();
        if (!s_everFixed) {
            s_everFixed = true;
            Serial.printf("[GNSS] PRIMEIRO FIX em %lus\n", (unsigned long)snap.uptimeS);
        }
    }

    snap.altM     = gps.altitude.isValid() ? gps.altitude.meters() : 0.0f;
    snap.hdop     = gps.hdop.isValid() ? (float)gps.hdop.hdop() : 0.0f;
    snap.speedKmh = (locOk && gps.speed.isValid()) ? gps.speed.kmph() : 0.0f;
    snap.speedMps = (locOk && gps.speed.isValid()) ? gps.speed.mps()  : 0.0f;

    // --- rumo com congelamento ----------------------------------------------
    heading.update(gps.course.isValid() ? (float)gps.course.deg() : 0.0f,
                   snap.speedMps,
                   locOk && gps.course.isValid() && gps.speed.isValid());
    snap.courseHas    = heading.has();
    snap.courseFrozen = heading.frozen();
    snap.courseDeg    = heading.course();

    buildUtc();
}

void gnssDiagnosticsTick() {
    const uint32_t now = millis();
    if (now - s_lastDiag < DIAG_INTERVAL_MS) return;
    s_lastDiag = now;

    // Janela de 2 s para o SNR: o valor interessa como "melhor sinal agora",
    // nao como maximo historico.
    snap.snrMaxDb = s_snrMax;
    s_snrMax = 0;

    if (snap.fix) {
        Serial.printf(
            "[GNSS] FIX  lat=%.7f lon=%.7f  vel=%.2fkm/h  cog=%.1f%s  "
            "em_uso=%lu hdop=%.2f alt=%.1fm  utc=%s  age=%lums\n",
            snap.lat, snap.lon, snap.speedKmh,
            snap.courseDeg, snap.courseFrozen ? "(congelado)" : "",
            (unsigned long)snap.sats, snap.hdop, snap.altM,
            snap.utc, (unsigned long)snap.fixAgeMs);
    } else {
        Serial.printf(
            "[GNSS] SEM FIX  chars=%lu cks_err=%lu sent_ok=%lu | "
            "em_uso=%lu em_vista=%lu snr_max=%lu qual=%u | t=%lus\n",
            (unsigned long)snap.chars, (unsigned long)snap.cksErr,
            (unsigned long)snap.sentencesOk,
            (unsigned long)snap.sats, (unsigned long)snap.satsInView,
            (unsigned long)snap.snrMaxDb, snap.fixQuality,
            (unsigned long)snap.uptimeS);
    }

    // --- heuristicas: transformam o contador em causa provavel --------------
    if (snap.chars == 0 && snap.uptimeS >= 5 && !s_warnedMute) {
        s_warnedMute = true;
        Serial.println(F("[GNSS] !! chars=0: NADA chega na UART."));
        Serial.println(F("[GNSS]    1) RX/TX invertidos -> ver include/pins.h"));
        Serial.println(F("[GNSS]    2) rail do GNSS desligado -> ver log [PMU]"));
    }
    if (snap.chars > 0) s_warnedMute = false;

    if (snap.chars > 500 && snap.sentencesOk == 0) {
        Serial.println(F("[GNSS] !! chars sobe mas nenhuma sentenca fecha: baud errado."));
        Serial.println(F("[GNSS]    Teste GPS_BAUD = 115200 em include/config.h"));
    }
    // NMEA chegando bem, mas o receptor nao enxerga nada no ceu por muito
    // tempo: o problema e de RF, nao de UART. Antena no conector errado (o
    // T-Beam tem dois u.FL: GPS e LoRa), antena solta, ou ambiente interno.
    if (!snap.fix && snap.sentencesOk > 20 && snap.satsInView == 0 && snap.uptimeS >= 60) {
        Serial.println(F("[GNSS] !! NMEA ok, mas 0 satelites EM VISTA apos 60s."));
        Serial.println(F("[GNSS]    Problema de RF: antena no u.FL errado, solta, ou ceu bloqueado."));
    }
    if (!snap.fix && snap.satsInView > 0 && snap.snrMaxDb == 0 && snap.uptimeS >= 60) {
        Serial.println(F("[GNSS] !! Satelites em vista com SNR 0: antena nao esta captando."));
    }

    if (snap.sentencesOk > 0 && snap.cksErr > snap.sentencesOk / 4) {
        Serial.println(F("[GNSS] !! cks_err alto: baud errado ou cabo/solda ruim."));
    }
}

const GnssSnapshot& gnssSnapshot() { return snap; }
