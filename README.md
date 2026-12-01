# 🛸 Genius OVNI

Releitura do clássico jogo da memória **Genius**, feita com **ESP32**, fitas de LED endereçáveis, display LCD, som amplificado e bateria recarregável — tudo dentro de uma case impressa em 3D em formato de **disco voador**.

Projeto desenvolvido na disciplina de **TOESI** do curso de **Análise e Desenvolvimento de Sistemas (ADS)** da **Fatec Botucatu**.

<p align="center">
  <img src="docs/midia/genius_ovni.jpg" width="420" alt="Genius OVNI visto de cima">
</p>


### 🎬 Vídeo de demonstração
https://github.com/user-attachments/assets/bb0b8c1e-9178-41aa-8323-39c1fd975f2e



---

## Por que "OVNI"?

A case é redonda e achatada (Ø 23 cm × 7,5 cm), como um disco voador. Os 4 botões grandes lembram as cúpulas da nave e as fitas de LED em meia-lua acendem em volta deles como as luzes de um OVNI. 👽

## Funcionalidades

- **5 modos de jogo**
  - **Clássico** – a sequência cresce uma cor por rodada
  - **2 Jogadores** – cada jogador repete a sequência e adiciona uma cor nova
  - **Embaralhado** – a sequência inteira muda a cada rodada
  - **Duelo** – teste de reflexo para 2 pessoas em lados opostos; quem fizer 3 pontos primeiro vence (o LCD mostra o texto de cabeça para baixo para o jogador do outro lado)
  - **Musical** – 10 músicas; as luzes indicam a nota e o jogador "toca" a música nos botões
- **3 níveis de dificuldade** (Fácil, Médio, Difícil) escolhidos no knob
- **Recordes salvos** na memória do ESP32 (continuam após desligar)
- **Ajuste de volume pelo knob**: segure **MODO + INICIAR** por 1 s na tela inicial
- **Segure MODO por 1 s** durante qualquer jogo para voltar ao início
- **Bateria 18650 recarregável** por USB-C, com chave liga/desliga

## Componentes

| Qtd | Componente | Função |
|---|---|---|
| 1 | ESP32 DevKit 30 pinos (HW-394) | Microcontrolador ("cérebro") |
| 4 | Botões arcade 60 mm com LED interno | Botões das cores |
| 2 | Botões táteis 12×12 mm | MODO e INICIAR |
| 4 | Fitas WS2812B com 3 LEDs cada | Luzes coloridas nas meias-luas |
| 1 | Display LCD 16x2 com módulo I2C (0x27) | Textos, pontos e menus |
| 1 | Potenciômetro | Dificuldade / volume |
| 1 | Amplificador PAM8610 | Amplifica o som do ESP32 |
| 1 | Step-up MT3608 (ajustado para ~9 V) | Alimenta o amplificador |
| 1 | Alto-falante | Som do jogo |
| 1 | Bateria 18650 + placa UPS JL-1P | Energia e recarga |
| 1 | Conector USB-C fêmea | Entrada de recarga |
| 1 | Chave KCD11 + LED + resistor 220 Ω | Liga/desliga e indicador |
| 1 | Resistor 1 kΩ | Entre o D4 e a entrada do amplificador |
| – | Capacitores 470 µF, 100 nF (104) e 10 nF (103) | Filtros de alimentação e de ruído |

## Pinagem (ESP32)

| Item | Pino(s) |
|---|---|
| Botões verde / amarelo / vermelho / azul | 32 / 33 / 25 / 26 (COM no GND) |
| LEDs dos botões verde / amarelo / vermelho / azul | 12 / 13 / 16 / 17 |
| Fitas LED (DIN) verde / amarela / vermelha / azul | 18 / 5 / 2 / 15 |
| Botão MODO / INICIAR | 14 / 27 |
| Potenciômetro (cursor) | 34 |
| Som (→ 1 kΩ → L_IN do PAM8610) | 4 |
| LCD SDA / SCL | 23 / 19 |
| LED ON/OFF | 3V3 → 220 Ω → LED → GND |

> Neste ESP32 os pinos padrão do I2C (21/22) estavam com defeito, por isso o LCD usa 23/19.

## Ligações

- Alimentação: **UPS+ → chave → fio comum de 5 V** (ESP32 VIN, LCD, fitas, MT3608). **UPS− → GND comum** de todo o sistema.
- Som: veja [`docs/ligacoes/som_amplificador.png`](docs/ligacoes/som_amplificador.png)
- Capacitores de filtro: [`docs/ligacoes/capacitores_filtro.png`](docs/ligacoes/capacitores_filtro.png)
- Funcionamento da chave: [`docs/ligacoes/chave_on_off.png`](docs/ligacoes/chave_on_off.png)

<p align="center">
  <img src="docs/midia/componentes_topo.jpg" width="240">
  <img src="docs/midia/componentes_tampa.jpg" width="240">
  <img src="docs/midia/componentes_base.jpg" width="240">
</p>

## Como gravar o código

1. Instale a **Arduino IDE** e o pacote **esp32 (Espressif)** — testado na versão **2.0.17** (também compila na 3.x).
2. Instale as bibliotecas: **Adafruit NeoPixel** e **LiquidCrystal I2C** (Frank de Brabander). `Preferences` já vem com o ESP32.
3. Abra [`firmware/genius_ovni/genius_ovni.ino`](firmware/genius_ovni/genius_ovni.ino), escolha a placa **ESP32 Dev Module** e grave.
4. Dica: grave com a **chave em ON e a bateria carregada** — só pela USB do computador pode faltar corrente e o ESP32 reiniciar. Se travar em "Connecting...", segure o botão **BOOT**.

## Impressão 3D

Arquivos em [`hardware/stl`](hardware/stl) (impressos numa Bambu Lab A1, bico 0,4 mm):

| Arquivo | Peça |
|---|---|
| `tampa.zip` / `base.zip` | Case (compactados por causa do tamanho — extraia para obter o `.stl`) |
| `knob.stl` | Knob do potenciômetro |
| `espelho_usbc.stl` | Acabamento do furo do USB-C |
| `plaquinhas_texto.stl` | Plaquinhas com os textos em alto relevo (troca de filamento na camada de 1,6 mm) |

A tampa usa insertos roscados **M2** e fecha com parafusos **M2 × 10 Allen cabeça cilíndrica**.

## Créditos

- **Mateus Antonio Courel** – desenvolvimento do projeto
- **João Marcos** – ajuda na programação
- **Prof. Dr. Ricardo Rall** – apoio com componentes e impressão 3D

Fatec Botucatu · ADS · TOESI

## Licença

Distribuído sob a licença MIT. Veja [`LICENSE`](LICENSE).
