/*
  GENIUS OVNI - ESP32 DevKit 30 pinos (HW-394) - v2.6
  Fatec Botucatu - TOESI

  Modos (botao MODO na tela inicial):
    CLASSICO, 2 JOGADORES, EMBARALHADO, DUELO, MUSICAL
  Durante qualquer jogo: SEGURE o botao MODO por 1 s para voltar a tela inicial.
  Na tela inicial: SEGURE MODO + INICIAR juntos por 1 s = ajuste de VOLUME
    (o knob vira volume; INICIAR salva, MODO cancela). Fica gravado no ESP.

  Bibliotecas: Adafruit NeoPixel, LiquidCrystal I2C (Frank de Brabander),
               Preferences (ja vem no ESP32)
  Funciona no pacote esp32 2.0.x e 3.x
*/
#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>
#include <setjmp.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
#define CORE3 1
#else
#define CORE3 0
#endif

// tipos usados no modo MUSICAL (precisam ficar no topo por causa da Arduino IDE)
struct Nota   { uint16_t f; uint8_t d; };                                       // frequencia (Hz) e duracao (colcheias)
struct Musica { const char* nome; const Nota* notas; uint8_t n; uint16_t ms; };  // ms por colcheia

// ======================= PINAGEM =======================
// ordem das cores em todos os vetores: 0 VERDE, 1 AMARELO, 2 VERMELHO, 3 AZUL
const int BOTAO[4]     = {32, 33, 25, 26};  // NO dos arcades (COM no GND)
const int LED_BOTAO[4] = {12, 13, 16, 17};  // LED branco dos arcades (HIGH acende)
const int PINO_FITA[4] = {18, 5, 2, 15};    // DIN de cada fita
const int BT_MODO      = 14;
const int BT_INICIAR   = 27;
const int POT          = 34;                // so entrada (ADC1)
const int SOM_PINO     = 4;                 // D4 -> 1k -> L_IN do amplificador
const int PINO_SDA     = 23;                // D21/D22 deste ESP estao com defeito
const int PINO_SCL     = 19;
const uint8_t LCD_END  = 0x27;
// LED ON/OFF: ligado no 3V3 com resistor (nao usa pino)

// ======================= FITAS =======================
#define LEDS_POR_FITA 3
#define BRILHO        80
Adafruit_NeoPixel fita[4] = {
  Adafruit_NeoPixel(LEDS_POR_FITA, PINO_FITA[0], NEO_GRB + NEO_KHZ800),
  Adafruit_NeoPixel(LEDS_POR_FITA, PINO_FITA[1], NEO_GRB + NEO_KHZ800),
  Adafruit_NeoPixel(LEDS_POR_FITA, PINO_FITA[2], NEO_GRB + NEO_KHZ800),
  Adafruit_NeoPixel(LEDS_POR_FITA, PINO_FITA[3], NEO_GRB + NEO_KHZ800)
};
const uint8_t RGB[4][3] = {{0,255,0}, {255,180,0}, {255,0,0}, {0,0,255}};
const int ORDEM_GIRO[4] = {0, 1, 3, 2};     // verde, amarelo, azul, vermelho (volta na caixa)

// ======================= SOM =======================
// O som e a MESMA onda quadrada (50%) do Genius original, nas mesmas frequencias.
// O volume muda a ALTURA da onda (e nao a largura do pulso), por isso o timbre nao muda.
// Como funciona: um timer alterna o pino D4 entre 0 (desligado) e um nivel de PWM
// bem rapido (625 kHz, inaudivel) na frequencia da nota. No silencio o pino fica em 0.
#define MULT_SOM      1     // 1 = alto-falante (notas normais)
#define CANAL_SOM     0
#define PWM_FREQ      625000   // portadora (inaudivel)
#define PWM_BITS      7        // 0..127
// Volumes padrao (usados ate voce salvar outro no ajuste de volume)
#define VOL_PADRAO_JOGO   5     // nivel 0-20 durante o jogo
#define VOL_PADRAO_EFEITO 12    // nivel 0-20 do giro de luzes (abertura, "Prepare-se", vitoria)
// 21 niveis (0 = mudo, 20 = maximo = som original sem controle de volume).
// Passos maiores no final porque o ouvido nao e linear
const uint8_t TABELA_VOL[21] = {0, 2, 3, 4, 5, 6, 8, 10, 12, 15, 18, 22, 27, 33, 40, 48, 58, 70, 85, 104, 127};
int volJogo   = VOL_PADRAO_JOGO;      // guardam o NIVEL (0-20)
int volEfeito = VOL_PADRAO_EFEITO;
int volumeAtual = VOL_PADRAO_JOGO;
hw_timer_t* timerSom = nullptr;
volatile uint8_t ampSom = 0;
volatile bool faseSom = false;
const int SOM_COR[4] = {415, 310, 252, 209}; // notas do Genius original
const int SOM_ERRO   = 100;
const int SOM_MODO    = 880;   // bip do MODO
const int SOM_INICIAR = 1047;  // bip do INICIAR

// ======================= MODOS =======================
#define MODO_CLASSICO    0
#define MODO_DOIS        1
#define MODO_EMBARALHADO 2
#define MODO_DUELO       3
#define MODO_MUSICAL     4
#define NUM_MODOS        5
const char* NOME_MODO[NUM_MODOS] = {"CLASSICO", "2 JOGADORES", "EMBARALHADO", "DUELO", "MUSICAL"};
int modo = MODO_CLASSICO;

// ======================= VOLTAR AO INICIO =======================
#define SEGURAR_MODO  1000   // ms segurando MODO para sair do jogo
#define SEGURAR_COMBO 1000   // ms segurando MODO + INICIAR para abrir o ajuste de volume
jmp_buf voltaInicio;
bool emJogo = false;

// ======================= DIFICULDADE =======================
const char* NOME_DIF[3]       = {"FACIL", "MEDIO", "DIFICIL"};
const int   TEMPO_ACESO[3]    = {600, 420, 280};
const int   TEMPO_PAUSA[3]    = {250, 180, 120};
const int   TEMPO_RESPOSTA[3] = {5000, 4000, 3000};
const bool  ACELERA = true;
const int   LIM_FACIL = 2500;   // 2500-4095 FACIL
const int   LIM_MEDIO = 1200;   // 1200-2499 MEDIO | 0-1199 DIFICIL

// ======================= JOGO =======================
const int MAX_SEQ = 100;
uint8_t sequencia[MAX_SEQ];
int tamanho = 0;
int dificuldade = 0;
int recorde[3][3];               // [modo 0-2][dificuldade]
int corCerta = 0;
bool porTempo = false;
Preferences prefs;

LiquidCrystal_I2C lcd(LCD_END, 16, 2);
bool temLCD = false;

