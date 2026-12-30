#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP_I2S.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <atomic>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// ==================== OLED ====================
#define OLED_SDA 8
#define OLED_SCL 9
Adafruit_SSD1306 display(128, 32, &Wire, -1);
unsigned long ultimaPantalla = 0;

// ==================== PARLANTE ====================
#define AMP_BCLK 5
#define AMP_LRC  6
#define AMP_DIN  7
I2SClass amp;

// ==================== MICROFONO ====================
#define MIC_SCK 10
#define MIC_WS  16
#define MIC_SD  12
I2SClass mic;
bool microListo = false;

// ==================== BOTON ====================
#define BOTON_HABLAR 4
bool grabacionPorBoton = false;
bool estadoBoton = HIGH;
bool ultimaLecturaBoton = HIGH;
unsigned long ultimoCambioBoton = 0;
constexpr unsigned long DEBOUNCE = 30;

// ==================== AUDIO ====================
constexpr int RATE = 16000;
constexpr int SEGUNDOS_GRABACION = 5;
constexpr size_t SAMPLES = RATE * SEGUNDOS_GRABACION;
constexpr size_t BLOCK = 256;
constexpr float VOLUMEN = 1.0;
int16_t* grabacion = nullptr;
size_t muestrasGrabadas = 0;
int32_t entrada[BLOCK * 2];
int16_t salida[BLOCK * 2];
std::atomic<int> nivelSonido{0};
bool grabando = false;
bool exportar = false;

// ==================== OJOS ====================
void animarRostro() {
  if (millis() - ultimaPantalla < 50) return;
  ultimaPantalla = millis();

  int mirada = sin(millis() / 700.0) * 12;
  int ciclo = millis() % 4000;
  int altura = 22;
  if (ciclo > 3800) {
    altura = 3;
  }

  display.clearDisplay();
  int y = (32 - altura) / 2;
  display.fillRoundRect(34 + mirada, y, 20, altura, 3, SSD1306_WHITE);
  display.fillRoundRect(74 + mirada, y, 20, altura, 3, SSD1306_WHITE);
  int barra = constrain(nivelSonido.load() / 5, 0, 128);
  display.fillRect(0, 30, barra, 2, SSD1306_WHITE);
  display.display();
}

