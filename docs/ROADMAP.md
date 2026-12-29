# ExaustorTech — Log de Atualizações Futuras (Roadmap)

Registro de melhorias planejadas para a evolução do projeto após a validação de bancada (**v1.0**).

---

## Status Atual — v1.2 (Concluído e Validado em Bancada)

- **Controlador:** ESP32-C3 SuperMini (`script_final` como ambiente padrão no `platformio.ini`).
- **Pinagem oficial:** `5V=LM2596 (via JP1)` | `POT=GPIO0` | `PWM=GPIO1 (MOSFET D4184)` | `SCL=GPIO2 (AHT20)` | `BOTAO=GPIO3` | `SDA/DHT=GPIO4 (AHT20 auto-detectado / fallback DHT11)`.
- **Estágio de potência:** módulo **MOSFET D4184** (`15 A`) + diodo flyback `1N4007` acionando **6× coolers DC 12V em paralelo** (**4× 140 mm** `0,44 A` + **2× 120 mm `A1225M12S`** `0,50 A` = **`0,94 A`** nos coolers; `~1,04 A` totais / ~52% da fonte `12V 2A`).
- **Alimentação atual:** **alimentação única 12V** — fonte externa `12V 2A` nos bornes `DC+`/`DC-` do D4184 em paralelo com módulo step-down **LM2596** regulado em **`4,95V`–`5,00V`** alimentando o pino `5V` do ESP32-C3 SuperMini *(operação 100% autônoma, sem cabo USB-C)*.
- **Validação:** sensor **AHT20** via I2C (100 kHz, CRC-8), modo `AUTO` com **histerese de `1,0 °C`** (liga `>= 20,0 °C`, desliga `< 19,0 °C`, rampa até `32,0 °C`), modo `MANUAL` (potenciômetro 10k com filtro + zona morta e controle remoto web), acionamento dos coolers 12V, histórico horário de 30 dias em LittleFS e **painel web local em tempo real via Wi-Fi (`/` + `/api/status` + mDNS `exaustortech.local`)** testados e aprovados de forma autônoma *(expansão para os 6 coolers juntos pendente de teste final em bancada)*.

---

## v1.1 — Alimentação Única 12V via Módulo Step-Down LM2596 *(Concluído — 15/12/2026)*

### Objetivo
Eliminar a necessidade do cabo USB-C para operação contínua, alimentando o **ESP32-C3 SuperMini** diretamente a partir da mesma **fonte externa 12V** através de um conversor buck **LM2596** regulado em **~5,0V** (`4,95V` validado). Assim, uma única tomada liga e desliga todo o sistema.

### Componentes Necessários
- [x] **1× Módulo Step-Down LM2596** (HW-411, entrada 12V → saída ajustada para `4,95V`, suporta até ~2 A; consumo do ESP32-C3 + sensores < 0,1 A).
- [x] **1× Multímetro** (utilizado para calibrar a tensão de saída antes de conectar o ESP32-C3).
- [ ] *(Opcional / Para placa definitiva)* **1× Chave/jumper de isolamento (`JP1`)** no fio `5V` (ou diodo Schottky `1N5819`) para evitar conflito com o USB-C durante futuras reprogramações no PC.
- [ ] *(Opcional / Para placa definitiva)* **1× Chave liga/desliga geral** na entrada 12V e **1× Diodo Flyback `1N4007`** nos bornes `OUT+`/`OUT-` do D4184 (faixa no `OUT+`).

### Checklist de Implantação (Seguir na Ordem!)
1. [x] **Calibração isolada do LM2596 (SEM o ESP32-C3 conectado):**
   - Ligue **somente** a fonte 12V nos terminais `IN+` (`+12V`) e `IN-` (`GND`) do LM2596.
   - Medido com multímetro e regulado no trimpot multivoltas para **`4,95V`**.
2. [x] **Desenergização total:** fonte 12V retirada da tomada e cabo USB-C desconectado do ESP32-C3.
3. [x] **Ligação da entrada 12V (em paralelo):**
   - `Fonte +12V` → `DC+` do D4184 **e** `IN+` do LM2596.
   - `Fonte GND (–)` → `DC–` do D4184 **e** `IN–` do LM2596.
4. [x] **Ligação da saída regulada ~5V no ESP32-C3 SuperMini:**
   - `LM2596 OUT+ (4,95V)` → pino **`5V`** do ESP32-C3 SuperMini *(1º pino da fileira direita)*.
   - `LM2596 OUT– (GND)` → barramento **`GND` (–)** da protoboard.
   - **AHT20** e **Potenciômetro** mantidos no pino **`3V3`** (gerado pelo regulador interno do ESP32-C3).
5. [x] **Validação autônoma (sem USB-C):**
   - Ligado apenas na fonte 12V, partiu em modo `AUTO`, conectou no Wi-Fi, leu o AHT20 e respondeu ao botão `AUTO ↔ MANUAL`, potenciômetro e painel web, com LM2596 e D4184 frios.
