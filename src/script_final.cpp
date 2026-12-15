#include <Arduino.h>
#include <DHT.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <Wire.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>
#include <time.h>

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
//   - GPIO2 : I2C SCL para sensor AHT20 (alimentar em 3.3V!)
//   - GPIO3 : Botao fisico (INPUT_PULLUP -> fecha para GND)
//   - GPIO4 : I2C SDA para sensor AHT20 (ou DATA se fallback para DHT11)
// =============================================================================

constexpr uint8_t POT_PIN = 0;
constexpr uint8_t FAN_PWM_PIN = 1;
constexpr uint8_t I2C_SCL_PIN = 2;
constexpr uint8_t BUTTON_PIN = 3;
constexpr uint8_t I2C_SDA_PIN = 4;
constexpr uint8_t DHT_PIN = 4;
constexpr uint8_t DHT_TYPE = DHT11;
constexpr uint8_t AHT20_ADDR = 0x38;
constexpr uint32_t I2C_FREQ_HZ = 100000UL; // 100 kHz: maior estabilidade em cabo externo
constexpr unsigned long AHT20_MEASURE_WAIT_MS = 85UL;
constexpr unsigned long AHT20_MEASURE_TIMEOUT_MS = 160UL;

constexpr unsigned long SENSOR_INTERVAL_MS = 2000UL;
constexpr unsigned long TELEMETRY_INTERVAL_MS = 2000UL;
constexpr unsigned long MANUAL_UPDATE_INTERVAL_MS = 25UL;
constexpr unsigned long DEBOUNCE_MS = 35UL;
constexpr unsigned long WIFI_RECONNECT_INTERVAL_MS = 15000UL;

constexpr int ADC_MAX = 4095;             // ESP32-C3: ADC 12 bits (0..4095)
constexpr uint8_t ADC_OVERSAMPLES = 8;    // Media rapida contra ruido de ADC
constexpr int MANUAL_DEAD_ZONE = 205;     // ~5% de 4095 -> coolers desligados
constexpr int POT_TAKEOVER_DELTA = 180;   // ~4.4% do curso: movimento real do pot retoma controle da Web
constexpr int AUTO_PWM_MIN = 100;         // ~39% (vence a inercia de coolers 12V)
constexpr float AUTO_TEMP_START_C = 20.0f;
constexpr float AUTO_TEMP_MAX_C = 32.0f;

constexpr uint32_t FAN_PWM_FREQ_HZ = 1000UL;
constexpr uint8_t FAN_PWM_RES_BITS = 8;
constexpr uint8_t FAN_PWM_CHANNEL = 0;    // Usado apenas no ESP32 Core 2.x

constexpr const char* MDNS_HOSTNAME = "exaustortech";

// Historico horario persistido na Flash (LittleFS)
constexpr uint16_t HISTORY_RETENTION_DAYS = 30;
constexpr uint16_t HISTORY_MAX_RECORDS = HISTORY_RETENTION_DAYS * 24; // 720 horas
constexpr const char* HISTORY_FILE = "/history.bin";
constexpr const char* HISTORY_TMP_FILE = "/history.tmp";
constexpr const char* TZ_INFO = "BRT3"; // Horario de Brasilia (UTC-3)
constexpr time_t MIN_VALID_EPOCH = 1700000000L; // Nov/2023

struct HourlyRecord {
  uint32_t hourEpoch;   // Epoch Unix truncado para hora cheia (UTC)
  int16_t tempAvgX10;   // Temperatura media em decimo de C (ex: 245 = 24.5 C)
  int16_t tempMinX10;   // Temperatura minima na hora (decimo de C)
  int16_t tempMaxX10;   // Temperatura maxima na hora (decimo de C)
  uint16_t humAvgX10;   // Umidade media em decimo de % (ex: 583 = 58.3 %)
  uint16_t samples;     // Quantidade de leituras validas na hora
  uint8_t fanAvgPct;    // Velocidade media dos coolers (0..100%)
  uint8_t flags;        // Reservado (0 = fechada)
};
static_assert(sizeof(HourlyRecord) == 16, "HourlyRecord deve ter exatamente 16 bytes");

struct HourAccumulator {
  bool active = false;
  uint32_t hourEpoch = 0; // 0 enquanto o relogio ainda nao sincronizou
  double tempSum = 0.0;
  float tempMin = 0.0f;
  float tempMax = 0.0f;
  double humSum = 0.0;
  uint32_t fanPctSum = 0;
  uint32_t samples = 0;
  unsigned long startedAtMs = 0;
};

enum class ManualSource : uint8_t {
  POT = 0,
  WEB = 1
};

enum class SensorKind : uint8_t {
  DHT11_SENSOR = 0,
  AHT20_SENSOR = 1
};

DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);

SensorKind activeSensor = SensorKind::DHT11_SENSOR;
bool ahtMeasuring = false;
unsigned long ahtTriggerAt = 0;
uint8_t ahtConsecutiveErrors = 0;

bool automaticMode = true;
ManualSource manualSource = ManualSource::POT;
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
bool ntpConfigured = false;
bool fsReady = false;
volatile bool wifiDisconnectFlag = false;
volatile uint8_t wifiDisconnectReason = 0;
uint8_t wifiTxProfileIdx = 0;

constexpr wifi_power_t WIFI_TX_PROFILES[] = {
    WIFI_POWER_11dBm,
    WIFI_POWER_8_5dBm,
    WIFI_POWER_15dBm,
    WIFI_POWER_17dBm,
    WIFI_POWER_19_5dBm,
};
constexpr uint8_t WIFI_TX_PROFILE_COUNT =
    static_cast<uint8_t>(sizeof(WIFI_TX_PROFILES) / sizeof(WIFI_TX_PROFILES[0]));

float temperatureC = NAN;
float humidityPct = NAN;
float tempSamples[3] = {NAN, NAN, NAN};
uint8_t sampleIndex = 0;
uint8_t validSamples = 0;

bool potFilterInitialized = false;
int potFiltered = 0;
int potAnchorAtWebTakeover = 0;
int webManualPwm = 0;

int appliedPwm = 0;
int lastAppliedPwm = -1;

HourlyRecord historyRecords[HISTORY_MAX_RECORDS];
uint16_t historyCount = 0;
HourAccumulator hourAcc;

