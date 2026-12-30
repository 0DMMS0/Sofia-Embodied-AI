#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP_I2S.h>
#include <esp_heap_caps.h>
#include <atomic>
#include <math.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Wiring
constexpr int OLED_SDA = 8, OLED_SCL = 9;
constexpr int AMP_BCLK = 5, AMP_LRC = 6, AMP_DIN = 7;
constexpr int MIC_SCK = 10, MIC_WS = 16, MIC_SD = 12;
constexpr int BOTON_HABLAR = 4, BOTON_SILENCIO = 14, RGB_PIN = 48;

constexpr int RATE = 16000;
constexpr size_t BLOQUE = 256;
constexpr size_t DIAGNOSTICO = RATE * 5; // Serial r/w only
constexpr float VOLUMEN = 1.0f;
constexpr unsigned long REBOTE = 30;

Adafruit_SSD1306 display(128, 32, &Wire, -1);
I2SClass mic, amp;

enum Estado { ESPERA, ESCUCHANDO, HABLANDO, SILENCIO, MEMORIA_LLENA };
enum Origen { NINGUNO, BOTON, SERIAL_PLAY, SERIAL_WAV };
void comenzarGrabacion(Origen nuevo);

std::atomic<int> estado{ESPERA};
std::atomic<int> nivel{0};
std::atomic<bool> silenciado{false};

Origen origen = NINGUNO;
bool microListo = false;
int16_t* grabacion = nullptr;
size_t capacidad = 0;
size_t grabadas = 0;
int32_t entrada[BLOQUE * 2];
int16_t salida[BLOQUE * 2];

struct Pulsador {
  int pin;
  bool lectura = HIGH, estable = HIGH;
  unsigned long cambio = 0;

  void iniciar() { pinMode(pin, INPUT_PULLUP); }

  // -1: press, +1: release, 0: no new edge.
  int actualizar() {
    bool actual = digitalRead(pin);
    if (actual != lectura) {
      lectura = actual;
      cambio = millis();
    }
    if (lectura != estable && millis() - cambio >= REBOTE) {
      estable = lectura;
      return estable == LOW ? -1 : 1;
    }
    return 0;
  }
};

Pulsador hablar{BOTON_HABLAR}, mute{BOTON_SILENCIO};

void reservarAudio() {
  // Use available PSRAM, not a fixed recording duration.
  // Leave room for the stack, I2S and future allocations.
  for (int intento = 0; intento < 2; ++intento) {
    uint32_t caps = MALLOC_CAP_8BIT |
      (intento == 0 ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL);
    size_t reserva = intento == 0 ? 512 * 1024 : 64 * 1024;
    size_t libre = heap_caps_get_largest_free_block(caps);
    if (libre <= reserva + 32000) continue;
    size_t bytes = (libre - reserva) & ~(size_t)1;
    grabacion = (int16_t*)heap_caps_malloc(bytes, caps);
    if (grabacion) {
      capacidad = bytes / sizeof(int16_t);
      Serial.printf("Memoria audio: %u bytes, hasta %.1f s (%s)\n",
        (unsigned)bytes, (double)capacidad / RATE,
        intento == 0 ? "PSRAM" : "RAM interna");
      return;
    }
  }
  Serial.println("ERROR: No hay memoria para audio");
}

void estadoReposo() {
  nivel.store(0);
  estado.store(silenciado.load() ? SILENCIO : ESPERA);
}

bool iniciarMicrofono() {
  if (silenciado.load()) return false;
  if (microListo) return true;
  mic.setPins(MIC_SCK, MIC_WS, -1, MIC_SD);
  microListo = mic.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_32BIT,
                         I2S_SLOT_MODE_STEREO);
  if (!microListo) {
    Serial.println("ERROR: Microfono I2S");
    return false;
  }
  for (int i = 0; i < 20; ++i) {
    if (mic.readBytes((char*)entrada, sizeof(entrada)) != sizeof(entrada)) {
      mic.end();
      microListo = false;
      Serial.println("ERROR: Inicio microfono");
      return false;
    }
  }
  return true;
}

void detenerMicrofono() {
  if (microListo) mic.end();
  microListo = false;
  nivel.store(0);
}

