<p align="center">
  <img src="docs/logo_exaustortech.png" alt="ExaustorTech — Smart ESP32-C3 6-Fan Exhaust Controller" width="780" />
</p>

# ExaustorTech — Controle de Exaustão 12V com ESP32-C3, Sensor AHT20 e 6× Coolers

Firmware em C++ (**PlatformIO** para **ESP32-C3 SuperMini**, mantendo compatibilidade legada com **Arduino Uno**) para controle automático (com **histerese de 1,0 °C**) e manual de **6 coolers DC 12V em paralelo** (**4× 140 mm + 2× 120 mm A1225M12S**) acionados via módulo **MOSFET D4184**, com leitura climática via **sensor AHT20 (I2C)** *(com fallback automático para DHT11)*, **alimentação única 12V→5V via LM2596** e **painel web local via Wi-Fi com histórico de 30 dias em LittleFS**.

---

## Destaques da Versão Atual (v1.2)

- **Sensor AHT20 (I2C 100 kHz com validação CRC-8):** leitura não-bloqueante de temperatura e umidade (`SDA=GPIO4`, `SCL=GPIO2`, endereço `0x38`), com auto-detecção no boot e fallback automático para **DHT11** no `GPIO4`.
- **6× Coolers 12V em Paralelo (`4× 140 mm + 2× 120 mm A1225M12S`):** estágio de potência com módulo **MOSFET D4184** (*dual AOD4184 logic-level 3,3V*, PWM `1 kHz` / 8 bits) + diodo flyback `1N4007`, somando **`0,94 A`** nos coolers (`~1,04 A` totais no sistema — ~52% da fonte `12V 2A`).
- **Histerese Térmica de `1,0 °C` no Modo `AUTO`:** média móvel + histerese implementadas no firmware principal (`script_final`) — os 6 coolers ligam em `>= 20,0 °C` e só desligam abaixo de `19,0 °C`, evitando liga/desliga repetido na faixa de transição.
- **Alimentação Única 12V (Sem Cabo USB-C):** módulo step-down **LM2596** calibrado em `5,00V` (`4,95V` validado) alimentando o pino `5V` do ESP32-C3 SuperMini com jumper de isolamento `JP1` para reprogramação segura via USB-C.
- **Controle Híbrido (`AUTO` + `MANUAL` Físico/Web):** alternância por botão push-button (`GPIO3`) ou pelo painel web (`http://exaustortech.local`), com retomada automática ao girar o potenciômetro físico (`GPIO0`).
- **Histórico Persistente de 30 Dias (LittleFS + NTP):** 720 registros horários (`Temp média/mín/máx`, `Umidade`, `Velocidade %`) com gráfico interativo (`24h` / `7d` / `30d`) e exportação **CSV** (`/api/history.csv`).
- **Projeto KiCad 10 para Placa Perfurada 5×7 cm:** esquemático e layout furo-a-furo na grade `2,54 mm` validados com **ERC = 0** e **DRC = 0**.

---

## Estrutura do Repositório

```text
ExaustorTech/
├── platformio.ini              # Configuração PlatformIO (env:script_final padrão + esp32c3 + uno)
├── docs/
│   ├── logo_exaustortech.png                     # Logo oficial do projeto ExaustorTech
│   ├── diagrama_ligacao_esp32c3.png              # Diagrama oficial (ESP32-C3 + AHT20 + LM2596 + D4184 + 6× Coolers)
│   ├── teste_aht20_protoboard.png                # Guia visual de teste isolado do sensor AHT20 (4 fios diretos)
│   ├── esquematico_kicad.png                     # Prévia em imagem do esquemático elétrico KiCad (v1.2)
│   ├── Exaustor_Ventilador_ESP32C3-SuperMini.ckt # Protótipo editável inicial (Cirkit Designer)
│   └── ROADMAP.md                                # Histórico de evolução e melhorias planejadas
├── hardware/
│   └── kicad/                  # Projeto KiCad 10 para placa perfurada 5×7 cm (AHT20 + LM2596 + 6× Coolers em J5)
├── include/
│   ├── config.h                # Pinagem (ESP32-C3 / ESP32 / Uno), limiares, PWM e temporizações (versão modular)
│   ├── secrets.h.example       # Modelo de credenciais Wi-Fi (copiar para include/secrets.h — ignorado pelo Git)
│   ├── types.h                 # Tipos compartilhados (ControlMode, SensorData, SystemState)
│   ├── hal.h                   # Interface de abstração de hardware (versão modular)
│   ├── button.h                # Debounce não-bloqueante por software
│   ├── fan_control.h           # Média móvel, histerese, curva AUTO e mapeamento MANUAL
│   └── telemetry.h             # Formatação de telemetria Serial
├── src/
│   ├── script_final.cpp        # Firmware principal (ESP32-C3 + AHT20/DHT11 + Web/Wi-Fi + LittleFS 30d)
│   ├── main.cpp                # Versão modular alternativa baseada em millis()
│   ├── hal.cpp                 # Implementação HAL (ESP32-C3 LEDC/ADC 12-bit + Uno legado)
│   ├── button.cpp              # Implementação do debounce de borda
│   ├── fan_control.cpp         # Implementação das curvas PWM e filtros
│   └── telemetry.cpp           # Envio periódico de telemetria no Monitor Serial
└── test/
    └── test_control_logic.cpp  # Testes unitários da lógica de controle (executáveis em host)
```

