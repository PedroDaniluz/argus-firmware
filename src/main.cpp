// ============================================================================
//  ARGUS - Fase 1
//  No unico: le o GNSS, sobe um AP Wi-Fi proprio e serve uma pagina com a
//  posicao ao vivo. Sem LoRa, sem deteccao de proximidade, sem API.
// ============================================================================
#include <Arduino.h>

#include "config.h"
#include "pins.h"
#include "board.h"
#include "gnss.h"
#include "webui.h"
#include "telemetry.h"

void setup() {
    Serial.begin(115200);
    delay(300);                      // tempo do CH9102 enumerar antes do banner

    Serial.println();
    Serial.println(F("========================================"));
    Serial.printf ("  ARGUS  %s  no=%s\n", FW_PHASE, NODE_ID);
    Serial.println(F("========================================"));

    pinMode(PIN_LED, OUTPUT);
    digitalWrite(PIN_LED, LOW);

    // Ordem obrigatoria: I2C -> PMU -> GNSS.
    // O rail que alimenta o NEO-6M vem do AXP2101; abrir a UART antes de
    // energizar o modulo so produz silencio.
    boardI2CBegin();
    pmuBegin();
    delay(200);                      // o modulo GNSS precisa de um instante pos-rail

    gnssBegin();

    // O radio Wi-Fi e o maior pico de corrente do boot. Se a placa resetar com
    // "Brownout detector was triggered", e aqui - ver README, secao Brownout.
    Serial.println(F("[SYS] subindo Wi-Fi (pico de corrente)"));
    delay(100);
    webBegin();
    telemetryBegin();   // depois do Wi-Fi: ele so associa a estacao apos o AP

    Serial.printf("[SYS] pronto. Diagnostico GNSS a cada 2 s. Heap livre: %lu B\n",
                  (unsigned long)ESP.getFreeHeap());
}

void loop() {
    gnssUpdate();             // drena a UART todo loop, sem delay
    gnssDiagnosticsTick();    // log serial a cada 2 s
    webTick();                // push SSE a cada 1 s
    telemetryTick();          // enfileira uma amostra a cada 5 s (o envio e outra tarefa)

    // LED aceso = com fix. Piscando lento = sem fix.
    const GnssSnapshot& g = gnssSnapshot();
    digitalWrite(PIN_LED, g.fix ? HIGH : ((millis() / 500) % 2));
}
