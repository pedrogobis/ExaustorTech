#include <Arduino.h>

#include "button.h"
#include "config.h"
#include "fan_control.h"
#include "hal.h"
#include "telemetry.h"
#include "types.h"

// =============================================================================
// ExaustorTech - Ponto de Entrada do Firmware (Arduino Uno / ESP32-ready)
// =============================================================================
// Arquitetura totalmente nao-bloqueante baseada em millis().
// Modulos desacoplados:
//   - HardwareHal     : abstracao de pinos, PWM, ADC e DHT11 (Uno <-> ESP32)
//   - DebouncedButton : debounce por software com deteccao de borda
//   - FanController   : media movel, histerese, curva automatica e curva manual
//   - Telemetry       : formatacao e envio periodico via Monitor Serial
// =============================================================================

namespace {

SystemState gState;
DebouncedButton gModeButton(Config::BUTTON_DEBOUNCE_MS);
MovingAverageFilter gTempFilter;
FanController gFanController;

uint32_t gLastSensorReadMs = 0;
uint32_t gLastManualUpdateMs = 0;
uint32_t gLastTelemetryMs = 0;
bool gPwmInitialized = false;

void applyFanPwm(uint8_t pwm, bool forceWrite = false) {
    if (forceWrite || !gPwmInitialized || pwm != gState.fanPwm) {
        gState.fanPwm = pwm;
        gState.fanPercent = FanController::pwmToPercent(pwm);
        HardwareHal::setFanPwm(pwm);
        gPwmInitialized = true;
    }
}

void updateManualOutputNow() {
    const uint16_t rawPot = HardwareHal::readPotentiometerRaw();
    const uint16_t filteredPot = gFanController.filterPotentiometer(rawPot);
    gState.potRaw = filteredPot;

    const uint8_t targetPwm =
        gFanController.computeManualPwm(filteredPot, Config::ADC_MAX_VALUE);
    applyFanPwm(targetPwm);
}

void updateAutoOutputNow() {
    if (!gState.sensor.hasValidReading) {
        applyFanPwm(Config::FAN_PWM_OFF);
        return;
    }

    const uint8_t targetPwm =
        gFanController.computeAutoPwm(gState.sensor.filteredTempC);
    applyFanPwm(targetPwm);
}

void toggleOperatingMode() {
    if (gState.mode == ControlMode::AUTO) {
        gState.mode = ControlMode::MANUAL;
        gFanController.resetPotFilter();
        Telemetry::printModeChanged(gState.mode);
        // Resposta imediata ao potenciometro ao entrar no Modo Manual
        updateManualOutputNow();
    } else {
        gState.mode = ControlMode::AUTO;
        gFanController.resetAutoHysteresis();
        Telemetry::printModeChanged(gState.mode);
        // Reavalia imediatamente a temperatura filtrada ao voltar ao Modo Automatico
        updateAutoOutputNow();
    }
}

void taskButton(uint32_t nowMs) {
    const bool rawPressed = HardwareHal::isButtonPressedRaw();
    if (gModeButton.update(rawPressed, nowMs)) {
        toggleOperatingMode();
    }
}

void taskSensor(uint32_t nowMs) {
    if ((nowMs - gLastSensorReadMs) < Config::SENSOR_READ_INTERVAL_MS) {
        return;
    }
    gLastSensorReadMs = nowMs;

    float tempC = 0.0f;
    float humidityPct = 0.0f;

    // Continua lendo o DHT11 nos dois modos para manter telemetria e media movel
    // atualizadas; no Modo Manual a temperatura e ignorada pelo controle PWM.
    if (HardwareHal::readDht(tempC, humidityPct)) {
        gState.sensor.rawTempC = tempC;
        gState.sensor.humidityPct = humidityPct;
        gState.sensor.filteredTempC = gTempFilter.addSample(tempC);
        gState.sensor.hasValidReading = true;
        gState.sensor.consecutiveErrors = 0;
        gState.sensor.sensorFault = false;

        if (gState.mode == ControlMode::AUTO) {
            updateAutoOutputNow();
        }
    } else {
        if (gState.sensor.consecutiveErrors < 255) {
            ++gState.sensor.consecutiveErrors;
        }
        if (gState.sensor.consecutiveErrors >= Config::SENSOR_MAX_CONSECUTIVE_ERRORS) {
            gState.sensor.sensorFault = true;
        }
    }
}

void taskManualControl(uint32_t nowMs) {
    if (gState.mode != ControlMode::MANUAL) {
        return;
    }

    if ((nowMs - gLastManualUpdateMs) < Config::MANUAL_UPDATE_INTERVAL_MS) {
        return;
    }
    gLastManualUpdateMs = nowMs;

    updateManualOutputNow();
}

void taskTelemetry(uint32_t nowMs) {
    if ((nowMs - gLastTelemetryMs) < Config::TELEMETRY_INTERVAL_MS) {
        return;
    }
    gLastTelemetryMs = nowMs;

    Telemetry::printStatus(gState);
}

} // namespace

void setup() {
    HardwareHal::begin();

    const uint32_t nowMs = HardwareHal::millisNow();
    gState.mode = ControlMode::AUTO;
    gModeButton.reset(HardwareHal::isButtonPressedRaw(), nowMs);

    gLastSensorReadMs = nowMs;
    gLastManualUpdateMs = nowMs;
    gLastTelemetryMs = nowMs;

    applyFanPwm(Config::FAN_PWM_OFF, true);
    Telemetry::printStartupBanner();
}

void loop() {
    const uint32_t nowMs = HardwareHal::millisNow();

    taskButton(nowMs);
    taskSensor(nowMs);
    taskManualControl(nowMs);
    taskTelemetry(nowMs);
}