void cambiarSilencio(bool reproduciendo) {
  bool nuevo = !silenciado.load();
  silenciado.store(nuevo);
  if (nuevo) {
    if (origen != NINGUNO) {
      origen = NINGUNO;
      grabadas = 0; // Cancel active recording when muted.
    }
    detenerMicrofono();
    Serial.println("MICROFONO SILENCIADO");
    if (!reproduciendo) estadoReposo();
  } else {
    Serial.println("MICROFONO ACTIVADO");
    if (!reproduciendo) {
      iniciarMicrofono();
      estadoReposo();
    }
  }
}

void botonesDurantePlayback() {
  hablar.actualizar(); // Ignore talk while the speaker is active.
  if (mute.actualizar() == -1) cambiarSilencio(true);
}

bool iniciarParlante() {
  amp.setPins(AMP_BCLK, AMP_LRC, AMP_DIN);
  return amp.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_16BIT,
                   I2S_SLOT_MODE_STEREO);
}

bool enviarBloque(size_t frames) {
  size_t bytes = frames * 2 * sizeof(int16_t);
  return amp.write((uint8_t*)salida, bytes) == bytes;
}

void detenerParlante() {
  memset(salida, 0, sizeof(salida));
  for (int i = 0; i < 20; ++i) {
    botonesDurantePlayback();
    if (!enviarBloque(BLOQUE)) break;
  }
  amp.end();
  estadoReposo();
  iniciarMicrofono(); // Does nothing if muted.
}

void reproducirAudio(bool tono) {
  if (!tono && (!grabacion || !grabadas)) {
    Serial.println("No hay audio grabado");
    return;
  }
  detenerMicrofono();
  if (!iniciarParlante()) {
    Serial.println("ERROR: Amplificador I2S");
    iniciarMicrofono();
    estadoReposo();
    return;
  }
  estado.store(HABLANDO);
  Serial.println(tono ? "Probando parlante..." : "SOFIA REPRODUCIENDO...");
  size_t total = tono ? RATE / 2 : grabadas;
  for (size_t pos = 0; pos < total; pos += BLOQUE) {
    botonesDurantePlayback();
    size_t n = min(BLOQUE, total - pos);
    double cuadrados = 0;
    for (size_t i = 0; i < n; ++i) {
      int16_t v = tono
        ? (int16_t)(2000 * sinf(2.0f * PI * 440 * (pos + i) / RATE))
        : (int16_t)constrain(grabacion[pos + i] * VOLUMEN, -32768.0f, 32767.0f);
      salida[2*i] = salida[2*i+1] = v;
      cuadrados += (double)v * v;
    }
    nivel.store((int)sqrt(cuadrados / n));
    if (!enviarBloque(n)) {
      Serial.println("ERROR: Reproduccion");
      break;
    }
  }
  detenerParlante();
  Serial.println("SOFIA LISTA");
}

uint32_t checksum(const uint8_t* data, size_t n) {
  uint32_t crc = 0xffffffff;
  for (size_t i = 0; i < n; ++i) {
    crc ^= data[i];
    for (int j = 0; j < 8; ++j)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
  }
  return ~crc;
}

void exportarAudio() {
  detenerMicrofono();
  size_t bytes = grabadas * sizeof(int16_t);
  const uint8_t* datos = (const uint8_t*)grabacion;
  Serial.printf("AUDIO %u %08lx\n", (unsigned)bytes,
                (unsigned long)checksum(datos, bytes));
  size_t pos = 0;
  while (pos < bytes) {
    size_t enviados = Serial.write(datos + pos, min((size_t)1024, bytes - pos));
    if (!enviados) break;
    pos += enviados;
  }
  Serial.flush();
  estadoReposo();
  iniciarMicrofono();
}

void comenzarGrabacion(Origen nuevo) {
  if (origen != NINGUNO || silenciado.load()) {
    Serial.println("Microfono silenciado u ocupado");
    return;
  }
  if (!grabacion || (nuevo != BOTON && capacidad < DIAGNOSTICO)) {
    Serial.println("ERROR: Memoria insuficiente");
    return;
  }
  if (!iniciarMicrofono()) return;
  grabadas = 0;
  origen = nuevo;
  estado.store(ESCUCHANDO);
  Serial.println(nuevo == BOTON ? "SOFIA ESCUCHANDO..." :
                "GRABANDO 5 segundos. Habla ahora.");
}

