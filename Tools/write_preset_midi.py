#!/usr/bin/env python3
"""Write the committed README demo phrases, Docs/audio/midi/<NN>-<slug>.mid.

The bank has eight kits, so every kit gets a demo (README G3), played on the
eight-slot device: C4 to G4 (MIDI 60 to 67) strike slots 1 to 8, so a
phrase names its strokes by slot. A stroke has no note-off in Perec; the
files carry one anyway, a sixteenth later, as a keyboard would send. NN is
the kit's program number. Every phrase is original, in the idiom of the
kit's instruments rather than a transcription. The .mid files are the
committed sources the demo renderer reads; this script only records how they
were written. Re-run it only to change a phrase on purpose, and commit the
changed .mid files on their own:

    python3 Tools/write_preset_midi.py           # write Docs/audio/midi
    python3 Tools/write_preset_midi.py --check   # the committed files match

Every file is format 0 on MIDI channel 1 at 480 PPQ, with a tempo and a track
name. Its last event falls 5.5-9.5 s in, so with the renderer's 2.5 s tail
every demo is 8-12 s long (G3c).
"""
import argparse
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
MIDI_DIR = ROOT / "Docs/audio/midi"
BANK = ROOT / "Source/DSP/PerecPresets.h"

PPQ = 480
SLOTS = 8
FIRST_KEY = 60  # C4 strikes slot 1


class Phrase:
    def __init__(self, bpm):
        self.bpm = bpm
        self.events = []   # (beat, order, bytes): note-offs sort before note-ons

    def hit(self, beat, slot, velocity=100):
        """A stroke on slot 1..8."""
        if not 1 <= slot <= SLOTS:
            sys.exit(f"slot {slot} is not one of the {SLOTS}")
        key = FIRST_KEY + slot - 1
        self.events.append((beat, 1, bytes((0x90, key, velocity))))
        self.events.append((beat + 0.25, 0, bytes((0x80, key, 0))))

    def pattern(self, start, slot, grid, steps, velocities=100):
        """Strokes on `slot` at the step numbers in `steps`, `grid` beats
        apart from `start`; `velocities` is one value or one per step."""
        for i, step in enumerate(steps):
            v = velocities if isinstance(velocities, int) else velocities[i]
            self.hit(start + step * grid, slot, v)

    def seconds(self):
        return max(beat for beat, _, _ in self.events) * 60 / self.bpm

    def smf(self, name):
        def vlq(value):
            out = [value & 0x7F]
            value >>= 7
            while value:
                out.append(0x80 | (value & 0x7F))
                value >>= 7
            return bytes(reversed(out))

        tempo = round(60_000_000 / self.bpm)
        track = bytearray()
        track += b"\x00\xff\x03" + vlq(len(name)) + name.encode("ascii")
        track += b"\x00\xff\x51\x03" + tempo.to_bytes(3, "big")
        previous = 0
        for beat, _, message in sorted(self.events, key=lambda e: (round(e[0] * PPQ), e[1], e[2])):
            tick = round(beat * PPQ)
            track += vlq(tick - previous) + message
            previous = tick
        track += b"\x00\xff\x2f\x00"
        return (b"MThd" + struct.pack(">IHHH", 6, 0, 1, PPQ)
                + b"MTrk" + struct.pack(">I", len(track)) + track)


S16 = 0.25  # a sixteenth, in beats


def studio_kit():
    # Kick, snare, hi-hat, rack tom | floor tom, crash, ride, shaker.
    # Two bars of a backbeat on the hat, a bar on the ride, a fill, a crash.
    p = Phrase(104)
    for bar in range(3):
        b = bar * 4
        p.pattern(b, 1, S16, (0, 6, 8, 11 if bar == 1 else 10), (118, 96, 110, 92))
        p.pattern(b, 2, S16, (4, 12), (112, 116))
        if bar < 2:
            p.pattern(b, 3, S16, range(0, 16, 2), [96 if i % 2 == 0 else 70 for i in range(8)])
        else:
            p.pattern(b, 7, S16, range(0, 16, 2), [100 if i % 2 == 0 else 78 for i in range(8)])
        p.pattern(b, 8, S16, range(1, 16, 2), 56)
    p.hit(0, 6, 112)
    p.pattern(12, 2, S16, (0, 2), (96, 104))
    p.pattern(12, 4, S16, (4, 5, 6), (104, 96, 108))
    p.pattern(12, 5, S16, (8, 9, 10, 12), (110, 100, 114, 118))
    p.hit(16, 1, 124)
    p.hit(16, 6, 124)
    return p