// =====================================================================
//  SEGURAR MODO = VOLTAR PARA A TELA INICIAL
// =====================================================================
void checaModo() {
  if (!emJogo) return;
  static unsigned long desde = 0, ultima = 0;
  unsigned long agora = millis();
  if (agora - ultima > 60) desde = 0;        // ficou muito tempo sem checar: recomeca a contagem
  ultima = agora;
  if (digitalRead(BT_MODO) == LOW) {
    if (desde == 0) desde = agora;
    else if (agora - desde >= SEGURAR_MODO) {
      desde = 0;
      longjmp(voltaInicio, 1);               // pula direto para o loop()
    }
  } else desde = 0;
}

// delay que continua vigiando o botao MODO
void pausa(unsigned long ms) {
  unsigned long t = millis();
  while (millis() - t < ms) {
    checaModo();
    delay(2);
  }
}

// =====================================================================
//  LUZES E SOM
// =====================================================================
void fitaCor(int c, uint8_t r, uint8_t g, uint8_t b) {
  fita[c].fill(fita[c].Color(r, g, b));
  fita[c].show();
}
void fitaApaga(int c) { fitaCor(c, 0, 0, 0); }

void luzCor(int c, bool liga) {
  if (liga) fitaCor(c, RGB[c][0], RGB[c][1], RGB[c][2]);
  else      fitaApaga(c);
  digitalWrite(LED_BOTAO[c], liga ? HIGH : LOW);
}

void pwmSom(int nivel) {
#if CORE3
  ledcWrite(SOM_PINO, nivel);
#else
  ledcWrite(CANAL_SOM, nivel);
#endif
}

void ARDUINO_ISR_ATTR isrSom() {          // chamado 2x por periodo da nota
  faseSom = !faseSom;
  pwmSom(faseSom ? ampSom : 0);           // metade do periodo ligado, metade em 0
}

void somInicia() {
#if CORE3
  ledcAttach(SOM_PINO, PWM_FREQ, PWM_BITS);
  timerSom = timerBegin(1000000);                       // 1 tique = 1 us
  timerAttachInterrupt(timerSom, &isrSom);
  timerStop(timerSom);
#else
  ledcSetup(CANAL_SOM, PWM_FREQ, PWM_BITS);
  ledcAttachPin(SOM_PINO, CANAL_SOM);
  timerSom = timerBegin(0, 80, true);                   // 1 tique = 1 us
  timerAttachInterrupt(timerSom, &isrSom, true);
#endif
  pwmSom(0);                                            // silencio = pino em 0
}

void som(int f) {
  int freq = (f > 0) ? f * MULT_SOM : 0;
  int amp = TABELA_VOL[constrain(volumeAtual, 0, 20)];
#if CORE3
  timerStop(timerSom);
#else
  timerAlarmDisable(timerSom);
#endif
  if (freq <= 0 || amp == 0) { pwmSom(0); return; }   // silencio: pino em 0
  ampSom = amp;
  faseSom = true;
  pwmSom(amp);                                          // comeca na metade "ligada"
  uint32_t meioPeriodo = (500000UL + freq / 2) / freq;   // us
  timerWrite(timerSom, 0);
#if CORE3
  timerAlarm(timerSom, meioPeriodo, true, 0);
  timerStart(timerSom);
#else
  timerAlarmWrite(timerSom, meioPeriodo, true);
  timerAlarmEnable(timerSom);
#endif
}
void semSom() { som(0); }
void bip(int f, int ms) { som(f); pausa(ms); semSom(); }

void apagaTudo() {
  semSom();
  for (int c = 0; c < 4; c++) luzCor(c, false);
}

void tocaCor(int c) { luzCor(c, true); som(SOM_COR[c]); }
void paraCor(int c) { semSom(); luzCor(c, false); }

void giro(int voltas, int ms) {            // giro de luzes com som MAIS ALTO
  int antes = volumeAtual;
  volumeAtual = volEfeito;
  for (int v = 0; v < voltas; v++)
    for (int k = 0; k < 4; k++) {
      tocaCor(ORDEM_GIRO[k]); pausa(ms); paraCor(ORDEM_GIRO[k]);
    }
  volumeAtual = antes;
}

void somErro(int cor) {           // ~1,5 s piscando a cor certa (cor = -1: so som)
  som(SOM_ERRO);
  for (int k = 0; k < 3; k++) {
    if (cor >= 0) luzCor(cor, true);
    pausa(250);
    if (cor >= 0) luzCor(cor, false);
    pausa(250);
  }
  semSom();
}

// =====================================================================
//  LCD
// =====================================================================
void limpaLCD() { if (temLCD) lcd.clear(); }

void escreve(int linha, const char* txt) {
  if (!temLCD) return;
  char b[17];
  snprintf(b, sizeof(b), "%-16s", txt);
  lcd.setCursor(0, linha);
  lcd.print(b);
}

void escreveCentro(int linha, const char* txt) {
  char b[17];
  int n = strlen(txt); if (n > 16) n = 16;
  memset(b, ' ', 16); b[16] = '\0';
  memcpy(b + (16 - n) / 2, txt, n);
  escreve(linha, b);
}

void mostraPlacar(const char* status) {
  char b[17];
  snprintf(b, sizeof(b), "Seq:%-3d Pts:%-3d", tamanho, tamanho - 1);
  escreve(0, b);
  escreveCentro(1, status);
}

void mostraVez(int jogador) {
  char b[17];
  snprintf(b, sizeof(b), "Vez: J%d  Seq:%-3d", jogador + 1, tamanho);
  escreve(0, b);
}

void escreveTempo(long ds) {
  if (!temLCD) return;
  char t[8], b[8];
  snprintf(t, sizeof(t), "T:%ld.%lds", ds / 10, ds % 10);
  snprintf(b, sizeof(b), "%-7s", t);
  lcd.setCursor(0, 1);
  lcd.print(b);
}

