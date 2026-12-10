#include "button.h"

DebouncedButton::DebouncedButton(uint32_t debounceMs)
    : debounceMs_(debounceMs),
      lastRawPressed_(false),
      stablePressed_(false),
      lastChangeMs_(0),
      initialized_(false) {}

void DebouncedButton::reset(bool initialPressedState, uint32_t nowMs) {
    lastRawPressed_ = initialPressedState;
    stablePressed_ = initialPressedState;
    lastChangeMs_ = nowMs;
    initialized_ = true;
}

bool DebouncedButton::update(bool rawPressed, uint32_t nowMs) {
    if (!initialized_) {
        reset(rawPressed, nowMs);
        return false;
    }

    // Se a leitura bruta mudou (ruido/bouncing), reinicia o temporizador
    if (rawPressed != lastRawPressed_) {
        lastRawPressed_ = rawPressed;
        lastChangeMs_ = nowMs;
        return false;
    }

    // Subtracao unsigned garante seguranca no overflow de millis() (~49,7 dias)
    if ((nowMs - lastChangeMs_) >= debounceMs_) {
        if (stablePressed_ != rawPressed) {
            stablePressed_ = rawPressed;
            // Dispara evento apenas na borda de subida do estado pressionado
            if (stablePressed_) {
                return true;
            }
        }
    }

    return false;
}