def latin():
    # Conga, bongo, claves, shaker | tumba, cajon, woodblock, triangle.
    # A son clave over a conga tumbao, bongo martillo and the shaker.
    p = Phrase(104)
    for bar in range(4):
        b = bar * 4
        if bar % 2 == 0:
            p.pattern(b, 3, S16, (0, 6, 12), 112)
        else:
            p.pattern(b, 3, S16, (4, 8), 112)
        p.pattern(b, 1, S16, (6, 8), (96, 84))
        p.pattern(b, 5, S16, (12, 14), (108, 104))
        p.pattern(b, 2, S16, range(0, 16, 2), [104, 70, 80, 72, 100, 70, 84, 76])
        p.pattern(b, 4, S16, range(0, 16, 2), [88, 60] * 4)
        p.pattern(b, 6, S16, (0,), 100)
        p.pattern(b, 8, S16, (2, 10), 64)
    p.pattern(15, 7, S16, (0, 1, 2), (96, 88, 110))
    return p


def middle_east():
    # Darbuka doum and tek, riq, bendir | aluminium doum and tek, large
    # frame drum, small triangle. Maqsum: doum tek . tek doum . tek .
    p = Phrase(100)
    for bar in range(3):
        b = bar * 4
        clay = bar != 1
        doum, tek = (1, 2) if clay else (5, 6)
        p.pattern(b, doum, 0.5, (0, 4), (116, 110))
        p.pattern(b, tek, 0.5, (1, 3, 6), (96, 100, 104))
        p.pattern(b, tek, S16, (3, 13), 62)
        p.pattern(b, 3, 0.5, range(8), [90, 58, 66, 58, 86, 58, 70, 60])
        p.pattern(b, 4, 0.5, (0, 4), 92)
        p.pattern(b, 7, 0.5, (0,), 100)
    p.pattern(12, 1, S16, (0,), 118)
    p.pattern(12, 2, S16, (2, 3, 4, 5, 6, 7), (88, 72, 96, 78, 104, 112))
    p.hit(13.75, 8, 90)
    return p


def india():
    # Mridangam thoppi and valanthalai, kanjira, tabla na | tabla tun,
    # kanjira rim, closed valanthalai, metal shaker. A cycle of eight beats.
    p = Phrase(84)
    for half in range(2):
        b = half * 4
        p.pattern(b, 1, S16, (0, 6, 10), (112, 96, 104))
        p.pattern(b, 2, S16, (2, 4, 8, 12, 14), (100, 92, 108, 96, 104))
        p.pattern(b, 7, S16, (3, 7, 11, 15), 76)
        p.pattern(b, 3, S16, range(0, 16, 2), [96, 64, 80, 64] * 2)
        p.pattern(b, 6, S16, (5, 13), 92)
        p.pattern(b, 8, S16, range(1, 16, 2), 52)
    p.pattern(8, 4, S16, (0, 2, 3, 4, 6, 7), (108, 92, 96, 104, 92, 100))
    p.pattern(8, 5, S16, (8, 10, 11), (112, 96, 104))
    p.hit(11, 1, 120)
    p.hit(11, 2, 110)
    return p


def asia():
    # O-daiko, shime, kendang bem and kempyang | Chinese gong, singing bowl,
    # woodblock, o-daiko's rim. The gong opens; the drums build to the bowl.
    p = Phrase(80)
    p.hit(0, 5, 110)
    p.pattern(1, 2, S16, range(0, 12, 2), [70, 76, 82, 88, 94, 100])
    for bar in range(2):
        b = 4 + bar * 4
        p.pattern(b, 1, 0.5, (0, 3, 4), (122, 104, 118))
        p.pattern(b, 8, 0.5, (2, 6, 7), (90, 96, 100))
        p.pattern(b, 2, S16, range(0, 16, 2), [96, 72] * 4)
        p.pattern(b, 3, S16, (4, 10), 100)
        p.pattern(b, 4, S16, (6, 14), 92)
        p.pattern(b, 7, S16, (1, 9), 70)
    p.pattern(11, 1, S16, (0, 2), (118, 124))
    p.hit(11.5, 6, 104)
    return p


