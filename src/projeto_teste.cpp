#include <Arduino.h>
#include <DHT.h>

// ESP32-C3 SuperMini (portas preservadas):
// GPIO0 = Potenciometro | GPIO1 = PWM MOSFET | GPIO3 = Botao | GPIO4 = DHT11 DATA
constexpr uint8_t DHT_PIN = 4;
constexpr uint8_t BUTTON_PIN = 3;
constexpr uint8_t FAN_PWM_PIN = 1;
constexpr uint8_t POT_PIN = 0;
constexpr uint8_t DHT_TYPE = DHT11;

DHT dht(DHT_PIN, DHT_TYPE);

constexpr unsigned long SENSOR_INTERVAL_MS = 2000UL;
constexpr unsigned long TELEMETRY_INTERVAL_MS = 2000UL;
constexpr unsigned long DEBOUNCE_MS = 35UL;
constexpr int ADC_MAX = 4095;             // ESP32-C3 ADC em 12 bits (0..4095)
constexpr int MANUAL_DEAD_ZONE = 205;     // ~5% da escala ADC -> desligado
constexpr int AUTO_PWM_MIN = 100;         // ~39%, para vencer a inercia dos coolers

bool automaticMode = true;
bool lastRawButton = HIGH;
bool stableButton = HIGH;
unsigned long buttonChangedAt = 0;
unsigned long lastSensorAt = 0;
unsigned long lastTelemetryAt = 0;
float temperatureC = NAN;
float humidityPct = NAN;
float tempSamples[3] = {NAN, NAN, NAN};
uint8_t sampleIndex = 0;
uint8_t validSamples = 0;
int appliedPwm = 0;
int lastAppliedPwm = -1;

float averagedTemperature() {
  if (validSamples == 0) return NAN;
  float sum = 0.0f;
  for (uint8_t i = 0; i < validSamples; ++i) sum += tempSamples[i];
  return sum / validSamples;
}

void updateButton(unsigned long now) {
  const bool raw = digitalRead(BUTTON_PIN);
  if (raw != lastRawButton) {
    lastRawButton = raw;
    buttonChangedAt = now;
  }
  if ((now - buttonChangedAt) >= DEBOUNCE_MS && raw != stableButton) {
    stableButton = raw;
    // INPUT_PULLUP: pressao estavel conecta GPIO3 ao GND (LOW).
    if (stableButton == LOW) {
      automaticMode = !automaticMode;
      // Exibe imediatamente a mudanca de modo na telemetria serial.
      lastTelemetryAt = now - TELEMETRY_INTERVAL_MS;
    }
  }
}

void readClimate(unsigned long now) {
  if ((now - lastSensorAt) < SENSOR_INTERVAL_MS) return;
  lastSensorAt = now;
  const float t = dht.readTemperature();
  const float h = dht.readHumidity();
  if (!isnan(t) && !isnan(h)) {
    temperatureC = t;
    humidityPct = h;
    tempSamples[sampleIndex] = t;
    sampleIndex = (sampleIndex + 1) % 3;
    if (validSamples < 3) ++validSamples;
  } else {
    // Leitura invalida: limpa o buffer e o indice para nao travar a media em NAN.
    temperatureC = NAN;
    humidityPct = NAN;
    sampleIndex = 0;
    validSamples = 0;
    for (uint8_t i = 0; i < 3; ++i) tempSamples[i] = NAN;
  }
}

int automaticPwm() {
  const float t = averagedTemperature();
  if (isnan(t) || t < 20.0f) return 0;
  if (t >= 32.0f) return 255;
  const float fraction = (t - 20.0f) / 12.0f;
  return constrain((int)(AUTO_PWM_MIN + fraction * (255 - AUTO_PWM_MIN) + 0.5f),
                   AUTO_PWM_MIN,
                   255);
}

int manualPwm() {
  const int reading = analogRead(POT_PIN); // 0..4095, ADC de 12 bits
  if (reading < MANUAL_DEAD_ZONE) return 0;
  return constrain(map(reading, MANUAL_DEAD_ZONE, ADC_MAX, AUTO_PWM_MIN, 255),
                   AUTO_PWM_MIN,
                   255);
}

void printTelemetry(unsigned long now) {
  if ((now - lastTelemetryAt) < TELEMETRY_INTERVAL_MS) return;
  lastTelemetryAt = now;
  Serial.print(F("Modo: "));
  Serial.print(automaticMode ? F("AUTO") : F("MANUAL"));
  Serial.print(F(" | Temperatura: "));
  if (isnan(temperatureC)) Serial.print(F("N/A")); else Serial.print(temperatureC, 1);
  Serial.print(F(" C | Umidade: "));
  if (isnan(humidityPct)) Serial.print(F("N/A")); else Serial.print(humidityPct, 1);
  Serial.print(F(" % | Velocidade aplicada: "));
  Serial.print((appliedPwm * 100L + 127L) / 255L);
  Serial.println(F(" %"));
}

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(FAN_PWM_PIN, OUTPUT);
  digitalWrite(FAN_PWM_PIN, LOW);
  analogWrite(FAN_PWM_PIN, 0);
  lastAppliedPwm = 0;

  analogReadResolution(12);
  analogSetPinAttenuation(POT_PIN, ADC_11db);

  Serial.begin(115200);
  const unsigned long serialWaitStart = millis();
  while (!Serial && (millis() - serialWaitStart) < 1500UL) {
    delay(10);
  }

  dht.begin();

  Serial.println(F("ExaustorTech - ESP32-C3 SuperMini iniciado"));
  Serial.println(F("Portas: POT=GPIO0 | PWM=GPIO1 | BOTAO=GPIO3 | DHT11=GPIO4"));

  // Sincroniza o debounce com o estado inicial para evitar alternancia fantasma.
  const unsigned long now = millis();
  lastRawButton = stableButton = digitalRead(BUTTON_PIN);
  buttonChangedAt = now;

  // Aguarda ~1s para estabilizacao inicial do DHT11 sem bloquear o loop.
  lastSensorAt = now - (SENSOR_INTERVAL_MS - 1000UL);
  lastTelemetryAt = now - (TELEMETRY_INTERVAL_MS - 1100UL);
}

void loop() {
  const unsigned long now = millis();
  updateButton(now);
  readClimate(now);

  appliedPwm = automaticMode ? automaticPwm() : manualPwm();
  if (appliedPwm != lastAppliedPwm) {
    analogWrite(FAN_PWM_PIN, appliedPwm);
    lastAppliedPwm = appliedPwm;
  }

  printTelemetry(now);
}
