#pragma once
#include <stdint.h>

// ============================================================================
//  Mapa de pinos - ESTE E O ARQUIVO QUE VOCE MEXE PARA TESTAR A PLACA.
//  A placa e escolhida pelo env do platformio.ini, nao por edicao aqui.
// ============================================================================

#if defined(ARGUS_BOARD_HELTEC_V3)
// ---------------------------------------------------------------------------
//  Heltec WiFi LoRa 32 V3  (ESP32-S3 + SX1262)
//  GNSS e um NEO-6M EXTERNO: esta placa nao traz GPS.
// ---------------------------------------------------------------------------

// I2C do OLED. O display nao e usado, mas o scan do boot continua util para
// saber se o barramento esta vivo - e para o IMU, se ele entrar depois.
static const int I2C_SDA = 17;
static const int I2C_SCL = 18;

// UART do GNSS. No ESP32-S3 qualquer GPIO serve para UART (matriz de GPIO),
// entao o criterio foi so escolher pinos livres: 47 e 48 nao tem funcao de
// boot, nao sao strapping e nao esbarram no radio (8-14), no OLED (17/18),
// no USB (19/20), no console (43/44) nem no Vext/LED (35/36/37).
static const int PIN_GPS_RX = 47;   // ESP32 <- TX do GPS
static const int PIN_GPS_TX = 48;   // ESP32 -> RX do GPS
static const int GPS_UART_NUM = 1;

static const int PIN_LED = 35;

// Radio SX1262 (o modulo de 863-928 MHz da placa).
static const int PIN_LORA_NSS  = 8;
static const int PIN_LORA_SCK  = 9;
static const int PIN_LORA_MOSI = 10;
static const int PIN_LORA_MISO = 11;
static const int PIN_LORA_RST  = 12;
static const int PIN_LORA_BUSY = 13;
static const int PIN_LORA_DIO1 = 14;

// Trilho Vext (3,3 V comutado), ATIVO EM LOW. Se o GPS estiver alimentado por
// ele e este pino ficar solto, o modulo fica mudo para sempre - exatamente a
// mesma armadilha do rail do PMU no T-Beam, por outro mecanismo. O firmware
// liga o Vext sempre, entao funciona tanto no 3V3 fixo quanto no Vext.
static const int PIN_VEXT = 36;

#elif defined(ARGUS_BOARD_TBEAM)
// ---------------------------------------------------------------------------
//  LILYGO T-Beam V1.2  (ESP32 + NEO-6M + AXP2101)
// ---------------------------------------------------------------------------

static const int I2C_SDA = 21;
static const int I2C_SCL = 22;
static const uint8_t ADDR_PMU = 0x34;   // AXP2101

// GPIO 34..39 do ESP32 sao INPUT-ONLY: servem para RX, NUNCA para TX.
// Se `chars` ficar em 0, o teste rapido e PIN_GPS_RX = 12 e PIN_GPS_TX = -1:
// o NEO-6M so precisa da linha TX->RX para cuspir NMEA.
static const int PIN_GPS_RX = 34;   // ESP32 <- TX do GPS
static const int PIN_GPS_TX = 12;   // ESP32 -> RX do GPS
static const int GPS_UART_NUM = 1;

static const int PIN_LED = 4;

// Radio SX1276.
static const int PIN_LORA_NSS  = 18;
static const int PIN_LORA_SCK  = 5;
static const int PIN_LORA_MOSI = 27;
static const int PIN_LORA_MISO = 19;
static const int PIN_LORA_RST  = 23;
static const int PIN_LORA_DIO0 = 26;
static const int PIN_LORA_DIO1 = 33;

#else
#error "Defina a placa no platformio.ini (-DARGUS_BOARD_HELTEC_V3 ou -DARGUS_BOARD_TBEAM)"
#endif
