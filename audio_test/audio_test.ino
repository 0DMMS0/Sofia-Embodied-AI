#include <ESP_I2S.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

constexpr int RATE = 16000;
constexpr size_t SAMPLES = RATE * 5;
constexpr size_t BLOCK = 256;
constexpr int MIC_SCK = 10, MIC_WS = 16, MIC_SD = 12;
constexpr int AMP_BCLK = 5, AMP_LRC = 6, AMP_DIN = 7;

I2SClass mic, amp;
int16_t *recording = nullptr;
size_t recorded = 0;
int32_t input[BLOCK * 2];
int16_t output[BLOCK * 2];

bool recordAudio() {
  recorded = 0;
  if (!recording) return false;
  mic.setPins(MIC_SCK, MIC_WS, -1, MIC_SD);
  if (!mic.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_32BIT,
                 I2S_SLOT_MODE_STEREO)) {
    Serial.println("ERROR: I2S microfono");
    return false;
  }
  // Discard initial samples while the microphone settles.
  for (int i = 0; i < 20; i++) {
    if (mic.readBytes((char*)input, sizeof(input)) != sizeof(input)) {
      mic.end();
      Serial.println("ERROR: inicio de captura");
      return false;
    }
  }
  Serial.println("GRABANDO 5 segundos. Habla ahora.");
  while (recorded < SAMPLES) {
    size_t bytes = mic.readBytes((char*)input, sizeof(input));
    if (bytes == 0 || bytes % 8 != 0) {
      mic.end();
      recorded = 0;
      Serial.println("ERROR: lectura I2S");
      return false;
    }
    for (size_t i = 0; i < bytes / 4 && recorded < SAMPLES; i += 2) {
      // L/R is grounded: left channel, signed top 16 bits.
      recording[recorded++] = (int16_t)(input[i] >> 16);
    }
  }
  mic.end();
  Serial.println("Grabacion completa.");
  return true;
}

bool startAmp() {
  amp.setPins(AMP_BCLK, AMP_LRC, AMP_DIN);
  if (!amp.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_16BIT,
                 I2S_SLOT_MODE_STEREO)) {
    Serial.println("ERROR: I2S amplificador");
    return false;
  }
  return true;
}

bool sendBlock(size_t frames) {
  const size_t bytes = frames * 2 * sizeof(int16_t);
  return amp.write((uint8_t*)output, bytes) == bytes;
}

void stopAmp() {
  memset(output, 0, sizeof(output));
  for (int i = 0; i < 20; i++) {
    if (!sendBlock(BLOCK)) break;
  }
  amp.end();
}

void playAudio() {
  if (!recorded) {
    Serial.println("No hay audio grabado.");
    return;
  }
  if (!startAmp()) return;
  Serial.println("Reproduciendo...");
  // Attenuate to 50% for a conservative initial speaker volume.
  for (size_t pos = 0; pos < recorded; pos += BLOCK) {
    size_t n = min(BLOCK, recorded - pos);
    for (size_t i = 0; i < n; i++) {
      int16_t v = recording[pos + i] / 2;
      output[2*i] = output[2*i+1] = v;
    }
    if (!sendBlock(n)) {
      Serial.println("ERROR: escritura I2S");
      break;
    }
  }
  stopAmp();
}

void testTone() {
  if (!startAmp()) return;
  for (size_t b = 0; b < 32; b++) {
    for (size_t i = 0; i < BLOCK; i++) {
      int16_t v = 2000 * sinf(2 * PI * 440 * (b * BLOCK + i) / RATE);
      output[2*i] = output[2*i+1] = v;
    }
    if (!sendBlock(BLOCK)) break;
  }
  stopAmp();
}

uint32_t checksum(const uint8_t *data, size_t n) {
  uint32_t crc = 0xffffffff;
  for (size_t i = 0; i < n; i++) {
    crc ^= data[i];
    for (int j = 0; j < 8; j++) {
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
    }
  }
  return ~crc;
}

void exportAudio() {
  const size_t bytes = recorded * sizeof(int16_t);
  const uint8_t *data = (const uint8_t*)recording;
  Serial.printf("AUDIO %u %08lx\n", (unsigned)bytes,
                (unsigned long)checksum(data, bytes));
  size_t offset = 0;
  while (offset < bytes) {
    size_t n = min((size_t)1024, bytes - offset);
    size_t sent = Serial.write(data + offset, n);
    if (!sent) break;
    offset += sent;
  }
  Serial.flush();
}

void menu() {
  Serial.println("Listo. r=grabar y reproducir, p=repetir, t=tono, w=grabar WAV.");
}

void setup() {
  Serial.begin(115200);
  recording = (int16_t*)heap_caps_malloc(SAMPLES * sizeof(int16_t),
                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!recording) recording = (int16_t*)heap_caps_malloc(
                SAMPLES * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!recording) Serial.println("ERROR: memoria insuficiente");
  menu();
}

void loop() {
  if (!Serial.available()) { delay(10); return; }
  switch (Serial.read()) {
    case 'r': case 'R':
      if (recordAudio()) playAudio();
      break;
    case 'p': case 'P': playAudio(); break;
    case 't': case 'T': testTone(); break;
    case 'w': case 'W':
      if (recordAudio()) exportAudio();
      break;
    default: return;
  }
  menu();
}
