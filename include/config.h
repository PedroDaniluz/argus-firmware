#pragma once
#include <stdint.h>

// ============================================================================
//  Configuracao do no - Fase 1
// ============================================================================

// --- identidade ------------------------------------------------------------
// Vem do secrets.h, junto da chave da API: identidade e credencial andam
// coladas para nao divergirem (divergencia = 403 e envio desligado).
#if !__has_include("secrets.h")
#error "Falta include/secrets.h (nao versionado). Veja a secao Credenciais do README."
#endif
#include "secrets.h"
#if !defined(ARGUS_NODE_ID)
#error "secrets.h nao define identidade para esta placa (ARGUS_NODE_ID/NUM/DEVICE_KEY)."
#endif

#define NODE_ID   ARGUS_NODE_ID
#define NODE_NUM  ARGUS_NODE_NUM
#define FW_PHASE  "fase-2"

// --- Access Point (AP puro, sem modo station nesta fase) -------------------
#define AP_SSID     NODE_ID
#define AP_PASSWORD "trator1234"      // >= 8 chars, exigencia do WPA2
static const uint8_t AP_CHANNEL     = 6;
static const uint8_t AP_MAX_CLIENTS = 4;
// IP fixo 192.168.4.1 (default do ESP32 em modo AP, fixado explicitamente).

// Potencia de TX do Wi-Fi. O default (19,5 dBm) puxa o maior pico de corrente
// e e o gatilho classico de brownout no T-Beam alimentado so por USB. 15 dBm
// cobre a cabine inteira de sobra. Se ainda houver brownout, desca para
// WIFI_POWER_11dBm.
#define AP_TX_POWER WIFI_POWER_15dBm

// --- GNSS ------------------------------------------------------------------
// NEO-6M sai de fabrica em 9600 8N1. Se `cks_err` subir muito, teste 115200.
static const uint32_t GPS_BAUD = 9600;

// --- temporizacao ----------------------------------------------------------
static const uint32_t DIAG_INTERVAL_MS   = 2000;  // log serial de diagnostico
static const uint32_t SSE_INTERVAL_MS    = 1000;  // push para o navegador (1 Hz = taxa do NEO-6M)
static const uint32_t FIX_STALE_MS       = 5000;  // sem sentenca valida por isso => fix velho

// --- congelamento de rumo --------------------------------------------------
// COG do GNSS e derivado da diferenca entre posicoes sucessivas. Parado, e
// ruido puro e gira aleatoriamente. Abaixo deste limiar, segura o ultimo valor.
static const float COG_FREEZE_MPS = 0.6f;   // 0,6 m/s ~= 2,16 km/h

// --- telemetria (Fase 3, transporte) ---------------------------------------
// A fazenda nao tem cobertura: o no NAO tem rota para a internet enquanto
// trabalha. Nada aqui e POST sincrono por leitura - e buffer em RAM com
// descarga oportunista quando aparece um enlace conhecido.
#define DEVICE_CODE NODE_ID           // tem que casar com o prefixo da chave
#define API_INGEST_URL "https://2-25-120-48.sslip.io/api/ingest/locations"

static const uint32_t TELE_PERIOD_S       = 5;    // uma amostra a cada 5 s
static const uint16_t TELE_BUFFER_SAMPLES = 600;  // ~50 min de buffer (16,8 kB)
static const uint8_t  TELE_BATCH_MAX      = 50;   // teto da API; 51 devolve 400

// Backoff de falha transitoria (5xx, timeout, sem rota).
static const uint32_t TELE_BACKOFF_MIN_MS = 5000;
static const uint32_t TELE_BACKOFF_MAX_MS = 300000;   // 5 min
// 401 nao e para martelar: a chave so volta se alguem trocar a credencial.
static const uint32_t TELE_BACKOFF_AUTH_MS = 900000;  // 15 min

// --- radio LoRa ------------------------------------------------------------
// Broadcast de posicao a 1 Hz. Os PARAMETROS de radio nao ficam aqui: estao em
// lora_params.h, um header so para todos os nos - ver o aviso la.
static const uint32_t LORA_PERIOD_MS = 1000;

// Jitter aleatorio somado a cada transmissao. Sem ele, dois nos que subirem
// juntos colidem no mesmo instante a cada segundo, para sempre, e nenhum ouve
// o outro. Com hora do GNSS daria para fatiar o segundo em slots por no, mas
// isso exige o PPS ligado - sem PPS, o erro de fase chega a centenas de ms.
static const uint32_t LORA_JITTER_MS = 250;

// Sem pacote por este tempo, o contato vira "perdido" na tela em vez de
// continuar desenhado onde estava - posicao velha e pior que ausencia.
static const uint32_t PEER_STALE_MS  = 10000;
static const uint8_t  PEER_MAX       = 6;

// --- rails do PMU ----------------------------------------------------------
static const uint16_t PMU_RAIL_MV = 3300;

// Corrente de carga da bateria. Alta demais, ela compete com o pico do radio
// pela corrente da porta USB (tipicamente 500 mA) e derruba a placa no boot.
#define PMU_CHARGE_CURRENT XPOWERS_AXP2101_CHG_CUR_300MA