---

## Diagrama de Ligação e Hardware (ESP32-C3 + AHT20 + LM2596 + D4184 + 6× Coolers)

- **Projeto KiCad 10 (placa perfurada 5×7 cm, LM2596 + AHT20 + 6× Coolers em `J5`):** [`hardware/kicad/README.md`](hardware/kicad/README.md) (inclui BOM, guia de soldagem, esquemático e layout em PDF/SVG)
- **Guia de teste isolado do AHT20 (4 fios):** [`docs/teste_aht20_protoboard.png`](docs/teste_aht20_protoboard.png)
- **Protótipo inicial editável (Cirkit Designer):** [`docs/Exaustor_Ventilador_ESP32C3-SuperMini.ckt`](docs/Exaustor_Ventilador_ESP32C3-SuperMini.ckt)

![Diagrama de Ligação ESP32-C3 SuperMini — AHT20 + LM2596 + 6x Coolers](docs/diagrama_ligacao_esp32c3.png)

### Projeto Definitivo — Placa Perfurada 5×7 cm (KiCad 10)

| Esquemático Elétrico (v1.2 — AHT20 + Saída Paralela `J5`) | Layout Placa Perfurada 5×7 cm (Grade 2,54 mm) |
| :---: | :---: |
| ![Esquemático KiCad](docs/esquematico_kicad.png) | ![Layout Placa 5x7cm](hardware/kicad/ExaustorTech_placa_5x7cm.svg) |

---

## Pinagem Oficial (ESP32-C3 SuperMini — Fileira Direita)

Todos os **8 pinos da fileira direita** (visto de cima com USB-C apontado para cima) cobrem 100% do circuito, mantendo livre a fileira esquerda (incluindo LED onboard `GPIO8`, `BOOT` `GPIO9`, USB nativo `GPIO18`/`GPIO19` e UART0 `GPIO20`/`GPIO21`):

| Pino (Fileira Dir.) | Componente | Observação |
| :---: | :--- | :--- |
| **`5V`** *(1º)* | **Saída `OUT+` do LM2596 (via `JP1`)** | Alimentação única regulada em **`5,00V`** (`4,95V` validado) — operação autônoma sem USB-C |
| **`GND`** *(2º)* | **Terra Comum (`−`)** | Comum entre ESP32-C3, AHT20, Potenciômetro, Botão, LM2596 `OUT−` e D4184 `GND` |
| **`3V3`** *(3º)* | **Barramento `3.3V (+)`** | Alimenta o **sensor AHT20 (`VIN`)** e uma extremidade do **Potenciômetro 10kΩ** |
| **`GPIO4`** *(4º)* | **Sensor AHT20 (`SDA`)** | Barramento I2C `100 kHz` (auto-detectado no boot; fallback automático para **DHT11** em `3.3V`) |
| **`GPIO3`** *(5º)* | **Botão Push-Button (`MODO`)** | `INPUT_PULLUP` interno — fecha para `GND` (alterna `AUTO ↔ MANUAL`) |
| **`GPIO2`** *(6º)* | **Sensor AHT20 (`SCL`)** | Clock I2C `100 kHz` para o **AHT20** (`0x38`) — estável em cabo externo |
| **`GPIO1`** *(7º)* | **Módulo MOSFET D4184 (`PWM/TRIG`)** | Controle PWM LEDC 8 bits (`0..255`) a `1 kHz` para os **6 coolers 12V** |
| **`GPIO0`** *(8º)* | **Potenciômetro Linear 10kΩ (`MEIO`)** | `ADC1_CH0` (12 bits `0..4095`, `ADC_11db`, compatível com Wi-Fi) |

### Teste Isolado do Sensor AHT20 na Protoboard

Para validar o sensor **AHT20** isoladamente antes da montagem completa, bastam **4 jumpers diretos** (`GND`, `3V3`, `GPIO2 → SCL`, `GPIO4 → SDA`):

