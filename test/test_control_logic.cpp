#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>

#include "button.h"
#include "config.h"
#include "fan_control.h"
#include "types.h"

namespace {

bool approxEqual(float a, float b, float eps = 0.01f) {
    return std::fabs(a - b) <= eps;
}

void testMovingAverage() {
    MovingAverageFilter filter;
    assert(!filter.hasSamples());
    assert(filter.count() == 0);

    // Primeira amostra deve refletir imediatamente sem puxar para zero
    assert(approxEqual(filter.addSample(20.0f), 20.0f));
    assert(filter.count() == 1);

    assert(approxEqual(filter.addSample(22.0f), 21.0f));
    assert(approxEqual(filter.addSample(24.0f), 22.0f));
    assert(approxEqual(filter.addSample(26.0f), 23.0f));
    assert(filter.count() == Config::TEMP_MOVING_AVG_WINDOW);

    // Janela deslizante: descarta 20.0 e adiciona 28.0 -> (22+24+26+28)/4 = 25.0
    assert(approxEqual(filter.addSample(28.0f), 25.0f));
    assert(filter.count() == Config::TEMP_MOVING_AVG_WINDOW);

    filter.reset();
    assert(!filter.hasSamples());
}

void testAutoControlAndHysteresis() {
    FanController controller;

    // Abaixo de 20 C inicia desligado
    assert(controller.computeAutoPwm(15.0f) == 0);
    assert(controller.computeAutoPwm(19.9f) == 0);
    assert(!controller.isAutoFanActive());

    // Ao atingir 20 C liga com PWM minimo seguro (~40%)
    const uint8_t pwmAt20 = controller.computeAutoPwm(20.0f);
    assert(pwmAt20 == Config::FAN_PWM_MIN_ACTIVE);
    assert(FanController::pwmToPercent(pwmAt20) == 40);
    assert(controller.isAutoFanActive());

    // Histerese: pequena queda abaixo de 20 C (ex.: 19.5 C e 19.0 C) mantem ligado no minimo
    assert(controller.computeAutoPwm(19.5f) == Config::FAN_PWM_MIN_ACTIVE);
    assert(controller.computeAutoPwm(19.0f) == Config::FAN_PWM_MIN_ACTIVE);
    assert(controller.isAutoFanActive());

    // Queda abaixo de 19.0 C desliga completamente
    assert(controller.computeAutoPwm(18.9f) == 0);
    assert(!controller.isAutoFanActive());

    // Subindo novamente para 19.5 C continua desligado ate cruzar >= 20.0 C
    assert(controller.computeAutoPwm(19.5f) == 0);
    assert(!controller.isAutoFanActive());

    // Rampa proporcional entre 20 C e 32 C
    assert(controller.computeAutoPwm(20.0f) == 102); // 40%
    const uint8_t pwmAt26 = controller.computeAutoPwm(26.0f); // 50% da rampa -> 179 (~70%)
    assert(pwmAt26 == 179);
    assert(FanController::pwmToPercent(pwmAt26) == 70);

    // 32 C e acima -> 100% (255)
    assert(controller.computeAutoPwm(32.0f) == 255);
    assert(controller.computeAutoPwm(38.5f) == 255);
    assert(FanController::pwmToPercent(255) == 100);
}

void testManualControlUnoAndEsp32() {
    FanController controller;

    // Arduino Uno (ADC 10 bits: 0..1023)
    assert(controller.computeManualPwm(0, 1023) == 0);
    assert(controller.computeManualPwm(25, 1023) == 0);
    assert(controller.computeManualPwm(50, 1023) == 0); // < 5% (51)
    assert(controller.computeManualPwm(51, 1023) == Config::FAN_PWM_MIN_ACTIVE); // ~40%
    assert(controller.computeManualPwm(537, 1023) == 179); // meio do curso ativo -> ~70%
    assert(controller.computeManualPwm(1023, 1023) == 255); // 100%

    // ESP32 (ADC 12 bits: 0..4095)
    assert(controller.computeManualPwm(0, 4095) == 0);
    assert(controller.computeManualPwm(204, 4095) == 0); // < 5% (205)
    assert(controller.computeManualPwm(205, 4095) == Config::FAN_PWM_MIN_ACTIVE); // ~40%
    assert(controller.computeManualPwm(4095, 4095) == 255); // 100%
}

void testPotentiometerFilter() {
    FanController controller;

    // Primeira leitura adota o valor imediatamente
    assert(controller.filterPotentiometer(500) == 500);

    // Degrau de 500 -> 900 converge suavemente e monotonicamente
    uint16_t prev = 500;
    for (int i = 0; i < 30; ++i) {
        const uint16_t current = controller.filterPotentiometer(900);
        assert(current >= prev && current <= 900);
        prev = current;
    }
    assert(prev >= 898);
}

void testButtonDebounceAndRollover() {
    DebouncedButton button(50);
    button.reset(false, 0);

    // Ruido rapido (bounce) nao deve disparar
    assert(!button.update(true, 10));
    assert(!button.update(false, 25));
    assert(!button.update(true, 40));
    assert(!button.update(true, 89)); // 49 ms desde t=40

    // Aos 50 ms estavel pressionado -> dispara UMA unica vez
    assert(button.update(true, 90));
    assert(button.isPressed());

    // Manter pressionado nao dispara novamente
    assert(!button.update(true, 200));
    assert(!button.update(true, 500));

    // Soltar o botao (precisa de 50 ms estavel solto)
    assert(!button.update(false, 600));
    assert(!button.update(false, 650));
    assert(!button.isPressed());

    // Teste de overflow de millis() (uint32_t)
    const uint32_t nearWrap = 0xFFFFFFE0U;
    assert(!button.update(true, nearWrap));
    assert(!button.update(true, static_cast<uint32_t>(nearWrap + 49U)));
    assert(button.update(true, static_cast<uint32_t>(nearWrap + 50U)));
}

} // namespace

int main() {
    testMovingAverage();
    testAutoControlAndHysteresis();
    testManualControlUnoAndEsp32();
    testPotentiometerFilter();
    testButtonDebounceAndRollover();

    std::printf("Todos os testes unitarios passaram com sucesso!\n");
    return 0;
}