// =============================================================================
// Pagina Web Embarcada (HTML/CSS/JS autocontido em Flash / PROGMEM)
// =============================================================================
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ExaustorTech — Controle</title>
<style>
  :root{--bg:#0f172a;--card:#1e293b;--border:#334155;--text:#f8fafc;--muted:#94a3b8;--auto:#22c55e;--manual:#a855f7;--accent:#38bdf8;--warn:#f59e0b}
  *{box-sizing:border-box;margin:0;padding:0}
  body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--text);min-height:100vh;padding:20px;display:flex;justify-content:center;align-items:flex-start}
  .wrap{width:100%;max-width:520px}
  .header{display:flex;justify-content:space-between;align-items:center;margin-bottom:18px;gap:12px}
  h1{font-size:1.35rem;font-weight:700;letter-spacing:-.01em}
  .sub{font-size:.82rem;color:var(--muted);margin-top:2px}
  .badge{padding:6px 14px;border-radius:999px;font-weight:700;font-size:.85rem;letter-spacing:.04em;text-transform:uppercase;white-space:nowrap}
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
  .bar-fill{height:100%;width:0%;background:linear-gradient(90deg,#0284c7,#38bdf8);border-radius:999px;transition:width .25s ease}
  .seg{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-top:8px}
  .btn{appearance:none;border:1px solid var(--border);background:#0f172a;color:var(--muted);border-radius:10px;padding:11px 12px;font-size:.92rem;font-weight:600;cursor:pointer;transition:all .15s ease;touch-action:manipulation}
  .btn:hover{border-color:#475569;color:var(--text)}
  .btn:active{transform:scale(.98)}
  .btn.active-auto{background:rgba(34,197,94,.18);color:#4ade80;border-color:rgba(34,197,94,.6)}
  .btn.active-manual{background:rgba(168,85,247,.2);color:#d8b4fe;border-color:rgba(168,85,247,.65)}
  .slider-head{display:flex;justify-content:space-between;align-items:baseline;margin-top:16px;margin-bottom:8px}
  .slider-title{font-size:.84rem;color:var(--muted);font-weight:600}
  .slider-val{font-size:1.05rem;font-weight:700;color:var(--accent)}
  input[type=range]{-webkit-appearance:none;appearance:none;width:100%;height:10px;border-radius:999px;background:#0f172a;border:1px solid var(--border);outline:none;cursor:pointer}
  input[type=range]::-webkit-slider-thumb{-webkit-appearance:none;appearance:none;width:24px;height:24px;border-radius:50%;background:var(--accent);border:2px solid #0f172a;box-shadow:0 0 0 2px rgba(56,189,248,.35);cursor:pointer}
  input[type=range]::-moz-range-thumb{width:24px;height:24px;border-radius:50%;background:var(--accent);border:2px solid #0f172a;box-shadow:0 0 0 2px rgba(56,189,248,.35);cursor:pointer}
  .presets{display:grid;grid-template-columns:repeat(5,1fr);gap:6px;margin-top:12px}
  .preset{padding:8px 4px;font-size:.82rem;border-radius:8px}
  .preset.on{background:rgba(56,189,248,.2);color:#7dd3fc;border-color:rgba(56,189,248,.6)}
  .ctrl-row{display:flex;justify-content:space-between;align-items:center;gap:10px;margin-top:12px;flex-wrap:wrap}
  .hint{font-size:.79rem;color:var(--muted);line-height:1.35;flex:1;min-width:180px}
  .btn-sm{padding:6px 10px;font-size:.78rem;border-radius:8px;white-space:nowrap}
  .btn-danger{color:#fca5a5;border-color:rgba(239,68,68,.35)}
  .btn-danger:hover{border-color:rgba(239,68,68,.75);color:#fecaca}
  .hist-top{display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;margin-bottom:10px}
  .tabs{display:inline-flex;gap:4px;background:#0f172a;padding:3px;border-radius:10px;border:1px solid var(--border)}
  .tab{appearance:none;border:none;background:transparent;color:var(--muted);font-size:.78rem;font-weight:600;padding:5px 10px;border-radius:7px;cursor:pointer}
  .tab.on{background:#1e293b;color:var(--text)}
  .stats{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;margin-bottom:10px}
  .stat{background:#0f172a;border:1px solid var(--border);border-radius:10px;padding:8px 10px}
  .stat-k{font-size:.7rem;color:var(--muted);text-transform:uppercase;letter-spacing:.05em}
  .stat-v{font-size:1.05rem;font-weight:700;margin-top:2px}
  .chart-box{background:#0f172a;border:1px solid var(--border);border-radius:10px;padding:8px 6px 4px;position:relative}
  .chart-svg{width:100%;height:175px;display:block;touch-action:pan-y}
  .chart-empty{height:150px;display:flex;align-items:center;justify-content:center;text-align:center;color:var(--muted);font-size:.82rem;padding:12px}
  .point-info{font-size:.79rem;color:#cbd5e1;margin-top:8px;min-height:1.25em;line-height:1.35}
  .hist-foot{display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;margin-top:10px;padding-top:10px;border-top:1px solid var(--border)}
  .hist-actions{display:flex;gap:6px;flex-wrap:wrap}
  .hidden{display:none}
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
      <div class="detail" id="sensorState">Sensor</div>
    </div>
    <div class="card full">
      <div class="label">Velocidade dos Coolers</div>
      <div class="val"><span id="speed">0</span><span class="unit">%</span></div>
      <div class="bar-bg"><div id="bar" class="bar-fill"></div></div>
      <div class="detail">PWM aplicado: <strong id="pwm">0/255</strong></div>
    </div>
    <div class="card full">
      <div class="label">Controle Remoto</div>
      <div class="seg">
        <button id="btnAuto" class="btn" type="button">Autom&aacute;tico</button>
        <button id="btnManual" class="btn" type="button">Manual</button>
      </div>
      <div class="slider-head">
        <span class="slider-title">Velocidade Manual</span>
        <span id="sliderVal" class="slider-val">0%</span>
      </div>
      <input id="speedSlider" type="range" min="0" max="100" step="1" value="0" aria-label="Velocidade dos coolers">
      <div class="presets">
        <button class="btn preset" type="button" data-speed="0">OFF</button>
        <button class="btn preset" type="button" data-speed="40">40%</button>
        <button class="btn preset" type="button" data-speed="60">60%</button>
        <button class="btn preset" type="button" data-speed="80">80%</button>
        <button class="btn preset" type="button" data-speed="100">100%</button>
      </div>
      <div class="ctrl-row">
        <div id="ctrlHint" class="hint">Carregando controles...</div>
        <button id="btnUsePot" class="btn btn-sm hidden" type="button">Usar Potenci&ocirc;metro</button>
      </div>
    </div>

    <div class="card full">
      <div class="hist-top">
        <div class="label" style="margin:0">Hist&oacute;rico Hor&aacute;rio</div>
        <div class="tabs" id="rangeTabs">
          <button class="tab on" type="button" data-hours="24">24h</button>
          <button class="tab" type="button" data-hours="168">7d</button>
          <button class="tab" type="button" data-hours="720">30d</button>
        </div>
      </div>
      <div class="hist-top" style="margin-bottom:8px">
        <div class="tabs" id="metricTabs">
          <button class="tab on" type="button" data-metric="temp">Temp &deg;C</button>
          <button class="tab" type="button" data-metric="hum">Umid %</button>
          <button class="tab" type="button" data-metric="fan">Cooler %</button>
        </div>
        <div id="histClock" class="detail" style="margin:0">Sincronizando hora...</div>
      </div>
      <div class="stats">
        <div class="stat"><div class="stat-k">M&eacute;dia</div><div id="stAvg" class="stat-v">--</div></div>
        <div class="stat"><div class="stat-k">M&iacute;nima</div><div id="stMin" class="stat-v">--</div></div>
        <div class="stat"><div class="stat-k">M&aacute;xima</div><div id="stMax" class="stat-v">--</div></div>
      </div>
      <div id="chartBox" class="chart-box">
        <div class="chart-empty">Carregando hist&oacute;rico...</div>
      </div>
      <div id="pointInfo" class="point-info">Toque ou passe o mouse no gr&aacute;fico para ver detalhes por hora.</div>
      <div class="hist-foot">
        <div id="histMeta" class="detail" style="margin:0">0 horas salvas (reten&ccedil;&atilde;o: 30 dias)</div>
        <div class="hist-actions">
          <a id="btnCsv" class="btn btn-sm" href="/api/history.csv?hours=720" style="text-decoration:none">Baixar CSV</a>
          <button id="btnClearHist" class="btn btn-sm btn-danger" type="button">Limpar</button>
        </div>
      </div>
    </div>
  </div>

  <div class="foot">
    <div><span id="dot" class="dot"></span><span id="conn">Conectando...</span></div>
    <div id="meta">Uptime: -- | Wi-Fi: -- dBm</div>
  </div>
</div>
<script>
let minActivePct=39;
let dragging=false;
let reqInFlight=false;
let pendingParams=null;
let throttleTimer=null;
let lastSendAt=0;
let controlSeq=0;
let timePushAttempted=false;
let histHours=24;
let histMetric='temp';
let histPoints=[];
let selectedIdx=-1;

const btnAuto=document.getElementById('btnAuto');
const btnManual=document.getElementById('btnManual');
const btnUsePot=document.getElementById('btnUsePot');
const slider=document.getElementById('speedSlider');
const sliderVal=document.getElementById('sliderVal');
const ctrlHint=document.getElementById('ctrlHint');
const presetBtns=[...document.querySelectorAll('.preset')];
const rangeBtns=[...document.querySelectorAll('#rangeTabs .tab')];
const metricBtns=[...document.querySelectorAll('#metricTabs .tab')];
const chartBox=document.getElementById('chartBox');
const pointInfo=document.getElementById('pointInfo');
const histMeta=document.getElementById('histMeta');
const histClock=document.getElementById('histClock');
const stAvg=document.getElementById('stAvg');
const stMin=document.getElementById('stMin');
const stMax=document.getElementById('stMax');

function fmtUptime(s){
  const h=Math.floor(s/3600),m=Math.floor((s%3600)/60),sec=s%60;
  return (h?h+'h ':'')+(m?m+'m ':'')+sec+'s';
}

function fmtHour(ts,includeDate){
  const dt=new Date(ts*1000);
  const dd=String(dt.getDate()).padStart(2,'0');
  const mm=String(dt.getMonth()+1).padStart(2,'0');
  const hh=String(dt.getHours()).padStart(2,'0');
  return includeDate?(dd+'/'+mm+' '+hh+':00'):(hh+':00');
}

function effectivePct(raw){
  const v=Math.max(0,Math.min(100,Number(raw)||0));
  if(v===0) return 0;
  return v<minActivePct?minActivePct:v;
}

function updatePresetHighlight(pct,isManual){
  presetBtns.forEach(btn=>{
    const target=Number(btn.dataset.speed);
    const active=isManual && (target===pct || (target===40 && pct===minActivePct));
    btn.classList.toggle('on',active);
  });
}

async function syncBrowserTimeOnce(){
  if(timePushAttempted) return;
  timePushAttempted=true;
  try{
    const epoch=Math.floor(Date.now()/1000);
    const r=await fetch('/api/time',{
      method:'POST',
      headers:{'Content-Type':'application/x-www-form-urlencoded'},
      body:'epoch='+epoch,
      cache:'no-store'
    });
    if(r.ok) setTimeout(loadHistory,1200);
  }catch(e){}
}

function applyState(d,fromControl){
  if(typeof d.minActivePct==='number') minActivePct=d.minActivePct;
  const isAuto=d.mode==='AUTO';
  const isWebManual=!isAuto && d.manualSource==='WEB';

  const b=document.getElementById('modeBadge');
  b.textContent=isAuto?'AUTO':('MANUAL \u2022 '+(isWebManual?'WEB':'POT'));
  b.className='badge '+(isAuto?'auto':'manual');

  const sName=d.sensorName||'Sensor';
  document.getElementById('temp').textContent=d.temp!==null?d.temp.toFixed(1):'N/A';
  document.getElementById('tempAvg').textContent=d.tempAvg!==null?d.tempAvg.toFixed(1):'N/A';
  document.getElementById('hum').textContent=d.humidity!==null?d.humidity.toFixed(1):'N/A';
  document.getElementById('sensorState').textContent=d.sensorOk?(sName+' OK'):(sName+' sem leitura');
  document.getElementById('speed').textContent=d.speedPct;
  document.getElementById('bar').style.width=d.speedPct+'%';
  document.getElementById('pwm').textContent=d.pwm+'/255';
  document.getElementById('dot').className='dot';
  document.getElementById('conn').textContent='Online ('+d.ip+')';
  document.getElementById('meta').textContent='Uptime: '+fmtUptime(d.uptimeSec)+' | Wi-Fi: '+d.rssi+' dBm';

  btnAuto.className='btn'+(isAuto?' active-auto':'');
  btnManual.className='btn'+(!isAuto?' active-manual':'');
  btnUsePot.classList.toggle('hidden',!isWebManual);

  if(isAuto){
    ctrlHint.textContent='Autom\u00e1tico via '+sName+' (20\u201332 \u00b0C). Ajustar a velocidade acima muda para Manual.';
  }else if(isWebManual){
    ctrlHint.textContent='Fonte ativa: Painel Web (girar o potenci\u00f4metro f\u00edsico retoma o controle).';
  }else{
    ctrlHint.textContent='Fonte ativa: Potenci\u00f4metro f\u00edsico (mover o controle acima assume pela Web).';
  }

  if(d.timeSynced===false){
    histClock.textContent='Sincronizando hora...';
    syncBrowserTimeOnce();
  }else if(d.timeSynced===true){
    histClock.textContent='Rel\u00f3gio sincronizado';
  }

  if(fromControl || (!dragging && !reqInFlight)){
    slider.value=d.speedPct;
    sliderVal.textContent=d.speedPct===0?'Desligado (0%)':(d.speedPct+'%');
    updatePresetHighlight(d.speedPct,!isAuto);
  }
}

function metricValue(pt){
  if(histMetric==='hum') return pt.hum;
  if(histMetric==='fan') return pt.fan;
  return pt.tAvg;
}

function showPointDetail(idx){
  if(idx<0 || idx>=histPoints.length) return;
  const pt=histPoints[idx];
  const tag=pt.live?' (em andamento)':'';
  pointInfo.textContent=
    fmtHour(pt.ts,true)+tag+' \u2022 Temp: '+pt.tAvg.toFixed(1)+' \u00b0C ('+
    pt.tMin.toFixed(1)+'\u2013'+pt.tMax.toFixed(1)+') \u2022 Umid: '+
    pt.hum.toFixed(1)+'% \u2022 Cooler: '+pt.fan+'%';
}

function renderHistory(){
  const pts=histPoints;
  const unit=histMetric==='temp'?' \u00b0C':'%';
  const dec=histMetric==='fan'?0:1;
  if(!pts.length){
    stAvg.textContent='--';
    stMin.textContent='--';
    stMax.textContent='--';
    chartBox.innerHTML='<div class="chart-empty">Sem registros neste per\u00edodo ainda.<br>As m\u00e9dias por hora s\u00e3o gravadas automaticamente na Flash.</div>';
    pointInfo.textContent='Aguardando leituras v\u00e1lidas do sensor e sincroniza\u00e7\u00e3o do rel\u00f3gio.';
    return;
  }

  let sum=0,vMin=Infinity,vMax=-Infinity;
  pts.forEach(p=>{
    const v=metricValue(p);
    sum+=v;
    const lo=histMetric==='temp'?p.tMin:v;
    const hi=histMetric==='temp'?p.tMax:v;
    if(lo<vMin) vMin=lo;
    if(hi>vMax) vMax=hi;
  });
  const avg=sum/pts.length;
  stAvg.textContent=avg.toFixed(dec)+unit;
  stMin.textContent=vMin.toFixed(dec)+unit;
  stMax.textContent=vMax.toFixed(dec)+unit;

  const W=460,H=175,pL=38,pR=12,pT=14,pB=26;
  const cW=W-pL-pR,cH=H-pT-pB;
  let yMin=histMetric==='fan'?0:Math.floor(vMin-1);
  let yMax=histMetric==='fan'?100:Math.ceil(vMax+1);
  if(histMetric==='hum'){yMin=Math.max(0,yMin);yMax=Math.min(100,Math.max(yMax,yMin+10));}
  if(yMax-yMin<2){yMin-=1;yMax+=1;}

  const xOf=i=>pts.length===1?(pL+cW/2):(pL+(i/(pts.length-1))*cW);
  const yOf=v=>pT+cH-((v-yMin)/(yMax-yMin))*cH;

  const color=histMetric==='temp'?'#38bdf8':(histMetric==='hum'?'#34d399':'#c084fc');
  const fillColor=histMetric==='temp'?'rgba(56,189,248,.18)':(histMetric==='hum'?'rgba(52,211,153,.16)':'rgba(192,132,252,.16)');

  let svg='<svg id="histSvg" class="chart-svg" viewBox="0 0 '+W+' '+H+'">';
  const yMid=(yMin+yMax)/2;
  [yMax,yMid,yMin].forEach(yv=>{
    const yy=yOf(yv).toFixed(1);
    svg+='<line x1="'+pL+'" y1="'+yy+'" x2="'+(W-pR)+'" y2="'+yy+'" stroke="#1e293b" stroke-width="1"/>';
    svg+='<text x="'+(pL-6)+'" y="'+(Number(yy)+3.5).toFixed(1)+'" fill="#94a3b8" font-size="10" text-anchor="end">'+yv.toFixed(dec)+'</text>';
  });

  if(histMetric==='temp' && 20>=yMin && 20<=yMax){
    const y20=yOf(20).toFixed(1);
    svg+='<line x1="'+pL+'" y1="'+y20+'" x2="'+(W-pR)+'" y2="'+y20+'" stroke="rgba(34,197,94,.45)" stroke-dasharray="4 3" stroke-width="1"/>';
  }

  if(pts.length>1){
    if(histMetric==='temp'){
      const topPts=pts.map((p,i)=>xOf(i).toFixed(1)+','+yOf(p.tMax).toFixed(1)).join(' ');
      const botPts=[...pts].reverse().map((p,ri)=>{
        const i=pts.length-1-ri;
        return xOf(i).toFixed(1)+','+yOf(p.tMin).toFixed(1);
      }).join(' ');
      svg+='<polygon points="'+topPts+' '+botPts+'" fill="'+fillColor+'"/>';
    }else{
      const linePts=pts.map((p,i)=>xOf(i).toFixed(1)+','+yOf(metricValue(p)).toFixed(1)).join(' ');
      svg+='<polygon points="'+pL+','+(pT+cH)+' '+linePts+' '+(pL+cW)+','+(pT+cH)+'" fill="'+fillColor+'"/>';
    }
    const avgPts=pts.map((p,i)=>xOf(i).toFixed(1)+','+yOf(metricValue(p)).toFixed(1)).join(' ');
    svg+='<polyline fill="none" stroke="'+color+'" stroke-width="2.2" stroke-linejoin="round" stroke-linecap="round" points="'+avgPts+'"/>';
  }else{
    const cx=xOf(0).toFixed(1);
    if(histMetric==='temp'){
      svg+='<line x1="'+cx+'" y1="'+yOf(pts[0].tMax).toFixed(1)+'" x2="'+cx+'" y2="'+yOf(pts[0].tMin).toFixed(1)+'" stroke="'+color+'" stroke-width="4" stroke-opacity=".35" stroke-linecap="round"/>';
    }
    svg+='<circle cx="'+cx+'" cy="'+yOf(metricValue(pts[0])).toFixed(1)+'" r="4.5" fill="'+color+'"/>';
  }

  const labelIdxs=pts.length===1?[0]:(pts.length===2?[0,1]:[0,Math.floor((pts.length-1)/2),pts.length-1]);
  const showDate=histHours>24;
  labelIdxs.forEach((idx,pos)=>{
    const anchor=pos===0?'start':(pos===labelIdxs.length-1?'end':'middle');
    svg+='<text x="'+xOf(idx).toFixed(1)+'" y="'+(H-6)+'" fill="#94a3b8" font-size="10" text-anchor="'+anchor+'">'+fmtHour(pts[idx].ts,showDate)+'</text>';
  });

  if(selectedIdx<0 || selectedIdx>=pts.length) selectedIdx=pts.length-1;
  const sx=xOf(selectedIdx).toFixed(1);
  const sy=yOf(metricValue(pts[selectedIdx])).toFixed(1);
  svg+='<line id="guideLine" x1="'+sx+'" y1="'+pT+'" x2="'+sx+'" y2="'+(pT+cH)+'" stroke="#475569" stroke-dasharray="3 3" stroke-width="1"/>';
  svg+='<circle id="guideDot" cx="'+sx+'" cy="'+sy+'" r="4.5" fill="'+color+'" stroke="#0f172a" stroke-width="2"/>';
  svg+='</svg>';

  chartBox.innerHTML=svg;
  showPointDetail(selectedIdx);

  const svgEl=document.getElementById('histSvg');
  const pick=ev=>{
    const rect=svgEl.getBoundingClientRect();
    const relX=((ev.clientX-rect.left)/rect.width)*W;
    const t=Math.max(0,Math.min(1,(relX-pL)/cW));
    const idx=pts.length===1?0:Math.round(t*(pts.length-1));
    selectedIdx=idx;
    const nx=xOf(idx).toFixed(1);
    const ny=yOf(metricValue(pts[idx])).toFixed(1);
    const gl=document.getElementById('guideLine');
    const gd=document.getElementById('guideDot');
    if(gl){gl.setAttribute('x1',nx);gl.setAttribute('x2',nx);}
    if(gd){gd.setAttribute('cx',nx);gd.setAttribute('cy',ny);}
    showPointDetail(idx);
  };
  svgEl.addEventListener('pointermove',pick);
  svgEl.addEventListener('click',pick);
}

async function loadHistory(){
  try{
    const r=await fetch('/api/history?hours='+histHours,{cache:'no-store'});
    if(!r.ok) throw new Error(r.status);
    const d=await r.json();
    histPoints=Array.isArray(d.points)?d.points:[];
    selectedIdx=histPoints.length-1;
    const closedTxt=d.totalStored===1?'1 hora salva':(d.totalStored+' horas salvas');
    histMeta.textContent=closedTxt+' na Flash (reten\u00e7\u00e3o: '+d.retentionDays+' dias)';
    histClock.textContent=d.timeSynced?'Rel\u00f3gio sincronizado':'Aguardando rel\u00f3gio...';
    renderHistory();
  }catch(e){
    histMeta.textContent='Erro ao carregar hist\u00f3rico';
  }
}

async function flushControl(){
  if(reqInFlight || !pendingParams) return;
  const params=pendingParams;
  pendingParams=null;
  reqInFlight=true;
  controlSeq++;
  lastSendAt=Date.now();
  try{
    const body=new URLSearchParams(params);
    const r=await fetch('/api/control',{
      method:'POST',
      headers:{'Content-Type':'application/x-www-form-urlencoded'},
      body:body.toString(),
      cache:'no-store'
    });
    if(!r.ok) throw new Error(r.status);
    const d=await r.json();
    if(!pendingParams && !dragging){
      applyState(d,true);
    }
  }catch(e){
    document.getElementById('dot').className='dot err';
    document.getElementById('conn').textContent='Erro ao enviar comando';
  }finally{
    reqInFlight=false;
    if(pendingParams) flushControl();
  }
}

function sendControl(params,immediate){
  pendingParams=params;
  if(throttleTimer){clearTimeout(throttleTimer);throttleTimer=null;}
  const elapsed=Date.now()-lastSendAt;
  if(immediate || elapsed>=160){
    flushControl();
  }else{
    throttleTimer=setTimeout(()=>{throttleTimer=null;flushControl();},160-elapsed);
  }
}

btnAuto.addEventListener('click',()=>sendControl({mode:'auto'},true));
btnManual.addEventListener('click',()=>sendControl({mode:'manual'},true));
btnUsePot.addEventListener('click',()=>sendControl({source:'pot'},true));

rangeBtns.forEach(btn=>{
  btn.addEventListener('click',()=>{
    histHours=Number(btn.dataset.hours);
    rangeBtns.forEach(b=>b.classList.toggle('on',b===btn));
    loadHistory();
  });
});

metricBtns.forEach(btn=>{
  btn.addEventListener('click',()=>{
    histMetric=btn.dataset.metric;
    metricBtns.forEach(b=>b.classList.toggle('on',b===btn));
    renderHistory();
  });
});

document.getElementById('btnClearHist').addEventListener('click',async()=>{
  if(!confirm('Apagar todo o hist\u00f3rico salvo na Flash do ESP32?')) return;
  try{
    const r=await fetch('/api/history/clear',{method:'POST',cache:'no-store'});
    if(r.ok) loadHistory();
  }catch(e){}
});

presetBtns.forEach(btn=>{
  btn.addEventListener('click',()=>{
    const pct=Number(btn.dataset.speed);
    slider.value=pct;
    sliderVal.textContent=pct===0?'Desligado (0%)':(pct+'%');
    updatePresetHighlight(pct,true);
    sendControl({speed:pct},true);
  });
});

slider.addEventListener('pointerdown',()=>{dragging=true;});
slider.addEventListener('touchstart',()=>{dragging=true;},{passive:true});

slider.addEventListener('input',()=>{
  const raw=Number(slider.value);
  const eff=effectivePct(raw);
  sliderVal.textContent=raw===0?'Desligado (0%)':(raw<minActivePct?(eff+'% (m\u00edn.)'):(eff+'%'));
  updatePresetHighlight(eff,true);
  sendControl({speed:eff},false);
});

function finishSlide(){
  const wasDragging=dragging;
  dragging=false;
  const eff=effectivePct(slider.value);
  slider.value=eff;
  sliderVal.textContent=eff===0?'Desligado (0%)':(eff+'%');
  if(wasDragging || pendingParams){
    sendControl({speed:eff},true);
  }
}
slider.addEventListener('change',()=>{
  dragging=false;
  const eff=effectivePct(slider.value);
  slider.value=eff;
  sliderVal.textContent=eff===0?'Desligado (0%)':(eff+'%');
  sendControl({speed:eff},true);
});
slider.addEventListener('pointerup',finishSlide);
slider.addEventListener('pointercancel',finishSlide);
slider.addEventListener('touchend',finishSlide);
slider.addEventListener('blur',finishSlide);

async function poll(){
  const seq=controlSeq;
  try{
    const r=await fetch('/api/status',{cache:'no-store'});
    if(!r.ok) throw new Error(r.status);
    const d=await r.json();
    if(seq!==controlSeq) return;
    applyState(d,false);
  }catch(e){
    document.getElementById('dot').className='dot err';
    document.getElementById('conn').textContent='Reconectando...';
  }
}
poll();
loadHistory();
setInterval(poll,2000);
setInterval(loadHistory,60000);
</script>
</body>
</html>)rawliteral";

int pwmToPercent(int pwm) {
  return static_cast<int>((static_cast<long>(pwm) * 100L + 127L) / 255L);
}

int percentToSafePwm(int percent) {
  const int clamped = constrain(percent, 0, 100);
  if (clamped == 0) {
    return 0;
  }
  const int pwm = static_cast<int>((static_cast<long>(clamped) * 255L + 50L) / 100L);
  return constrain(pwm, AUTO_PWM_MIN, 255);
}

int sanitizePwm(int pwm) {
  if (pwm <= 0) {
    return 0;
  }
  return constrain(pwm, AUTO_PWM_MIN, 255);
}

bool parseStrictInt(const String& text, int& out) {
  if (text.length() == 0) {
    return false;
  }
  char* endPtr = nullptr;
  const long value = std::strtol(text.c_str(), &endPtr, 10);
  if (endPtr == text.c_str() || *endPtr != '\0') {
    return false;
  }
  if (value < -100000L || value > 100000L) {
    return false;
  }
  out = static_cast<int>(value);
  return true;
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
      manualSource = ManualSource::POT;
      potFilterInitialized = false;
      return true;
    }
  }
  return false;
}

const char* activeSensorName() {
  return (activeSensor == SensorKind::AHT20_SENSOR) ? "AHT20" : "DHT11";
}

uint8_t aht20Crc8(const uint8_t* data, size_t len) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      if (crc & 0x80) {
        crc = static_cast<uint8_t>((crc << 1) ^ 0x31);
      } else {
        crc = static_cast<uint8_t>(crc << 1);
      }
    }
  }
  return crc;
}

bool aht20Calibrate() {
  Wire.beginTransmission(AHT20_ADDR);
  Wire.write(0xBE);
  Wire.write(0x08);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) {
    return false;
  }
  delay(12);
  return true;
}

bool initAht20() {
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(I2C_FREQ_HZ);
  Wire.setTimeOut(50);
  delay(40);

  Wire.beginTransmission(AHT20_ADDR);
  if (Wire.endTransmission() != 0) {
    Wire.end();
    return false;
  }

  Wire.beginTransmission(AHT20_ADDR);
  Wire.write(0x71);
  if (Wire.endTransmission() != 0) {
    Wire.end();
    return false;
  }
  if (Wire.requestFrom(AHT20_ADDR, static_cast<uint8_t>(1)) != 1) {
    Wire.end();
    return false;
  }
  const uint8_t status = Wire.read();
  if ((status & 0x08) == 0) {
    if (!aht20Calibrate()) {
      Wire.end();
      return false;
    }
  }
  return true;
}

void initClimateSensor() {
  if (initAht20()) {
    activeSensor = SensorKind::AHT20_SENSOR;
    ahtMeasuring = false;
    ahtConsecutiveErrors = 0;
    Serial.println(F("[SENSOR] AHT20 detectado via I2C (SDA=GPIO4, SCL=GPIO2, 100 kHz)"));
  } else {
    activeSensor = SensorKind::DHT11_SENSOR;
    dht.begin();
    Serial.println(F("[SENSOR] AHT20 nao encontrado; usando fallback DHT11 (GPIO4)"));
  }
}

void clearClimateSamples() {
  temperatureC = NAN;
  humidityPct = NAN;
  sampleIndex = 0;
  validSamples = 0;
  for (uint8_t i = 0; i < 3; ++i) {
    tempSamples[i] = NAN;
  }
}

void acceptClimateSample(float t, float h) {
  temperatureC = t;
  humidityPct = h;
  tempSamples[sampleIndex] = t;
  sampleIndex = (sampleIndex + 1) % 3;
  if (validSamples < 3) {
    ++validSamples;
  }
}

bool readAht20NonBlocking(unsigned long now) {
  if (!ahtMeasuring) {
    if ((now - lastSensorAt) < SENSOR_INTERVAL_MS) {
      return false;
    }
    lastSensorAt = now;

    Wire.beginTransmission(AHT20_ADDR);
    Wire.write(0xAC);
    Wire.write(0x33);
    Wire.write(0x00);
    if (Wire.endTransmission() != 0) {
      if (ahtConsecutiveErrors < 255) {
        ++ahtConsecutiveErrors;
      }
      if (ahtConsecutiveErrors >= 3) {
        aht20Calibrate();
      }
      clearClimateSamples();
      return false;
    }

    ahtMeasuring = true;
    ahtTriggerAt = now;
    return false;
  }

  const unsigned long elapsed = now - ahtTriggerAt;
  if (elapsed < AHT20_MEASURE_WAIT_MS) {
    return false;
  }

  uint8_t buf[7] = {0};
  const uint8_t got = Wire.requestFrom(AHT20_ADDR, static_cast<uint8_t>(7));
  if (got != 7) {
    ahtMeasuring = false;
    if (ahtConsecutiveErrors < 255) {
      ++ahtConsecutiveErrors;
    }
    if (ahtConsecutiveErrors >= 3) {
      aht20Calibrate();
    }
    clearClimateSamples();
    return false;
  }

  for (uint8_t i = 0; i < 7; ++i) {
    buf[i] = Wire.read();
  }

  // Bit 7 (0x80) = medicao ainda em andamento
  if (buf[0] & 0x80) {
    if (elapsed >= AHT20_MEASURE_TIMEOUT_MS) {
      ahtMeasuring = false;
      clearClimateSamples();
    }
    return false;
  }

  ahtMeasuring = false;

  // Valida CRC-8 dos 6 bytes contra o 7o byte (protecao contra ruido em cabo externo)
  if (aht20Crc8(buf, 6) != buf[6]) {
    if (ahtConsecutiveErrors < 255) {
      ++ahtConsecutiveErrors;
    }
    clearClimateSamples();
    return false;
  }

  const uint32_t rawHum =
      (static_cast<uint32_t>(buf[1]) << 12) |
      (static_cast<uint32_t>(buf[2]) << 4) |
      (static_cast<uint32_t>(buf[3]) >> 4);
  const uint32_t rawTemp =
      (static_cast<uint32_t>(buf[3] & 0x0F) << 16) |
      (static_cast<uint32_t>(buf[4]) << 8) |
      static_cast<uint32_t>(buf[5]);

  const float h = (static_cast<float>(rawHum) * 100.0f) / 1048576.0f;
  const float t = ((static_cast<float>(rawTemp) * 200.0f) / 1048576.0f) - 50.0f;

  if (isnan(t) || isnan(h) || t < -40.0f || t > 85.0f || h < 0.0f || h > 100.0f) {
    clearClimateSamples();
    return false;
  }

  ahtConsecutiveErrors = 0;
  acceptClimateSample(t, h);
  return true;
}

bool readClimate(unsigned long now) {
  if (activeSensor == SensorKind::AHT20_SENSOR) {
    return readAht20NonBlocking(now);
  }

  if ((now - lastSensorAt) < SENSOR_INTERVAL_MS) {
    return false;
  }
  lastSensorAt = now;

  // Continua medindo temperatura e umidade mesmo no modo MANUAL
  const float t = dht.readTemperature();
  const float h = dht.readHumidity();

  if (!isnan(t) && !isnan(h)) {
    acceptClimateSample(t, h);
    return true;
  }

  // Falha de leitura: limpa leituras e reseta indice/buffer para nunca travar em NAN
  clearClimateSamples();
  return false;
}

// =============================================================================
// Historico Horario (Acumulador em RAM + Persistencia em LittleFS - 30 dias)
// =============================================================================

bool isClockSynced() {
  return time(nullptr) >= MIN_VALID_EPOCH;
}

uint32_t currentHourEpoch() {
  const time_t nowEpoch = time(nullptr);
  if (nowEpoch < MIN_VALID_EPOCH) {
    return 0;
  }
  return static_cast<uint32_t>((nowEpoch / 3600L) * 3600L);
}

int16_t floatToTenthsInt16(float value) {
  const float clamped = constrain(value, -100.0f, 150.0f);
  return static_cast<int16_t>(std::lround(clamped * 10.0f));
}

uint16_t floatToTenthsUInt16(float value) {
  const float clamped = constrain(value, 0.0f, 100.0f);
  return static_cast<uint16_t>(std::lround(clamped * 10.0f));
}

void resetHourAccumulator() {
  hourAcc = HourAccumulator{};
}

bool buildLiveRecord(HourlyRecord& out) {
  if (!hourAcc.active || hourAcc.samples == 0) {
    return false;
  }
  uint32_t bucket = hourAcc.hourEpoch;
  if (bucket == 0) {
    bucket = currentHourEpoch();
  }
  if (bucket == 0) {
    return false;
  }

  const float avgTemp = static_cast<float>(hourAcc.tempSum / static_cast<double>(hourAcc.samples));
  const float avgHum = static_cast<float>(hourAcc.humSum / static_cast<double>(hourAcc.samples));
  const uint32_t avgFan = (hourAcc.fanPctSum + (hourAcc.samples / 2UL)) / hourAcc.samples;

  out.hourEpoch = bucket;
  out.tempAvgX10 = floatToTenthsInt16(avgTemp);
  out.tempMinX10 = floatToTenthsInt16(hourAcc.tempMin);
  out.tempMaxX10 = floatToTenthsInt16(hourAcc.tempMax);
  out.humAvgX10 = floatToTenthsUInt16(avgHum);
  out.samples = (hourAcc.samples > 65535UL) ? 65535U : static_cast<uint16_t>(hourAcc.samples);
  out.fanAvgPct = static_cast<uint8_t>(constrain(static_cast<int>(avgFan), 0, 100));
  out.flags = 0;
  return true;
}

void pruneHistory(uint32_t referenceHour) {
  if (historyCount == 0) {
    return;
  }
  if (historyCount > HISTORY_MAX_RECORDS) {
    historyCount = HISTORY_MAX_RECORDS;
  }

  uint32_t cutoff = 0;
  const uint32_t windowSec = static_cast<uint32_t>(HISTORY_MAX_RECORDS) * 3600UL;
  if (referenceHour > windowSec) {
    cutoff = referenceHour - windowSec;
  }

  uint16_t writeIdx = 0;
  for (uint16_t i = 0; i < historyCount; ++i) {
    if (historyRecords[i].hourEpoch >= static_cast<uint32_t>(MIN_VALID_EPOCH) &&
        historyRecords[i].hourEpoch >= cutoff) {
      if (writeIdx != i) {
        historyRecords[writeIdx] = historyRecords[i];
      }
      ++writeIdx;
    }
  }
  historyCount = writeIdx;
}

void saveHistory() {
  if (!fsReady) {
    return;
  }

  if (historyCount == 0) {
    if (LittleFS.exists(HISTORY_FILE)) {
      LittleFS.remove(HISTORY_FILE);
    }
    return;
  }

  File f = LittleFS.open(HISTORY_TMP_FILE, "w");
  if (!f) {
    Serial.println(F("[HIST] Falha ao abrir arquivo temporario na Flash"));
    return;
  }

  const size_t expected = static_cast<size_t>(historyCount) * sizeof(HourlyRecord);
  const size_t written = f.write(reinterpret_cast<const uint8_t*>(historyRecords), expected);
  f.close();

  if (written != expected) {
    LittleFS.remove(HISTORY_TMP_FILE);
    Serial.println(F("[HIST] Escrita incompleta na Flash; preservando historico anterior"));
    return;
  }

  if (LittleFS.exists(HISTORY_FILE)) {
    LittleFS.remove(HISTORY_FILE);
  }
  if (!LittleFS.rename(HISTORY_TMP_FILE, HISTORY_FILE)) {
    Serial.println(F("[HIST] Falha ao consolidar historico na Flash"));
    return;
  }

  Serial.print(F("[HIST] Historico salvo na Flash ("));
  Serial.print(historyCount);
  Serial.print(F("/"));
  Serial.print(HISTORY_MAX_RECORDS);
  Serial.println(F(" horas)"));
}

void upsertHistoryRecord(const HourlyRecord& rec) {
  if (rec.hourEpoch < static_cast<uint32_t>(MIN_VALID_EPOCH) || rec.samples == 0) {
    return;
  }

  // Se a mesma hora ja existir (ex: reinicio no meio da hora), mescla ponderadamente
  for (uint16_t i = 0; i < historyCount; ++i) {
    if (historyRecords[i].hourEpoch == rec.hourEpoch) {
      HourlyRecord& dst = historyRecords[i];
      const uint32_t w1 = dst.samples;
      const uint32_t w2 = rec.samples;
      const uint32_t total = w1 + w2;
      if (total > 0) {
        dst.tempAvgX10 = static_cast<int16_t>(
            (static_cast<int64_t>(dst.tempAvgX10) * w1 + static_cast<int64_t>(rec.tempAvgX10) * w2 +
             static_cast<int64_t>(total / 2)) /
            static_cast<int64_t>(total));
        dst.humAvgX10 = static_cast<uint16_t>(
            (static_cast<uint64_t>(dst.humAvgX10) * w1 + static_cast<uint64_t>(rec.humAvgX10) * w2 +
             (total / 2)) /
            total);
        dst.fanAvgPct = static_cast<uint8_t>(
            (static_cast<uint32_t>(dst.fanAvgPct) * w1 + static_cast<uint32_t>(rec.fanAvgPct) * w2 +
             (total / 2)) /
            total);
        if (rec.tempMinX10 < dst.tempMinX10) {
          dst.tempMinX10 = rec.tempMinX10;
        }
        if (rec.tempMaxX10 > dst.tempMaxX10) {
          dst.tempMaxX10 = rec.tempMaxX10;
        }
        dst.samples = (total > 65535UL) ? 65535U : static_cast<uint16_t>(total);
      }
      pruneHistory(rec.hourEpoch);
      saveHistory();
      return;
    }
  }

  // Mantem array ordenado por hourEpoch crescente
  if (historyCount >= HISTORY_MAX_RECORDS) {
    std::memmove(
        historyRecords,
        historyRecords + 1,
        static_cast<size_t>(HISTORY_MAX_RECORDS - 1) * sizeof(HourlyRecord));
    historyCount = HISTORY_MAX_RECORDS - 1;
  }

  uint16_t insertPos = historyCount;
  while (insertPos > 0 && historyRecords[insertPos - 1].hourEpoch > rec.hourEpoch) {
    historyRecords[insertPos] = historyRecords[insertPos - 1];
    --insertPos;
  }
  historyRecords[insertPos] = rec;
  ++historyCount;

  pruneHistory(rec.hourEpoch);
  saveHistory();
}

void initHistory() {
  fsReady = LittleFS.begin(true);
  if (!fsReady) {
    Serial.println(F("[HIST] Aviso: LittleFS indisponivel (historico apenas em RAM)"));
    return;
  }

  historyCount = 0;
  if (!LittleFS.exists(HISTORY_FILE)) {
    Serial.println(F("[HIST] LittleFS pronto (0 horas registradas)"));
    return;
  }

  File f = LittleFS.open(HISTORY_FILE, "r");
  if (!f) {
    Serial.println(F("[HIST] Falha ao ler historico existente"));
    return;
  }

  const size_t fileSize = f.size();
  uint16_t count = static_cast<uint16_t>(fileSize / sizeof(HourlyRecord));
  if (count > HISTORY_MAX_RECORDS) {
    // Le os registros mais recentes caso o arquivo exceda o limite
    const size_t skipBytes = static_cast<size_t>(count - HISTORY_MAX_RECORDS) * sizeof(HourlyRecord);
    f.seek(skipBytes, SeekSet);
    count = HISTORY_MAX_RECORDS;
  }

  const size_t toRead = static_cast<size_t>(count) * sizeof(HourlyRecord);
  const size_t got = f.read(reinterpret_cast<uint8_t*>(historyRecords), toRead);
  f.close();

  historyCount = static_cast<uint16_t>(got / sizeof(HourlyRecord));
  Serial.print(F("[HIST] Historico carregado da Flash: "));
  Serial.print(historyCount);
  Serial.print(F("/"));
  Serial.print(HISTORY_MAX_RECORDS);
  Serial.println(F(" horas"));
}

void flushHistoryIfHourRolled(unsigned long nowMs) {
  const uint32_t curHour = currentHourEpoch();
  if (curHour == 0) {
    // Sem relogio sincronizado ainda: evita acumular mais de 1h no mesmo balde
    if (hourAcc.active && (nowMs - hourAcc.startedAtMs) >= 3600000UL) {
      resetHourAccumulator();
    }
    return;
  }

  if (!hourAcc.active) {
    return;
  }

  if (hourAcc.hourEpoch == 0) {
    hourAcc.hourEpoch = curHour;
    return;
  }

  if (curHour != hourAcc.hourEpoch) {
    HourlyRecord closedRec;
    if (buildLiveRecord(closedRec)) {
      upsertHistoryRecord(closedRec);
    }
    resetHourAccumulator();
  }
}

void recordHistorySample(float tempC, float humPct, int fanPct, unsigned long nowMs) {
  flushHistoryIfHourRolled(nowMs);

  const uint32_t curHour = currentHourEpoch();
  if (!hourAcc.active) {
    hourAcc.active = true;
    hourAcc.hourEpoch = curHour;
    hourAcc.tempSum = tempC;
    hourAcc.tempMin = tempC;
    hourAcc.tempMax = tempC;
    hourAcc.humSum = humPct;
    hourAcc.fanPctSum = static_cast<uint32_t>(constrain(fanPct, 0, 100));
    hourAcc.samples = 1;
    hourAcc.startedAtMs = nowMs;
    return;
  }

  if (hourAcc.hourEpoch == 0 && curHour != 0) {
    hourAcc.hourEpoch = curHour;
  }

  hourAcc.tempSum += tempC;
  if (tempC < hourAcc.tempMin) {
    hourAcc.tempMin = tempC;
  }
  if (tempC > hourAcc.tempMax) {
    hourAcc.tempMax = tempC;
  }
  hourAcc.humSum += humPct;
  hourAcc.fanPctSum += static_cast<uint32_t>(constrain(fanPct, 0, 100));
  ++hourAcc.samples;
}

int samplePotentiometerNow() {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < ADC_OVERSAMPLES; ++i) {
    sum += static_cast<uint32_t>(analogRead(POT_PIN));
  }
  return static_cast<int>(sum / ADC_OVERSAMPLES);
}

int readPotentiometerFiltered() {
  const int sample = samplePotentiometerNow();

  if (!potFilterInitialized) {
    potFiltered = sample;
    potFilterInitialized = true;
  } else {
    // Suavizacao EMA leve (peso 1/4) para eliminar trepidacao do ADC de 12 bits
    potFiltered += (sample - potFiltered) / 4;
  }
  return potFiltered;
}

void anchorPotentiometerForWeb() {
  potFiltered = samplePotentiometerNow();
  potFilterInitialized = true;
  potAnchorAtWebTakeover = potFiltered;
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

int manualPwmFromReading(int reading) {
  if (reading < MANUAL_DEAD_ZONE) {
    return 0;
  }
  const long mapped = map(reading, MANUAL_DEAD_ZONE, ADC_MAX, AUTO_PWM_MIN, 255);
  return constrain(static_cast<int>(mapped), AUTO_PWM_MIN, 255);
}

int manualPwm() {
  return manualPwmFromReading(readPotentiometerFiltered());
}

void printTelemetry(unsigned long now, bool force = false) {
  if (!force && (now - lastTelemetryAt) < TELEMETRY_INTERVAL_MS) {
    return;
  }
  lastTelemetryAt = now;

  Serial.print(F("Modo: "));
  if (automaticMode) {
    Serial.print(F("AUTO"));
  } else if (manualSource == ManualSource::WEB) {
    Serial.print(F("MANUAL (WEB)"));
  } else {
    Serial.print(F("MANUAL (POT)"));
  }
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

void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void sendStatusJson() {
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
  const bool synced = isClockSynced();
  const String ipStr = WiFi.localIP().toString();
  char json[480];
  std::snprintf(
      json,
      sizeof(json),
      "{\"mode\":\"%s\",\"manualSource\":\"%s\",\"temp\":%s,\"tempAvg\":%s,\"humidity\":%s,"
      "\"speedPct\":%d,\"pwm\":%d,\"minActivePct\":%d,\"sensorOk\":%s,\"sensorName\":\"%s\","
      "\"timeSynced\":%s,\"historyHours\":%u,\"retentionDays\":%u,"
      "\"uptimeSec\":%lu,\"rssi\":%d,\"ip\":\"%s\"}",
      automaticMode ? "AUTO" : "MANUAL",
      (manualSource == ManualSource::WEB) ? "WEB" : "POT",
      tempBuf,
      tempAvgBuf,
      humBuf,
      pwmToPercent(appliedPwm),
      appliedPwm,
      pwmToPercent(AUTO_PWM_MIN),
      sensorOk ? "true" : "false",
      activeSensorName(),
      synced ? "true" : "false",
      static_cast<unsigned int>(historyCount),
      static_cast<unsigned int>(HISTORY_RETENTION_DAYS),
      millis() / 1000UL,
      static_cast<int>(WiFi.RSSI()),
      ipStr.c_str());

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", json);
}

void handleApiStatus() {
  sendStatusJson();
}

void sendBadRequest(const char* message) {
  char json[128];
  std::snprintf(json, sizeof(json), "{\"error\":\"%s\"}", message);
  server.sendHeader("Cache-Control", "no-store");
  server.send(400, "application/json; charset=utf-8", json);
}

void formatRecordJson(char* dst, size_t dstSize, const HourlyRecord& rec, bool isLive) {
  std::snprintf(
      dst,
      dstSize,
      "{\"ts\":%lu,\"tAvg\":%.1f,\"tMin\":%.1f,\"tMax\":%.1f,"
      "\"hum\":%.1f,\"fan\":%u,\"n\":%u,\"live\":%s}",
      static_cast<unsigned long>(rec.hourEpoch),
      static_cast<double>(rec.tempAvgX10) / 10.0,
      static_cast<double>(rec.tempMinX10) / 10.0,
      static_cast<double>(rec.tempMaxX10) / 10.0,
      static_cast<double>(rec.humAvgX10) / 10.0,
      static_cast<unsigned int>(rec.fanAvgPct),
      static_cast<unsigned int>(rec.samples),
      isLive ? "true" : "false");
}

void handleApiHistory() {
  int hours = 24;
  if (server.hasArg("hours")) {
    if (!parseStrictInt(server.arg("hours"), hours)) {
      sendBadRequest("hours invalido");
      return;
    }
    hours = constrain(hours, 1, static_cast<int>(HISTORY_MAX_RECORDS));
  }

  const time_t nowEpoch = time(nullptr);
  const bool synced = (nowEpoch >= MIN_VALID_EPOCH);
  HourlyRecord liveRec;
  const bool hasLive = buildLiveRecord(liveRec);

  uint32_t refEpoch = 0;
  if (synced) {
    refEpoch = static_cast<uint32_t>((nowEpoch / 3600L) * 3600L);
  } else if (historyCount > 0) {
    refEpoch = historyRecords[historyCount - 1].hourEpoch;
  }

  uint32_t cutoff = 0;
  const uint32_t windowSec = static_cast<uint32_t>(hours) * 3600UL;
  if (refEpoch > windowSec) {
    cutoff = refEpoch - windowSec;
  }

  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json; charset=utf-8", "");

  char chunk[512];
  size_t len = static_cast<size_t>(std::snprintf(
      chunk,
      sizeof(chunk),
      "{\"retentionDays\":%u,\"totalStored\":%u,\"timeSynced\":%s,"
      "\"nowEpoch\":%lu,\"hours\":%d,\"points\":[",
      static_cast<unsigned int>(HISTORY_RETENTION_DAYS),
      static_cast<unsigned int>(historyCount),
      synced ? "true" : "false",
      synced ? static_cast<unsigned long>(nowEpoch) : 0UL,
      hours));

  bool first = true;
  auto appendItem = [&](const HourlyRecord& rec, bool isLive) {
    char item[144];
    formatRecordJson(item, sizeof(item), rec, isLive);
    const size_t itemLen = std::strlen(item);
    if (len + itemLen + 2 >= sizeof(chunk)) {
      chunk[len] = '\0';
      server.sendContent(chunk);
      len = 0;
    }
    if (!first) {
      chunk[len++] = ',';
    }
    std::memcpy(chunk + len, item, itemLen);
    len += itemLen;
    first = false;
  };

  for (uint16_t i = 0; i < historyCount; ++i) {
    const HourlyRecord& rec = historyRecords[i];
    if (rec.hourEpoch < cutoff) {
      continue;
    }
    if (hasLive && rec.hourEpoch == liveRec.hourEpoch) {
      continue; // Evita duplicar se a mesma hora esta em andamento
    }
    appendItem(rec, false);
  }

  if (hasLive && liveRec.hourEpoch >= cutoff) {
    appendItem(liveRec, true);
  }

  if (len + 3 >= sizeof(chunk)) {
    chunk[len] = '\0';
    server.sendContent(chunk);
    len = 0;
  }
  chunk[len++] = ']';
  chunk[len++] = '}';
  chunk[len] = '\0';
  server.sendContent(chunk);
  server.sendContent("");
}

void formatCsvLine(char* dst, size_t dstSize, const HourlyRecord& rec, bool isLive) {
  const time_t t = static_cast<time_t>(rec.hourEpoch);
  struct tm tmLocal;
  localtime_r(&t, &tmLocal);
  char dateBuf[24];
  strftime(dateBuf, sizeof(dateBuf), "%Y-%m-%d %H:00", &tmLocal);

  std::snprintf(
      dst,
      dstSize,
      "%s,%.1f,%.1f,%.1f,%.1f,%u,%u,%s\n",
      dateBuf,
      static_cast<double>(rec.tempAvgX10) / 10.0,
      static_cast<double>(rec.tempMinX10) / 10.0,
      static_cast<double>(rec.tempMaxX10) / 10.0,
      static_cast<double>(rec.humAvgX10) / 10.0,
      static_cast<unsigned int>(rec.fanAvgPct),
      static_cast<unsigned int>(rec.samples),
      isLive ? "parcial" : "fechada");
}

void handleApiHistoryCsv() {
  int hours = static_cast<int>(HISTORY_MAX_RECORDS);
  if (server.hasArg("hours")) {
    if (!parseStrictInt(server.arg("hours"), hours)) {
      sendBadRequest("hours invalido");
      return;
    }
    hours = constrain(hours, 1, static_cast<int>(HISTORY_MAX_RECORDS));
  }

  const time_t nowEpoch = time(nullptr);
  HourlyRecord liveRec;
  const bool hasLive = buildLiveRecord(liveRec);

  uint32_t refEpoch = 0;
  if (nowEpoch >= MIN_VALID_EPOCH) {
    refEpoch = static_cast<uint32_t>((nowEpoch / 3600L) * 3600L);
  } else if (historyCount > 0) {
    refEpoch = historyRecords[historyCount - 1].hourEpoch;
  }

  uint32_t cutoff = 0;
  const uint32_t windowSec = static_cast<uint32_t>(hours) * 3600UL;
  if (refEpoch > windowSec) {
    cutoff = refEpoch - windowSec;
  }

  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Content-Disposition", "attachment; filename=\"exaustortech_historico.csv\"");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/csv; charset=utf-8", "");

  server.sendContent(
      "data_hora,temp_media_c,temp_min_c,temp_max_c,umidade_media_pct,velocidade_media_pct,amostras,status\n");

  char chunk[512];
  size_t len = 0;
  auto appendLine = [&](const HourlyRecord& rec, bool isLive) {
    char line[96];
    formatCsvLine(line, sizeof(line), rec, isLive);
    const size_t lineLen = std::strlen(line);
    if (len + lineLen >= sizeof(chunk)) {
      chunk[len] = '\0';
      server.sendContent(chunk);
      len = 0;
    }
    std::memcpy(chunk + len, line, lineLen);
    len += lineLen;
  };

  for (uint16_t i = 0; i < historyCount; ++i) {
    const HourlyRecord& rec = historyRecords[i];
    if (rec.hourEpoch < cutoff) {
      continue;
    }
    if (hasLive && rec.hourEpoch == liveRec.hourEpoch) {
      continue;
    }
    appendLine(rec, false);
  }

  if (hasLive && liveRec.hourEpoch >= cutoff) {
    appendLine(liveRec, true);
  }

  if (len > 0) {
    chunk[len] = '\0';
    server.sendContent(chunk);
  }
  server.sendContent("");
}

void handleApiHistoryClear() {
  historyCount = 0;
  resetHourAccumulator();
  saveHistory();
  Serial.println(F("[HIST] Historico limpo pelo painel web"));
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", "{\"ok\":true}");
}

void handleApiTime() {
  if (!server.hasArg("epoch")) {
    sendBadRequest("informe epoch");
    return;
  }

  const String raw = server.arg("epoch");
  char* endPtr = nullptr;
  const long long val = std::strtoll(raw.c_str(), &endPtr, 10);
  if (raw.length() == 0 || endPtr == raw.c_str() || *endPtr != '\0' ||
      val < static_cast<long long>(MIN_VALID_EPOCH) || val > 4102444800LL) {
    sendBadRequest("epoch invalido");
    return;
  }

  if (!isClockSynced()) {
    struct timeval tv;
    tv.tv_sec = static_cast<time_t>(val);
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
    setenv("TZ", TZ_INFO, 1);
    tzset();
    Serial.println(F("[HORA] Relogio sincronizado via navegador (fallback sem NTP)"));
  }

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", "{\"timeSynced\":true}");
}

void handleApiControl() {
  const bool hasMode = server.hasArg("mode");
  const bool hasSpeed = server.hasArg("speed");
  const bool hasPwm = server.hasArg("pwm");
  const bool hasSource = server.hasArg("source");

  if (!hasMode && !hasSpeed && !hasPwm && !hasSource) {
    sendBadRequest("informe mode, speed, pwm ou source");
    return;
  }

  String modeArg;
  if (hasMode) {
    modeArg = server.arg("mode");
    modeArg.trim();
    modeArg.toLowerCase();
    if (modeArg != "auto" && modeArg != "manual") {
      sendBadRequest("mode invalido (use auto ou manual)");
      return;
    }
  }

  if (modeArg == "auto" && (hasSpeed || hasPwm || hasSource)) {
    sendBadRequest("nao combine mode=auto com speed/pwm/source");
    return;
  }

  int speedArg = 0;
  if (hasSpeed && !parseStrictInt(server.arg("speed"), speedArg)) {
    sendBadRequest("speed invalido (use inteiro 0..100)");
    return;
  }

  int pwmArg = 0;
  if (hasPwm && !parseStrictInt(server.arg("pwm"), pwmArg)) {
    sendBadRequest("pwm invalido (use inteiro 0..255)");
    return;
  }

  String sourceArg;
  if (hasSource) {
    sourceArg = server.arg("source");
    sourceArg.trim();
    sourceArg.toLowerCase();
    if (sourceArg != "pot" && sourceArg != "web") {
      sendBadRequest("source invalido (use pot ou web)");
      return;
    }
  }

  const unsigned long now = millis();
  const bool wasAuto = automaticMode;
  const ManualSource prevSource = manualSource;

  if (modeArg == "auto") {
    automaticMode = true;
    manualSource = ManualSource::POT;
    appliedPwm = automaticPwm();
    writeFanPwm(appliedPwm);
    if (!wasAuto) {
      Serial.println(F("[WEB] Modo alterado para: AUTO"));
      printTelemetry(now, true);
    }
    sendStatusJson();
    return;
  }

  if (sourceArg == "pot") {
    automaticMode = false;
    manualSource = ManualSource::POT;
    potFilterInitialized = false;
    lastManualAt = now;
    appliedPwm = manualPwm();
    writeFanPwm(appliedPwm);
    Serial.println(F("[WEB] Modo MANUAL com controle devolvido ao potenciometro"));
    printTelemetry(now, true);
    sendStatusJson();
    return;
  }

  // Modo MANUAL pela Web (via mode=manual, speed=... ou pwm=...)
  const bool enteringWebManual = wasAuto || (prevSource != ManualSource::WEB);
  automaticMode = false;
  manualSource = ManualSource::WEB;
  if (enteringWebManual) {
    anchorPotentiometerForWeb();
  }

  if (hasSpeed) {
    webManualPwm = percentToSafePwm(speedArg);
  } else if (hasPwm) {
    webManualPwm = sanitizePwm(pwmArg);
  } else if (enteringWebManual) {
    // Ao entrar em MANUAL pela web sem speed/pwm, preserva velocidade atual sem tranco
    webManualPwm = appliedPwm;
  }

  lastManualAt = now;
  appliedPwm = webManualPwm;
  writeFanPwm(appliedPwm);

  if (hasSpeed || hasPwm) {
    Serial.print(F("[WEB] Velocidade manual: "));
    Serial.print(pwmToPercent(appliedPwm));
    Serial.print(F("% (PWM: "));
    Serial.print(appliedPwm);
    Serial.println(F("/255)"));
    printTelemetry(now, true);
  } else if (enteringWebManual) {
    Serial.println(F("[WEB] Modo alterado para: MANUAL (WEB)"));
    printTelemetry(now, true);
  }

  sendStatusJson();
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
  WiFi.setAutoReconnect(false);
  WiFi.setHostname(MDNS_HOSTNAME);
  WiFi.onEvent(
      [](WiFiEvent_t /*event*/, WiFiEventInfo_t info) {
        wifiDisconnectReason = info.wifi_sta_disconnected.reason;
        wifiDisconnectFlag = true;
      },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  // Inicia em 11 dBm (estavel na antena ceramica do ESP32-C3 SuperMini) e cicla se falhar
  wifiTxProfileIdx = 0;
  WiFi.setTxPower(WIFI_TX_PROFILES[wifiTxProfileIdx]);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiAttemptAt = millis();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.on("/api/control", HTTP_POST, handleApiControl);
  server.on("/api/history", HTTP_GET, handleApiHistory);
  server.on("/api/history.csv", HTTP_GET, handleApiHistoryCsv);
  server.on("/api/history/clear", HTTP_POST, handleApiHistoryClear);
  server.on("/api/time", HTTP_POST, handleApiTime);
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
      if (!ntpConfigured) {
        configTzTime(TZ_INFO, "a.st1.ntp.br", "pool.ntp.org", "time.nist.gov");
        ntpConfigured = true;
        Serial.println(F("[HORA] Sincronizacao NTP iniciada (UTC-3 / Brasilia)"));
      }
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
    if (wifiDisconnectFlag) {
      const uint8_t reason = wifiDisconnectReason;
      wifiDisconnectFlag = false;
      Serial.print(F("[WIFI] Desconectado (motivo="));
      Serial.print(reason);
      Serial.println(F(")"));
    }
    if (wifiConnected) {
      wifiConnected = false;
      Serial.println(F("[WIFI] Conexao perdida. Tentando reconectar em segundo plano..."));
    }
    if ((now - lastWifiAttemptAt) >= WIFI_RECONNECT_INTERVAL_MS) {
      lastWifiAttemptAt = now;
      wifiTxProfileIdx = static_cast<uint8_t>((wifiTxProfileIdx + 1U) % WIFI_TX_PROFILE_COUNT);
      WiFi.disconnect(false, false);
      WiFi.setTxPower(WIFI_TX_PROFILES[wifiTxProfileIdx]);
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      Serial.print(F("[WIFI] Nova tentativa (perfil TX #"));
      Serial.print(wifiTxProfileIdx);
      Serial.println(F(")..."));
    }
  }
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

  Serial.println();
  Serial.println(F("=================================================="));
  Serial.println(F("  ExaustorTech - ESP32-C3 SuperMini (Final + Web)"));
  Serial.println(F("=================================================="));
  Serial.println(F("Portas: POT=GPIO0 | PWM=GPIO1 | SCL=GPIO2 | BOTAO=GPIO3 | SDA/DHT=GPIO4"));
  Serial.println(F("PWM: LEDC 1 kHz (8 bits) | Modo inicial: AUTO"));
  Serial.println(F("--------------------------------------------------"));

  initClimateSensor();
  initHistory();
  initWifi();

  // Sincroniza estado inicial do botao para evitar alternancia fantasma no boot
  const unsigned long now = millis();
  lastRawButton = stableButton = digitalRead(BUTTON_PIN);
  buttonChangedAt = now;

  // Aguarda ~1s para estabilizacao eletrica do sensor antes da 1a leitura
  lastSensorAt = now - (SENSOR_INTERVAL_MS - 1000UL);
  lastManualAt = now;
  lastTelemetryAt = now - (TELEMETRY_INTERVAL_MS - 1100UL);
}

void loop() {
  const unsigned long now = millis();
  const bool modeChanged = updateButton(now);
  bool potTookOver = false;

  const bool gotSample = readClimate(now);

  if (automaticMode) {
    appliedPwm = automaticPwm();
  } else if (modeChanged || (now - lastManualAt) >= MANUAL_UPDATE_INTERVAL_MS) {
    lastManualAt = now;
    if (manualSource == ManualSource::WEB) {
      const int reading = readPotentiometerFiltered();
      if (std::abs(reading - potAnchorAtWebTakeover) >= POT_TAKEOVER_DELTA) {
        manualSource = ManualSource::POT;
        appliedPwm = manualPwmFromReading(reading);
        potTookOver = true;
      } else {
        appliedPwm = webManualPwm;
      }
    } else {
      appliedPwm = manualPwm();
    }
  }

  writeFanPwm(appliedPwm);

  if (gotSample) {
    recordHistorySample(temperatureC, humidityPct, pwmToPercent(appliedPwm), now);
  } else {
    flushHistoryIfHourRolled(now);
  }

  handleWifi(now);

  if (modeChanged) {
    Serial.print(F("[EVENTO] Modo alterado (botao) para: "));
    Serial.println(automaticMode ? F("AUTO") : F("MANUAL (POT)"));
    printTelemetry(now, true);
  } else if (potTookOver) {
    Serial.println(F("[EVENTO] Controle manual retomado pelo potenciometro"));
    printTelemetry(now, true);
  } else {
    printTelemetry(now, false);
  }
}