6. [x] **Atualização de documentação visual:**
   - Atualizado [`docs/diagrama_ligacao_esp32c3.png`](diagrama_ligacao_esp32c3.png) com **AHT20 (I2C)**, **LM2596 (`12V → 5V` via `JP1`)** e **6× coolers 12V em paralelo** (`4× 140 mm + 2× 120 mm A1225M12S`) com diodo flyback `1N4007`.
   - Criado [`docs/teste_aht20_protoboard.png`](teste_aht20_protoboard.png) (substituindo o antigo teste do DHT11) e gerada prévia [`docs/esquematico_kicad.png`](esquematico_kicad.png).
   - Atualizado o `README.md` com alimentação única, sensor AHT20, 6× coolers (`4× 140 mm + 2× 120 mm`) e painel web.

### Cuidados Críticos de Segurança
- **NUNCA** conecte `12V` diretamente nos pinos `5V` ou `3V3` do ESP32-C3.
- **NUNCA** conecte o LM2596 ao ESP32-C3 antes de confirmar `5,0V` na saída com multímetro.
- **Reprogramação via PC:** sempre **desligue a fonte 12V da tomada** (ou desconecte o fio do pino `5V`) antes de plugar o cabo USB-C no computador.

---

## v1.2 — Sensor AHT20, 6× Coolers, Histerese e Documentação Completa *(Concluído)*

- [x] **Suporte ao sensor AHT20 (I2C) com fallback DHT11 + Projeto KiCad 5×7 cm:** driver AHT20 não-bloqueante com CRC-8 (`SDA=GPIO4`, `SCL=GPIO2`, 100 kHz) em `src/script_final.cpp` com auto-detecção (fallback automático para DHT11 se AHT20 não estiver plugado), validado em bancada em 15/12/2026, mais projeto completo em `hardware/kicad/` (ERC=0, DRC=0) compatível com os **6× coolers 12V em paralelo (`4× 140 mm + 2× 120 mm A1225M12S`, `0,94 A`)** no borne `J5`.
- [x] **Histerese de `1,0 °C` no `script_final`:** implementada em `src/script_final.cpp` (`AUTO_TEMP_HYSTERESIS_C = 1.0f`, estado `autoFanActive`): liga em `>= 20,0 °C`, mantém rotação mínima segura na banda `[19,0 °C, 20,0 °C]` e desliga somente `< 19,0 °C`, com reset seguro em troca de modo e falha de sensor.
- [x] **Identidade visual e documentação atualizada:** logo oficial [`docs/logo_exaustortech.png`](logo_exaustortech.png), diagrama principal atualizado com **AHT20 + LM2596 + 6× coolers** ([`docs/diagrama_ligacao_esp32c3.png`](diagrama_ligacao_esp32c3.png)), guia isolado do AHT20 ([`docs/teste_aht20_protoboard.png`](teste_aht20_protoboard.png)) e prévia do esquemático KiCad ([`docs/esquematico_kicad.png`](esquematico_kicad.png)).
- [x] **Telemetria Wi-Fi (Painel Web Local):** implementado em `src/script_final.cpp` (`/` + `/api/status` + `http://exaustortech.local`), com credenciais protegidas em `include/secrets.h` (fora do Git).
- [x] **Controle remoto via painel web:** implementado em `src/script_final.cpp` (`POST /api/control` + seletor `AUTO ↔ MANUAL`, slider de velocidade e presets rápidos com retomada automática pelo potenciômetro físico).
- [x] **Histórico horário persistente (30 dias):** implementado em `src/script_final.cpp` com **LittleFS** (`/history.bin`, 720 horas), sincronização de hora via **NTP** (UTC-3 com fallback via navegador), gráfico SVG interativo (`24h` / `7d` / `30d`, Temp média/mín/máx, Umidade e Cooler) e exportação **CSV** (`/api/history.csv`).
- [x] **Reconexão Wi-Fi resiliente com perfis de potência TX:** ciclo automático de potência (`11 → 8.5 → 15 → 17 → 19.5 dBm`) e registro do motivo de desconexão em `src/script_final.cpp` para maior estabilidade na antena cerâmica do ESP32-C3 SuperMini.

---

## v1.3+ — Backlog de Atualizações Futuras

- [ ] **Validação em bancada dos 6 coolers juntos (`4× 140 mm + 2× 120 mm A1225M12S`):** confirmar partida suave dos 2 coolers de 120 mm em `AUTO_PWM_MIN` (`100/255` ≈ `39%`; ajustar para `110–115` se necessário), estabilidade na transição `0% → 100%` e temperatura da fonte `12V 2A` / diodo `1N4007` após 30 min em carga máxima.
- [ ] **Montagem definitiva na placa perfurada 5×7 cm:** soldar o layout validado em `hardware/kicad/` com bornes KF301, jumper `JP1` e acomodar em gabinete impresso/ventilado com botão e potenciômetro no painel frontal.
- [ ] **Ajuste de limiares da curva `AUTO` pelo painel web:** permitir configurar `T_start`, `T_max` e histerese diretamente na interface web com persistência em NVS (`Preferences`).
- [ ] **Atualização OTA (Over-The-Air):** permitir atualizar o firmware pela rede local sem precisar desconectar a alimentação 12V / plugar USB-C.
- [ ] **Alertas de sobretemperatura / falha de sensor:** indicador visual destacado no painel web e opcionalmente integração via webhook/MQTT/Home Assistant.
