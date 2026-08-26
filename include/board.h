#pragma once
#include <stdint.h>

// ============================================================================
//  board - I2C, deteccao de periferico em runtime e energizacao dos rails.
//
//  A deteccao e por scan I2C em runtime, NAO por flag de compilacao: existem
//  lotes do T-Beam sem AXP2101 e o mesmo binario tem que rodar nos dois.
// ============================================================================

void boardI2CBegin();

// Faz um scan real no barramento (nao depende de lib).
bool i2cPresent(uint8_t addr);

// Energiza os rails que alimentam o GNSS (e a placa em geral).
// Sem isso, na V1.2 o NEO-6M fica mudo para sempre: a placa acende, o serial
// funciona e parece defeito de fabrica.
// Retorna false quando nao ha PMU no barramento (placa sem AXP2101 - nesse
// caso o GNSS ja e alimentado direto e nao ha nada a fazer).
bool pmuBegin();

bool pmuPresent();

// Tensao da bateria em mV; 0 quando nao ha PMU.
uint16_t pmuBatteryMillivolts();
