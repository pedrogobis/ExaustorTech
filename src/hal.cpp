#include "hal.h"

#include <Arduino.h>
#include <DHT.h>
#include <math.h>
#include "config.h"

namespace {

// Instancia unica do sensor DHT11 encapsulada na HAL
DHT dhtSensor(Config::PIN_DHT, DHT11);

} // namespace

namespace HardwareHal {

void begin() {
    Serial.begin(Config::SERIAL_BAUD_RATE);

#if defined(ARDUINO_USB_CDC_ON_BOOT) && (ARDUINO_USB_CDC_ON_BOOT == 1)
    // Aguarda brevemente o host abrir o USB Serial/JTAG nativo do ESP32-C3,
    // sem bloquear o boot quando operando de forma autonoma sem PC conectado.
    const uint32_t serialWaitStartMs = millis();
    while (!Serial && (millis() - serialWaitStartMs) < 1500U) {
        delay(10);
    }
#endif

    // Botao fisico conectado entre pino digital e GND com pull-up interno
    pinMode(Config::PIN_BUTTON, INPUT_PULLUP);

    // Potenciometro conectado a entrada analogica
    pinMode(Config::PIN_POT, INPUT);

    // Configuracao de ADC e PWM conforme a arquitetura alvo
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32)
    analogReadResolution(12);
    analogSetPinAttenuation(Config::PIN_POT, ADC_11db);

    #if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
        // ESP32 Arduino Core 3.x
        ledcAttach(Config::PIN_FAN_PWM,
                   Config::FAN_PWM_FREQ_HZ,
                   Config::FAN_PWM_RES_BITS);
    #else
        // ESP32 Arduino Core 2.x
        ledcSetup(Config::FAN_PWM_CHANNEL,
                  Config::FAN_PWM_FREQ_HZ,
                  Config::FAN_PWM_RES_BITS);
        ledcAttachPin(Config::PIN_FAN_PWM, Config::FAN_PWM_CHANNEL);
    #endif
#else
    // Arduino Uno (ATmega328P) - Pino D9 (Timer1 PWM ~490 Hz)
    pinMode(Config::PIN_FAN_PWM, OUTPUT);
#endif

    // Garante coolers desligados na inicializacao
    setFanPwm(Config::FAN_PWM_OFF);

    // Inicializa sensor DHT11
    dhtSensor.begin();
}

void setFanPwm(uint8_t pwm) {
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32)
    #if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
        ledcWrite(Config::PIN_FAN_PWM, pwm);
    #else
        ledcWrite(Config::FAN_PWM_CHANNEL, pwm);
    #endif
#else
    analogWrite(Config::PIN_FAN_PWM, pwm);
#endif
}

bool isButtonPressedRaw() {
    // Logica ativa em nivel BAIXO (INPUT_PULLUP -> botao fecha para GND)
    return digitalRead(Config::PIN_BUTTON) == LOW;
}

uint16_t readPotentiometerRaw() {
    return static_cast<uint16_t>(analogRead(Config::PIN_POT));
}

bool readDht(float& outTempC, float& outHumidityPct) {
    const float humidity = dhtSensor.readHumidity();
    const float tempC = dhtSensor.readTemperature();

    if (isnan(humidity) || isnan(tempC)) {
        return false;
    }

    outTempC = tempC;
    outHumidityPct = humidity;
    return true;
}

uint32_t millisNow() {
    return millis();
}

} // namespace HardwareHal
