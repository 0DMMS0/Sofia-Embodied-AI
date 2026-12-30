#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP_I2S.h>
#include <math.h>

// ==================== OLED ====================

#define OLED_SDA 8
#define OLED_SCL 9

Adafruit_SSD1306 display(128, 32, &Wire, -1);

// ==================== PARLANTE ====================

#define BCLK 5
#define LRC  6
#define DIN  7

I2SClass audio;
bool audioListo = false;

// ==================== MICROFONO ====================

#define MIC_SCK 10
#define MIC_WS  16
#define MIC_SD  12

I2SClass micro;
bool microListo = false;

int32_t muestrasMicro[512];

unsigned long ultimoReporte = 0;
unsigned long ultimaPantalla = 0;

float nivelSonido = 0;

// ==================== OJOS ====================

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

// ==================== PARLANTE ====================

void iniciarAudio() {
  audio.setPins(BCLK, LRC, DIN);

  audioListo = audio.begin(
    I2S_MODE_STD,
    16000,
    I2S_DATA_BIT_WIDTH_16BIT,
    I2S_SLOT_MODE_STEREO
  );

  if (audioListo) {
    Serial.println("OK: Parlante configurado");
  } else {
    Serial.println("ERROR: Parlante");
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

  audio.write(
    (uint8_t*)silencio,
    sizeof(silencio)
  );
}

// ==================== MICROFONO ====================

void iniciarMicrofono() {
  micro.setPins(
    MIC_SCK,
    MIC_WS,
    -1,
    MIC_SD
  );

  microListo = micro.begin(
    I2S_MODE_STD,
    16000,
    I2S_DATA_BIT_WIDTH_32BIT,
    I2S_SLOT_MODE_STEREO
  );

  if (microListo) {
    Serial.println("OK: I2S del microfono configurado");
  } else {
    Serial.println("ERROR: Microfono");
  }
}

void leerMicrofono() {
  if (!microListo) return;

  size_t bytesLeidos = micro.readBytes(
    (char*)muestrasMicro,
    sizeof(muestrasMicro)
  );

  int cantidad = bytesLeidos / sizeof(int32_t);

  if (cantidad < 2) return;

  double suma = 0;
  double sumaCuadrados = 0;
  int total = 0;

  // Canal izquierdo: L/R conectado a GND

  for (int i = 0; i + 1 < cantidad; i += 2) {
    int32_t muestra = muestrasMicro[i] >> 16;

    suma += muestra;
    sumaCuadrados += (double)muestra * muestra;

    total++;
  }

  if (total == 0) return;

  double promedio = suma / total;

  double varianza =
    sumaCuadrados / total - promedio * promedio;

  if (varianza < 0) varianza = 0;

  nivelSonido = sqrt(varianza);

  if (millis() - ultimoReporte >= 50) {

    Serial.print("Microfono:");
    Serial.println(nivelSonido);

    ultimoReporte = millis();
  }
}

// ==================== ANIMACION ====================

void animarRostro() {
  if (millis() - ultimaPantalla < 50) return;

  ultimaPantalla = millis();

  int mirada = sin(millis() / 700.0) * 12;

  int ciclo = millis() % 4000;
  int altura = 22;

  // Parpadeo

  if (ciclo > 3800) {
    altura = 3;
  }

  display.clearDisplay();

  int y = (32 - altura) / 2;

  display.fillRoundRect(
    34 + mirada, y, 20, altura, 3, SSD1306_WHITE
  );

  display.fillRoundRect(
    74 + mirada, y, 20, altura, 3, SSD1306_WHITE
  );

  // Indicador de sonido

  int barra = constrain(
    (int)(nivelSonido / 5.0), 0, 128
  );

  display.fillRect(
    0, 30, barra, 2, SSD1306_WHITE
  );

  display.display();
}

// ==================== SETUP ====================

void setup() {
  Serial.begin(115200);

  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(
    SSD1306_SWITCHCAPVCC, 0x3C, true, false
  )) {
    Serial.println("ERROR: OLED no detectada");

    while (true) delay(1000);
  }

  display.clearDisplay();
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(32, 8);
  display.println("SOFIA");
  display.display();

  iniciarAudio();

  beep(440, 300);
  delay(150);
  beep(880, 300);

  iniciarMicrofono();

  delay(1000);
}

// ==================== LOOP ====================

void loop() {
  leerMicrofono();
  animarRostro();
}