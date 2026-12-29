# ExaustorTech — Projeto KiCad para Placa Perfurada 5×7 cm (v1.2 — AHT20 + 6× Coolers)

Projeto elétrico e layout furo-a-furo (grade exata de **2,54 mm**, formato paisagem **70 × 50 mm**) pronto para abrir no **KiCad 10** (`ExaustorTech.kicad_pro`) e soldar em placa perfurada universal **5×7 cm** (18×24 furos úteis).

> Validado com **KiCad 10.0.8 CLI**: **ERC = 0 violações** e **DRC = 0 violações / 0 conexões pendentes**.

---

## Arquivos do Projeto

- `ExaustorTech.kicad_pro` — Arquivo principal do projeto (abra este no KiCad)
- `ExaustorTech.kicad_sch` — Esquemático elétrico completo (ESP32-C3 + LM2596 + D4184 + AHT20 I2C + saída paralela `J5` para até 6× Coolers)
- `ExaustorTech.kicad_pcb` — Layout da placa perfurada 5×7 cm na grade 2,54 mm
- `ExaustorTech.kicad_sym` + `ExaustorTech.pretty/` — Biblioteca local de símbolos e footprints (100% autocontida)
- `ExaustorTech_esquematico.pdf` — Esquemático pronto para impressão
- `ExaustorTech_placa_5x7cm.pdf` — Layout escala 1:1 (70 × 50 mm)
- `ExaustorTech_placa_5x7cm.svg` — Prévia vetorial ampliada da placa perfurada

### Prévia Visual (Esquemático e Layout 5×7 cm)

| Esquemático Elétrico | Layout Placa Perfurada 5×7 cm |
| :---: | :---: |
| ![Esquemático KiCad](../../docs/esquematico_kicad.png) | ![Placa Perfurada 5x7cm](ExaustorTech_placa_5x7cm.svg) |

---

## Lista de Materiais para Montagem (BOM)

| Ref | Componente | Quantidade | Observação |
| :--- | :--- | :---: | :--- |
| — | **Placa perfurada universal 5×7 cm** (dupla-face verde, 2,54 mm) | 1 | 70 × 50 mm (24 × 18 furos úteis) |
| `U1` | **ESP32-C3 SuperMini** + 2× barra de pinos **fêmea 1×8** (2,54 mm) | 1 | Encaixável (espaçadas em 6 furos / 15,24 mm), USB-C voltado para a borda superior |
| `U2` | **Módulo Step-Down LM2596** (padrão azul 43×21 mm) | 1 | Montado elevado com 4 pinos rígidos (`IN+`, `IN-`, `OUT+`, `OUT-`); **ajustar para 5,00V antes de fechar `JP1`** |
| `U3` | **Módulo MOSFET D4184** (34×17 mm) | 1 | Lado `DC-/DC+/OUT+/OUT-` voltado para a esquerda, lado `PWM/GND` voltado para a direita |
| `J1` | **Borne KF301 2 pinos** (5,08 mm) — Entrada 12V | 1 | Recebe os 2 fios vindos do borne/jack P4 da fonte `12V 2A` (`1 = GND`, `2 = +12V`) |
| `J5` | **Borne KF301 2 pinos** (5,08 mm) — Saída 6× Coolers 12V | 1 | Liga os **6 coolers 12V em paralelo** (**4× 140 mm** `0,44 A` + **2× 120 mm `A1225M12S`** `0,50 A` = **`0,94 A`** totais): `1 = OUT+`, `2 = OUT-` *(o layout/esquemático original rotula `J5` como `4x_COOLERS_12V`, mas o borne, o D4184 e o `1N4007` suportam os 6 em paralelo sem alteração na placa)* |
| `D1` | **Diodo 1N4007** (flyback) | 1 | **Faixa prateada (K)** no pino `1` (`OUT+`), ânodo (A) no pino `2` (`OUT-`) |
| `JP1` | **Barra de pinos macho 1×2** + **Jumper removível** (2,54 mm) | 1 | Isola o `5V` do LM2596 quando quiser plugar o USB-C no PC |
| `J2` | **Conector 1×4** (header 2,54 mm ou JST-XH 4p) — **Sensor AHT20 externo** | 1 | Cabo 4 vias levando o AHT20 para fora da caixa: `1 = GND`, `2 = 3V3`, `3 = SDA (GPIO4)`, `4 = SCL (GPIO2)` *(compatível também com DHT11 nos pinos 1–3!)* |
| `J3` | **Conector 1×2** (header 2,54 mm ou JST-XH 2p) — **Botão painel** | 1 | Fio do botão push-button do painel: `1 = GPIO3`, `2 = GND` |
| `J4` | **Conector 1×3** (header 2,54 mm ou JST-XH 3p) — **Potenciômetro 10k** | 1 | Fio do potenciômetro do painel: `1 = 3V3`, `2 = GPIO0 (meio)`, `3 = GND` |

---

## Guia de Soldagem na Placa Perfurada

- **Camada `B.Cu` (Azul — lado de baixo da placa):** todas as trilhas principais e barramentos (`+12V`, `GND`, `OUT+`, `OUT-`, `+5V`, `+3V3`, `I2C_SDA`, `I2C_SCL`). Use fio mais grosso (`20–22 AWG`) nas linhas de potência 12V.
- **Camada `F.Cu` (Vermelho — lado de cima da placa):** apenas **3 jumpers isolados retos por cima** (nenhuma via necessária!):
  1. `BTN_MODE`: `U1` pino `GPIO3` → `J3` pino `1` (curtinho na borda direita)
  2. `FAN_PWM`: `U1` pino `GPIO1` → `U3` pino `PWM`
  3. `POT_WIPER`: `U1` pino `GPIO0` → `J4` pino `2` (meio do potenciômetro)

### Checklist de Segurança antes de Ligar pela 1ª Vez

1. **Remova o jumper `JP1`** e **deixe o ESP32-C3 desencaixado** das barras fêmea.
2. Conecte a fonte **12V 2A** em `J1` (conferindo polaridade: pino 1 = `GND`, pino 2 = `+12V`).
3. Meça com multímetro os pinos `OUT+` e `OUT-` do `U2` (LM2596) e gire o trimpot até cravar **`5,00V`**.
4. Desligue a fonte 12V, encaixe o **ESP32-C3 SuperMini** (USB-C apontado para cima!), plugue `J2` (AHT20), `J3` (Botão), `J4` (Potenciômetro) e `J5` (6× Coolers em paralelo).
5. Feche o jumper `JP1` e ligue a fonte 12V na tomada!
6. **Para reprogramar via PC no futuro:** basta **puxar o jumper `JP1`** (ou desligar a fonte 12V) antes de conectar o cabo USB-C.
