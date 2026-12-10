#include <Arduino.h>

// =============================================================================
// Teste Basico de Saude - ESP32-C3 SuperMini
// =============================================================================
// Verifica:
//   - Gravacao na Flash e boot do firmware
//   - Comunicacao USB-Serial CDC nativa (115200 baud)
//   - LED onboard no GPIO8 (ativo em LOW no ESP32-C3 SuperMini)
//   - Informacoes do chip (modelo, clock, flash, RAM livre, temperatura interna)
// =============================================================================

namespace {

constexpr uint8_t PIN_LED = 8; // LED azul onboard (ativo em LOW)
constexpr uint32_t TOGGLE_INTERVAL_MS = 500;

bool gLedOn = false;
uint32_t gLastToggleMs = 0;
uint32_t gHeartbeat = 0;

void printChipInfo() {
    Serial.println();
    Serial.println(F("=================================================="));
    Serial.println(F("     TESTE DE FUNCIONAMENTO - ESP32-C3 SUPERMINI  "));
    Serial.println(F("=================================================="));
    Serial.printf("Chip:        %s (rev %d, %d core)\n",
                  ESP.getChipModel(),
                  ESP.getChipRevision(),
                  ESP.getChipCores());
    Serial.printf("CPU Clock:   %u MHz\n", ESP.getCpuFreqMHz());
    Serial.printf("Flash:       %u KB (%u MHz)\n",
                  ESP.getFlashChipSize() / 1024U,
                  ESP.getFlashChipSpeed() / 1000000U);
    Serial.printf("Heap Livre:  %u bytes\n", ESP.getFreeHeap());
    Serial.printf("Temp. Chip:  %.1f C\n", temperatureRead());
    Serial.printf("MAC Efuse:   %012llX\n", ESP.getEfuseMac());
    Serial.printf("LED Onboard: GPIO%u (ativo em LOW)\n", PIN_LED);
    Serial.println(F("--------------------------------------------------"));
    Serial.println(F("Status: OK! Iniciando pisca-pisca e heartbeat..."));
}

} // namespace

void setup() {
    pinMode(PIN_LED, OUTPUT);
    digitalWrite(PIN_LED, HIGH); // inicia apagado

    Serial.begin(115200);
    const uint32_t startMs = millis();
    while (!Serial && (millis() - startMs) < 2000U) {
        delay(10);
    }

    printChipInfo();
}

void loop() {
    const uint32_t nowMs = millis();
    if ((nowMs - gLastToggleMs) < TOGGLE_INTERVAL_MS) {
        return;
    }
    gLastToggleMs = nowMs;

    gLedOn = !gLedOn;
    digitalWrite(PIN_LED, gLedOn ? LOW : HIGH);

    if (gLedOn) {
        ++gHeartbeat;
        Serial.printf("[#%lu] ESP32-C3 OK | uptime=%lu ms | LED=ON | heap=%u B | temp=%.1f C\n",
                      static_cast<unsigned long>(gHeartbeat),
                      static_cast<unsigned long>(nowMs),
                      ESP.getFreeHeap(),
                      temperatureRead());
    }
}
