#!/usr/bin/env python3
"""Makes sounds/chime.wav, the end-of-timer sound: two low, soft notes. Raise ATTACK or lower NOTES to soften it."""
import math, struct, wave
from pathlib import Path

RATE, LENGTH, ATTACK, PEAK = 44100, 2.4, 0.03, 0.35
NOTES = [(0.0, 329.63), (0.32, 440.0)]  # start in seconds, pitch in Hz
OVERTONES = [(1, 1.0, 0.55), (2, 0.12, 0.25)]  # multiple, loudness, fade time

samples = []
for i in range(int(RATE * LENGTH)):
    t, v = i / RATE, 0.0
    for start, pitch in NOTES:
        s = t - start
        if s < 0: continue
        rise = 0.5 - 0.5 * math.cos(math.pi * min(1, s / ATTACK))
        v += rise * sum(a * math.exp(-s / fade) * math.sin(2 * math.pi * pitch * m * s) for m, a, fade in OVERTONES)
    samples.append(v * min(1, (LENGTH - t) / 0.2))
top = max(map(abs, samples))
with wave.open(str(Path(__file__).parent.parent / "sounds/chime.wav"), "wb") as f:
    f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE)
    f.writeframes(b"".join(struct.pack("<h", int(v / top * PEAK * 32767)) for v in samples))