def africa_americas():
    # Udu side hole and belly, teponaztli low, shaker | maguare female and
    # male, claves, teponaztli high. An udu groove answered by the logs.
    p = Phrase(96)
    for bar in range(3):
        b = bar * 4
        p.pattern(b, 1, S16, (0, 10), (116, 104))
        p.pattern(b, 2, S16, (3, 6, 8, 14), (88, 96, 92, 100))
        p.pattern(b, 4, S16, range(0, 16, 2), [84, 60, 70, 60] * 2)
        p.pattern(b, 7, S16, (0, 6, 12), 96)
        if bar == 1:
            p.pattern(b, 3, 0.5, (0, 1, 3, 4, 6), (100, 92, 104, 96, 108))
            p.pattern(b, 8, 0.5, (2, 5, 7), (96, 100, 104))
        else:
            p.pattern(b, 5, 0.5, (2, 5), 110)
            p.pattern(b, 6, 0.5, (3, 6, 7), (100, 104, 112))
    p.hit(12, 5, 120)
    p.hit(12, 1, 118)
    return p


def metals():
    # Triangle, singing bowl, Chinese gong, hi-hat | cymbal, choked large
    # triangle, large bowl, the cymbal's bell. Sparse, to let them ring.
    p = Phrase(76)
    p.hit(0, 2, 100)
    p.pattern(0, 1, 0.5, range(2, 8), [80, 60, 84, 64, 88, 68])
    p.hit(4, 7, 104)
    p.pattern(4, 4, S16, range(0, 16, 2), [92, 64] * 4)
    p.pattern(4, 8, 1, (1, 3), 96)
    p.pattern(4, 6, S16, (6, 7, 14, 15), (84, 96, 88, 104))
    p.hit(8, 5, 112)
    p.hit(8, 3, 104)
    p.pattern(8, 1, 0.5, (2, 3, 4), (96, 76, 104))
    return p


def woods():
    # Claves, woodblock, teponaztli, cajon | maguare, high woodblock, low
    # claves, shaker. Interlocking parts over the cajon.
    p = Phrase(112)
    for bar in range(4):
        b = bar * 4
        p.pattern(b, 4, S16, (0, 7, 10), (112, 92, 104))
        p.pattern(b, 4, S16, (4, 12), 100)
        p.pattern(b, 1, S16, (0, 3, 6, 10, 12), 104)
        p.pattern(b, 7, S16, (2, 8, 14), 92)
        p.pattern(b, 2, S16, (5, 13), 96)
        p.pattern(b, 6, S16, (1, 9, 11), 84)
        p.pattern(b, 8, S16, range(0, 16, 2), [80, 56] * 4)
        if bar % 2 == 1:
            p.pattern(b, 3, 0.5, (4, 5, 6), (96, 100, 108))
    p.pattern(16, 5, S16, (0,), 120)
    p.hit(16, 4, 116)
    return p


# Slug and phrase of each kit's demo; the number is its place in the bank.
DEMOS = [
    ("studio-kit", studio_kit), ("latin", latin), ("middle-east", middle_east), ("india", india),
    ("asia", asia), ("africa-and-the-americas", africa_americas), ("metals", metals), ("woods", woods),
]


def files():
    bank = [re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")
            for name in re.findall(r'^    \{"([^"]+)",$', BANK.read_text(encoding="utf-8"), re.MULTILINE)]
    result = {}
    for slug, build in DEMOS:
        if slug not in bank:
            sys.exit(f"{slug} is not a kit of the bank {bank}")
        phrase = build()
        end = phrase.seconds()
        if not 5.5 <= end <= 9.5:
            sys.exit(f"{slug}: {end:.1f} s is outside the 5.5-9.5 s phrase length")
        result[f"{bank.index(slug) + 1:02d}-{slug}.mid"] = phrase.smf(slug)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="fail unless the committed files match")
    args = parser.parse_args()
    expected = files()
    found = {path.name: path.read_bytes() for path in MIDI_DIR.glob("*.mid")}
    if args.check:
        stale = sorted(set(found) ^ set(expected) | {name for name in expected if found.get(name) != expected[name]})
        if stale:
            sys.exit(f"Docs/audio/midi differs from {Path(__file__).name} in: {', '.join(stale)}")
        print(f"{len(expected)} demo phrases match {Path(__file__).name}")
        return
    MIDI_DIR.mkdir(parents=True, exist_ok=True)
    for name in set(found) - set(expected):
        (MIDI_DIR / name).unlink()
    for name, data in expected.items():
        (MIDI_DIR / name).write_bytes(data)
        print(name)


if __name__ == "__main__":
    main()
