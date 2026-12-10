#pragma once

#include <stdint.h>
#if defined(ARDUINO)
    #include <Arduino.h>
#endif

// =============================================================================
// Configuracoes de Hardware e Parametros do Sistema (ExaustorTech)
// =============================================================================
// Toda dependencia de pinagem e resolucao de perifericos fica centralizada aqui
// para suportar ESP32-C3 (alvo principal), ESP32 classico e Arduino Uno
// sem alterar a logica de controle.
// =============================================================================

namespace Config {

// -----------------------------------------------------------------------------
// 1. Pinagem e Caracteristicas de Hardware por Plataforma
// -----------------------------------------------------------------------------
#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(ARDUINO_ESP32C3_DEV)
    // Pinagem oficial para ESP32-C3 SuperMini (alinhada com bancada):
    // - Evita GPIO18/19 (USB D-/D+ nativo) e GPIO20/21 (UART0)
    // - Evita pinos de strapping (GPIO2, GPIO8, GPIO9) e LED onboard (GPIO8)
    // - Usa canal ADC1 (GPIO0 / ADC1_CH0) para compatibilidade com Wi-Fi/BLE
    constexpr const char* PLATFORM_NAME = "ESP32-C3";
    constexpr uint8_t PIN_POT = 0;            // GPIO0 - Potenciometro 10k (ADC1_CH0, 3.3V!)
    constexpr uint8_t PIN_FAN_PWM = 1;        // GPIO1 - Modulo MOSFET (pino SIG, LEDC PWM)
    constexpr uint8_t PIN_BUTTON = 3;         // GPIO3 - Botao fisico (INPUT_PULLUP -> GND)
    constexpr uint8_t PIN_DHT = 4;            // GPIO4 - Sensor DHT11 (DATA, 3.3V)

    constexpr uint16_t ADC_MAX_VALUE = 4095;  // ADC 12 bits no ESP32-C3 (0..4095)
    constexpr uint32_t FAN_PWM_FREQ_HZ = 1000;// Frequencia PWM via LEDC (Hz)
    constexpr uint8_t FAN_PWM_RES_BITS = 8;   // Resolucao 8 bits (0..255)
    constexpr uint8_t FAN_PWM_CHANNEL = 0;    // Canal LEDC (usado no ESP32 Arduino Core v2)
#elif defined(ARDUINO_ARCH_ESP32) || defined(ESP32)
    // Pinagem para ESP32 classico (ex.: Wemos D1 Mini ESP32)
    constexpr const char* PLATFORM_NAME = "ESP32";
    constexpr uint8_t PIN_DHT = 4;            // GPIO4  - Sensor DHT11
    constexpr uint8_t PIN_BUTTON = 18;        // GPIO18 - Botao fisico (INPUT_PULLUP -> GND)
    constexpr uint8_t PIN_FAN_PWM = 19;       // GPIO19 - Modulo MOSFET (pino SIG)
    constexpr uint8_t PIN_POT = 34;           // GPIO34 - Potenciometro 10k (ADC1, input-only)

    constexpr uint16_t ADC_MAX_VALUE = 4095;  // ADC 12 bits no ESP32 (0..4095)
    constexpr uint32_t FAN_PWM_FREQ_HZ = 1000;// Frequencia PWM via LEDC (Hz)
    constexpr uint8_t FAN_PWM_RES_BITS = 8;   // Resolucao 8 bits (0..255)
    constexpr uint8_t FAN_PWM_CHANNEL = 0;    // Canal LEDC (usado no ESP32 Arduino Core v2)
#else
    // Pinagem legada para Arduino Uno (ATmega328P)
    constexpr const char* PLATFORM_NAME = "Arduino Uno";
    constexpr uint8_t PIN_DHT = 2;            // D2  - Sensor DHT11
    constexpr uint8_t PIN_BUTTON = 3;         // D3  - Botao fisico (INPUT_PULLUP -> GND)
    constexpr uint8_t PIN_FAN_PWM = 9;        // D9  - Modulo MOSFET IRF520 (pino SIG, PWM)
#if defined(ARDUINO)
    constexpr uint8_t PIN_POT = A0;           // A0  - Potenciometro linear 10k
#else
    constexpr uint8_t PIN_POT = 14;           // A0 == 14 no Arduino Uno (fallback para testes host)
#endif

    constexpr uint16_t ADC_MAX_VALUE = 1023;  // ADC 10 bits no Arduino Uno (0..1023)
#endif

// -----------------------------------------------------------------------------
// 2. Comunicacao Serial / Telemetria
// -----------------------------------------------------------------------------
constexpr uint32_t SERIAL_BAUD_RATE = 115200;
constexpr uint32_t TELEMETRY_INTERVAL_MS = 2000;

// -----------------------------------------------------------------------------
// 3. Sensor DHT11 e Filtragem
// -----------------------------------------------------------------------------
constexpr uint32_t SENSOR_READ_INTERVAL_MS = 2000;
constexpr uint8_t TEMP_MOVING_AVG_WINDOW = 4;      // Media movel das ultimas 4 leituras (~8s)
constexpr uint8_t SENSOR_MAX_CONSECUTIVE_ERRORS = 5;

// -----------------------------------------------------------------------------
// 4. Botao Fisico (Debounce por Software)
// -----------------------------------------------------------------------------
constexpr uint32_t BUTTON_DEBOUNCE_MS = 50;

// -----------------------------------------------------------------------------
// 5. Controle PWM dos Coolers 12V (2 fios via MOSFET IRF520)
// -----------------------------------------------------------------------------
constexpr uint8_t FAN_PWM_OFF = 0;
constexpr uint8_t FAN_PWM_MIN_ACTIVE = 102;        // ~40% de 255 (em torno de 100, vence inercia)
constexpr uint8_t FAN_PWM_MAX = 255;               // 100%

// Curva de Temperatura no Modo Automatico
constexpr float AUTO_TEMP_START_C = 20.0f;         // >= 20 C liga na rotacao minima segura
constexpr float AUTO_TEMP_MAX_C = 32.0f;           // >= 32 C atinge 100% (PWM = 255)
constexpr float AUTO_TEMP_HYSTERESIS_C = 1.0f;     // Desliga somente abaixo de 19.0 C apos ligado

// -----------------------------------------------------------------------------
// 6. Modo Manual (Potenciometro)
// -----------------------------------------------------------------------------
constexpr float MANUAL_DEADZONE_PERCENT = 5.0f;    // Abaixo de ~5% do curso desliga os coolers
constexpr uint32_t MANUAL_UPDATE_INTERVAL_MS = 25; // Atualizacao responsiva (~40 Hz)
constexpr uint8_t POT_EMA_SHIFT = 2;               // Filtro EMA leve (peso 1/4) contra ruido de ADC

} // namespace Config