void finalizarGrabacion() {
  Origen anterior = origen;
  origen = NINGUNO;
  Serial.printf("Duracion: %.2f segundos\n", (double)grabadas / RATE);
  if (grabadas < RATE / 10) {
    grabadas = 0;
    estadoReposo();
    Serial.println("Grabacion demasiado corta");
    return;
  }
  if (anterior == SERIAL_WAV) exportarAudio();
  else reproducirAudio(false);
}

void leerMicrofono() {
  if (!microListo) { delay(10); return; }
  size_t bytes = mic.readBytes((char*)entrada, sizeof(entrada));
  if (bytes == 0 || bytes % 8 != 0) {
    if (origen != NINGUNO) {
      origen = NINGUNO;
      grabadas = 0;
      Serial.println("ERROR: Captura I2S");
      estadoReposo();
    }
    delay(1);
    return;
  }
  double suma = 0, cuadrados = 0;
  size_t total = bytes / 8;
  size_t limite = origen == BOTON ? capacidad : DIAGNOSTICO;
  for (size_t i = 0; i < total; ++i) {
    int16_t v = (int16_t)(entrada[i*2] >> 16);
    suma += v;
    cuadrados += (double)v * v;
    if (origen != NINGUNO && grabadas < limite)
      grabacion[grabadas++] = v;
  }
  double media = suma / total;
  nivel.store((int)sqrt(max(0.0, cuadrados / total - media * media)));

  if (origen == BOTON && grabadas >= capacidad) {
    if (estado.load() != MEMORIA_LLENA) {
      estado.store(MEMORIA_LLENA);
      Serial.println("Memoria llena. Suelta el boton para reproducir.");
    }
  } else if (origen != NINGUNO && origen != BOTON && grabadas >= DIAGNOSTICO) {
    finalizarGrabacion();
  }
}

void procesarComandos() {
  if (origen != NINGUNO) return;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'r' || c == 'R') comenzarGrabacion(SERIAL_PLAY);
    else if (c == 'w' || c == 'W') comenzarGrabacion(SERIAL_WAV);
    else if (c == 'p' || c == 'P') reproducirAudio(false);
    else if (c == 't' || c == 'T') reproducirAudio(true);
    else if (c == 'm' || c == 'M') cambiarSilencio(false);
    if (origen != NINGUNO) return;
  }
}

void tareaAudio(void*) {
  iniciarMicrofono();
  while (true) {
    if (mute.actualizar() == -1) cambiarSilencio(false);
    int pulsacion = hablar.actualizar();
    if (pulsacion == -1) comenzarGrabacion(BOTON);
    if (pulsacion == 1 && origen == BOTON) finalizarGrabacion();
    procesarComandos();
    leerMicrofono();
  }
}

// ==================== FACE AND RGB ====================
void sonrisa(int y) {
  display.drawLine(56, y, 59, y+2, SSD1306_WHITE);
  display.drawLine(59, y+2, 68, y+2, SSD1306_WHITE);
  display.drawLine(68, y+2, 71, y, SSD1306_WHITE);
}

void dibujarOreja(int x, int y, int intensidad) {
  // Outline and a small animated sound wave.
  display.drawRoundRect(x+3, y, 9, 13, 4, SSD1306_WHITE);
  display.drawLine(x+6, y+12, x+6, y+15, SSD1306_WHITE);
  display.drawLine(x+6, y+15, x+10, y+15, SSD1306_WHITE);
  display.drawLine(x+6, y+4, x+9, y+4, SSD1306_WHITE);
  display.drawLine(x+9, y+4, x+9, y+8, SSD1306_WHITE);
  display.drawLine(x+9, y+8, x+7, y+9, SSD1306_WHITE);
  if (intensidad > 40 || (millis()/250)%2) {
    display.drawLine(x, y+3, x-2, y+6, SSD1306_WHITE);
    display.drawLine(x-2, y+6, x, y+9, SSD1306_WHITE);
  }
}

