"""Tests for tools/audio.py (native helper) on synthetic WAVs: resampling, payload header,
IMA ADPCM round trip through the engine's block decoder.

Run: ./bin/python -I tests/test_audio.py
"""
import io
import math
import os
import struct
import sys
import wave

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import audio  # noqa: E402

fails = 0


def check(cond, msg):
    global fails
    if not cond:
        fails += 1
        print("FAIL:", msg)


def make_wav(rate, channels, seconds, freq):
    n = int(rate * seconds)
    frames = bytearray()
    for i in range(n):
        v = int(12000 * math.sin(2 * math.pi * freq * i / rate))
        for c in range(channels):
            frames += struct.pack("<h", v if c == 0 else v // 2)
    b = io.BytesIO()
    with wave.open(b, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(frames))
    return b.getvalue(), n


def header(p):
    magic, ver, _, codec, ch, rate, frames, bf, bb, off, _ = struct.unpack("<4sBBBBIIIIII", p[:32])
    return magic, ver, codec, ch, rate, frames, bf, bb, off


# Sound effect: stereo 44.1 kHz -> mono 22.05 kHz PCM16.
wav, n = make_wav(44100, 2, 0.5, 440)
p = audio.convert(wav, True, 22050, audio.SOUND)
magic, ver, codec, ch, rate, frames, bf, bb, off = header(p)
check(magic == b"FSND" and ver == 1 and codec == 0 and ch == 1 and rate == 22050 and off == 32, "sound header")
check(abs(frames - n // 2) <= 1 and len(p) == 32 + frames * 2, f"sound frames {frames} vs {n // 2}")
pcm = struct.unpack(f"<{frames}h", p[32:32 + frames * 2])
peak = max(abs(x) for x in pcm[100:-100])
check(8000 < peak < 10000, f"downmixed 440 Hz peak {peak} (expect ~9000)")

# 44.1 kHz target: no resampling, same length.
p = audio.convert(wav, True, 44100, audio.SOUND)
check(header(p)[5] == n, "no resample at 44100")

# Music: stereo IMA ADPCM; decode the first block with the engine decoder and compare.
wav, n = make_wav(22050, 2, 1.0, 300)
p = audio.convert(wav, True, 22050, audio.MUSIC)
magic, ver, codec, ch, rate, frames, bf, bb, off = header(p)
check(codec == 1 and ch == 2 and frames == n and bf == audio.BLOCK_FRAMES, "music header")
check(bb == 2 * (4 + bf // 2) and len(p) == 32 + ((n + bf - 1) // bf) * bb, "music block size")
dec = audio.decode_block(p[32:32 + bb], 2, bf)
err = 0.0
sig = 0.0
for i in range(bf):
    ref = int(12000 * math.sin(2 * math.pi * 300 * i / 22050))
    err += (dec[i * 2] - ref) ** 2
    sig += ref * ref
    check(abs(dec[i * 2 + 1] - ref // 2) < 1500, f"right channel sample {i}") if i % 97 == 0 else None
snr = 10 * math.log10(sig / max(err, 1))
check(snr > 25, f"ADPCM SNR {snr:.1f} dB")

print("audio tests:", "OK" if fails == 0 else f"{fails} FAILED")
sys.exit(1 if fails else 0)
