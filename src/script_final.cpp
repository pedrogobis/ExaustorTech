#include <Arduino.h>
#include <DHT.h>

// =============================================================================
// ExaustorTech - Firmware Final Otimizado para ESP32-C3 SuperMini
// =============================================================================
// Pinagem oficial:
//   - GPIO0 : Potenciometro 10k (ADC1_CH0, alimentar em 3.3V!)
//   - GPIO1 : Modulo MOSFET D4184 (pino PWM/TRIG -> LEDC 1 kHz, 8 bits)
//   - GPIO3 : Botao fisico (INPUT_PULLUP -> fecha para GND)
//   - GPIO4 : Sensor DHT11 (DATA, alimentar em 3.3V!)
// =============================================================================

constexpr uint8_t POT_PIN = 0;
constexpr uint8_t FAN_PWM_PIN = 1;
constexpr uint8_t BUTTON_PIN = 3;
constexpr uint8_t DHT_PIN = 4;
constexpr uint8_t DHT_TYPE = DHT11;

constexpr unsigned long SENSOR_INTERVAL_MS = 2000UL;
constexpr unsigned long TELEMETRY_INTERVAL_MS = 2000UL;
constexpr unsigned long MANUAL_UPDATE_INTERVAL_MS = 25UL;
constexpr unsigned long DEBOUNCE_MS = 35UL;

constexpr int ADC_MAX = 4095;             // ESP32-C3: ADC 12 bits (0..4095)
constexpr uint8_t ADC_OVERSAMPLES = 8;    // Media rapida contra ruido de ADC
constexpr int MANUAL_DEAD_ZONE = 205;     // ~5% de 4095 -> coolers desligados
constexpr int AUTO_PWM_MIN = 100;         // ~39% (vence a inercia de coolers 12V)
constexpr float AUTO_TEMP_START_C = 20.0f;
constexpr float AUTO_TEMP_MAX_C = 32.0f;

constexpr uint32_t FAN_PWM_FREQ_HZ = 1000UL;
constexpr uint8_t FAN_PWM_RES_BITS = 8;
constexpr uint8_t FAN_PWM_CHANNEL = 0;    // Usado apenas no ESP32 Core 2.x

DHT dht(DHT_PIN, DHT_TYPE);

bool automaticMode = true;
bool lastRawButton = HIGH;
bool stableButton = HIGH;
unsigned long buttonChangedAt = 0;

unsigned long lastSensorAt = 0;
unsigned long lastManualAt = 0;
unsigned long lastTelemetryAt = 0;

float temperatureC = NAN;
float humidityPct = NAN;
float tempSamples[3] = {NAN, NAN, NAN};
uint8_t sampleIndex = 0;
uint8_t validSamples = 0;

bool potFilterInitialized = false;
int potFiltered = 0;

int appliedPwm = 0;
int lastAppliedPwm = -1;

void initFanPwm() {
  pinMode(FAN_PWM_PIN, OUTPUT);
  digitalWrite(FAN_PWM_PIN, LOW);

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcAttach(FAN_PWM_PIN, FAN_PWM_FREQ_HZ, FAN_PWM_RES_BITS);
#else
  ledcSetup(FAN_PWM_CHANNEL, FAN_PWM_FREQ_HZ, FAN_PWM_RES_BITS);
  ledcAttachPin(FAN_PWM_PIN, FAN_PWM_CHANNEL);
#endif
}

void writeFanPwm(int pwm) {
  const uint8_t clamped = static_cast<uint8_t>(constrain(pwm, 0, 255));
  if (clamped == lastAppliedPwm) {
    return;
  }

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcWrite(FAN_PWM_PIN, clamped);
#else
  ledcWrite(FAN_PWM_CHANNEL, clamped);
#endif
  lastAppliedPwm = clamped;
}

float averagedTemperature() {
  if (validSamples == 0) {
    return NAN;
  }
  float sum = 0.0f;
  for (uint8_t i = 0; i < validSamples; ++i) {
    sum += tempSamples[i];
  }
  return sum / static_cast<float>(validSamples);
}

bool updateButton(unsigned long now) {
  const bool raw = digitalRead(BUTTON_PIN);
  if (raw != lastRawButton) {
    lastRawButton = raw;
    buttonChangedAt = now;
  }

  if ((now - buttonChangedAt) >= DEBOUNCE_MS && raw != stableButton) {
    stableButton = raw;
    // INPUT_PULLUP: pressao estavel conecta GPIO3 ao GND (LOW)
    if (stableButton == LOW) {
      automaticMode = !automaticMode;
      potFilterInitialized = false;
      return true;
    }
  }
  return false;
}

void readClimate(unsigned long now) {
  if ((now - lastSensorAt) < SENSOR_INTERVAL_MS) {
    return;
  }
  lastSensorAt = now;

  // Continua medindo temperatura e umidade mesmo no modo MANUAL
  const float t = dht.readTemperature();
  const float h = dht.readHumidity();

  if (!isnan(t) && !isnan(h)) {
    temperatureC = t;
    humidityPct = h;
    tempSamples[sampleIndex] = t;
    sampleIndex = (sampleIndex + 1) % 3;
    if (validSamples < 3) {
      ++validSamples;
    }
  } else {
    // Falha de leitura: limpa leituras e reseta indice/buffer para nunca travar em NAN
    temperatureC = NAN;
    humidityPct = NAN;
    sampleIndex = 0;
    validSamples = 0;
    for (uint8_t i = 0; i < 3; ++i) {
      tempSamples[i] = NAN;
    }
  }
}