![Teste Isolado AHT20 na Protoboard](docs/teste_aht20_protoboard.png)

### Boas Práticas Elétricas e Segurança

- **Tensão Lógica 3,3V (Crítico):** o ESP32-C3 **não é tolerante a 5V**. Alimente o sensor **AHT20** (`VIN`) e o potenciômetro em **`3.3V`** (nunca conecte 5V ou 12V nos GPIOs ou no ADC).
- **Calibração do LM2596 (`12V → 5,00V`):** ajuste o trimpot do LM2596 para **`5,00V`** (`4,95V`) com multímetro **ANTES** de conectar o ESP32-C3 (ou fechar o jumper `JP1`).
- **Reprogramação via USB-C:** sempre **desligue a fonte 12V da tomada** (ou abra o jumper `JP1`) antes de plugar o cabo USB-C no computador.
- **Módulo MOSFET D4184 (*Logic-Level* 3,3V):** o módulo dual **AOD4184** satura plenamente com `3,3V` sem aquecer (ao contrário do `IRF520`, que tem $V_{GS(th)}$ de 2V–4V projetado para 5V/10V).
- **Ligação dos 6 Coolers 12V em Paralelo (`0,94 A`):** conecte os **4 coolers 140 mm** (`0,44 A` totais) + **2 coolers 120 mm `A1225M12S`** (`0,25 A` cada = `0,50 A`) em **paralelo** nos bornes `OUT+ / OUT−` do módulo D4184. Somando o consumo do ESP32-C3 + AHT20 via LM2596 (`~0,10 A` típico / `~0,20 A` pico na linha `12V`), o sistema totaliza **`~1,04 A` (`~1,14 A` de pico)** — cerca de **52%–57% da fonte `12V 2A`** (use fio `20–22 AWG` nas linhas de potência).
- **Diodo Flyback (`1N4007`):** instale um diodo `1N4007` (`1 A` contínuo / `30 A` surto) em antiparalelo nos bornes `OUT+ / OUT−` do D4184 (**faixa prateada/cátodo no `OUT+`**, ânodo no `OUT−`) para suprimir picos indutivos dos 6 motores durante o chaveamento PWM.

### Dimensionamento Elétrico (Fonte `12V 2A` / `24 W`)

| Carga | Corrente (`12V`) | Potência (`12V`) |
| :--- | :---: | :---: |
| **4× Coolers 140 mm** | `0,44 A` | `5,28 W` |
| **2× Coolers 120 mm (`A1225M12S`, `0,25 A` cada)** | `0,50 A` | `6,00 W` |
| **ESP32-C3 + AHT20** *(via LM2596 `12V → 5V`)* | `~0,10 A` *(pico `~0,20 A`)* | `~1,2–2,4 W` |
| **Total a 100% de rotação** | **`~1,04 A`** *(pico `~1,14 A`)* | **`~12,5–13,7 W` (~52–57%)** |

---

## Regras de Funcionamento

1. **Alternância de Modos (`GPIO3` ou Painel Web)**
   - Inicia sempre em **Modo Automático (`AUTO`)**.
   - Pressionar o botão físico alterna entre `AUTO` e `MANUAL (POT)` com debounce por software (detecção de borda, sem disparo repetido ao segurar).
   - O painel web também permite alternar entre `AUTO` e `MANUAL (WEB)`; ao girar o potenciômetro físico (`Δ >= ~4,4%`), o controle manual retorna automaticamente ao potenciômetro.

2. **Modo Automático (`AUTO` com Histerese de `1,0 °C`)**
   - Lê o **sensor AHT20 via I2C** (`100 kHz`, medição não-bloqueante com validação **CRC-8**) a cada **2 segundos** — caso o AHT20 não responda no boot, faz fallback automático para **DHT11** no `GPIO4`.
   - Aplica **média móvel** (3 amostras no `script_final`; 4 amostras na versão modular `esp32c3`) + **histerese de `1,0 °C`** para eliminar oscilações em torno de `20,0 °C`:
     - `< 20,0 °C` *(partindo de desligado)*: coolers desligados (`PWM = 0`, `0%`).
     - `20,0 °C` a `32,0 °C`: parte na rotação mínima segura (`PWM = 100/255` ≈ `39%` no `script_final` / `102/255` ≈ `40%` na versão modular, para vencer a inércia dos 6 coolers 12V — caso os 120 mm `A1225M12S` precisem de mais torque na partida em bancada, basta ajustar `AUTO_PWM_MIN` para `110–115`) e cresce linearmente até `100%` (`PWM = 255`) em `32,0 °C`.
     - **Banda de histerese (`19,0 °C` a `20,0 °C`):** com os coolers já ligados, mantém a rotação mínima segura (`PWM = 100/255`) e **só desliga quando a temperatura filtrada cair abaixo de `19,0 °C`**.

