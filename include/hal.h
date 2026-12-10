#pragma once

#include <stdint.h>

// =============================================================================
// Camada de Abstracao de Hardware (HAL)
// =============================================================================
// Isola chamadas especificas de placa (Arduino Uno AVR vs ESP32 LEDC/ADC/GPIO).
// Ao migrar para ESP32 Mini, apenas este modulo e include/config.h precisam
// refletir particularidades do microcontrolador.
// =============================================================================

namespace HardwareHal {

// Inicializa Serial, GPIOs, PWM dos coolers e sensor DHT11.
void begin();

// Aplica sinal PWM (0..255) no pino SIG do modulo MOSFET IRF520.
void setFanPwm(uint8_t pwm);

// Retorna true se o botao fisico (INPUT_PULLUP -> GND) estiver pressionado.
bool isButtonPressedRaw();

// Le valor analogico bruto do potenciometro (0..1023 no Uno, 0..4095 no ESP32).
uint16_t readPotentiometerRaw();

// Le temperatura (C) e umidade (%) do sensor DHT11.
// Retorna false caso a leitura falhe (NaN).
bool readDht(float& outTempC, float& outHumidityPct);

// Retorna tempo decorrido desde o boot em milissegundos.
uint32_t millisNow();

} // namespace HardwareHal
