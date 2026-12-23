#!/usr/bin/env python3
"""Generates Cairn's one sound sample, the singing bowl (resources/sfx/bowl.raw).

It is struck when the app opens, when a session is done, for a badge and for
the daily reminder. Everything else Cairn plays -- the music of a session, the
small cues -- is worked out on the watch itself (src/c/music.c).

The bowl is computed, not recorded, so there is nothing to license; rerun after
changing it. Its pitch is A4: a watch speaker barely moves air below ~400 Hz.
One second of it takes 16 KB on the watch, so the ring is a loop.

Output: mono, signed 8-bit PCM at 16 kHz.

    python3 tools/gen_sfx.py            # writes resources/sfx/bowl.raw
    python3 tools/gen_sfx.py --wav DIR  # also writes a .wav preview to DIR
"""
import argparse
import math
import os
import struct
import wave

RATE = 16000
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'resources', 'sfx')


STRIKE = 0.5      # seconds: the strike, and the loop that carries its ring


def bowl():
    """A singing bowl: a strike, followed by the half second of ringing that the
    watch repeats, ever softer, for as long as the bowl should sing (sfx.c).

    The partials are inharmonic, as a bowl's modes are, and each is a pair two
    cycles a second apart, which is the slow wah-wah of a real bowl. Every
    frequency is a multiple of 2 Hz, so half a second holds a whole number of
    cycles of all of them: the ring loops without a seam, and starts exactly
    where the strike leaves off. Only the two lowest partials live that long."""
    modes = [  # Hz, level, decay s
        (440, 1.00, 2.0),
        (1192, 0.42, 0.45),
        (2252, 0.20, 0.13),
        (3524, 0.08, 0.06),
    ]

    def tone(f, t):
        return math.sin(2 * math.pi * f * t) + 0.65 * math.sin(2 * math.pi * (f + 2) * t)

    n = int(RATE * STRIKE)
    out = []
    for i in range(n):
        t = i / RATE
        att = 0.5 - 0.5 * math.cos(math.pi * min(1.0, t / 0.008))
        out.append(att * sum(level * math.exp(-t / tau) * tone(f, t) for f, level, tau in modes))
    ring = [(f, level * math.exp(-STRIKE / tau)) for f, level, tau in modes[:2]]
    out += [sum(level * tone(f, i / RATE) for f, level in ring) for i in range(n)]
    return out


def to_pcm8(samples, top=120):
    """Normalised so the loudest sample hits `top` (of 127)."""
    peak = max(abs(s) for s in samples) or 1.0
    return b''.join(struct.pack('b', max(-127, min(127, int(round(s / peak * top)))))
                    for s in samples)


def write_wav(path, pcm8):
    """Preview from the 8-bit data itself, so the grain you hear is the real one.
    Padded with silence: players that wake the audio device clip the first few
    hundred ms, which swallows a cue that starts by fading in."""
    pad = b'\0\0' * (RATE // 2)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(pad + b''.join(struct.pack('<h', v * 250)
                               for v in struct.unpack('%db' % len(pcm8), pcm8)) + pad)


# name: (generator, peak level)
SOUNDS = {
    'bowl': (bowl, 118),
}

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--wav', help='also write .wav previews to this directory')
    args = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    for name, (fn, top) in SOUNDS.items():
        pcm = to_pcm8(fn(), top)
        with open(os.path.join(OUT, name + '.raw'), 'wb') as f:
            f.write(pcm)
        if args.wav:
            write_wav(os.path.join(args.wav, name + '.wav'), pcm)
        print('%-11s %5d bytes' % (name, len(pcm)))
