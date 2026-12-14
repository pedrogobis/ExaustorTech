# ExaustorTech — Log de Atualizações Futuras (Roadmap)

Registro de melhorias planejadas para a evolução do projeto após a validação de bancada (**v1.0**).

---

## Status Atual — v1.0 (Concluído e Validado em Bancada — 10/12/2026)

- **Controlador:** ESP32-C3 SuperMini (`script_final` como ambiente padrão no `platformio.ini`).
- **Pinagem oficial:** `POT=GPIO0` | `PWM=GPIO1 (MOSFET D4184)` | `BOTAO=GPIO3` | `DHT11=GPIO4`.
- **Alimentação atual:** ESP32-C3 via cabo **USB-C** (5V) + estágio de potência via **fonte externa 12V** nos bornes `DC+`/`DC-` do D4184.
- **Validação:** modo `AUTO` (curva 20 °C–32 °C), modo `MANUAL` (potenciômetro 10k com filtro + zona morta), leitura contínua do DHT11 nos dois modos, acionamento dos 2 coolers 12V e **painel web local em tempo real via Wi-Fi (`/` + `/api/status` + mDNS `exaustortech.local`)** testados e aprovados.

---

## v1.1 — Alimentação Única 12V via Módulo Step-Down LM2596 *(Próxima Prioridade)*

### Objetivo
Eliminar a necessidade do cabo USB-C para operação contínua, alimentando o **ESP32-C3 SuperMini** diretamente a partir da mesma **fonte externa 12V** através de um conversor buck **LM2596** regulado em **5,0V**. Assim, uma única tomada liga e desliga todo o sistema.

### Componentes Necessários
- [ ] **1× Módulo Step-Down LM2596** (entrada 12V → saída ajustada para `5,0V`, suporta até ~2 A; consumo do ESP32-C3 + sensores < 0,1 A).
- [ ] **1× Multímetro** (obrigatório para calibrar a tensão de saída antes de conectar o ESP32-C3).
- [ ] *(Opcional / Recomendado)* **1× Chave/jumper de isolamento** no fio `5V` (ou diodo Schottky `1N5819`) para evitar conflito com o USB-C durante futuras reprogramações no PC.
- [ ] *(Opcional)* **1× Chave liga/desliga geral** na entrada 12V e **1× Diodo Flyback `1N4007`** nos bornes `OUT+`/`OUT-` do D4184 (faixa no `OUT+`).

### Checklist de Implantação (Seguir na Ordem!)
1. [ ] **Calibração isolada do LM2596 (SEM o ESP32-C3 conectado):**
   - Ligue **somente** a fonte 12V nos terminais `IN+` (`+12V`) e `IN-` (`GND`) do LM2596.
   - Meça `OUT+` e `OUT-` com o multímetro e gire o trimpot multivoltas até cravar **`5,00V`** *(pode exigir 10–15 voltas até a tensão começar a baixar)*.
2. [ ] **Desenergização total:** retire a fonte 12V da tomada e desconecte o cabo USB-C do ESP32-C3.
3. [ ] **Ligação da entrada 12V (em paralelo):**
   - `Fonte +12V` → `DC+` do D4184 **e** `IN+` do LM2596.
   - `Fonte GND (–)` → `DC–` do D4184 **e** `IN–` do LM2596.
4. [ ] **Ligação da saída regulada 5V no ESP32-C3 SuperMini:**
   - `LM2596 OUT+ (5,0V)` → pino **`5V`** do ESP32-C3 SuperMini *(1º pino da fileira direita)*.
   - `LM2596 OUT– (GND)` → barramento **`GND` (–)** da protoboard.
   - Manter **DHT11** e **Potenciômetro** alimentados no pino **`3V3`** (gerado pelo regulador interno do ESP32-C3).
5. [ ] **Validação autônoma (sem USB-C):**
   - Ligue a fonte 12V na tomada e aguarde ~1,5 s (timeout da serial no boot).
   - Confirme partida em modo `AUTO`, resposta ao botão `AUTO ↔ MANUAL` e controle de velocidade pelo potenciômetro.
   - Verifique que o LM2596 e o D4184 permanecem frios após 10 minutos de operação.
6. [ ] **Atualização de documentação:**
   - Atualizar [`docs/diagrama_ligacao_esp32c3.png`](diagrama_ligacao_esp32c3.png) adicionando o bloco do LM2596 (`12V → 5V`).
   - Atualizar o `README.md` com o esquema de alimentação única.

### Cuidados Críticos de Segurança
- **NUNCA** conecte `12V` diretamente nos pinos `5V` ou `3V3` do ESP32-C3.
- **NUNCA** conecte o LM2596 ao ESP32-C3 antes de confirmar `5,0V` na saída com multímetro.
- **Reprogramação via PC:** sempre **desligue a fonte 12V da tomada** (ou desconecte o fio do pino `5V`) antes de plugar o cabo USB-C no computador.

---

## v1.2+ — Backlog de Melhorias Futuras

- [ ] **Montagem definitiva:** migrar da protoboard para placa perfurada/PCI com bornes parafusados e acomodar em gabinete com passagem de ar e botão/potenciômetro no painel frontal.
- [ ] **Histerese de `1,0 °C` no `script_final`:** opcionalmente portar a histerese (liga em `>= 20,0 °C`, desliga somente `< 19,0 °C`) caso o ambiente trabalhe frequentemente próximo de `20 °C`.
- [x] **Telemetria Wi-Fi (Painel Web Local):** implementado em `src/script_final.cpp` (`/` + `/api/status` + `http://exaustortech.local`), com credenciais protegidas em `include/secrets.h` (fora do Git).
- [x] **Controle remoto via painel web:** implementado em `src/script_final.cpp` (`POST /api/control` + seletor `AUTO ↔ MANUAL`, slider de velocidade e presets rápidos com retomada automática pelo potenciômetro físico).
- [x] **Histórico horário persistente (30 dias):** implementado em `src/script_final.cpp` com **LittleFS** (`/history.bin`, 720 horas), sincronização de hora via **NTP** (UTC-3 com fallback via navegador), gráfico SVG interativo (`24h` / `7d` / `30d`, Temp média/mín/máx, Umidade e Cooler) e exportação **CSV** (`/api/history.csv`).
- [x] **Suporte ao sensor AHT20 (I2C) com fallback DHT11 + Projeto KiCad 5×7 cm:** driver AHT20 não-bloqueante com CRC-8 (`SDA=GPIO4`, `SCL=GPIO2`, 100 kHz) em `src/script_final.cpp` com auto-detecção (fallback automático para DHT11 se AHT20 não estiver plugado), mais projeto completo em `hardware/kicad/` (ERC=0, DRC=0).