3. **Modo Manual (`MANUAL`)**
   - Ignora a temperatura para o controle PWM e lê o potenciômetro em `GPIO0` (ADC 12 bits `0..4095`, `ADC_11db`, oversampling 8× + filtro EMA).
   - Zona morta no início do curso: abaixo de `~5%` (`ADC < 205`) desliga os 6 coolers (`PWM = 0`).
   - Do final da zona morta até `100%`, mapeia suavemente de `~39%` (`PWM = 100`) até `100%` (`PWM = 255`).

4. **Painel Web Local (Wi-Fi) e Histórico de 30 Dias (LittleFS)**
   - Para ativar o painel web, copie [`include/secrets.h.example`](include/secrets.h.example) para `include/secrets.h` e preencha o SSID e a senha da sua rede Wi-Fi 2,4 GHz *(o arquivo `include/secrets.h` já é ignorado pelo `.gitignore` e nunca sobe para o Git)*.
   - Acesse via **`http://exaustortech.local`** (mDNS) ou pelo IP exibido no Monitor Serial.
   - Endpoints disponíveis: `/` (painel web), `GET /api/status`, `POST /api/control`, `GET /api/history`, `GET /api/history.csv`, `POST /api/history/clear` e `POST /api/time`.
   - Inclui reconexão Wi-Fi resiliente com alternância automática de potência TX (`11 → 8.5 → 15 → 17 → 19.5 dBm`) otimizada para a antena cerâmica do ESP32-C3 SuperMini.

5. **Telemetria Serial (`115200 baud` via USB-Serial/JTAG nativo)**
   - Imprime a cada **2 segundos** o modo atual, temperatura, umidade e velocidade aplicada:

```text
==================================================
  ExaustorTech - ESP32-C3 SuperMini (Final + Web)
==================================================
Portas: POT=GPIO0 | PWM=GPIO1 | SCL=GPIO2 | BOTAO=GPIO3 | SDA/DHT=GPIO4
PWM: LEDC 1 kHz (8 bits) | Modo inicial: AUTO | Curva: 20.0C..32.0C (Histerese: 1.0C)
--------------------------------------------------
[SENSOR] AHT20 detectado via I2C (SDA=GPIO4, SCL=GPIO2, 100 kHz)
[WIFI] Conectado! Acesse: http://192.168.0.50  ou  http://exaustortech.local | RSSI: -54 dBm
Modo: AUTO | Temperatura: 24.5 C | Umidade: 58.3 % | Velocidade aplicada: 62 % (PWM: 158/255)
[EVENTO] Modo alterado (botao) para: MANUAL (POT)
Modo: MANUAL (POT) | Temperatura: 24.5 C | Umidade: 58.3 % | Velocidade aplicada: 75 % (PWM: 191/255)
```

---

## Como Compilar, Gravar e Testar

### Com PlatformIO (ESP32-C3 SuperMini — Firmware Final Padrão)
O ambiente padrão (`script_final`, em `src/script_final.cpp`) já está configurado para o ESP32-C3 SuperMini com **AHT20 + MOSFET D4184 + Painel Web**:
```bash
# Compilar firmware final para ESP32-C3 SuperMini
pio run

# Compilar e gravar no ESP32-C3 conectado (desligue a fonte 12V / abra JP1 antes!)
pio run -t upload

# Abrir Monitor Serial (115200 baud via USB CDC)
pio device monitor

# Compilar a versão modular alternativa (include/ + src/main.cpp)
pio run -e esp32c3
```

### Compatibilidade Legada (Arduino Uno)
O ambiente `uno` continua disponível (`DHT=D2`, `Botão=D3`, `PWM=D9`, `Pot=A0`):
```bash
pio run -e uno
pio run -e uno -t upload
```

### Testes Unitários da Lógica (Host Linux/macOS/WSL)
Como `button.cpp` e `fan_control.cpp` não dependem da API do Arduino/ESP32, é possível validar a lógica diretamente no PC com `g++`:
```bash
g++ -std=c++17 -Wall -Wextra -Iinclude src/button.cpp src/fan_control.cpp test/test_control_logic.cpp -o /tmp/exaustor_tests && /tmp/exaustor_tests
```

---

## Histórico e Atualizações Futuras (Roadmap)

Veja o histórico de validações em bancada e o plano de evolução em [`docs/ROADMAP.md`](docs/ROADMAP.md).
