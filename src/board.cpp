#include <Arduino.h>
#include <Wire.h>

#include "board.h"
#include "pins.h"
#include "config.h"

#if defined(ARGUS_BOARD_TBEAM)
#include <XPowersLib.h>
static XPowersAXP2101 pmu;
#endif

static void i2cBeginAndScan() {
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(400000);
    // Teto de 10 ms por endereco. Num barramento sadio ninguem chega perto
    // disso; num barramento morto, e a diferenca entre 1 s e 6 s de boot
    // aparentemente travado.
    Wire.setTimeOut(10);

    // Scan completo no boot: e a informacao mais util quando a placa "nao faz
    // nada", porque mostra de imediato se o barramento esta vivo.
    Serial.println(F("[I2C] scan:"));
    uint8_t found = 0;
    for (uint8_t addr = 1; addr < 127; addr++) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            Serial.printf("[I2C]   0x%02X\n", addr);
            found++;
        }
    }
    if (found == 0) {
        Serial.println(F("[I2C]   nenhum dispositivo - verifique SDA/SCL"));
    }
}

#if defined(ARGUS_BOARD_HELTEC_V3)

void boardBegin() {
    // Vext e ativo em LOW. Ligado sempre: assim o GNSS funciona tanto no 3V3
    // fixo quanto no Vext, sem depender de como o cabo foi soldado. E como os
    // pull-ups do I2C dependem dele, tem que vir ANTES do scan.
    pinMode(PIN_VEXT, OUTPUT);
    digitalWrite(PIN_VEXT, LOW);
    delay(50);
    Serial.println(F("[PWR] Heltec V3: trilho Vext ligado (sem PMU nesta placa)"));

    i2cBeginAndScan();
}

#elif defined(ARGUS_BOARD_TBEAM)

static bool i2cPresent(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

void boardBegin() {
    i2cBeginAndScan();

    // Deteccao por scan I2C em runtime, nao por flag: ha lotes do T-Beam sem
    // AXP2101 e o mesmo binario tem que rodar nos dois.
    if (!i2cPresent(ADDR_PMU)) {
        Serial.println(F("[PWR] AXP2101 ausente (0x34 sem resposta)."));
        Serial.println(F("[PWR] Placa sem PMU: GNSS deve estar alimentado direto."));
        return;
    }
    if (!pmu.begin(Wire, ADDR_PMU, I2C_SDA, I2C_SCL)) {
        Serial.println(F("[PWR] 0x34 respondeu mas begin() falhou."));
        return;
    }

    // Liga TODOS os rails candidatos em 3300 mV. Qual deles alimenta o NEO-6M
    // varia com a revisao da placa; ligar todos custa nada e evita o modo de
    // falha "GPS mudo para sempre".
    pmu.setDC1Voltage(PMU_RAIL_MV);    pmu.enableDC1();
    pmu.setALDO1Voltage(PMU_RAIL_MV);  pmu.enableALDO1();
    pmu.setALDO2Voltage(PMU_RAIL_MV);  pmu.enableALDO2();
    pmu.setALDO3Voltage(PMU_RAIL_MV);  pmu.enableALDO3();
    pmu.setALDO4Voltage(PMU_RAIL_MV);  pmu.enableALDO4();

    // Protecao contra brownout no boot do Wi-Fi: o radio puxa picos de ~300 mA
    // e o AXP2101 sai de fabrica limitando a entrada USB em 500 mA, carregando
    // a bateria ao mesmo tempo. O pico nao cabe no que sobra e a placa reseta.
    pmu.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA);
    pmu.setChargerConstantCurr(PMU_CHARGE_CURRENT);
    pmu.setSysPowerDownVoltage(2600);

    pmu.disableTSPinMeasure();   // T-Beam nao tem termistor na bateria
    pmu.enableBattVoltageMeasure();
    pmu.enableVbusVoltageMeasure();
    pmu.enableSystemVoltageMeasure();

    Serial.println(F("[PWR] AXP2101 ok - DC1 + ALDO1..ALDO4 em 3300 mV"));
    Serial.printf("[PWR] vbus=%umV sys=%umV batt=%umV %s\n",
                  pmu.getVbusVoltage(), pmu.getSystemVoltage(), pmu.getBattVoltage(),
                  pmu.isBatteryConnect() ? "(bateria presente)" : "(sem bateria)");
}

#endif
