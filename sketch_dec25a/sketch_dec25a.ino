#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP_I2S.h>
#include <math.h>

I2SClass audio;

#define BCLK 5
#define LRC  6
#define DIN  7

bool audioListo = false;

Adafruit_SSD1306 display(128, 32, &Wire, -1);

void dibujarOjos(int mirada, int altura) {
  display.clearDisplay();

  int y = (32 - altura) / 2;

  display.fillRoundRect(
    34 + mirada, y, 20, altura, 3, SSD1306_WHITE
  );

  display.fillRoundRect(
    74 + mirada, y, 20, altura, 3, SSD1306_WHITE
  );

  display.display();
}

void parpadear(int mirada) {
  for (int h = 22; h >= 2; h -= 4) {
    dibujarOjos(mirada, h);
    delay(25);
  }

  delay(80);

  for (int h = 2; h <= 22; h += 4) {
    dibujarOjos(mirada, h);
    delay(25);
  }
}

void iniciarAudio() {
  audio.setPins(BCLK, LRC, DIN);

  audioListo = audio.begin(
    I2S_MODE_STD,
    16000,
    I2S_DATA_BIT_WIDTH_16BIT,
    I2S_SLOT_MODE_STEREO
  );

  if (audioListo) {
    Serial.println("I2S configurado");
  } else {
    Serial.println("ERROR inicializando I2S");
  }
}

void beep(int frecuencia, int duracion) {
  if (!audioListo) return;

  int muestras = 16000 * duracion / 1000;

  for (int i = 0; i < muestras; i++) {
    int16_t valor = 2000 * sin(
      2.0 * PI * frecuencia * i / 16000.0
    );

    int16_t canales[2] = {valor, valor};

    audio.write(
      (uint8_t*)canales,
      sizeof(canales)
    );
  }

  int16_t silencio[256] = {0};
  audio.write((uint8_t*)silencio, sizeof(silencio));
}

void setup() {
  Serial.begin(115200);
  Wire.begin(8, 9);

  if (!display.begin(
    SSD1306_SWITCHCAPVCC, 0x3C, true, false
  )) {
    Serial.println("OLED no detectada");
    while (true) delay(1000);
  }

  display.clearDisplay();
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(32, 8);
  display.println("SOFIA");
  display.display();

  delay(2000);
  iniciarAudio();

beep(440, 300);
delay(150);

beep(880, 300);
}

void loop() {
  // Mira al frente
  dibujarOjos(0, 22);
  delay(1500);

  parpadear(0);

  // Mira a la izquierda
  for (int i = 0; i >= -12; i--) {
    dibujarOjos(i, 22);
    delay(25);
  }

  delay(800);

  // Mira a la derecha
  for (int i = -12; i <= 12; i++) {
    dibujarOjos(i, 22);
    delay(25);
  }

  delay(800);
  parpadear(12);

  // Regresa al centro
  for (int i = 12; i >= 0; i--) {
    dibujarOjos(i, 22);
    delay(25);
  }
}