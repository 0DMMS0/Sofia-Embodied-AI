# Sofia — Embodied AI

Sofia is a personal project exploring how a conversational AI assistant can interact with the physical world through embedded hardware. I'm building the device from scratch around an ESP32-S3, starting with an animated face and digital audio before connecting it to a locally hosted AI backend.

The current prototype displays animated eyes, plays test tones and measures microphone input in real time.

## Hardware

- ESP32-S3 N16R8
- SSD1306 OLED (128 × 32, I2C)
- MAX98357A I2S amplifier and speaker
- Digital I2S microphone
- Breadboards and jumper wires

## Wiring

| Device | Signal | ESP32-S3 pin |
| --- | --- | --- |
| OLED | SDA | GPIO 8 |
| OLED | SCL | GPIO 9 |
| Amplifier | BCLK | GPIO 5 |
| Amplifier | LRC | GPIO 6 |
| Amplifier | DIN | GPIO 7 |
| Microphone | SCK | GPIO 10 |
| Microphone | WS | GPIO 16 |
| Microphone | SD | GPIO 12 |

The OLED and microphone use 3.3 V. The amplifier uses the verified 5 V supply. All modules share ground. The microphone's L/R pin is connected to ground to select the left channel.

## Running the firmware

Open `ojos_parlante_micro/ojos_parlante_micro.ino` in Arduino IDE, select ESP32S3 Dev Module and install Adafruit GFX and Adafruit SSD1306 through Library Manager. The Arduino ESP32 board package provides Wire and ESP_I2S.

Upload the sketch and open Serial Plotter at 115200 baud to see microphone levels. The OLED displays an animated face and a sound-level indicator.

## Voice loopback (experimental)

Open `voice_loopback/voice_loopback.ino` and use the Arduino Serial Monitor at 115200 baud. Send `r` to record five seconds of mono audio and automatically play it back, or `p` to replay the last recording. The sketch uses 160 KB of RAM for the recording and retains the original facial animation. Recordings stay in volatile memory and are not transmitted or saved to disk.

Hardware validation of this new sketch is pending.

## Next steps

- Record and play back short voice samples.
- Reduce background noise and detect speech.
- Send audio over Wi-Fi to a FastAPI backend.
- Integrate speech recognition, text-to-speech and a local LLM through Ollama.
- Move from the breadboard prototype to a permanent hardware assembly.

This repository tracks the firmware, hardware experiments and integration decisions as the project develops. The conversational AI backend is not yet connected to the device.