// ==================== MICROFONO ====================
bool iniciarMicrofono() {
  mic.setPins(MIC_SCK, MIC_WS, -1, MIC_SD);
  microListo = mic.begin(
    I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO
  );
  if (!microListo) {
    Serial.println("ERROR: Microfono I2S");
    return false;
  }
  // Descartar muestras iniciales
  for (int i = 0; i < 20; i++) {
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
  if (microListo) {
    mic.end();
    microListo = false;
  }
  nivelSonido.store(0);
}

// ==================== PARLANTE ====================
bool iniciarParlante() {
  amp.setPins(AMP_BCLK, AMP_LRC, AMP_DIN);
  bool listo = amp.begin(
    I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO
  );
  if (!listo) {
    Serial.println("ERROR: Amplificador I2S");
  }
  return listo;
}

void detenerParlante() {
  memset(salida, 0, sizeof(salida));
  for (int i = 0; i < 20; i++) {
    if (amp.write((uint8_t*)salida, sizeof(salida)) != sizeof(salida)) {
      break;
    }
  }
  amp.end();
  nivelSonido.store(0);
}

// ==================== REPRODUCCION ====================
void reproducirAudio() {
  if (!grabacion || muestrasGrabadas == 0) {
    Serial.println("No hay audio grabado");
    return;
  }
  detenerMicrofono();
  if (!iniciarParlante()) {
    iniciarMicrofono();
    return;
  }
  Serial.println("SOFIA REPRODUCIENDO...");
  for (size_t pos = 0; pos < muestrasGrabadas; pos += BLOCK) {
    size_t cantidad = min(BLOCK, muestrasGrabadas - pos);
    double suma = 0;
    for (size_t i = 0; i < cantidad; i++) {
      // Control de volumen con proteccion contra desbordamiento numerico
      int16_t valor = (int16_t)constrain(
        grabacion[pos + i] * VOLUMEN, -32768.0f, 32767.0f
      );
      salida[i * 2] = valor;
      salida[i * 2 + 1] = valor;
      suma += (double)valor * valor;
    }
    nivelSonido.store((int)sqrt(suma / cantidad));
    size_t bytes = cantidad * 2 * sizeof(int16_t);
    if (amp.write((uint8_t*)salida, bytes) != bytes) {
      Serial.println("ERROR: Reproduccion");
      break;
    }
  }
  detenerParlante();
  iniciarMicrofono();
  Serial.println("Reproduccion completa");
}

// ==================== TONO DE PRUEBA ====================
void probarTono() {
  detenerMicrofono();
  if (!iniciarParlante()) {
    iniciarMicrofono();
    return;
  }
  Serial.println("Probando parlante...");
  for (size_t b = 0; b < 32; b++) {
    for (size_t i = 0; i < BLOCK; i++) {
      int16_t valor = 2000 * sinf(2.0 * PI * 440 * (b * BLOCK + i) / RATE);
      salida[i * 2] = valor;
      salida[i * 2 + 1] = valor;
    }
    nivelSonido.store(1000);
    if (amp.write((uint8_t*)salida, sizeof(salida)) != sizeof(salida)) {
      Serial.println("ERROR: Tono");
      break;
    }
  }
  detenerParlante();
  iniciarMicrofono();
  Serial.println("Tono completado");
}

// ==================== CHECKSUM CRC32 ====================
uint32_t checksum(const uint8_t* datos, size_t cantidad) {
  uint32_t crc = 0xffffffff;
  for (size_t i = 0; i < cantidad; i++) {
    crc ^= datos[i];
    for (int j = 0; j < 8; j++) {
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
    }
  }
  return ~crc;
}

// ==================== EXPORTAR AUDIO ====================
void exportarAudio() {
  detenerMicrofono();
  size_t bytes = muestrasGrabadas * sizeof(int16_t);
  const uint8_t* datos = (const uint8_t*)grabacion;
  Serial.printf("AUDIO %u %08lx\n", (unsigned)bytes,
                (unsigned long)checksum(datos, bytes));
  size_t posicion = 0;
  while (posicion < bytes) {
    size_t cantidad = min((size_t)1024, bytes - posicion);
    size_t enviados = Serial.write(datos + posicion, cantidad);
    if (enviados == 0) break;
    posicion += enviados;
  }
  Serial.flush();
  iniciarMicrofono();
}

// ==================== LEER MICROFONO ====================
void leerMicrofono() {
  if (!microListo) {
    delay(10);
    return;
  }
  size_t bytes = mic.readBytes((char*)entrada, sizeof(entrada));
  if (bytes == 0 || bytes % 8 != 0) {
    if (grabando) {
      grabando = false;
      grabacionPorBoton = false;
      exportar = false;
      muestrasGrabadas = 0;
      Serial.println("ERROR: Captura I2S");
    }
    return;
  }
  double suma = 0;
  double cuadrados = 0;
  int total = 0;
  for (size_t i = 0; i < bytes / 4; i += 2) {
    // Canal izquierdo: L/R conectado a GND
    int16_t muestra = (int16_t)(entrada[i] >> 16);
    suma += muestra;
    cuadrados += (double)muestra * muestra;
    total++;
    if (grabando && muestrasGrabadas < SAMPLES) {
      grabacion[muestrasGrabadas++] = muestra;
    }
  }
  if (total == 0) return;
  double promedio = suma / total;
  double varianza = cuadrados / total - promedio * promedio;
  if (varianza < 0) varianza = 0;
  nivelSonido.store((int)sqrt(varianza));

  // Finalizacion automatica para grabaciones iniciadas por Serial
  if (grabando && !grabacionPorBoton && muestrasGrabadas >= SAMPLES) {
    grabando = false;
    Serial.println("Grabacion completa");
    if (exportar) {
      exportar = false;
      exportarAudio();
    } else {
      reproducirAudio();
    }
    Serial.println("SOFIA LISTA");
  }
}

// ==================== BOTON PUSH TO TALK ====================
void procesarBoton() {
  bool lectura = digitalRead(BOTON_HABLAR);
  if (lectura != ultimaLecturaBoton) {
    ultimoCambioBoton = millis();
    ultimaLecturaBoton = lectura;
  }
  if (millis() - ultimoCambioBoton < DEBOUNCE) return;
  if (lectura == estadoBoton) return;
  estadoBoton = lectura;

  if (estadoBoton == LOW) {
    // BOTON PRESIONADO
    if (!grabando && microListo && grabacion) {
      muestrasGrabadas = 0;
      exportar = false;
      grabacionPorBoton = true;
      grabando = true;
      Serial.println("SOFIA ESCUCHANDO...");
    }
  } else {
    // BOTON LIBERADO
    if (grabando && grabacionPorBoton) {
      grabando = false;
      grabacionPorBoton = false;
      Serial.printf("Duracion: %.2f segundos\n",
                    (float)muestrasGrabadas / RATE);

      // Ignorar pulsaciones menores a 100 ms
      if (muestrasGrabadas >= 1600) {
        reproducirAudio();
      } else {
        muestrasGrabadas = 0;
        Serial.println("Grabacion demasiado corta");
      }
      Serial.println("SOFIA LISTA");
    }
  }
}

// ==================== COMANDOS SERIAL ====================
void procesarComandos() {
  if (grabando) return;
  while (Serial.available()) {
    char comando = Serial.read();
    if (comando == 'r' || comando == 'R' ||
        comando == 'w' || comando == 'W') {
      if (!grabacion || !microListo) {
        Serial.println("ERROR: Audio no disponible");
        return;
      }
      muestrasGrabadas = 0;
      grabacionPorBoton = false;
      exportar = comando == 'w' || comando == 'W';
      grabando = true;
      Serial.printf("GRABANDO %d segundos. Habla ahora.\n",
                    SEGUNDOS_GRABACION);
      return;
    }
    if (comando == 'p' || comando == 'P') {
      reproducirAudio();
    }
    if (comando == 't' || comando == 'T') {
      probarTono();
    }
  }
}

// ==================== TAREA AUDIO ====================
void tareaAudio(void*) {
  iniciarMicrofono();
  while (true) {
    procesarBoton();
    procesarComandos();
    leerMicrofono();
  }
}

// ==================== SETUP ====================
void setup() {
  Serial.begin(115200);
  pinMode(BOTON_HABLAR, INPUT_PULLUP);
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

  grabacion = (int16_t*)heap_caps_malloc(
    SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
  );
  if (!grabacion) {
    grabacion = (int16_t*)heap_caps_malloc(
      SAMPLES * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT
    );
  }
  if (!grabacion) {
    Serial.println("ERROR: Memoria insuficiente");
  }

  BaseType_t resultado = xTaskCreatePinnedToCore(
    tareaAudio, "sofia_audio", 6144, nullptr, 2, nullptr, 0
  );
  if (resultado != pdPASS) {
    Serial.println("ERROR: Tarea de audio");
    while (true) delay(1000);
  }
  Serial.println("SOFIA INICIADA");
  Serial.println("Push to Talk activo en GPIO4");
  Serial.println("r=grabar, p=repetir, t=tono, w=WAV");
}

// ==================== LOOP ====================
void loop() {
  animarRostro();
  delay(1);
}
