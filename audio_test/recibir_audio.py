"""Capture an unmodified PCM16 WAV from audio_test.ino over serial."""
import argparse
import math
import struct
import time
import wave
import zlib
import serial

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", default="COM4")
    parser.add_argument("--output", default="sofia_test.wav")
    args = parser.parse_args()
    with serial.Serial(args.port, 115200, timeout=1) as esp:
        time.sleep(2)
        esp.reset_input_buffer()
        print("Habla durante cinco segundos...")
        esp.write(b"w")
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            line = esp.readline().strip()
            if line.startswith(b"ERROR"):
                raise RuntimeError(line.decode(errors="replace"))
            if line.startswith(b"AUDIO "):
                _, length, expected = line.split()
                length, expected = int(length), int(expected, 16)
                if length != 160000:
                    raise ValueError(f"Unexpected PCM size: {length}")
                break
            if line:
                print(line.decode(errors="replace"), flush=True)
        else:
            raise TimeoutError("No se recibio la cabecera AUDIO")
        print("Recibiendo audio...")
        data = bytearray()
        deadline = time.monotonic() + 35
        while len(data) < length and time.monotonic() < deadline:
            data.extend(esp.read(min(4096, length-len(data))))
        if len(data) != length:
            raise RuntimeError("Audio incompleto")
        if zlib.crc32(data) != expected:
            raise RuntimeError("CRC incorrecto: datos corruptos")
    with wave.open(args.output, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(16000)
        wav.writeframes(data)
    samples = struct.unpack(f"<{length//2}h", data)
    dc = sum(samples)/len(samples)
    rms = math.sqrt(sum(x*x for x in samples)/len(samples))
    print(f"Audio guardado: {args.output}")
    print(f"Pico: {max(map(abs,samples))}\nRMS: {rms:.2f}\nDC: {dc:.2f}")
    print(f"Ceros: {samples.count(0)} / {len(samples)}; CRC OK")

if __name__ == "__main__":
    main()
