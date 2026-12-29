#!/usr/bin/env python3
"""Tidies voice clips for the cockpit: trims leading and trailing silence to short margins and brings every clip to the
same peak level, so callouts start promptly and none sounds quieter than another. 16-bit PCM WAV in, the same out.
--tempo X also speeds the speech up by X without changing its pitch (WSOLA: overlapped 30 ms frames, each shifted up
to 8 ms to line up with the last), for TTS models that have no speed setting.

    tools/voice_tidy.py [--tempo 1.15] assets/voice/*.wav
"""
import array
import math
import sys
import wave

PEAK = 10 ** (-3 / 20)      # -3 dBFS: headroom for the game's intercom filter
LEAD, TAIL = 0.02, 0.12     # s of margin kept before the first and after the last sound
GATE = 0.03                 # "sound" is anything above 3% of the clip's peak


def stretch(x, sr, rate):
    """Mono samples x played `rate` times faster, same pitch."""
    n = int(0.030 * sr)
    hop, tol = n // 2, int(0.008 * sr)
    win = [0.5 - 0.5 * math.cos(2 * math.pi * i / n) for i in range(n)]
    x = list(x) + [0] * (2 * n + tol)
    out = [0.0] * (int(len(x) / rate) + 2 * n)
    norm = [0.0] * len(out)
    prev, k = 0, 0
    while True:
        target = int(k * hop * rate)
        if target + n + tol >= len(x):
            break
        best = 0
        if k:
            ref, bc = x[prev + hop: prev + hop + n: 4], -1e300
            for d in range(-tol, tol + 1, 2):
                if target + d >= 0:
                    c = sum(a * b for a, b in zip(ref, x[target + d: target + d + n: 4]))
                    if c > bc:
                        bc, best = c, d
        s = max(0, target + best)
        prev, o = s, k * hop
        for i in range(n):
            out[o + i] += x[s + i] * win[i]
            norm[o + i] += win[i]
        k += 1
    return array.array("h", (max(-32768, min(32767, int(v / w))) if w > 1e-3 else 0 for v, w in zip(out, norm)))


def tidy(path, tempo=1.0):
    with wave.open(path) as w:
        if w.getsampwidth() != 2:
            sys.exit(f"{path}: needs 16-bit PCM")
        ch, rate = w.getnchannels(), w.getframerate()
        a = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder == "big":
        a.byteswap()
    if tempo != 1.0:
        if ch != 1:
            sys.exit(f"{path}: --tempo needs mono")
        a = stretch(a, rate, tempo)
    peak = max((abs(x) for x in a), default=0)
    if peak == 0:
        return
    loud = [i for i, x in enumerate(a) if abs(x) > GATE * peak]
    first = max(0, loud[0] // ch - int(LEAD * rate)) * ch
    last = min(len(a) // ch, loud[-1] // ch + 1 + int(TAIL * rate)) * ch
    g = PEAK * 32767 / peak
    out = array.array("h", (max(-32768, min(32767, round(x * g))) for x in a[first:last]))
    if sys.byteorder == "big":
        out.byteswap()
    with wave.open(path, "wb") as w:
        w.setnchannels(ch)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(out.tobytes())


if __name__ == "__main__":
    args, tempo = sys.argv[1:], 1.0
    if args[:1] == ["--tempo"]:
        tempo, args = float(args[1]), args[2:]
    for p in args:
        tidy(p, tempo)