// ---------- Texto de cabeca para baixo (para quem esta do outro lado) ----------
// Desenho 5x7 de cada caractere (linhas de cima para baixo)
struct Glifo { char c; uint8_t l[7]; };
const Glifo FONTE[] = {
  {'1',{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}}, {'2',{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}},
  {'3',{0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}}, {'4',{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}},
  {'5',{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}}, {'6',{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}},
  {'7',{0x1F,0x01,0x02,0x04,0x08,0x08,0x08}}, {'9',{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
  {'A',{0x0E,0x11,0x11,0x11,0x1F,0x11,0x11}}, {'C',{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}},
  {'D',{0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}}, {'E',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}},
  {'G',{0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}}, {'J',{0x07,0x02,0x02,0x02,0x02,0x12,0x0C}},
  {'L',{0x10,0x10,0x10,0x10,0x10,0x10,0x1F}}, {'M',{0x11,0x1B,0x15,0x15,0x11,0x11,0x11}},
  {'P',{0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}}, {'R',{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
  {'T',{0x1F,0x04,0x04,0x04,0x04,0x04,0x04}}, {'U',{0x11,0x11,0x11,0x11,0x11,0x11,0x0E}},
  {'V',{0x11,0x11,0x11,0x11,0x11,0x0A,0x04}}, {'!',{0x04,0x04,0x04,0x04,0x04,0x00,0x04}},
};
// estes ficam iguais de cabeca para baixo: usa o caractere normal do LCD
const char SIMETRICOS[] = " 0OXNSIHZ8-:";

const uint8_t* achaGlifo(char c) {
  for (size_t i = 0; i < sizeof(FONTE) / sizeof(FONTE[0]); i++)
    if (FONTE[i].c == c) return FONTE[i].l;
  return nullptr;
}
uint8_t rev5(uint8_t b) {
  uint8_t r = 0;
  for (int i = 0; i < 5; i++) if (b & (1 << i)) r |= 1 << (4 - i);
  return r;
}

// Escreve na linha de CIMA, girado 180 graus (no maximo 8 caracteres especiais por tela)
void escreveInvertido(const char* txt) {
  if (!temLCD) return;
  char b[17];
  int n = strlen(txt); if (n > 16) n = 16;
  memset(b, ' ', 16); b[16] = '\0';
  memcpy(b + (16 - n) / 2, txt, n);

  char usados[8]; int nUsados = 0;
  uint8_t saida[16];
  for (int i = 0; i < 16; i++) {
    char c = toupper(b[i]);
    uint8_t cod = (uint8_t)c;
    if (!strchr(SIMETRICOS, c)) {
      const uint8_t* g = achaGlifo(c);
      if (g) {
        int s = -1;
        for (int k = 0; k < nUsados; k++) if (usados[k] == c) s = k;
        if (s < 0 && nUsados < 8) {
          s = nUsados;
          usados[nUsados++] = c;
          uint8_t rot[8];
          for (int r = 0; r < 7; r++) rot[r] = rev5(g[6 - r]);
          rot[7] = 0;
          lcd.createChar(s, rot);
        }
        if (s >= 0) cod = (uint8_t)s;
      }
    }
    saida[15 - i] = cod;          // de tras para frente
  }
  lcd.setCursor(0, 0);
  for (int i = 0; i < 16; i++) lcd.write(saida[i]);
}

// J1 (frente) le a linha de baixo; J2 (fundo) le a de cima invertida
void textoDuelo(const char* j1, const char* j2) {
  escreveInvertido(j2);
  escreveCentro(1, j1);
}

// =====================================================================
//  ENTRADAS
// =====================================================================
int lerDificuldade() {                       // 0 FACIL, 1 MEDIO, 2 DIFICIL
  static int nivel = -1;
  long soma = 0;
  for (int i = 0; i < 8; i++) soma += analogRead(POT);
  int v = soma / 8;
  int bruto = (v >= LIM_FACIL) ? 0 : (v >= LIM_MEDIO ? 1 : 2);
  if (nivel < 0) { nivel = bruto; return nivel; }
  const int H = 80;                          // folga para nao ficar pulando
  if (bruto != nivel) {
    bool troca;
    if (nivel == 0)      troca = v < LIM_FACIL - H;
    else if (nivel == 1) troca = (v >= LIM_FACIL + H) || (v < LIM_MEDIO - H);
    else                 troca = v >= LIM_MEDIO + H;
    if (troca) nivel = bruto;
  }
  return nivel;
}

int leBotao() {                              // cor apertada (0-3) ou -1
  checaModo();
  for (int c = 0; c < 4; c++) {
    if (digitalRead(BOTAO[c]) == LOW) {
      delay(15);
      if (digitalRead(BOTAO[c]) == LOW) return c;
    }
  }
  return -1;
}

void esperaSoltar(int pino) {
  unsigned long soltoDesde = 0;
  while (true) {
    checaModo();
    if (digitalRead(pino) == HIGH) {
      if (soltoDesde == 0) soltoDesde = millis();
      else if (millis() - soltoDesde >= 30) return;
    } else soltoDesde = 0;
    delay(2);
  }
}

void esperaSoltarTodos() {
  unsigned long soltoDesde = 0;
  while (true) {
    checaModo();
    bool algum = false;
    for (int c = 0; c < 4; c++) if (digitalRead(BOTAO[c]) == LOW) algum = true;
    if (!algum) {
      if (soltoDesde == 0) soltoDesde = millis();
      else if (millis() - soltoDesde >= 30) return;
    } else soltoDesde = 0;
    delay(2);
  }
}

bool apertou(int pino) {
  if (digitalRead(pino) == LOW) {
    delay(20);
    if (digitalRead(pino) == LOW) { esperaSoltar(pino); return true; }
  }
  return false;
}

// Espera um botao com contagem regressiva. Retorna a cor ou -2 (tempo acabou).
int esperaAperto(const char* direita) {
  char b[17];
  snprintf(b, sizeof(b), "%7s%9s", "", direita);
  escreve(1, b);
  unsigned long inicio = millis();
  unsigned long limite = TEMPO_RESPOSTA[dificuldade];
  long ultimoDs = -1;
  while (true) {
    unsigned long passou = millis() - inicio;
    if (passou > limite) { escreveTempo(0); return -2; }
    long ds = (limite - passou + 99) / 100;
    if (ds != ultimoDs) { ultimoDs = ds; escreveTempo(ds); }
    int c = leBotao();
    if (c >= 0) return c;
    delay(2);
  }
}

void acendeEnquantoApertado(int c) {
  tocaCor(c);
  unsigned long t0 = millis();
  esperaSoltar(BOTAO[c]);
  while (millis() - t0 < 150) pausa(5);
  paraCor(c);
}

// =====================================================================
//  RECORDES
// =====================================================================
void chaveRecorde(char* chave, int m, int d) {
  snprintf(chave, 8, "%s%d", (m == MODO_EMBARALHADO) ? "emb" : "rec", d);
}

bool salvaRecorde(int pontos) {
  if (modo != MODO_CLASSICO && modo != MODO_EMBARALHADO) return false;
  if (pontos <= recorde[modo][dificuldade]) return false;
  recorde[modo][dificuldade] = pontos;
  char chave[8];
  chaveRecorde(chave, modo, dificuldade);
  prefs.putInt(chave, pontos);
  return true;
}

// =====================================================================
//  AJUSTE DE VOLUME (MODO + INICIAR segurados na tela inicial)
// =====================================================================
// Le MODO/INICIAR na tela inicial: 0 nada, 1 MODO, 2 INICIAR, 3 os dois segurados
int leComandoInicial() {
  if (digitalRead(BT_MODO) == HIGH && digitalRead(BT_INICIAR) == HIGH) return 0;
  delay(20);
  bool foiM = false, foiI = false;
  unsigned long ambosDesde = 0, soltoDesde = 0;
  while (true) {
    bool m = digitalRead(BT_MODO) == LOW, i = digitalRead(BT_INICIAR) == LOW;
    if (m) foiM = true;
    if (i) foiI = true;
    if (m && i) {
      if (ambosDesde == 0) ambosDesde = millis();
      else if (millis() - ambosDesde >= SEGURAR_COMBO) {
        bip(SOM_MODO, 60); bip(SOM_MODO * 2, 60);
        while (digitalRead(BT_MODO) == LOW || digitalRead(BT_INICIAR) == LOW) delay(5);
        delay(50);
        return 3;
      }
    } else ambosDesde = 0;
    if (!m && !i) {
      if (soltoDesde == 0) soltoDesde = millis();
      else if (millis() - soltoDesde >= 30) break;
    } else soltoDesde = 0;
    delay(3);
  }
  if (!foiM && !foiI) return 0;        // foi so ruido/repique do botao: ignora
  if (foiM && foiI) return 0;          // apertou os dois rapidinho: ignora
  return foiM ? 1 : 2;
}

// knob -> nivel 0..20 (girando no sentido do DIFICIL = mais alto)
int nivelDoKnob(int nivelAtual) {
  long soma = 0;
  for (int i = 0; i < 16; i++) soma += analogRead(POT);
  float pos = (4095 - soma / 16) * 20.0f / 4095.0f;   // 0.0 a 20.0
  if (nivelAtual < 0) return (int)(pos + 0.5f);
  if (pos > nivelAtual + 0.7f || pos < nivelAtual - 0.7f) return (int)(pos + 0.5f);  // folga anti-tremida
  return nivelAtual;
}

void mostraBarra(const char* titulo, int nivel) {
  char b[17];
  if (nivel == 0) snprintf(b, sizeof(b), "%s  MUDO", titulo);
  else            snprintf(b, sizeof(b), "%s %2d/20", titulo, nivel);
  escreve(0, b);
  int cheios = (nivel * 16 + 10) / 20;
  for (int i = 0; i < 16; i++) b[i] = (i < cheios) ? (char)255 : '-';   // 255 = bloco cheio no LCD
  b[16] = '\0';
  escreve(1, b);
}

// Um passo do ajuste. tipo 0 = volume do jogo, 1 = volume dos efeitos.
// Retorna o volume escolhido (INICIAR) ou -1 (MODO = cancelar)
int ajustaUmVolume(int tipo) {
  const char* titulo = (tipo == 0) ? "VOL JOGO" : "VOL EFEITO";
  limpaLCD();
  escreveCentro(0, (tipo == 0) ? "VOLUME DO JOGO" : "VOLUME EFEITOS");
  escreveCentro(1, "gire o knob");
  delay(1200);
  int nivel = nivelDoKnob(-1), mostrado = -1, passo = 0;
  unsigned long tSom = 0;
  while (true) {
    nivel = nivelDoKnob(nivel);
    if (nivel != mostrado) { mostrado = nivel; mostraBarra(titulo, nivel); }
    if (millis() - tSom >= 650) {          // amostra do som no volume escolhido
      tSom = millis();
      volumeAtual = nivel;
      int c = ORDEM_GIRO[passo]; passo = (passo + 1) % 4;
      if (tipo == 0) { tocaCor(c); delay(150); paraCor(c); }
      else           { tocaCor(c); delay(90); paraCor(c); c = ORDEM_GIRO[passo]; tocaCor(c); delay(90); paraCor(c); }
    }
    if (apertou(BT_INICIAR)) { bip(SOM_INICIAR, 80); return nivel; }
    if (apertou(BT_MODO))    { bip(SOM_MODO, 50);    return -1; }
    delay(10);
  }
}

void configVolume() {
  apagaTudo();
  int j = ajustaUmVolume(0);
  if (j < 0) {
    volumeAtual = volJogo;
    limpaLCD(); escreveCentro(0, "CANCELADO"); escreveCentro(1, "nada mudou");
    delay(1200); return;
  }
  int e = ajustaUmVolume(1);
  if (e < 0) e = volEfeito;                // MODO no 2o passo: mantem o efeito antigo
  volJogo = j; volEfeito = e; volumeAtual = volJogo;
  prefs.putInt("nvJ", volJogo);
  prefs.putInt("nvE", volEfeito);
  apagaTudo();
  limpaLCD();
  escreveCentro(0, "VOLUME SALVO!");
  char b[17];
  snprintf(b, sizeof(b), "Jogo%2d Efeito%2d", volJogo, volEfeito);
  escreveCentro(1, b);
  giro(1, 90);
  delay(1500);
  Serial.printf("Volume salvo: jogo=%d/20 efeito=%d/20\n", volJogo, volEfeito);
}

// =====================================================================
//  TELA INICIAL
// =====================================================================
void telaInicial() {
  apagaTudo();
  limpaLCD();
  int nivelMostrado = -1, slot0 = -1, slot1 = -1, passo = 0;
  unsigned long base0 = millis(), base1 = millis(), tLuz = 0;

  while (true) {
    unsigned long agora = millis();
    int nivel = lerDificuldade();

    if (nivel != nivelMostrado) { nivelMostrado = nivel; base1 = agora; slot1 = -1; }

    int cmd = leComandoInicial();
    if (cmd == 3) {                         // MODO + INICIAR segurados: ajuste de volume
      configVolume();
      limpaLCD();
      agora = millis();
      base0 = agora; slot0 = -1; base1 = agora; slot1 = -1;
      continue;
    }
    if (cmd == 1) {
      modo = (modo + 1) % NUM_MODOS;
      prefs.putInt("modo", modo);
      bip(SOM_MODO, 50);
      agora = millis();
      base0 = agora; slot0 = -1;
      base1 = agora; slot1 = -1;
    }

    int s0 = ((agora - base0) / 1800) % 2;
    if (s0 != slot0) {
      slot0 = s0;
      escreveCentro(0, s0 == 0 ? NOME_MODO[modo] : "GENIUS");
    }

    int n1 = (modo == MODO_CLASSICO || modo == MODO_EMBARALHADO) ? 3 : 2;
    int s1 = ((agora - base1) / 1800) % n1;
    if (s1 != slot1) {
      slot1 = s1;
      char b[17];
      if (s1 == 0) {
        if (modo == MODO_DUELO) snprintf(b, sizeof(b), "Quem fizer 3");
        else                    snprintf(b, sizeof(b), "Nivel: %s", NOME_DIF[nivel]);
      }
      else if (s1 == 1) snprintf(b, sizeof(b), "Aperte INICIAR");
      else              snprintf(b, sizeof(b), "Recorde: %d", recorde[modo][nivel]);
      escreveCentro(1, b);
    }

    if (agora - tLuz >= 700) {             // fitas girando devagar (sem som)
      tLuz = agora;
      for (int c = 0; c < 4; c++) fitaApaga(c);
      int c = ORDEM_GIRO[passo];
      passo = (passo + 1) % 4;
      fitaCor(c, RGB[c][0], RGB[c][1], RGB[c][2]);
    }

    if (cmd == 2) {
      dificuldade = nivel;
      bip(SOM_INICIAR, 80);
      apagaTudo();
      return;
    }
    delay(10);
  }
}

// =====================================================================
//  CLASSICO / EMBARALHADO
// =====================================================================
int fatorVelocidade() {
  if (!ACELERA) return 100;
  if (tamanho >= 22) return 60;
  if (tamanho >= 14) return 70;
  if (tamanho >= 6)  return 85;
  return 100;
}

void mostraSequencia() {
  int f = fatorVelocidade();
  int aceso = TEMPO_ACESO[dificuldade] * f / 100;
  int pausaCor = TEMPO_PAUSA[dificuldade] * f / 100;
  for (int i = 0; i < tamanho; i++) {
    int c = sequencia[i];
    tocaCor(c); pausa(aceso);
    paraCor(c); pausa(pausaCor);
  }
}

int vezDoJogador() {                       // 1 acertou, 0 errou/demorou
  for (int i = 0; i < tamanho; i++) {
    char d[10];
    snprintf(d, sizeof(d), "Cor %d/%d", i + 1, tamanho);
    int c = esperaAperto(d);
    if (c == -2) { corCerta = sequencia[i]; porTempo = true;  return 0; }
    if (c != sequencia[i]) { corCerta = sequencia[i]; porTempo = false; return 0; }
    acendeEnquantoApertado(c);
  }
  return 1;
}

void fimDeJogo() {
  int pontos = tamanho - 1;
  char b[17];
  escreveCentro(0, "VOCE PERDEU!");
  escreveCentro(1, porTempo ? "Tempo esgotado" : "Cor errada");
  somErro(corCerta);
  snprintf(b, sizeof(b), "Pontos: %d", pontos);
  escreveCentro(1, b);
  pausa(2000);
  bool novo = salvaRecorde(pontos);
  escreveCentro(0, novo ? "NOVO RECORDE!" : "FIM DE JOGO");
  snprintf(b, sizeof(b), "Pts:%d  Rec:%d", pontos, recorde[modo][dificuldade]);
  escreveCentro(1, b);
  if (novo) giro(2, 70);
  pausa(3000);
}

void vitoria() {
  salvaRecorde(tamanho);
  char b[17];
  escreveCentro(0, "VOCE VENCEU!");
  snprintf(b, sizeof(b), "Pontos: %d", tamanho);
  escreveCentro(1, b);
  giro(5, 70);
  pausa(4000);
}

void jogarSolo() {
  tamanho = 0;
  limpaLCD();
  escreveCentro(0, NOME_MODO[modo]);
  escreveCentro(1, "Prepare-se!");
  giro(2, 90); pausa(600);

  while (true) {
    tamanho++;
    if (modo == MODO_EMBARALHADO)
      for (int i = 0; i < tamanho; i++) sequencia[i] = (uint8_t)random(4);
    else
      sequencia[tamanho - 1] = (uint8_t)random(4);

    mostraPlacar("Memorize...");
    pausa(500);
    mostraSequencia();

    if (vezDoJogador() == 0) { fimDeJogo(); return; }
    if (tamanho >= MAX_SEQ) { vitoria(); return; }

    char b[17];
    escreveCentro(0, "ACERTOU!");
    snprintf(b, sizeof(b), "Pontos: %d", tamanho);
    escreveCentro(1, b);
    pausa(1000);
  }
}

// =====================================================================
//  2 JOGADORES (jogo 2 do Genius original)
// =====================================================================
void fimDois(int perdedor) {
  char b[17];
  snprintf(b, sizeof(b), "J%d PERDEU!", perdedor + 1);
  escreveCentro(0, b);
  escreveCentro(1, porTempo ? "Tempo esgotado" : "Cor errada");
  somErro(corCerta);
  snprintf(b, sizeof(b), "VENCEDOR: J%d", 2 - perdedor);
  escreveCentro(0, b);
  snprintf(b, sizeof(b), "Sequencia: %d", tamanho);
  escreveCentro(1, b);
  giro(2, 70);
  pausa(4000);
}

void jogarDois() {
  tamanho = 0;
  limpaLCD();
  escreveCentro(0, "2 JOGADORES");
  escreveCentro(1, "Prepare-se!");
  giro(2, 90); pausa(600);

  sequencia[tamanho++] = (uint8_t)random(4);
  escreveCentro(0, "Primeira cor:");
  escreveCentro(1, "");
  pausa(400);
  mostraSequencia();

  int jogador = 0;
  while (true) {
    mostraVez(jogador);
    if (vezDoJogador() == 0) { fimDois(jogador); return; }

    if (tamanho >= MAX_SEQ) {
      escreveCentro(0, "EMPATE!");
      escreveCentro(1, "Memoria de aco");
      giro(5, 70); pausa(4000);
      return;
    }

    escreveCentro(1, "ACERTOU!");
    pausa(600);

    int c = esperaAperto("Nova cor");
    if (c == -2) { corCerta = -1; porTempo = true; fimDois(jogador); return; }
    acendeEnquantoApertado(c);
    sequencia[tamanho++] = c;

    jogador = 1 - jogador;
    mostraVez(jogador);
    escreveCentro(1, "Sua vez!");
    pausa(700);
  }
}

// =====================================================================
//  DUELO (reflexo, quem fizer 3 pontos primeiro ganha, sem niveis)
// =====================================================================
// J1 = lado em que se le "GENIUS" certo: VERMELHO (esquerda) e AZUL (direita)
// J2 = lado oposto:                       AMARELO (esquerda) e VERDE (direita)
#define VITORIAS_DUELO 3
const int LADO_J[2][2] = {{2, 3}, {1, 0}};   // [jogador][0 = esquerda, 1 = direita]
int donoDoBotao(int c) { return (c == 2 || c == 3) ? 0 : 1; }

void piscaLado(int j, int vezes) {
  for (int k = 0; k < vezes; k++) {
    for (int s = 0; s < 2; s++) {
      int c = LADO_J[j][s];
      fitaCor(c, 255, 255, 255);
      digitalWrite(LED_BOTAO[c], HIGH);
    }
    som(1568); pausa(180);
    for (int s = 0; s < 2; s++) luzCor(LADO_J[j][s], false);
    semSom(); pausa(180);
  }
}

// espera "ms" e devolve quem apertou antes da hora (0 ou 1), ou -1
int vigia(unsigned long ms) {
  unsigned long t = millis();
  while (millis() - t < ms) {
    int c = leBotao();
    if (c >= 0) return donoDoBotao(c);
    delay(1);
  }
  return -1;
}

void jogarDuelo() {
  int pts[2] = {0, 0};
  char t1[17], t2[17];
  limpaLCD();
  textoDuelo("Quem fizer 3", "DUELO");
  giro(2, 90);
  pausa(1200);

  int r = 0;
  while (pts[0] < VITORIAS_DUELO && pts[1] < VITORIAS_DUELO) {
    r++;
    esperaSoltarTodos();
    int queimou = -1;

    for (int n = 3; n >= 1 && queimou < 0; n--) {
      snprintf(t1, sizeof(t1), "Rodada %d:  %d", r, n);
      snprintf(t2, sizeof(t2), "RODADA %d  %d", r, n);
      textoDuelo(t1, t2);
      bip(880, 120);
      queimou = vigia(880);
    }
    if (queimou < 0) {
      textoDuelo("Atencao...", "ATENCAO");
      queimou = vigia(random(800, 2500));
    }

    int vencedor = -1;
    bool adiantou = false, errou = false;
    unsigned long reacao = 0;

    if (queimou >= 0) {
      vencedor = 1 - queimou;
      adiantou = true;
    } else {
      int lado = random(2);
      int alvo[2] = {LADO_J[0][lado], LADO_J[1][lado]};
      textoDuelo("JA!", "JA!");          // escreve primeiro...
      luzCor(alvo[0], true);             // ...e so depois acende e comeca a contar
      luzCor(alvo[1], true);
      som(1320);
      unsigned long t0 = millis();
      while (millis() - t0 < 3000) {
        int c = leBotao();
        if (c >= 0) {
          int d = donoDoBotao(c);
          reacao = millis() - t0;
          if (c == alvo[d]) vencedor = d;
          else { vencedor = 1 - d; errou = true; }
          break;
        }
        delay(1);
      }
      semSom();
      luzCor(alvo[0], false);
      luzCor(alvo[1], false);
    }

    if (vencedor < 0) {                  // ninguem apertou: rodada nao conta
      textoDuelo("Ninguem apertou", "NINGUEM");
      bip(SOM_ERRO, 400);
      pausa(1500);
      r--;
      continue;
    }

    pts[vencedor]++;
    for (int j = 0; j < 2; j++) {
      char* t = (j == 0) ? t1 : t2;
      if (j == vencedor) {
        if (adiantou || errou) snprintf(t, 17, "VENCEU!");
        else if (j == 0)       snprintf(t, 17, "VENCEU! %lu ms", reacao);
        else                   snprintf(t, 17, "VENCEU %lu", reacao);
      } else {
        snprintf(t, 17, "%s", adiantou ? "ADIANTOU!" : (errou ? "ERROU" : "PERDEU"));
      }
    }
    textoDuelo(t1, t2);
    piscaLado(vencedor, 3);
    pausa(800);

    snprintf(t1, sizeof(t1), "VOCE %d X %d", pts[0], pts[1]);
    snprintf(t2, sizeof(t2), "VOCE %d X %d", pts[1], pts[0]);
    textoDuelo(t1, t2);
    pausa(2000);
  }

  esperaSoltarTodos();
  int v = (pts[0] > pts[1]) ? 0 : 1;
  textoDuelo(v == 0 ? "CAMPEAO!" : "PERDEU", v == 1 ? "CAMPEAO!" : "PERDEU");
  piscaLado(v, 5);
  pausa(2000);
  snprintf(t1, sizeof(t1), "VOCE %d X %d", pts[0], pts[1]);
  snprintf(t2, sizeof(t2), "VOCE %d X %d", pts[1], pts[0]);
  textoDuelo(t1, t2);
  pausa(3000);
}

// =====================================================================
//  MUSICAL (10 musicas)
// =====================================================================
#define N_G3 196
#define N_A3 220
#define N_B3 247
#define N_C4 262
#define N_D4 294
#define N_E4 330
#define N_F4 349
#define N_G4 392
#define N_A4 440
#define N_B4 494
#define N_C5 523
#define N_D5 587
#define N_E5 659
#define N_F5 698
#define N_G5 784

const Nota M_ESCALA[] = {
  {N_C4,2},{N_D4,2},{N_E4,2},{N_F4,2},{N_G4,2},{N_A4,2},{N_B4,2},{N_C5,4},
  {N_C5,2},{N_B4,2},{N_A4,2},{N_G4,2},{N_F4,2},{N_E4,2},{N_D4,2},{N_C4,4}};
const Nota M_BRILHA[] = {
  {N_C4,2},{N_C4,2},{N_G4,2},{N_G4,2},{N_A4,2},{N_A4,2},{N_G4,4},
  {N_F4,2},{N_F4,2},{N_E4,2},{N_E4,2},{N_D4,2},{N_D4,2},{N_C4,4},
  {N_G4,2},{N_G4,2},{N_F4,2},{N_F4,2},{N_E4,2},{N_E4,2},{N_D4,4},
  {N_G4,2},{N_G4,2},{N_F4,2},{N_F4,2},{N_E4,2},{N_E4,2},{N_D4,4},
  {N_C4,2},{N_C4,2},{N_G4,2},{N_G4,2},{N_A4,2},{N_A4,2},{N_G4,4},
  {N_F4,2},{N_F4,2},{N_E4,2},{N_E4,2},{N_D4,2},{N_D4,2},{N_C4,4}};
const Nota M_CARNEIRO[] = {
  {N_E4,2},{N_D4,2},{N_C4,2},{N_D4,2},{N_E4,2},{N_E4,2},{N_E4,4},
  {N_D4,2},{N_D4,2},{N_D4,4},{N_E4,2},{N_G4,2},{N_G4,4},
  {N_E4,2},{N_D4,2},{N_C4,2},{N_D4,2},{N_E4,2},{N_E4,2},{N_E4,2},{N_E4,2},
  {N_D4,2},{N_D4,2},{N_E4,2},{N_D4,2},{N_C4,8}};
const Nota M_FREIJOAO[] = {
  {N_C4,2},{N_D4,2},{N_E4,2},{N_C4,2},{N_C4,2},{N_D4,2},{N_E4,2},{N_C4,2},
  {N_E4,2},{N_F4,2},{N_G4,4},{N_E4,2},{N_F4,2},{N_G4,4},
  {N_G4,1},{N_A4,1},{N_G4,1},{N_F4,1},{N_E4,2},{N_C4,2},
  {N_G4,1},{N_A4,1},{N_G4,1},{N_F4,1},{N_E4,2},{N_C4,2},
  {N_C4,2},{N_G3,2},{N_C4,4},{N_C4,2},{N_G3,2},{N_C4,4}};
const Nota M_PARABENS[] = {
  {N_G4,1},{N_G4,1},{N_A4,2},{N_G4,2},{N_C5,2},{N_B4,4},
  {N_G4,1},{N_G4,1},{N_A4,2},{N_G4,2},{N_D5,2},{N_C5,4},
  {N_G4,1},{N_G4,1},{N_G5,2},{N_E5,2},{N_C5,2},{N_B4,2},{N_A4,4},
  {N_F5,1},{N_F5,1},{N_E5,2},{N_C5,2},{N_D5,2},{N_C5,4}};
const Nota M_PONTE[] = {
  {N_G4,3},{N_A4,1},{N_G4,2},{N_F4,2},{N_E4,2},{N_F4,2},{N_G4,4},
  {N_D4,2},{N_E4,2},{N_F4,4},{N_E4,2},{N_F4,2},{N_G4,4},
  {N_G4,3},{N_A4,1},{N_G4,2},{N_F4,2},{N_E4,2},{N_F4,2},{N_G4,4},
  {N_D4,4},{N_G4,4},{N_E4,2},{N_C4,6}};
const Nota M_LOBATO[] = {
  {N_G4,2},{N_G4,2},{N_G4,2},{N_D4,2},{N_E4,2},{N_E4,2},{N_D4,4},
  {N_B4,2},{N_B4,2},{N_A4,2},{N_A4,2},{N_G4,6},{N_D4,2},
  {N_G4,2},{N_G4,2},{N_G4,2},{N_D4,2},{N_E4,2},{N_E4,2},{N_D4,4},
  {N_B4,2},{N_B4,2},{N_A4,2},{N_A4,2},{N_G4,8}};
const Nota M_ODE[] = {
  {N_E4,2},{N_E4,2},{N_F4,2},{N_G4,2},{N_G4,2},{N_F4,2},{N_E4,2},{N_D4,2},
  {N_C4,2},{N_C4,2},{N_D4,2},{N_E4,2},{N_E4,3},{N_D4,1},{N_D4,4},
  {N_E4,2},{N_E4,2},{N_F4,2},{N_G4,2},{N_G4,2},{N_F4,2},{N_E4,2},{N_D4,2},
  {N_C4,2},{N_C4,2},{N_D4,2},{N_E4,2},{N_D4,3},{N_C4,1},{N_C4,4}};
const Nota M_SINO[] = {
  {N_E4,2},{N_E4,2},{N_E4,4},{N_E4,2},{N_E4,2},{N_E4,4},
  {N_E4,2},{N_G4,2},{N_C4,3},{N_D4,1},{N_E4,8},
  {N_F4,2},{N_F4,2},{N_F4,3},{N_F4,1},{N_F4,2},{N_E4,2},{N_E4,2},{N_E4,1},{N_E4,1},
  {N_E4,2},{N_D4,2},{N_D4,2},{N_E4,2},{N_D4,4},{N_G4,4},
  {N_E4,2},{N_E4,2},{N_E4,4},{N_E4,2},{N_E4,2},{N_E4,4},
  {N_E4,2},{N_G4,2},{N_C4,3},{N_D4,1},{N_E4,8},
  {N_F4,2},{N_F4,2},{N_F4,3},{N_F4,1},{N_F4,2},{N_E4,2},{N_E4,2},{N_E4,1},{N_E4,1},
  {N_G4,2},{N_G4,2},{N_F4,2},{N_D4,2},{N_C4,8}};
const Nota M_NOITE[] = {
  {N_G4,3},{N_A4,1},{N_G4,2},{N_E4,6},{N_G4,3},{N_A4,1},{N_G4,2},{N_E4,6},
  {N_D5,4},{N_D5,2},{N_B4,6},{N_C5,4},{N_C5,2},{N_G4,6},
  {N_A4,4},{N_A4,2},{N_C5,3},{N_B4,1},{N_A4,2},{N_G4,3},{N_A4,1},{N_G4,2},{N_E4,6},
  {N_A4,4},{N_A4,2},{N_C5,3},{N_B4,1},{N_A4,2},{N_G4,3},{N_A4,1},{N_G4,2},{N_E4,6},
  {N_D5,4},{N_D5,2},{N_F5,3},{N_D5,1},{N_B4,2},{N_C5,6},{N_E5,6},
  {N_C5,3},{N_G4,1},{N_E4,2},{N_G4,3},{N_F4,1},{N_D4,2},{N_C4,12}};

#define QTD(x) (uint8_t)(sizeof(x) / sizeof(x[0]))
#define NUM_MUSICAS 10
const Musica MUSICAS[NUM_MUSICAS] = {
  {"Escala DoReMi", M_ESCALA,   QTD(M_ESCALA),   220},
  {"Brilha Brilha", M_BRILHA,   QTD(M_BRILHA),   260},
  {"Carneirinho",   M_CARNEIRO, QTD(M_CARNEIRO), 250},
  {"Frei Joao",     M_FREIJOAO, QTD(M_FREIJOAO), 250},
  {"Parabens",      M_PARABENS, QTD(M_PARABENS), 230},
  {"Ponte Londres", M_PONTE,    QTD(M_PONTE),    250},
  {"Seu Lobato",    M_LOBATO,   QTD(M_LOBATO),   220},
  {"Ode a Alegria", M_ODE,      QTD(M_ODE),      250},
  {"Bate o Sino",   M_SINO,     QTD(M_SINO),     200},
  {"Noite Feliz",   M_NOITE,    QTD(M_NOITE),    230},
};

#define MAX_NOTAS 64
uint8_t corNota[MAX_NOTAS];
int melhorMusica[NUM_MUSICAS][3];
int musicaAtual = 0;

// nota mais grave -> verde ... mais aguda -> vermelho (dando a volta na caixa)
void calculaCores(const Musica& m) {
  uint16_t lista[16]; int n = 0;
  for (int i = 0; i < m.n; i++) {
    bool tem = false;
    for (int k = 0; k < n; k++) if (lista[k] == m.notas[i].f) tem = true;
    if (!tem && n < 16) lista[n++] = m.notas[i].f;
  }
  for (int a = 0; a < n; a++)
    for (int b = a + 1; b < n; b++)
      if (lista[b] < lista[a]) { uint16_t t = lista[a]; lista[a] = lista[b]; lista[b] = t; }
  for (int i = 0; i < m.n && i < MAX_NOTAS; i++) {
    int r = 0;
    for (int k = 0; k < n; k++) if (lista[k] == m.notas[i].f) r = k;
    corNota[i] = ORDEM_GIRO[r * 4 / n];
  }
}

void chaveMusica(char* chave, int idx, int d) { snprintf(chave, 8, "m%d_%d", idx, d); }

void tocaDemo(int idx) {
  const Musica& m = MUSICAS[idx];
  calculaCores(m);
  escreveCentro(1, "Ouvindo...");
  for (int i = 0; i < m.n; i++) {
    int dur = m.notas[i].d * m.ms;
    luzCor(corNota[i], true);
    som(m.notas[i].f);
    pausa(dur * 85 / 100);
    semSom();
    luzCor(corNota[i], false);
    pausa(dur * 15 / 100);
    if (digitalRead(BT_MODO) == LOW) { esperaSoltar(BT_MODO); break; }  // MODO interrompe
  }
  apagaTudo();
}

// Menu: VERDE/AZUL trocam, VERMELHO ouve, INICIAR joga, MODO volta. Retorna -1 para voltar.
int escolheMusica() {
  limpaLCD();
  int mostrado = -1, slot = -1;
  unsigned long base = millis();
  while (true) {
    if (musicaAtual != mostrado) {
      mostrado = musicaAtual;
      char b[17];
      snprintf(b, sizeof(b), "%d %s", musicaAtual + 1, MUSICAS[musicaAtual].nome);
      escreve(0, b);
      base = millis(); slot = -1;
    }
    int s = ((millis() - base) / 1800) % 3;
    if (s != slot) {
      slot = s;
      char b[17];
      if (s == 0)      snprintf(b, sizeof(b), "<Vd Az> Vm:ouvir");
      else if (s == 1) snprintf(b, sizeof(b), "INICIAR: jogar");
      else             snprintf(b, sizeof(b), "Melhor: %d%%", melhorMusica[musicaAtual][dificuldade]);
      escreve(1, b);
    }

    int c = leBotao();
    if (c == 0) { musicaAtual = (musicaAtual + NUM_MUSICAS - 1) % NUM_MUSICAS; bip(SOM_COR[0], 60); esperaSoltar(BOTAO[0]); }
    if (c == 3) { musicaAtual = (musicaAtual + 1) % NUM_MUSICAS;               bip(SOM_COR[3], 60); esperaSoltar(BOTAO[3]); }
    if (c == 2) { esperaSoltar(BOTAO[2]); tocaDemo(musicaAtual); slot = -1; }
    if (apertou(BT_INICIAR)) { bip(SOM_INICIAR, 80); return musicaAtual; }
    if (apertou(BT_MODO))    { bip(SOM_MODO, 50);    return -1; }
    delay(10);
  }
}

const int ANDAMENTO[3]  = {100, 100, 75};   // % da duracao da nota (DIFICIL = 25% mais rapido)
const int FOLGA_NOTA[3] = {0, 700, 300};    // ms extras para apertar (FACIL = sem limite)

void jogaMusica(int idx) {
  const Musica& m = MUSICAS[idx];
  calculaCores(m);
  int acertos = 0, erros = 0, perdidas = 0;

  limpaLCD();
  escreveCentro(0, m.nome);
  escreveCentro(1, NOME_DIF[dificuldade]);
  giro(1, 90);
  pausa(800);

  for (int i = 0; i < m.n; i++) {
    int c = corNota[i];
    int dur = m.notas[i].d * m.ms * ANDAMENTO[dificuldade] / 100;
    char b[17];
    snprintf(b, sizeof(b), "Nota %d/%d", i + 1, m.n);
    escreve(1, b);

    esperaSoltarTodos();
    luzCor(c, true);
    unsigned long t0 = millis();
    bool acertou = false;

    while (true) {
      if (dificuldade > 0 && millis() - t0 > (unsigned long)(dur + FOLGA_NOTA[dificuldade])) {
        perdidas++;
        break;
      }
      int p = leBotao();
      if (p < 0) { delay(2); continue; }
      if (p == c) { acertou = true; break; }
      erros++;                                       // nota errada (desafinada)
      som(m.notas[i].f * 89 / 100);
      pausa(180);
      semSom();
      esperaSoltar(BOTAO[p]);
      if (dificuldade > 0) break;                    // MEDIO/DIFICIL: passa para a proxima
    }

    if (acertou) {
      acertos++;
      som(m.notas[i].f);
      pausa(dur * 85 / 100);
      semSom();
      luzCor(c, false);
      pausa(dur * 15 / 100);
    } else {
      luzCor(c, false);
      pausa(120);
    }
  }

  apagaTudo();
  int pct = acertos * 100 / m.n;
  char b[17];
  escreveCentro(0, pct >= 90 ? "EXCELENTE!" : (pct >= 60 ? "MUITO BEM!" : "TREINE MAIS!"));
  snprintf(b, sizeof(b), "Acertos %d/%d", acertos, m.n);
  escreveCentro(1, b);
  if (pct >= 90) giro(3, 70); else pausa(1500);
  pausa(1500);

  snprintf(b, sizeof(b), "%d%%  Erros:%d", pct, erros + perdidas);
  escreveCentro(1, b);
  if (pct > melhorMusica[idx][dificuldade]) {
    melhorMusica[idx][dificuldade] = pct;
    char chave[8];
    chaveMusica(chave, idx, dificuldade);
    prefs.putInt(chave, pct);
    escreveCentro(0, "NOVO RECORDE!");
  }
  pausa(3000);
}

void jogarMusical() {
  while (true) {
    int idx = escolheMusica();
    if (idx < 0) return;
    jogaMusica(idx);
  }
}

// =====================================================================
//  SETUP / LOOP
// =====================================================================
void setup() {
  Serial.begin(115200);
  esp_reset_reason_t motivo = esp_reset_reason();
  if (motivo == ESP_RST_BROWNOUT) Serial.println(">>> REINICIOU POR QUEDA DE TENSAO (brownout)");
  else Serial.printf(">>> Motivo do reinicio: %d\n", (int)motivo);

  for (int c = 0; c < 4; c++) {
    pinMode(BOTAO[c], INPUT_PULLUP);
    pinMode(LED_BOTAO[c], OUTPUT);
    digitalWrite(LED_BOTAO[c], LOW);
    fita[c].begin();
    fita[c].setBrightness(BRILHO);
    fita[c].clear();
    fita[c].show();
  }
  pinMode(BT_INICIAR, INPUT_PULLUP);
  pinMode(BT_MODO, INPUT_PULLUP);
  analogReadResolution(12);
  somInicia();
  randomSeed(esp_random());

  Wire.begin(PINO_SDA, PINO_SCL);
  Wire.beginTransmission(LCD_END);
  temLCD = (Wire.endTransmission() == 0);
  if (temLCD) { lcd.init(); lcd.backlight(); lcd.clear(); }
  else Serial.println("Aviso: LCD nao encontrado (o jogo funciona sem ele)");

  prefs.begin("genius", false);
  volJogo   = constrain(prefs.getInt("nvJ", VOL_PADRAO_JOGO),   0, 20);
  volEfeito = constrain(prefs.getInt("nvE", VOL_PADRAO_EFEITO), 0, 20);
  volumeAtual = volJogo;
  Serial.printf("Volume: jogo=%d/20 efeito=%d/20\n", volJogo, volEfeito);
  modo = prefs.getInt("modo", MODO_CLASSICO);
  if (modo < 0 || modo >= NUM_MODOS) modo = MODO_CLASSICO;
  for (int m = 0; m < 3; m++)
    for (int d = 0; d < 3; d++) {
      recorde[m][d] = 0;
      if (m == MODO_DOIS) continue;
      char chave[8];
      chaveRecorde(chave, m, d);
      recorde[m][d] = prefs.getInt(chave, 0);
    }
  for (int i = 0; i < NUM_MUSICAS; i++)
    for (int d = 0; d < 3; d++) {
      char chave[8];
      chaveMusica(chave, i, d);
      melhorMusica[i][d] = prefs.getInt(chave, 0);
    }

  escreveCentro(0, "GENIUS OVNI");
  escreveCentro(1, "Fatec - TOESI");
  giro(1, 120);
  Serial.println("Genius OVNI pronto");
}

void loop() {
  // MODO segurado durante o jogo cai aqui (via longjmp)
  if (setjmp(voltaInicio) != 0) {
    emJogo = false;
    volumeAtual = volJogo;
    apagaTudo();
    limpaLCD();
    escreveCentro(0, "VOLTANDO AO");
    escreveCentro(1, "INICIO...");
    bip(SOM_MODO, 80);
    while (digitalRead(BT_MODO) == LOW) delay(5);   // espera soltar o MODO
    delay(300);
    return;                                         // o loop() roda de novo -> tela inicial
  }

  emJogo = false;
  telaInicial();
  emJogo = true;
  switch (modo) {
    case MODO_DOIS:    jogarDois();    break;
    case MODO_DUELO:   jogarDuelo();   break;
    case MODO_MUSICAL: jogarMusical(); break;
    default:           jogarSolo();    break;   // CLASSICO e EMBARALHADO
  }
  emJogo = false;
}
