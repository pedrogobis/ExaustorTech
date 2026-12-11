#include <Arduino.h>
#include <DHT.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <cstring>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

// =============================================================================
// ExaustorTech - Firmware Final Otimizado para ESP32-C3 SuperMini + Painel Web
// =============================================================================
// Pinagem oficial:
//   - GPIO0 : Potenciometro 10k (ADC1_CH0, alimentar em 3.3V! Compativel c/ Wi-Fi)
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
constexpr unsigned long WIFI_RECONNECT_INTERVAL_MS = 15000UL;

constexpr int ADC_MAX = 4095;             // ESP32-C3: ADC 12 bits (0..4095)
constexpr uint8_t ADC_OVERSAMPLES = 8;    // Media rapida contra ruido de ADC
constexpr int MANUAL_DEAD_ZONE = 205;     // ~5% de 4095 -> coolers desligados
constexpr int AUTO_PWM_MIN = 100;         // ~39% (vence a inercia de coolers 12V)
constexpr float AUTO_TEMP_START_C = 20.0f;
constexpr float AUTO_TEMP_MAX_C = 32.0f;

constexpr uint32_t FAN_PWM_FREQ_HZ = 1000UL;
constexpr uint8_t FAN_PWM_RES_BITS = 8;
constexpr uint8_t FAN_PWM_CHANNEL = 0;    // Usado apenas no ESP32 Core 2.x

constexpr const char* MDNS_HOSTNAME = "exaustortech";

DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);

bool automaticMode = true;
bool lastRawButton = HIGH;
bool stableButton = HIGH;
unsigned long buttonChangedAt = 0;

unsigned long lastSensorAt = 0;
unsigned long lastManualAt = 0;
unsigned long lastTelemetryAt = 0;
unsigned long lastWifiAttemptAt = 0;

bool wifiConfigured = false;
bool wifiConnected = false;
bool webServerStarted = false;
bool mdnsStarted = false;

float temperatureC = NAN;
float humidityPct = NAN;
float tempSamples[3] = {NAN, NAN, NAN};
uint8_t sampleIndex = 0;
uint8_t validSamples = 0;

bool potFilterInitialized = false;
int potFiltered = 0;

int appliedPwm = 0;
int lastAppliedPwm = -1;

