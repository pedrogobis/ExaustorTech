#pragma once

#include <stdint.h>

// =============================================================================
// Modulo de Botao Fisico com Debounce por Software (Nao-Bloqueante)
// =============================================================================
// Independente de hardware: recebe o estado eletrico bruto (pressionado ou nao)
// e o timestamp atual em milissegundos, detectando borda de acionamento estavel.
// =============================================================================

class DebouncedButton {
public:
    explicit DebouncedButton(uint32_t debounceMs);

    // Inicializa o estado interno para evitar disparo falso no boot.
    void reset(bool initialPressedState, uint32_t nowMs);

    // Atualiza o filtro de debounce.
    // Retorna true UMA unica vez na transicao estavel de solto -> pressionado.
    bool update(bool rawPressed, uint32_t nowMs);

    // Estado estavel atual do botao.
    bool isPressed() const { return stablePressed_; }

private:
    uint32_t debounceMs_;
    bool lastRawPressed_;
    bool stablePressed_;
    uint32_t lastChangeMs_;
    bool initialized_;
};
