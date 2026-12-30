# Sofia — Embodied AI

Sofia is a personal project exploring how a conversational AI assistant can interact with the physical world through embedded hardware. I'm building the device from scratch around an ESP32-S3, starting with an animated face and digital audio before connecting it to a locally hosted AI backend.

The current prototype displays animated eyes and a live sound-level bar, records voice with a physical push-to-talk button, and plays it back through the speaker. The integrated push-to-talk prototype has been tested on hardware.

## Hardware

- ESP32-S3 N16R8
- SSD1306 OLED (128 × 32, I2C)
- MAX98357A I2S amplifier and speaker
- Digital I2S microphone
- Two momentary push buttons (talk and mute)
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
| Push-to-talk button | Contact 1 | GPIO 4 |
| Push-to-talk button | Contact 2 | GND |
| Mute button | Contact 1 | GPIO 14 |
| Mute button | Contact 2 | GND |
| Onboard RGB LED | Data | GPIO 48 |

The OLED and microphone use 3.3 V. The amplifier uses the verified 5 V supply. All modules share ground. The microphone's L/R pin is connected to ground to select the left channel.

## Latest firmware (interactive)

Open [sofia_interactive/sofia_interactive.ino](sofia_interactive/sofia_interactive.ino) in Arduino IDE. Hold GPIO4 to record and release to play. There is no fixed five-second limit for the button: recordings are bounded by available RAM. The firmware prints the maximum capacity at startup and waits for release if memory fills. Enable PSRAM in the board settings for longer recordings. GPIO14 toggles microphone capture off/on and cancels an in-progress recording when muted. This is a software mute, not a physical power disconnect.

The RGB LED is red in standby, blue while recording, green while playing, yellow while muted and orange if recording memory fills (mute takes priority). The OLED shows a smile, attentive eyes with an animated ear, a speaking mouth and a muted expression. The display stays rotated 180 degrees.

Serial commands: `r` (five-second diagnostic recording and playback), `p` (repeat), `t` (tone), `m` (toggle mute). The `w` export stays at five seconds for compatibility with `audio_test/recibir_audio.py` and its CRC32 check. Close Serial Monitor before running that script. The physical repeat button is still planned.

The interactive firmware is pending hardware validation. The earlier tested push-to-talk sketch is retained unchanged.

## Previous tested firmware

Open [sofia_push_to_talk/sofia_push_to_talk.ino](sofia_push_to_talk/sofia_push_to_talk.ino) in Arduino IDE, select ESP32S3 Dev Module and install Adafruit GFX and Adafruit SSD1306 through Library Manager. The Arduino ESP32 board package provides Wire and ESP_I2S.

Hold the button to record, then release it to play back the recording. Capture is limited to five seconds. The button uses the internal pull-up and requires no external resistor. The OLED is rotated 180 degrees to match the physical mounting, with the original eye animation and sound-level bar.

Serial Monitor at 115200 baud also supports `r` (record and play), `p` (repeat), and `t` (test tone). Close Serial Monitor and run `py audio_test/recibir_audio.py --port COM4` to export a five-second WAV with CRC32 checking.

## Voice loopback (experimental)

Open `voice_loopback/voice_loopback.ino` and use the Arduino Serial Monitor at 115200 baud. Send `r` to record five seconds of mono audio and automatically play it back, or `p` to replay the last recording. The sketch uses 160 KB of RAM for the recording and retains the original facial animation. Recordings stay in volatile memory and are not transmitted or saved to disk.

The earlier serial-only sketch is retained for comparison; use the earlier push-to-talk firmware as the hardware-tested fallback.

## Roadmap

| Stage | Status |
| --- | --- |
| ESP32-S3, OLED, animated eyes | Working |
| I2S microphone, amplifier and speaker | Working |
| Recording, playback and WAV export | Working |
| GPIO4 push-to-talk | Working |
| RGB idle / pressed test | Working |
| GPIO14 mute, expressive face and variable-length recording | Implemented; hardware test pending |
| Physical repeat button (GPIO11) | Planned |
| Wi-Fi and backend | Planned |
| STT, LLM, TTS, conversational memory | Planned |
| Wake word, enclosure and battery | Planned |

## Next steps

- Validate the interactive firmware and physical mute button.
- Detect speech and improve audio robustness.
- Send audio over Wi-Fi to a FastAPI backend.
- Integrate speech recognition, text-to-speech and a local LLM through Ollama.
- Move from the breadboard prototype to a permanent hardware assembly.

This repository tracks the firmware, hardware experiments and integration decisions as the project develops. The conversational AI backend is not yet connected to the device.
