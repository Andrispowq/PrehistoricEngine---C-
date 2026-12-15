"""Rebuild the original practice cues using only Python's standard library."""
import math
import random
import struct
import wave
from pathlib import Path

directory = Path(__file__).resolve().parents[1] / "res" / "sounds"
directory.mkdir(parents=True, exist_ok=True)
rate = 24000
rng = random.Random(303)


def cue(name, length, frequency, sweep, grit, decay, overtone=1.5):
    samples = []
    noise = phase = 0
    for i in range(round(length * rate)):
        t = i / rate
        phase += math.tau * (frequency + sweep * math.exp(-28 * t)) / rate
        noise += (rng.uniform(-1, 1) - noise) * min(1, frequency / 900 + .12)
        signal = math.sin(phase) + .36 * math.sin(phase * overtone)
        signal += noise * grit * math.exp(-18 * t)
        envelope = min(1, t * 1200, (length - t) * 100) * math.exp(-decay * t)
        samples.append(round(26000 * math.tanh(signal * envelope * .74)))
    with wave.open(str(directory / (name + ".wav")), "wb") as stream:
        stream.setparams((1, 2, rate, 0, "NONE", ""))
        stream.writeframes(struct.pack("<%dh" % len(samples), *samples))


cue("pulse", .34, 86, 830, 2, 15, 2.03)
cue("empty", .084, 230, -105, .6, 40)
cue("lift", .21, 470, -330, 1.4, 17)
cue("charge", .49, 720, -660, .14, 6, 1.01)
cue("lock", .14, 190, 1220, 3, 32)
cue("confirm", .21, 1320, -180, .04, 16, 1.25)
cue("land", .27, 62, 47, 5, 17)
cue("step", .17, 100, 120, 6, 27)
cue("Concrete", .18, 164, 330, 7, 29)
cue("Metal", .39, 1520, 12, 2, 12, 1.72)
cue("Wood", .22, 385, 50, 1.4, 24, 1.37)
cue("Glass", .46, 2470, 54, .7, 10, 1.43)
cue("Target", .31, 660, -255, .33, 13, 2)
