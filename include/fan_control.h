#pragma once

#include <stdint.h>
#include "config.h"

// =============================================================================
// Modulo de Logica de Controle dos Coolers (Portavel / Independente de Hardware)
// =============================================================================
// Implementa:
// - Media movel simples para suavizar leituras do DHT11
// - Controle Automatico com curva 20 C..32 C -> ~40%..100% e histerese
// - Controle Manual via potenciometro com zona morta inicial (< ~5% -> OFF)
// - Filtro exponencial leve (EMA) para leitura estavel do ADC
// =============================================================================

class MovingAverageFilter {
public:
    MovingAverageFilter();

    void reset();
    float addSample(float sample);

    float value() const;
    uint8_t count() const { return count_; }
    bool hasSamples() const { return count_ > 0; }

private:
    float buffer_[Config::TEMP_MOVING_AVG_WINDOW];
    float sum_;
    uint8_t index_;
    uint8_t count_;
};

class FanController {
public:
    FanController();

    // Calcula PWM no Modo Automatico usando histerese na transicao de 20 C
    // e rampa linear proporcional de 20 C (PWM ~102 / 40%) ate 32 C (PWM 255 / 100%).
    uint8_t computeAutoPwm(float tempC);

    // Calcula PWM no Modo Manual mapeando ADC (0..adcMax) com zona morta < ~5%
    // para desligar completamente e rampa de ~40% ate 100% no restante do curso.
    uint8_t computeManualPwm(uint16_t adcValue,
                             uint16_t adcMax = Config::ADC_MAX_VALUE) const;

    // Aplica suavizacao leve (EMA) no sinal analogico do potenciometro.
    uint16_t filterPotentiometer(uint16_t rawSample);

    // Converte valor PWM (0..255) em porcentagem inteira (0..100%).
    static uint8_t pwmToPercent(uint8_t pwm);

    // Reinicia o estado de histerese do modo automatico (ex.: ao trocar de modo).
    void resetAutoHysteresis();

    // Reinicia o filtro do potenciometro.
    void resetPotFilter();

    bool isAutoFanActive() const { return autoFanActive_; }

private:
    bool autoFanActive_;
    bool potFilterInitialized_;
    uint32_t potFilteredScaled_;
};
