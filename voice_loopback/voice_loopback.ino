#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP_I2S.h>
#include <math.h>
#include <esp_heap_caps.h>
#include <atomic>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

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

std::atomic<float> nivelSonido{0.0f};

// Voice loopback: mono PCM16, 16 kHz, up to five seconds.
constexpr uint32_t SAMPLE_RATE = 16000;
constexpr size_t RECORD_SAMPLES = SAMPLE_RATE * 5;
constexpr size_t PLAY_CHUNK = 256;

enum VoiceMode { IDLE, RECORDING, PLAYING };
VoiceMode modoVoz = IDLE;

int16_t* grabacion = nullptr;
size_t muestrasGrabadas = 0;
size_t posicionPlayback = 0;
float gananciaPlayback = 1.0f;
bool playbackSinGanancia = false;
bool tareaAudioActiva = false;
int32_t mediaGrabacion = 0;
int16_t bufferPlayback[PLAY_CHUNK * 2];

void reproducirGrabacion() {
  if (!audioListo || !grabacion || muestrasGrabadas == 0) {
    Serial.println("No hay audio para reproducir.");
    return;
  }

  int64_t suma = 0;
  for (size_t i = 0; i < muestrasGrabadas; i++) {
    suma += grabacion[i];
  }
  mediaGrabacion = suma / (int64_t)muestrasGrabadas;

  int32_t pico = 0;
  for (size_t i = 0; i < muestrasGrabadas; i++) {
    int32_t v = (int32_t)grabacion[i] - mediaGrabacion;
    if (v < 0) v = -v;
    if (v > pico) pico = v;
  }

  // Avoid amplifying weak background noise by up to 8x.
  gananciaPlayback = (!playbackSinGanancia && pico > 0)
    ? constrain(8000.0f / pico, 0.1f, 2.0f)
    : 1.0f;
  Serial.printf("PCM16 pico=%ld, DC=%ld, ganancia=%.2f\n",
                (long)pico, (long)mediaGrabacion, gananciaPlayback);

  posicionPlayback = 0;
  modoVoz = PLAYING;
  Serial.println("Reproduciendo...");
}

void iniciarGrabacionVoz() {
  if (!microListo || !audioListo || !grabacion) {
    Serial.println("Audio o memoria no disponible.");
    return;
  }

  muestrasGrabadas = 0;
  playbackSinGanancia = false;
  modoVoz = RECORDING;
  Serial.println("GRABANDO 5 segundos. Habla ahora.");
}

// Known digital signal: no microphone or recording involved.
void probarSalida() {
  if (!audioListo) return;
  constexpr size_t bloques = 48; // 768 ms at 16 kHz
  Serial.println("Prueba de salida: tono limpio, luego silencio.");
  for (size_t b = 0; b < bloques; ++b) {
    for (size_t i = 0; i < PLAY_CHUNK; ++i) {
      size_t n = b * PLAY_CHUNK + i;
      int16_t v = b < 32 ? (int16_t)(3000.0f * sinf(2.0f * PI * 440.0f * n / SAMPLE_RATE)) : 0;
      bufferPlayback[2 * i] = v;
      bufferPlayback[2 * i + 1] = v;
    }
    if (audio.write((uint8_t*)bufferPlayback, sizeof(bufferPlayback)) != sizeof(bufferPlayback)) {
      Serial.println("ERROR: prueba de salida I2S");
      return;
    }
  }
  Serial.println("Prueba de salida completa.");
}

void procesarComandos() {
  while (Serial.available()) {
    char c = Serial.read();
    if (modoVoz != IDLE) continue;

    if (c == 'r' || c == 'R') iniciarGrabacionVoz();
    if (c == 'p' || c == 'P') {
      playbackSinGanancia = false;
      reproducirGrabacion();
    }
    if (c == 'u' || c == 'U') {
      playbackSinGanancia = true;
      reproducirGrabacion();
    }
    if (c == 't' || c == 'T') probarSalida();
  }
}

void procesarPlayback() {
  size_t restantes = muestrasGrabadas - posicionPlayback;
  size_t cantidad = restantes < PLAY_CHUNK ? restantes : PLAY_CHUNK;

  for (size_t i = 0; i < cantidad; i++) {
    float valor = ((int32_t)grabacion[posicionPlayback + i]
                  - mediaGrabacion) * gananciaPlayback;

    int16_t pcm = (int16_t)constrain(valor, -16000.0f, 16000.0f);
    bufferPlayback[i * 2] = pcm;
    bufferPlayback[i * 2 + 1] = pcm;
  }

  size_t enviados = audio.write(
    (uint8_t*)bufferPlayback,
    cantidad * 2 * sizeof(int16_t)
  );

  if (enviados == 0 || enviados % (2 * sizeof(int16_t)) != 0) {
    Serial.println("ERROR: escritura I2S");
    modoVoz = IDLE;
    return;
  }

  posicionPlayback += enviados / (2 * sizeof(int16_t));

  if (posicionPlayback >= muestrasGrabadas) {
    // Flush queued audio with silence so the final samples finish cleanly.
    memset(bufferPlayback, 0, sizeof(bufferPlayback));
    for (int i = 0; i < 12; ++i) {
      if (audio.write((uint8_t*)bufferPlayback, sizeof(bufferPlayback)) != sizeof(bufferPlayback)) break;
    }
    modoVoz = IDLE;
    Serial.println("Listo. r=grabar, p=repetir, u=sin ganancia, t=tono.");
  }
}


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

    if (modoVoz == RECORDING && muestrasGrabadas < RECORD_SAMPLES) {
      grabacion[muestrasGrabadas++] = (int16_t)muestra;
    }
  }

  if (total == 0) return;

  double promedio = suma / total;

  double varianza =
    sumaCuadrados / total - promedio * promedio;

  if (varianza < 0) varianza = 0;

  nivelSonido.store((float)sqrt(varianza), std::memory_order_relaxed);

  if (modoVoz == RECORDING && muestrasGrabadas >= RECORD_SAMPLES) {
    Serial.println("Grabacion completa.");
    reproducirGrabacion();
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

// Run time-sensitive I2S processing independently of the OLED refresh.
void servicioAudio() {
  procesarComandos();
  if (modoVoz == PLAYING) {
    procesarPlayback();
  } else if (microListo) {
    leerMicrofono();
  } else {
    vTaskDelay(1);
  }
}

void tareaAudio(void*) {
  for (;;) servicioAudio();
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

  // Prefer external PSRAM; fall back to internal RAM.
  grabacion = (int16_t*)heap_caps_malloc(
    RECORD_SAMPLES * sizeof(int16_t),
    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
  );

  if (!grabacion) {
    grabacion = (int16_t*)heap_caps_malloc(
      RECORD_SAMPLES * sizeof(int16_t),
      MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT
    );
  }

  if (!grabacion) {
    Serial.println("ERROR: no hay 160000 bytes para grabar.");
  } else {
    Serial.println("Listo. r=grabar 5s, p=repetir, u=sin ganancia, t=tono.");
  }

  delay(1000);
  tareaAudioActiva = xTaskCreatePinnedToCore(tareaAudio, "sofia_audio", 6144,
      nullptr, 2, nullptr, 0) == pdPASS;
  if (!tareaAudioActiva) Serial.println("AVISO: audio y OLED comparten el loop.");
}

// ==================== LOOP ====================

void loop() {
  if (!tareaAudioActiva) servicioAudio();
  animarRostro();
  if (tareaAudioActiva) delay(1);
}