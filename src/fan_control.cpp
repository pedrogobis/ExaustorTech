#include "fan_control.h"

// =============================================================================
// MovingAverageFilter
// =============================================================================

MovingAverageFilter::MovingAverageFilter()
    : sum_(0.0f), index_(0), count_(0) {
    for (uint8_t i = 0; i < Config::TEMP_MOVING_AVG_WINDOW; ++i) {
        buffer_[i] = 0.0f;
    }
}

void MovingAverageFilter::reset() {
    sum_ = 0.0f;
    index_ = 0;
    count_ = 0;
    for (uint8_t i = 0; i < Config::TEMP_MOVING_AVG_WINDOW; ++i) {
        buffer_[i] = 0.0f;
    }
}

float MovingAverageFilter::addSample(float sample) {
    if (count_ == Config::TEMP_MOVING_AVG_WINDOW) {
        sum_ -= buffer_[index_];
    } else {
        ++count_;
    }

    buffer_[index_] = sample;
    sum_ += sample;
    index_ = static_cast<uint8_t>((index_ + 1U) % Config::TEMP_MOVING_AVG_WINDOW);

    return value();
}

float MovingAverageFilter::value() const {
    if (count_ == 0) {
        return 0.0f;
    }
    return sum_ / static_cast<float>(count_);
}

// =============================================================================
// FanController
// =============================================================================

FanController::FanController()
    : autoFanActive_(false),
      potFilterInitialized_(false),
      potFilteredScaled_(0) {}

void FanController::resetAutoHysteresis() {
    autoFanActive_ = false;
}

void FanController::resetPotFilter() {
    potFilterInitialized_ = false;
    potFilteredScaled_ = 0;
}

uint8_t FanController::computeAutoPwm(float tempC) {
    const float turnOffTempC =
        Config::AUTO_TEMP_START_C - Config::AUTO_TEMP_HYSTERESIS_C;

    // Maquina de estados com histerese na transicao de 20 C
    if (!autoFanActive_) {
        if (tempC < Config::AUTO_TEMP_START_C) {
            return Config::FAN_PWM_OFF;
        }
        autoFanActive_ = true;
    } else {
        if (tempC < turnOffTempC) {
            autoFanActive_ = false;
            return Config::FAN_PWM_OFF;
        }
    }

    // Dentro da banda de histerese [19 C, 20 C], mantem rotacao minima segura
    if (tempC <= Config::AUTO_TEMP_START_C) {
        return Config::FAN_PWM_MIN_ACTIVE;
    }

    // Acima ou igual a 32 C, opera em velocidade maxima (100%)
    if (tempC >= Config::AUTO_TEMP_MAX_C) {
        return Config::FAN_PWM_MAX;
    }

    // Interpolacao linear proporcional: [20 C .. 32 C] -> [FAN_PWM_MIN_ACTIVE .. 255]
    const float spanTemp = Config::AUTO_TEMP_MAX_C - Config::AUTO_TEMP_START_C;
    const float ratio = (tempC - Config::AUTO_TEMP_START_C) / spanTemp;
    const float spanPwm =
        static_cast<float>(Config::FAN_PWM_MAX - Config::FAN_PWM_MIN_ACTIVE);
    const float pwmFloat =
        static_cast<float>(Config::FAN_PWM_MIN_ACTIVE) + (ratio * spanPwm);

    return static_cast<uint8_t>(pwmFloat + 0.5f);
}

uint8_t FanController::computeManualPwm(uint16_t adcValue, uint16_t adcMax) const {
    if (adcMax == 0) {
        return Config::FAN_PWM_OFF;
    }

    if (adcValue > adcMax) {
        adcValue = adcMax;
    }

    // Limiar da zona morta (~5% do curso total do potenciometro)
    const uint16_t deadzoneThreshold = static_cast<uint16_t>(
        (static_cast<float>(adcMax) * Config::MANUAL_DEADZONE_PERCENT / 100.0f) + 0.5f);

    if (adcValue < deadzoneThreshold) {
        return Config::FAN_PWM_OFF;
    }

    if (adcValue >= adcMax || deadzoneThreshold >= adcMax) {
        return Config::FAN_PWM_MAX;
    }

    // Mapeamento suave do restante do curso [~5% .. 100%] -> [~40% .. 100%] PWM
    const float ratio = static_cast<float>(adcValue - deadzoneThreshold) /
                        static_cast<float>(adcMax - deadzoneThreshold);
    const float spanPwm =
        static_cast<float>(Config::FAN_PWM_MAX - Config::FAN_PWM_MIN_ACTIVE);
    const float pwmFloat =
        static_cast<float>(Config::FAN_PWM_MIN_ACTIVE) + (ratio * spanPwm);

    return static_cast<uint8_t>(pwmFloat + 0.5f);
}

uint16_t FanController::filterPotentiometer(uint16_t rawSample) {
    // Filtro EMA em ponto fixo (evita ponto flutuante em alta frequencia no AVR)
    const uint32_t scaledSample =
        static_cast<uint32_t>(rawSample) << Config::POT_EMA_SHIFT;

    if (!potFilterInitialized_) {
        potFilteredScaled_ = scaledSample;
        potFilterInitialized_ = true;
        return rawSample;
    }

    // y[n] = y[n-1] + (x[n] - y[n-1]) / 2^shift
    if (scaledSample >= potFilteredScaled_) {
        potFilteredScaled_ += (scaledSample - potFilteredScaled_) >> Config::POT_EMA_SHIFT;
    } else {
        potFilteredScaled_ -= (potFilteredScaled_ - scaledSample) >> Config::POT_EMA_SHIFT;
    }

    return static_cast<uint16_t>(
        (potFilteredScaled_ + (1UL << (Config::POT_EMA_SHIFT - 1U))) >> Config::POT_EMA_SHIFT);
}

uint8_t FanController::pwmToPercent(uint8_t pwm) {
    // Arredondamento inteiro exato de (pwm * 100) / 255
    return static_cast<uint8_t>((static_cast<uint16_t>(pwm) * 100U + 127U) / 255U);
}