int readPotentiometerFiltered() {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < ADC_OVERSAMPLES; ++i) {
    sum += static_cast<uint32_t>(analogRead(POT_PIN));
  }
  const int sample = static_cast<int>(sum / ADC_OVERSAMPLES);

  if (!potFilterInitialized) {
    potFiltered = sample;
    potFilterInitialized = true;
  } else {
    // Suavizacao EMA leve (peso 1/4) para eliminar trepidacao do ADC de 12 bits
    potFiltered += (sample - potFiltered) / 4;
  }
  return potFiltered;
}

int automaticPwm() {
  const float t = averagedTemperature();
  if (isnan(t) || t < AUTO_TEMP_START_C) {
    return 0;
  }
  if (t >= AUTO_TEMP_MAX_C) {
    return 255;
  }
  const float fraction = (t - AUTO_TEMP_START_C) / (AUTO_TEMP_MAX_C - AUTO_TEMP_START_C);
  const int pwm = static_cast<int>(AUTO_PWM_MIN + fraction * (255 - AUTO_PWM_MIN) + 0.5f);
  return constrain(pwm, AUTO_PWM_MIN, 255);
}

int manualPwm() {
  const int reading = readPotentiometerFiltered();
  if (reading < MANUAL_DEAD_ZONE) {
    return 0;
  }
  const long mapped = map(reading, MANUAL_DEAD_ZONE, ADC_MAX, AUTO_PWM_MIN, 255);
  return constrain(static_cast<int>(mapped), AUTO_PWM_MIN, 255);
}

void printTelemetry(unsigned long now, bool force = false) {
  if (!force && (now - lastTelemetryAt) < TELEMETRY_INTERVAL_MS) {
    return;
  }
  lastTelemetryAt = now;

  const long pct = (static_cast<long>(appliedPwm) * 100L + 127L) / 255L;
  Serial.print(F("Modo: "));
  Serial.print(automaticMode ? F("AUTO") : F("MANUAL"));
  Serial.print(F(" | Temperatura: "));
  if (isnan(temperatureC)) {
    Serial.print(F("N/A"));
  } else {
    Serial.print(temperatureC, 1);
  }
  Serial.print(F(" C | Umidade: "));
  if (isnan(humidityPct)) {
    Serial.print(F("N/A"));
  } else {
    Serial.print(humidityPct, 1);
  }
  Serial.print(F(" % | Velocidade aplicada: "));
  Serial.print(pct);
  Serial.print(F(" % (PWM: "));
  Serial.print(appliedPwm);
  Serial.println(F("/255)"));
}

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(POT_PIN, INPUT);

  initFanPwm();
  writeFanPwm(0);

  analogReadResolution(12);
  analogSetPinAttenuation(POT_PIN, ADC_11db);

  Serial.begin(115200);
  const unsigned long serialWaitStart = millis();
  while (!Serial && (millis() - serialWaitStart) < 1500UL) {
    delay(10);
  }

  dht.begin();

  Serial.println();
  Serial.println(F("=================================================="));
  Serial.println(F("  ExaustorTech - ESP32-C3 SuperMini (Final)"));
  Serial.println(F("=================================================="));
  Serial.println(F("Portas: POT=GPIO0 | PWM=GPIO1 | BOTAO=GPIO3 | DHT11=GPIO4"));
  Serial.println(F("PWM: LEDC 1 kHz (8 bits) | Modo inicial: AUTO"));
  Serial.println(F("--------------------------------------------------"));

  // Sincroniza estado inicial do botao para evitar alternancia fantasma no boot
  const unsigned long now = millis();
  lastRawButton = stableButton = digitalRead(BUTTON_PIN);
  buttonChangedAt = now;

  // Aguarda ~1s para estabilizacao eletrica do DHT11 antes da 1a leitura
  lastSensorAt = now - (SENSOR_INTERVAL_MS - 1000UL);
  lastManualAt = now;
  lastTelemetryAt = now - (TELEMETRY_INTERVAL_MS - 1100UL);
}

void loop() {
  const unsigned long now = millis();
  const bool modeChanged = updateButton(now);

  readClimate(now);

  if (automaticMode) {
    appliedPwm = automaticPwm();
  } else if (modeChanged || (now - lastManualAt) >= MANUAL_UPDATE_INTERVAL_MS) {
    lastManualAt = now;
    appliedPwm = manualPwm();
  }

  writeFanPwm(appliedPwm);

  if (modeChanged) {
    Serial.print(F("[EVENTO] Modo alterado para: "));
    Serial.println(automaticMode ? F("AUTO") : F("MANUAL"));
    printTelemetry(now, true);
  } else {
    printTelemetry(now, false);
  }
}
