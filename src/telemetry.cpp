#include "telemetry.h"

#include <Arduino.h>
#include "config.h"

namespace Telemetry {

void printStartupBanner() {
    Serial.println();
    Serial.println(F("=================================================="));
    Serial.println(F("  ExaustorTech - Controle de Exaustao 12V (PWM)"));
    Serial.println(F("=================================================="));
    Serial.print(F("Plataforma: "));
    Serial.print(Config::PLATFORM_NAME);
    Serial.print(F(" | Pinos -> DHT: "));
    Serial.print(Config::PIN_DHT);
    Serial.print(F(" | Botao: "));
    Serial.print(Config::PIN_BUTTON);
    Serial.print(F(" | PWM: "));
    Serial.print(Config::PIN_FAN_PWM);
    Serial.print(F(" | Pot: "));
    Serial.println(Config::PIN_POT);
    Serial.print(F("Modo Inicial: AUTO | Curva: "));
    Serial.print(Config::AUTO_TEMP_START_C, 1);
    Serial.print(F("C.."));
    Serial.print(Config::AUTO_TEMP_MAX_C, 1);
    Serial.print(F("C (Histerese: "));
    Serial.print(Config::AUTO_TEMP_HYSTERESIS_C, 1);
    Serial.println(F("C)"));
    Serial.print(F("PWM Min Ativo: "));
    Serial.print(Config::FAN_PWM_MIN_ACTIVE);
    Serial.print(F("/255 | Zona Morta Manual: < "));
    Serial.print(Config::MANUAL_DEADZONE_PERCENT, 0);
    Serial.println(F("%"));
    Serial.println(F("--------------------------------------------------"));
}

void printModeChanged(ControlMode newMode) {
    Serial.print(F("[EVENTO] Modo alterado para: "));
    Serial.println(controlModeToString(newMode));
}

void printStatus(const SystemState& state) {
    Serial.print(F("[TELEMETRIA] Modo: "));
    Serial.print(controlModeToString(state.mode));

    Serial.print(F(" | Temp: "));
    if (state.sensor.hasValidReading) {
        Serial.print(state.sensor.filteredTempC, 1);
        Serial.print(F(" C"));
    } else {
        Serial.print(F("--.- C"));
    }

    Serial.print(F(" | Umid: "));
    if (state.sensor.hasValidReading) {
        Serial.print(state.sensor.humidityPct, 1);
        Serial.print(F(" %"));
    } else {
        Serial.print(F("--.- %"));
    }

    Serial.print(F(" | Velocidade: "));
    Serial.print(state.fanPercent);
    Serial.print(F("% (PWM: "));
    Serial.print(state.fanPwm);
    Serial.print(F("/255)"));

    if (state.sensor.sensorFault) {
        Serial.print(F(" [ALERTA: FALHA DHT11]"));
    }

    Serial.println();
}

} // namespace Telemetry
