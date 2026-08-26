#pragma once
#include <stdint.h>

// ============================================================================
//  Mapa de pinos - LILYGO T-Beam V1.2
//  ESTE E O ARQUIVO QUE VOCE MEXE PARA TESTAR A PLACA.
//  Os pinos variam entre revisoes (V0.7 / V1.0 / V1.1 / V1.2).
// ============================================================================

// --- I2C: PMU (AXP2101) ----------------------------------------------------
static const int  I2C_SDA = 21;
static const int  I2C_SCL = 22;

static const uint8_t ADDR_PMU = 0x34;   // AXP2101
// Esta placa nao tem OLED. O scan I2C do boot lista o que houver no barramento.

// --- GNSS (NEO-6M) ---------------------------------------------------------
// PIN_GPS_RX = pino do ESP32 que RECEBE o TX do modulo GPS.
// GPIO 34..39 do ESP32 sao INPUT-ONLY: servem para RX, NUNCA para TX.
//
// Se `chars` ficar em 0 no diagnostico, o primeiro teste e inverter estes
// dois valores. Como 34 e input-only, a inversao valida e:
//     PIN_GPS_RX = 12;  PIN_GPS_TX = 34;   <-- NAO compila logicamente (34 nao
//                                              transmite), o ESP32 aceita mas
//                                              o TX fica mudo.
// Na pratica: teste PIN_GPS_RX = 12 e PIN_GPS_TX = -1 (sem TX). O NEO-6M so
// precisa do TX->RX para cuspir NMEA; o RX do GPS so serve para configura-lo.
static const int PIN_GPS_RX = 34;   // ESP32 <- GPS TX
static const int PIN_GPS_TX = 12;   // ESP32 -> GPS RX

// UART de hardware dedicada ao GNSS (UART0 e o USB, UART2 fica livre).
static const int GPS_UART_NUM = 1;

// --- LED da placa ----------------------------------------------------------
static const int PIN_LED = 4;