// =============================================================================
// Pagina Web Embarcada (HTML/CSS/JS autocontido em Flash / PROGMEM)
// =============================================================================
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ExaustorTech — Status</title>
<style>
  :root{--bg:#0f172a;--card:#1e293b;--border:#334155;--text:#f8fafc;--muted:#94a3b8;--auto:#22c55e;--manual:#a855f7;--accent:#38bdf8;--warn:#f59e0b}
  *{box-sizing:border-box;margin:0;padding:0}
  body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--text);min-height:100vh;padding:20px;display:flex;justify-content:center;align-items:flex-start}
  .wrap{width:100%;max-width:520px}
  .header{display:flex;justify-content:space-between;align-items:center;margin-bottom:18px;gap:12px}
  h1{font-size:1.35rem;font-weight:700;letter-spacing:-.01em}
  .sub{font-size:.82rem;color:var(--muted);margin-top:2px}
  .badge{padding:6px 14px;border-radius:999px;font-weight:700;font-size:.85rem;letter-spacing:.04em;text-transform:uppercase}
  .badge.auto{background:rgba(34,197,94,.18);color:#4ade80;border:1px solid rgba(34,197,94,.45)}
  .badge.manual{background:rgba(168,85,247,.18);color:#c084fc;border:1px solid rgba(168,85,247,.45)}
  .grid{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:12px}
  .card{background:var(--card);border:1px solid var(--border);border-radius:14px;padding:16px}
  .card.full{grid-column:1/-1}
  .label{font-size:.78rem;color:var(--muted);text-transform:uppercase;letter-spacing:.06em;margin-bottom:6px}
  .val{font-size:2rem;font-weight:700;line-height:1.1}
  .unit{font-size:1rem;color:var(--muted);font-weight:500;margin-left:3px}
  .detail{font-size:.82rem;color:var(--muted);margin-top:6px}
  .bar-bg{width:100%;height:12px;background:#0f172a;border-radius:999px;overflow:hidden;margin-top:12px;border:1px solid var(--border)}
  .bar-fill{height:100%;width:0%;background:linear-gradient(90deg,#0284c7,#38bdf8);border-radius:999px;transition:width .35s ease}
  .foot{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:8px;margin-top:14px;font-size:.78rem;color:var(--muted)}
  .dot{display:inline-block;width:8px;height:8px;border-radius:50%;background:var(--auto);margin-right:6px;vertical-align:middle}
  .dot.err{background:var(--warn)}
</style>
</head>
<body>
<div class="wrap">
  <div class="header">
    <div>
      <h1>ExaustorTech</h1>
      <div class="sub">ESP32-C3 SuperMini &bull; MOSFET D4184</div>
    </div>
    <div id="modeBadge" class="badge auto">--</div>
  </div>

  <div class="grid">
    <div class="card">
      <div class="label">Temperatura</div>
      <div class="val"><span id="temp">--</span><span class="unit">&deg;C</span></div>
      <div class="detail">M&eacute;dia: <span id="tempAvg">--</span> &deg;C</div>
    </div>
    <div class="card">
      <div class="label">Umidade</div>
      <div class="val"><span id="hum">--</span><span class="unit">%</span></div>
      <div class="detail" id="sensorState">Sensor DHT11</div>
    </div>
    <div class="card full">
      <div class="label">Velocidade dos Coolers</div>
      <div class="val"><span id="speed">0</span><span class="unit">%</span></div>
      <div class="bar-bg"><div id="bar" class="bar-fill"></div></div>
      <div class="detail">PWM aplicado: <strong id="pwm">0/255</strong></div>
    </div>
  </div>

  <div class="foot">
    <div><span id="dot" class="dot"></span><span id="conn">Conectando...</span></div>
    <div id="meta">Uptime: -- | Wi-Fi: -- dBm</div>
  </div>
</div>
<script>
function fmtUptime(s){
  const h=Math.floor(s/3600),m=Math.floor((s%3600)/60),sec=s%60;
  return (h?h+'h ':'')+(m?m+'m ':'')+sec+'s';
}
async function poll(){
  try{
    const r=await fetch('/api/status',{cache:'no-store'});
    if(!r.ok) throw new Error(r.status);
    const d=await r.json();
    const b=document.getElementById('modeBadge');
    b.textContent=d.mode;
    b.className='badge '+(d.mode==='AUTO'?'auto':'manual');
    document.getElementById('temp').textContent=d.temp!==null?d.temp.toFixed(1):'N/A';
    document.getElementById('tempAvg').textContent=d.tempAvg!==null?d.tempAvg.toFixed(1):'N/A';
    document.getElementById('hum').textContent=d.humidity!==null?d.humidity.toFixed(1):'N/A';
    document.getElementById('sensorState').textContent=d.sensorOk?'DHT11 OK':'DHT11 sem leitura';
    document.getElementById('speed').textContent=d.speedPct;
    document.getElementById('bar').style.width=d.speedPct+'%';
    document.getElementById('pwm').textContent=d.pwm+'/255';
    document.getElementById('dot').className='dot';
    document.getElementById('conn').textContent='Online ('+d.ip+')';
    document.getElementById('meta').textContent='Uptime: '+fmtUptime(d.uptimeSec)+' | Wi-Fi: '+d.rssi+' dBm';
  }catch(e){
    document.getElementById('dot').className='dot err';
    document.getElementById('conn').textContent='Reconectando...';
  }
}
poll();
setInterval(poll,2000);
</script>
</body>
</html>)rawliteral";

int pwmToPercent(int pwm) {
  return static_cast<int>((static_cast<long>(pwm) * 100L + 127L) / 255L);
}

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

void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void handleApiStatus() {
  char tempBuf[16];
  char tempAvgBuf[16];
  char humBuf[16];
  const float avgTemp = averagedTemperature();

  if (isnan(temperatureC)) {
    std::strcpy(tempBuf, "null");
  } else {
    std::snprintf(tempBuf, sizeof(tempBuf), "%.1f", temperatureC);
  }

  if (isnan(avgTemp)) {
    std::strcpy(tempAvgBuf, "null");
  } else {
    std::snprintf(tempAvgBuf, sizeof(tempAvgBuf), "%.1f", avgTemp);
  }

  if (isnan(humidityPct)) {
    std::strcpy(humBuf, "null");
  } else {
    std::snprintf(humBuf, sizeof(humBuf), "%.1f", humidityPct);
  }

  const bool sensorOk = !isnan(temperatureC) && !isnan(humidityPct);
  const String ipStr = WiFi.localIP().toString();
  char json[280];
  std::snprintf(
      json,
      sizeof(json),
      "{\"mode\":\"%s\",\"temp\":%s,\"tempAvg\":%s,\"humidity\":%s,"
      "\"speedPct\":%d,\"pwm\":%d,\"sensorOk\":%s,"
      "\"uptimeSec\":%lu,\"rssi\":%d,\"ip\":\"%s\"}",
      automaticMode ? "AUTO" : "MANUAL",
      tempBuf,
      tempAvgBuf,
      humBuf,
      pwmToPercent(appliedPwm),
      appliedPwm,
      sensorOk ? "true" : "false",
      millis() / 1000UL,
      static_cast<int>(WiFi.RSSI()),
      ipStr.c_str());

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", json);
}

void initWifi() {
  wifiConfigured =
      (std::strlen(WIFI_SSID) > 0) && (std::strcmp(WIFI_SSID, "SEU_WIFI_2_4GHZ") != 0);

  if (!wifiConfigured) {
    Serial.println(F("[WIFI] Desativado (configure include/secrets.h para ativar o painel web)"));
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setHostname(MDNS_HOSTNAME);
  // Potencia moderada evita instabilidade de RF comum na antena do ESP32-C3 SuperMini
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiAttemptAt = millis();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.onNotFound([]() {
    server.sendHeader("Location", "/", true);
    server.send(302, "text/plain", "");
  });

  Serial.print(F("[WIFI] Conectando em: "));
  Serial.println(WIFI_SSID);
}

void handleWifi(unsigned long now) {
  if (!wifiConfigured) {
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiConnected) {
      wifiConnected = true;
      if (!webServerStarted) {
        server.begin();
        webServerStarted = true;
      }
      if (!mdnsStarted) {
        mdnsStarted = MDNS.begin(MDNS_HOSTNAME);
      }

      Serial.print(F("[WIFI] Conectado! Acesse: http://"));
      Serial.print(WiFi.localIP());
      if (mdnsStarted) {
        Serial.print(F("  ou  http://"));
        Serial.print(MDNS_HOSTNAME);
        Serial.print(F(".local"));
      }
      Serial.print(F(" | RSSI: "));
      Serial.print(WiFi.RSSI());
      Serial.println(F(" dBm"));
    }
    server.handleClient();
  } else {
    if (wifiConnected) {
      wifiConnected = false;
      Serial.println(F("[WIFI] Conexao perdida. Tentando reconectar em segundo plano..."));
    }
    if ((now - lastWifiAttemptAt) >= WIFI_RECONNECT_INTERVAL_MS) {
      lastWifiAttemptAt = now;
      WiFi.reconnect();
    }
  }
}

void printTelemetry(unsigned long now, bool force = false) {
  if (!force && (now - lastTelemetryAt) < TELEMETRY_INTERVAL_MS) {
    return;
  }
  lastTelemetryAt = now;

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
  Serial.print(pwmToPercent(appliedPwm));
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
  Serial.println(F("  ExaustorTech - ESP32-C3 SuperMini (Final + Web)"));
  Serial.println(F("=================================================="));
  Serial.println(F("Portas: POT=GPIO0 | PWM=GPIO1 | BOTAO=GPIO3 | DHT11=GPIO4"));
  Serial.println(F("PWM: LEDC 1 kHz (8 bits) | Modo inicial: AUTO"));
  Serial.println(F("--------------------------------------------------"));

  initWifi();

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
  handleWifi(now);

  if (modeChanged) {
    Serial.print(F("[EVENTO] Modo alterado para: "));
    Serial.println(automaticMode ? F("AUTO") : F("MANUAL"));
    printTelemetry(now, true);
  } else {
    printTelemetry(now, false);
  }
}
