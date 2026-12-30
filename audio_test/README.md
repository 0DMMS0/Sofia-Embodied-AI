# Audio test

Standalone microphone and MAX98357A speaker test. OLED is not initialized.
The existing voice_loopback sketch is untouched.

| Device | Signal | ESP32-S3 |
| --- | --- | --- |
| Mic | VDD | 3V3 |
| Mic | GND / L/R | Common GND |
| Mic | SCK / WS / SD | 10 / 16 / 12 |
| MAX98357A | VIN / GND | 5V / Common GND |
| MAX98357A | BCLK / LRC / DIN | 5 / 6 / 7 |

The microphone and amplifier are opened for recording and playback separately.
At 115200 baud in Serial Monitor, send t (test tone), r (record five seconds and
play), or p (repeat). Playback is attenuated to 50%; no record gain or filters.

To export a new recording, close Serial Monitor and run from the repository root:

```powershell
py -m pip install pyserial
py audio_test/recibir_audio.py --port COM4
```

The matching sketch sends unmodified PCM16 at 16 kHz, with a CRC32 check.
The script writes sofia_test.wav in the current working directory.

samples/sofia_test.wav is the original third diagnostic recording, taken after
moving the microphone ground connection. It has 80,000 samples, only 6 exact
zero values and no long zero runs. It predates this standalone sketch.
