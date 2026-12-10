#pragma once

#include <stdint.h>

// =============================================================================
// Tipos de Dominio Compartilhados
// =============================================================================

enum class ControlMode : uint8_t {
    AUTO = 0,
    MANUAL = 1
};

struct SensorData {
    float rawTempC = 0.0f;
    float filteredTempC = 0.0f;
    float humidityPct = 0.0f;
    bool hasValidReading = false;
    bool sensorFault = false;
    uint8_t consecutiveErrors = 0;
};

struct SystemState {
    ControlMode mode = ControlMode::AUTO;
    SensorData sensor;
    uint16_t potRaw = 0;
    uint8_t fanPwm = 0;
    uint8_t fanPercent = 0;
};

inline const char* controlModeToString(ControlMode mode) {
    return (mode == ControlMode::AUTO) ? "AUTO" : "MANUAL";
}
