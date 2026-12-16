#!/usr/bin/env python3
"""Write the committed README demo phrases, Docs/audio/midi/<NN>-<slug>.mid.

Perec currently has one Init preset in its canonical scaffold; this script
writes its 8-12 s demo phrase (ending around 6.5 s so the renderer's 2.5 s
tail produces ~9.0 s) and verifies committed MIDI sources under --check:

    python3 Tools/write_preset_midi.py           # write Docs/audio/midi
    python3 Tools/write_preset_midi.py --check   # the committed files match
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
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def n(name):
    """'C4' is MIDI 60; sharps as 'F#3', flats as 'Bb2'."""
    pitch = NAMES[name[0]]
    rest = name[1:]
    if rest[0] == "#":
        pitch, rest = pitch + 1, rest[1:]
    elif rest[0] == "b":
        pitch, rest = pitch - 1, rest[1:]
    return 12 * (int(rest) + 1) + pitch


class Phrase:
    def __init__(self, bpm):
        self.bpm = bpm
        self.events = []  # (beat, order, bytes): note-offs sort before note-ons

    def note(self, beat, length, pitch, velocity=100):
        key = n(pitch) if isinstance(pitch, str) else pitch
        self.events.append((beat, 1, bytes((0x90, key, velocity))))
        self.events.append((beat + length, 0, bytes((0x80, key, 0))))

    def chord(self, beat, length, pitches, velocity=96):
        for p in pitches:
            self.note(beat, length, p, velocity)

    def line(self, beat, notes, velocity=100, gate=0.9):
        for pitch, length in notes:
            if pitch is not None:
                self.note(beat, length * gate, pitch, velocity)
            beat += length
        return beat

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
        last = 0
        for beat, _, payload in sorted(self.events, key=lambda e: (round(e[0] * PPQ), e[1])):
            tick = round(beat * PPQ)
            track += vlq(tick - last) + payload
            last = tick
        track += b"\x00\xff\x2f\x00"
        return b"MThd" + struct.pack(">IHHH", 6, 0, 1, PPQ) + b"MTrk" + struct.pack(">I", len(track)) + bytes(track)


def bank_presets():
    text = BANK.read_text(encoding="utf-8")
    return re.findall(r'\{\s*"([^"]+)"\s*,', text)


def slug(name):
    return re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")


def init_phrase():
    p = Phrase(120)
    # 13 beats at 120 BPM = 6.5 s last event (+ 2.5 s tail = 9.0 s total).
    p.chord(0.0, 3.5, ["C4", "E4", "G4", "B4"], velocity=88)
    p.line(0.0, [("G4", 1.0), ("B4", 1.0), ("D5", 1.0), ("E5", 1.0)], velocity=96)
    p.chord(4.0, 3.5, ["A3", "E4", "G4", "C5"], velocity=90)
    p.line(4.0, [("C5", 1.0), ("B4", 1.0), ("G4", 1.0), ("E4", 1.0)], velocity=94)
    p.chord(8.0, 4.5, ["F3", "C4", "A4", "E5"], velocity=92)
    p.line(8.0, [("A4", 1.0), ("C5", 1.0), ("D5", 1.5), ("C5", 1.5)], velocity=100)
    return p


def build_sources():
    presets = bank_presets()
    if presets != ["Init"]:
        raise RuntimeError(f"Expected Init preset in {BANK}, found {presets!r}")
    width = 3 if len(presets) >= 100 else 2
    name = presets[0]
    filename = f"{1:0{width}d}-{slug(name)}.mid"
    phrase = init_phrase()
    seconds = phrase.seconds()
    if not (5.5 <= seconds <= 9.5):
        raise RuntimeError(f"{filename} ends at {seconds:.2f} s, outside 5.5-9.5 s")
    return {MIDI_DIR / filename: phrase.smf(name)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="Fail unless Docs/audio/midi matches this writer")
    args = parser.parse_args()

    sources = build_sources()
    if args.check:
        existing = {p for p in MIDI_DIR.glob("*.mid") if p.is_file()}
        expected = set(sources.keys())
        if existing != expected:
            print(f"FAIL: MIDI files differ: existing={sorted(p.name for p in existing)} "
                  f"expected={sorted(p.name for p in expected)}", file=sys.stderr)
            return 1
        for path, data in sources.items():
            if path.read_bytes() != data:
                print(f"FAIL: {path.relative_to(ROOT)} differs from Tools/write_preset_midi.py", file=sys.stderr)
                return 1
        return 0

    MIDI_DIR.mkdir(parents=True, exist_ok=True)
    for old in MIDI_DIR.glob("*.mid"):
        if old not in sources:
            old.unlink()
    for path, data in sources.items():
        path.write_bytes(data)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
