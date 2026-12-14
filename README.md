# ExaustorTech — Firmware de Controle de Exaustão 12V (ESP32-C3)

Firmware modular em C++ (estrutura **PlatformIO** configurada para **ESP32-C3**, mantendo compatibilidade legada com **Arduino Uno**) para controle de dois coolers DC 12V de 2 fios acionados via módulo MOSFET PWM.

---

## Arquitetura Modular

O projeto separa completamente a **lógica de controle** da **camada de hardware (HAL)** para facilitar testes e portabilidade entre microcontroladores:

```text
ExaustorTech/
├── platformio.ini              # Configuração PlatformIO (env:script_final padrão + esp32c3 + uno)
├── docs/
│   ├── Exaustor_Ventilador_ESP32C3-SuperMini.ckt # Diagrama editável de conexões (Cirkit Designer)
│   ├── diagrama_ligacao_esp32c3.png              # Diagrama visual de ligação (ESP32-C3 + D4184)
│   └── ROADMAP.md                                # Histórico de evolução e melhorias planejadas
├── hardware/
│   └── kicad/                  # Projeto KiCad 10 para placa perfurada 5×7 cm (ERC=0, DRC=0)
├── include/
│   ├── config.h                # Pinagem (ESP32-C3 / ESP32 / Uno), limiares, PWM e temporizações
│   ├── secrets.h.example       # Modelo de credenciais Wi-Fi (copiar para include/secrets.h)
│   ├── types.h                 # Tipos compartilhados (ControlMode, SensorData, SystemState)
│   ├── hal.h                   # Interface de abstração de hardware (GPIO, PWM, ADC, DHT11)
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

## Diagrama de Ligação e Hardware (ESP32-C3 SuperMini + MOSFET D4184)

- **Diagrama de conexões editável (Cirkit Designer):** [`docs/Exaustor_Ventilador_ESP32C3-SuperMini.ckt`](docs/Exaustor_Ventilador_ESP32C3-SuperMini.ckt)
- **Projeto KiCad 10 (placa perfurada 5×7 cm, LM2596 + AHT20 + 4× Coolers):** [`hardware/kicad/README.md`](hardware/kicad/README.md) (inclui esquemático e layout em PDF/SVG)

![Diagrama de Ligação ESP32-C3 SuperMini](docs/diagrama_ligacao_esp32c3.png)

## Pinagem (ESP32-C3 — Alvo Principal)

A pinagem padrão evita pinos de USB nativo (`GPIO18`/`GPIO19`), UART0 (`GPIO20`/`GPIO21`) e LED onboard (`GPIO8`), sendo compatível com **ESP32-C3 SuperMini**, **WEMOS LOLIN C3 Mini**, **ESP32-C3-DevKitM-1** e **XIAO ESP32C3**:

| Componente | Pino no ESP32-C3 | Observação |
| :--- | :---: | :--- |
| **Potenciômetro Linear 10k** | `GPIO0` (`ADC1_CH0`) | Extremos em **`3.3V`** e `GND`, terminal central (wiper) em `GPIO0` (ADC 12 bits: `0..4095`) |
| **Módulo MOSFET (SIG)** | `GPIO1` (LEDC PWM) | Controle PWM 8 bits (`0..255`) a `1 kHz` via LEDC |
| **Sensor AHT20 (SCL)** | `GPIO2` (I2C) | Barramento I2C 100 kHz para **AHT20** (`0x38`, alimentação **`3.3V`**) no `script_final` |
| **Botão Push-Button** | `GPIO3` e `GND` | Usa `INPUT_PULLUP` interno (ativo em nível `LOW`) |
| **Sensor AHT20 (SDA) / DHT11 (DATA)** | `GPIO4` | `SDA` do **AHT20** (auto-detectado no boot) ou fallback automático para **DHT11** em **`3.3V`** |

### Boas Práticas Elétricas (ESP32-C3 em 3,3V + Coolers 12V)
- **Tensão Lógica 3,3V (Crítico):** o ESP32-C3 **não é tolerante a 5V**. Alimente o potenciômetro e o sensor DHT11 em **`3.3V`** (nunca conecte 5V nos GPIOs ou no ADC).
- **Módulo MOSFET (IRF520 vs Logic-Level):** o IRF520 possui $V_{GS(th)}$ de 2V–4V projetado para 5V/10V; acionado por 3,3V pode não saturar totalmente e aquecer. Recomenda-se usar um módulo com MOSFET *logic-level* (ex.: **IRLZ44N**, **AOD4184** ou **AO3400**) ou estágio driver/optocoupler.
- **GND Comum:** interligue o `GND` da fonte externa de 12V com o `GND` do ESP32-C3.
- **Diodo Flyback:** instale um diodo de proteção (ex.: `1N4007` ou `1N5819`) em antiparalelo nos terminais dos coolers (cátodo no `+12V`, ânodo no `V-` do MOSFET) para suprimir picos indutivos do chaveamento PWM.
- **Ligação dos 2 Coolers:** conecte os dois coolers 12V em **paralelo** na saída `V+ / V-` do módulo MOSFET (respeitando o limite de corrente do módulo e da fonte 12V).

---

## Regras de Funcionamento

1. **Alternância de Modos (`GPIO3`)**
   - Inicia sempre em **Modo Automático (`AUTO`)**.
   - Pressionar o botão alterna entre `AUTO` e `MANUAL` com debounce por software de `50 ms` (detecção de borda, sem disparo repetido ao segurar).

2. **Modo Automático (`AUTO`)**
   - Lê o DHT11 a cada **2 segundos** via `millis()` (sem `delay()` bloqueante).
   - Aplica **média móvel simples** das últimas 4 leituras + **histerese de 1,0 °C** para eliminar oscilações em torno de 20 °C:
     - `< 20,0 °C` (partindo de desligado): coolers desligados (`PWM = 0`, `0%`).
     - `>= 20,0 °C`: liga na rotação mínima segura (`PWM = 102/255`, equivalente a `40%`, para vencer a inércia de coolers 2 fios) e cresce linearmente até `100%` (`PWM = 255`) em `32,0 °C`.
     - Com os coolers ligados, eles só desligam se a temperatura filtrada cair abaixo de `19,0 °C`.

3. **Modo Manual (`MANUAL`)**
   - Ignora a temperatura para o controle PWM e lê o potenciômetro em `GPIO0` (ADC 12 bits `0..4095` com atenuação `ADC_11db` e suavização EMA leve contra ruído).
   - Zona morta no início do curso: abaixo de `~5%` (`ADC < 205` de `0..4095`) desliga os coolers (`PWM = 0`).
   - Do final da zona morta até `100%`, mapeia suavemente de `40%` (`PWM = 102`) até `100%` (`PWM = 255`).

4. **Telemetria Serial (`115200 baud` via USB-Serial/JTAG nativo)**
   - Imprime a cada **2 segundos** o modo atual, temperatura, umidade e velocidade aplicada:

```text
==================================================
  ExaustorTech - Controle de Exaustao 12V (PWM)
