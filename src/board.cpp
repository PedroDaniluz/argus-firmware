#include <Arduino.h>
#include <Wire.h>
#include <XPowersLib.h>

#include "board.h"
#include "pins.h"
#include "config.h"

static XPowersAXP2101 pmu;
static bool s_pmuOk = false;

void boardI2CBegin() {
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(400000);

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

bool i2cPresent(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

bool pmuBegin() {
    if (!i2cPresent(ADDR_PMU)) {
        Serial.println(F("[PMU] AXP2101 ausente (0x34 sem resposta)."));
        Serial.println(F("[PMU] Placa sem PMU: GNSS deve estar alimentado direto."));
        s_pmuOk = false;
        return false;
    }

    if (!pmu.begin(Wire, ADDR_PMU, I2C_SDA, I2C_SCL)) {
        Serial.println(F("[PMU] 0x34 respondeu mas begin() falhou."));
        s_pmuOk = false;
        return false;
    }

    // Liga TODOS os rails candidatos em 3300 mV. Qual deles alimenta o NEO-6M
    // varia com a revisao da placa; ligar todos custa nada e evita o modo de
    // falha "GPS mudo para sempre".
    pmu.setDC1Voltage(PMU_RAIL_MV);    pmu.enableDC1();
    pmu.setALDO1Voltage(PMU_RAIL_MV);  pmu.enableALDO1();
    pmu.setALDO2Voltage(PMU_RAIL_MV);  pmu.enableALDO2();
    pmu.setALDO3Voltage(PMU_RAIL_MV);  pmu.enableALDO3();
    pmu.setALDO4Voltage(PMU_RAIL_MV);  pmu.enableALDO4();

    // --- protecao contra brownout no boot do Wi-Fi -------------------------
    // O radio Wi-Fi puxa picos de ~300 mA ao iniciar. O AXP2101 sai de fabrica
    // limitando a entrada USB em 500 mA e carregando a bateria em corrente
    // alta ao mesmo tempo: o pico do radio nao cabe no que sobra, a tensao
    // afunda e o ESP32 reseta com "Brownout detector was triggered".
    pmu.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA);
    pmu.setChargerConstantCurr(PMU_CHARGE_CURRENT);
    pmu.setSysPowerDownVoltage(2600);   // so corta quando afunda de verdade

    pmu.disableTSPinMeasure();   // T-Beam nao tem termistor na bateria
    pmu.enableBattVoltageMeasure();
    pmu.enableVbusVoltageMeasure();
    pmu.enableSystemVoltageMeasure();

    Serial.println(F("[PMU] AXP2101 ok - DC1 + ALDO1..ALDO4 em 3300 mV"));
    Serial.printf("[PMU] DC1=%dmV ALDO1=%dmV ALDO2=%dmV ALDO3=%dmV ALDO4=%dmV\n",
                  pmu.getDC1Voltage(), pmu.getALDO1Voltage(), pmu.getALDO2Voltage(),
                  pmu.getALDO3Voltage(), pmu.getALDO4Voltage());
    Serial.printf("[PMU] vbus=%umV sys=%umV batt=%umV %s\n",
                  pmu.getVbusVoltage(), pmu.getSystemVoltage(), pmu.getBattVoltage(),
                  pmu.isBatteryConnect() ? "(bateria presente)" : "(sem bateria)");

    s_pmuOk = true;
    return true;
}

bool pmuPresent() { return s_pmuOk; }

uint16_t pmuBatteryMillivolts() {
    if (!s_pmuOk) return 0;
    return pmu.getBattVoltage();
}