void animarRostro() {
  static unsigned long anterior = 0;
  static int colorAnterior = -1;
  unsigned long ahora = millis();
  if (ahora - anterior < 50) return;
  anterior = ahora;
  int e = estado.load();
  int sonido = nivel.load();
  bool m = silenciado.load();
  int color = m ? SILENCIO : e;
  if (color != colorAnterior) {
    switch (color) {
      case ESCUCHANDO: rgbLedWrite(RGB_PIN, 0, 0, 40); break;
      case HABLANDO: rgbLedWrite(RGB_PIN, 0, 40, 0); break;
      case SILENCIO: rgbLedWrite(RGB_PIN, 40, 40, 0); break;
      case MEMORIA_LLENA: rgbLedWrite(RGB_PIN, 40, 12, 0); break;
      default: rgbLedWrite(RGB_PIN, 40, 0, 0); break;
    }
    colorAnterior = color;
  }

  display.clearDisplay();
  int mirada = (int)(sinf(ahora/700.0f)*10);
  if (e == SILENCIO) {
    display.fillRoundRect(34, 12, 20, 3, 1, SSD1306_WHITE);
    display.fillRoundRect(74, 12, 20, 3, 1, SSD1306_WHITE);
    display.drawLine(57, 25, 70, 25, SSD1306_WHITE);
    display.drawRoundRect(109, 5, 7, 12, 3, SSD1306_WHITE);
    display.drawLine(112, 17, 112, 20, SSD1306_WHITE);
    display.drawLine(106, 4, 119, 21, SSD1306_WHITE);
  } else if (e == ESCUCHANDO || e == MEMORIA_LLENA) {
    // Wide attentive eyes, leaning towards the ear.
    display.fillRoundRect(38, 4, 19, 20, 4, SSD1306_WHITE);
    display.fillRoundRect(76, 2, 19, 22, 4, SSD1306_WHITE);
    display.drawCircle(64, 26, 2, SSD1306_WHITE);
    dibujarOreja(109, 5, sonido);
    if (e == MEMORIA_LLENA) display.fillRect(3, 4, 3, 20, SSD1306_WHITE);
  } else if (e == HABLANDO) {
    display.fillRoundRect(34 + mirada/3, 5, 20, 17, 4, SSD1306_WHITE);
    display.fillRoundRect(74 + mirada/3, 5, 20, 17, 4, SSD1306_WHITE);
    int boca = constrain(sonido/350, 1, 7);
    display.fillRoundRect(59, 25-boca/2, 10, boca, 2, SSD1306_WHITE);
  } else {
    int altura = ahora % 4000 > 3800 ? 3 : 18;
    int y = 12 - altura/2;
    display.fillRoundRect(34+mirada, y, 20, altura, 4, SSD1306_WHITE);
    display.fillRoundRect(74+mirada, y, 20, altura, 4, SSD1306_WHITE);
    sonrisa(25);
  }
  int barra = (m && e != HABLANDO) ? 0 : constrain(sonido/5, 0, 128);
  display.fillRect(0, 30, barra, 2, SSD1306_WHITE);
  display.display();
}

void setup() {
  Serial.begin(115200);
  hablar.iniciar();
  mute.iniciar();
  rgbLedWrite(RGB_PIN, 40, 0, 0);
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C, true, false)) {
    Serial.println("ERROR: OLED");
    while (true) delay(1000);
  }
  display.setRotation(2);
  display.clearDisplay();
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(32, 8);
  display.println("SOFIA");
  display.display();
  delay(1500);
  reservarAudio();
  if (xTaskCreatePinnedToCore(tareaAudio, "sofia_audio", 6144,
                             nullptr, 2, nullptr, 0) != pdPASS) {
    Serial.println("ERROR: Tarea de audio");
    while (true) delay(1000);
  }
  Serial.println("SOFIA LISTA. GPIO4=hablar, GPIO14=silencio");
  Serial.println("r=prueba, p=repetir, t=tono, w=WAV, m=silencio");
}

void loop() {
  animarRostro();
  delay(1);
}