==================================================
Plataforma: ESP32-C3 | Pinos -> DHT: 4 | Botao: 3 | PWM: 1 | Pot: 0
Modo Inicial: AUTO | Curva: 20.0C..32.0C (Histerese: 1.0C)
PWM Min Ativo: 102/255 | Zona Morta Manual: < 5%
--------------------------------------------------
[TELEMETRIA] Modo: AUTO | Temp: 24.5 C | Umid: 58.0 % | Velocidade: 62% (PWM: 159/255)
[EVENTO] Modo alterado para: MANUAL
[TELEMETRIA] Modo: MANUAL | Temp: 24.5 C | Umid: 58.0 % | Velocidade: 75% (PWM: 191/255)
```

---

## Como Compilar, Gravar e Testar

### Com PlatformIO (ESP32-C3 SuperMini — Firmware Final Padrão)
O ambiente padrão (`script_final`, em `src/script_final.cpp` / `script final/script final.txt`) já está configurado para o ESP32-C3 SuperMini com módulo **MOSFET D4184**:
```bash
# Compilar firmware final para ESP32-C3 SuperMini
pio run

# Compilar e gravar no ESP32-C3 conectado (auto-detecta USB 303A:1001 / ttyACM0)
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

## Atualizações Futuras (Roadmap)

Veja o plano de evolução — incluindo a **v1.1 (alimentação única 12V com módulo step-down LM2596 para operação autônoma sem USB-C)** — em [`docs/ROADMAP.md`](docs/ROADMAP.md).
