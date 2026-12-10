#pragma once

#include "types.h"

// =============================================================================
// Modulo de Telemetria / Debug via Monitor Serial
// =============================================================================

namespace Telemetry {

// Imprime cabecalho inicial com resumo de pinagem e parametros.
void printStartupBanner();

// Imprime evento imediato ao alternar o modo de operacao.
void printModeChanged(ControlMode newMode);

// Imprime linha periodica de telemetria (Modo, Temperatura, Umidade e Velocidade).
void printStatus(const SystemState& state);

} // namespace Telemetry
