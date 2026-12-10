#include <Arduino.h>
#include <DHT.h>

// =============================================================================
// Teste Isolado do Sensor DHT11 no ESP32-C3 SuperMini
// =============================================================================
// Ligacao (3 fios apenas):
//   - DHT11 VCC (+)         -> ESP32-C3 pino 3V3
//   - DHT11 DATA (OUT / S)  -> ESP32-C3 pino GPIO4 (marcado como "4")
//   - DHT11 GND (-)         -> ESP32-C3 pino GND
// =============================================================================

namespace {

constexpr uint8_t PIN_DHT = 4;        // GPIO4 (mesmo pino do projeto principal)
constexpr uint8_t PIN_LED = 8;        // LED azul onboard do ESP32-C3 SuperMini (ativo em LOW)
constexpr uint32_t READ_INTERVAL_MS = 2000;

DHT dht(PIN_DHT, DHT11);
uint32_t gLastReadMs = 0;
uint32_t gAttempt = 0;

void blinkLed(uint8_t times, uint16_t onMs, uint16_t offMs) {
    for (uint8_t i = 0; i < times; ++i) {
        digitalWrite(PIN_LED, LOW);   // acende (ativo em LOW no SuperMini)
        delay(onMs);
        digitalWrite(PIN_LED, HIGH);  // apaga
        if (i + 1 < times) {
            delay(offMs);
        }
    }
}

} // namespace

void setup() {
    pinMode(PIN_LED, OUTPUT);
    digitalWrite(PIN_LED, HIGH); // apaga LED inicialmente

    Serial.begin(115200);
    const uint32_t startMs = millis();
    while (!Serial && (millis() - startMs) < 1500U) {
        delay(10);
    }

    dht.begin();

    Serial.println();
    Serial.println(F("=================================================="));
    Serial.println(F("     TESTE ISOLADO - SENSOR DHT11 (ESP32-C3)      "));
    Serial.println(F("=================================================="));
    Serial.println(F("Conexoes esperadas (apenas 3 fios):"));
    Serial.println(F("  1) VCC / +          -> pino 3V3 do ESP32-C3"));
    Serial.println(F("  2) DATA / OUT / S   -> pino 4 (GPIO4) do ESP32-C3"));
    Serial.println(F("  3) GND / -          -> pino GND do ESP32-C3"));
    Serial.println(F("--------------------------------------------------"));
}

void loop() {
    const uint32_t nowMs = millis();
    if ((nowMs - gLastReadMs) < READ_INTERVAL_MS) {
        return;
    }
    gLastReadMs = nowMs;
    ++gAttempt;

    // Checa nivel eletrico em repouso no GPIO4 antes de disparar leitura
    pinMode(PIN_DHT, INPUT_PULLUP);
    delayMicroseconds(50);
    const int idleLevel = digitalRead(PIN_DHT);

    const float humidity = dht.readHumidity();
    const float tempC = dht.readTemperature();

    Serial.print(F("[#"));
    Serial.print(gAttempt);
    Serial.print(F("] GPIO4 repouso="));
    Serial.print(idleLevel == HIGH ? F("HIGH(ok)") : F("LOW(curto/GND?)"));

    if (!isnan(humidity) && !isnan(tempC)) {
        Serial.print(F(" | OK! Temp: "));
        Serial.print(tempC, 1);
        Serial.print(F(" C | Umid: "));
        Serial.print(humidity, 1);
        Serial.println(F(" %"));
        blinkLed(2, 80, 80); // 2 piscadas = leitura OK
    } else {
        Serial.println(F(" | FALHA na leitura do DHT11 (sem resposta)"));
        blinkLed(1, 40, 0);  // 1 piscada curta = sem resposta
    }
}
