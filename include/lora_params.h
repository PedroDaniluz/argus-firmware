#pragma once
#include <stdint.h>

// ============================================================================
//  PARAMETROS DE RADIO - O ARQUIVO MAIS PERIGOSO DO PROJETO.
//
//  Todos os nos incluem este header, e e por isso que ele existe. Se dois nos
//  divergirem em UM parametro - frequencia, spreading factor, largura de
//  banda, coding rate ou sync word - o resultado nao e erro, nao e log, nao e
//  pacote corrompido: e SILENCIO ABSOLUTO. Os dois transmitem felizes, os
//  dois escutam, e nenhum ouve nada. O sintoma e identico ao de radio
//  queimado, e e o bug mais caro de achar em LoRa.
//
//  Nao copie estes valores para lugar nenhum. Nao os passe por parametro.
//  Mudou aqui, todos os nos precisam ser regravados juntos.
// ============================================================================

// --- banda -----------------------------------------------------------------
// 923,0 MHz. A escolha e do hardware mais restrito, nao do mais folgado:
//
//   T-Beam V1.2   modulo SX1276 de 923 MHz - e ele quem manda
//   Heltec V3     SX1262 de 863-928 - cobre 923 de sobra
//
// Dentro da faixa ISM de 915-928 MHz liberada no Brasil (a outra e 902-907,5).
//
// Trocar de banda so vale se as DUAS placas aceitarem: um radio de 868
// transmitindo em 915 tem filtro e casamento de antena errados e o alcance
// despenca sem dar erro nenhum. Mudou aqui, regrave todos os nos juntos.
static const float    LORA_FREQ_MHZ   = 923.0f;

// --- modulacao -------------------------------------------------------------
// SF9 / 125 kHz / 4:5 e o meio-termo para fazenda: ~82 ms de tempo no ar para
// o pacote de 20 bytes, alcance de quilometros em campo aberto, e folga de
// ar para varios nos transmitindo a 1 Hz. SF maior alcanca mais e ocupa o ar
// por muito mais tempo; SF menor e o contrario.
static const float    LORA_BW_KHZ     = 125.0f;
static const uint8_t  LORA_SF         = 9;
static const uint8_t  LORA_CR         = 5;      // 4/5

// Sync word 0x12 = rede privada. 0x34 e o valor publico do LoRaWAN e faria os
// nos ouvirem gateways alheios (e vice-versa). A RadioLib traduz este byte
// para o formato de cada chip (SX126x usa dois bytes).
static const uint8_t  LORA_SYNC_WORD  = 0x12;

static const uint16_t LORA_PREAMBLE   = 8;

// 17 dBm (50 mW). O SX1262 chega a 22 e o SX1276 a 20, mas 17 e onde os dois
// funcionam igual, sem depender do PA_BOOST do 1276 nem estourar consumo.
static const int8_t   LORA_TX_DBM     = 17;

// ============================================================================
//  Pacote de posicao - 20 bytes, binario, alinhado sem folga.
//
//  Campos inteiros de proposito: float na rede e uma forma de dois nos
//  discordarem sobre o mesmo numero. lat/lon em graus x 1e7 (int32) guardam
//  exatamente os 7 decimais que o resto do sistema usa.
// ============================================================================
static const uint8_t LORA_MAGIC   = 0xA6;   // descarta lixo de outras redes
static const uint8_t LORA_VERSION = 1;      // muda quando o layout mudar

struct __attribute__((packed)) LoraPosPacket {
    uint8_t  magic;
    uint8_t  version;
    uint8_t  node;         // 1..254, numero do trator
    uint8_t  flags;        // bit 0: rumo e medicao viva
    uint32_t ts;           // epoch UTC do GNSS - mesma hora em todos os nos
    int32_t  lat1e7;
    int32_t  lon1e7;
    uint16_t speedCms;     // cm/s
    uint16_t courseDdeg;   // decigraus, 0..3599
};

static const uint8_t LORA_FLAG_COURSE = 0x01;

static_assert(sizeof(LoraPosPacket) == 20, "layout do pacote mudou - todos os nos precisam concordar");
