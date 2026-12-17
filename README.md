# Perec

Perec is a physically modelled percussion instrument: 24 drums, metals, woods
and a shaker, each built from what it is made of. A head or a plate rings in
its own modes, the air inside a shell or a pot answers it, snare wires and
jingles rattle against it, and a stick, mallet or hand lands on it through a
Hertz contact that decides how bright the stroke is. It plays in slots, as a
drum machine does: four or eight slots, each holding one model with four
knobs of its own, repeated up the keyboard, and each knob, Level and Pan can
follow velocity and the mod wheel. This repository holds the JUCE-free C++17
engine, its tools and its tests. Perec is being built as a Rack Extension for
Reason, Perec 4, which plays this engine's four-slot form; a plug-in front
end is not built yet, and this repository has no release.

## Audio demos

These eight demos play the factory kits as they load, one phrase each, on the
keys C to G that play slots 1 to 8: a studio drum kit, Latin hand drums, a
Middle Eastern set, South and North Indian drums, Japanese and Javanese drums
with a gong and a bowl, African and American instruments, the metals alone
and the woods alone. `Tools/write_preset_midi.py` generates the phrases in
`Docs/audio/midi/`.

<!-- audio-demos-begin -->

| # | Preset | Demo | Length | Peak |
| --- | --- | --- | --- | --- |
| 1 | Studio Kit | [01-studio-kit.wav](Docs/audio/01-studio-kit.wav) | 11.9 s | -4.2 dBFS |
| 2 | Latin | [02-latin.wav](Docs/audio/02-latin.wav) | 11.6 s | -1.5 dBFS |
| 3 | Middle East | [03-middle-east.wav](Docs/audio/03-middle-east.wav) | 10.9 s | -1.5 dBFS |
| 4 | India | [04-india.wav](Docs/audio/04-india.wav) | 10.5 s | -3.3 dBFS |
| 5 | Asia | [05-asia.wav](Docs/audio/05-asia.wav) | 11.3 s | -1.5 dBFS |
| 6 | Africa and the Americas | [06-africa-and-the-americas.wav](Docs/audio/06-africa-and-the-americas.wav) | 10.2 s | -5.6 dBFS |
| 7 | Metals | [07-metals.wav](Docs/audio/07-metals.wav) | 10.6 s | -7.8 dBFS |
| 8 | Woods | [08-woods.wav](Docs/audio/08-woods.wav) | 11.2 s | -2.2 dBFS |

<!-- audio-demos-end -->

`build-dsp/RenderPerecPresetDemos Docs/audio/midi <out-dir>` renders them,
48 kHz 24-bit stereo, with the `demos.json` from which `python3
Tools/update_readme_blocks.py demos --readme README.md --manifest
<out-dir>/demos.json` writes the table. There is no main build yet, so the
WAVs are rendered and committed by hand after a change that alters them.

## Version history

### 0.2.1 — 2026-12-17 — strokes after a rest vary again

- A slot that had rung out was built again for its next stroke with the
  same seed, so every stroke after a rest repeated the first one's small
  variation of place and force exactly. Each new object now draws its own,
  as strokes on the prototype the models were chosen on did. A slot's
  first object is unchanged; every demo changes from its first rest or
  knob change on.

### 0.2.0 — 2026-12-17 — the wheels, and velocity and the mod wheel on every knob

- Pitch bend bends every slot up to two semitones either way, strokes
  already ringing included, gliding over a few milliseconds.
- Every knob, Level and Pan of a slot has a Vel and a Mod amount: the target
  plays at knob + Vel × velocity + Mod × wheel, held to its range. Level and
  Pan moved by a stroke's velocity take that stroke's value at once.
- The amounts are new controls after Room and Volume, all at none, so a
  0.1.0 session or patch loads and plays as before.

### 0.1.0 — 2026-12-16 — first pass: 24 models, eight kits

- The 24 models the owner kept by ear over four listening rounds
  ([decisions](Docs/decisions.md)): kick, snare, tom, hi-hat, cymbal, conga,
  bongo, cajón, darbuka, frame drum, tabla, mridangam, kanjira, kendang,
  taiko, udu, triangle, Chinese gong, singing bowl, claves, woodblock,
  teponaztli, maguaré and shaker.
- Four or eight slots on a repeating key map, an empty slot playing the
  filled one before it; per-slot Level and Pan, a drum room and Volume.
- Eight factory kits, each standing alone in its first four slots.
- Each slot can play on its own output instead of the main mix: after its
  Level and Pan, before the room, Volume and limiter.
- Level, Pan, Room and Volume moved while something rings glide there over
  2.5 ms instead of stepping.

## Downloads

There is no build to download yet.

---

## How it works

**Slots and keys.** Every octave repeats the slots from C. With four slots,
C plays slot 1, C♯ slot 2, D slot 3, D♯ slot 4 and E slot 1 again; with
eight, C to G play slots 1 to 8 and G♯ to B slots 1 to 4. A key whose slot is
empty plays the nearest filled slot before it, wrapping from the first to the
last, so every key sounds while any slot holds a model. Velocity is the
speed of the stroke; there is no note-off, as a struck object has none.

**Velocity, the wheels.** Each slot's four knobs, Level and Pan have a Vel
and a Mod amount, from -1 to 1 of the target's range, as a mod matrix adds
its sources: the target plays at knob + Vel × velocity + Mod × wheel, with
the slot's last stroke's velocity and the mod wheel from 0 to 1, held to
0..1. A knob moved so acts as if turned by hand, on the ringing object or
from the next stroke as below, so velocity on a size or a tuning builds an
object for each stroke while the one before rings on. Level and Pan follow a
stroke's velocity at once, so its attack is heard at its own level; moved by
a knob or the wheel, they glide over 2.5 ms. The pitch wheel bends every
slot by up to two semitones either way, retuning each ringing mode in place
with its phase and amplitude kept, as a hand pressing a head would.

**One object per slot.** A slot holds one physical object, as the real
instrument is one: a new stroke lands on whatever is still ringing, and two
strikers alternate, so rolls and flams land as two hands' would. A knob that
describes another object (a size, a tuning, a stick) is heard from the
slot's next stroke, which builds the new object while the old one rings out;
a knob that a player changes on a sounding instrument (a damping hand, a
hi-hat pedal, snares on or off, a kanjira player's fingers behind the head)
reaches the ringing object at once. `PerecModels.h` says which is which for
every knob. An object that has rung out below -140 dBFS is let go, so a
silent slot costs nothing.

**A stroke.** The striker is a mass on a Hertz spring (ProtocodusDSP's
`MalletContact`): a felt beater, a hickory stick, a rubber mallet or a hand,
each with its own mass, stiffness, exponent and loss. It lands on the
surface's modes, held in physical units, so the contact feels the surface it
lands on: a hard stick bounces off in a fraction of a millisecond and excites
the high modes, a hand stays longer and excites only the low ones, and a
hand left on the head (a closed or muted stroke) damps it.

**The objects.**

| Kind | Models | Built from |
| --- | --- | --- |
| Drums | kick, snare, tom, conga, bongo, cajón, darbuka, frame drum, tabla, mridangam, kanjira, kendang, taiko | One or two heads (circular membranes, or a cajón's rectangular tapa) with their Bessel modes, the air in the shell or bowl coupled to them through each mode's net volume, a port's air mass, snare wires or a cajón's strings rattling against the surface, frame jingles, shell modes, a tabla's or mridangam's loaded centre, and the pitch glide a loud stroke gives a head |
| Metals | hi-hat, cymbal, Chinese gong | Thin circular plates with their modes, a cubic coupling that moves energy between them (a cymbal's or tam-tam's bloom), the mass-law continuum above the built modes, two hi-hat plates chattering as the pedal closes, and a gong's rising or falling pitch |
| Bars, vessels and logs | triangle, claves, woodblock, udu, teponaztli, maguaré, singing bowl | Listed modes for each body (a bent rod, a wooden bar struck by another, a slotted block, a clay pot with its mouth and side hole, a slit drum's two tongues, a hollowed log, a bronze bowl with its beating pairs), the air the body encloses, and a hand that chokes or holds it |
| Shaker | shaker | Grains in a shell (PhISEM, Cook 1997): the arm's stroke fills an energy store that collisions drain, each collision ringing the shell's resonances |

**Hearing it.** Each model is heard through a cardioid close mic at a
typical distance for it, with the proximity effect such a mic has, and a
6 × 5 × 3 m drum room (ProtocodusDSP's `StudioRoom`) behind all of them at
the Room level. Level and Pan set each slot's place, Volume the whole, and
the portfolio's output stage limits it at -1.5 dBFS. A front end can take
any slot out of the main mix onto its own output, after its Level and Pan and
before the room, Volume and limiter, so without the limiter's look-ahead.

```
key ─▶ slot (or the filled one before it) ─▶ striker on the surface (Hertz contact)
    ─▶ modes + air + wires / jingles + residual ─▶ close mic ─▶ Level, Pan
    ─▶ Σ slots ─▶ + room ─▶ Volume ─▶ limiter at -1.5 dBFS
```

**Where every value comes from.** Each model's design function in
`Source/DSP/PerecInstruments.cpp` gives its dimensions, materials and decays,
and says beside each constant whether it was set against recordings (which
ones), taken from the literature or estimated. The recordings were fetched
for measurement only and are not part of this repository
([reference recordings](Docs/research/reference-recordings-2026-12-16.md)).
Every model's level at its defaults is calibrated to the same peak
(`Tools/PerecLevels.cpp`, `Source/DSP/PerecLevels.h`).

## Known gaps

- **CPU.** A stroke builds its object if the slot's model or a structural
  knob changed, which takes up to 0.2 ms. On one thread of the development
  container the heaviest demo, Asia, takes 0.19x realtime and its worst
  block 44 % of the block's period; the eight-slot stress phrase's worst
  block reaches 69 %, far above the portfolio's 10 % target. A kick, taiko,
  mridangam or kendang costs about 5-7 % of a core while it rings.
  `Perec.CpuBudget` warns and does not fail.
- **Estimated throughout:** the maguaré (no recording of one was found), and
  every model's dimensions, which are typical of the instrument rather than
  measured from one.
- **Against the recordings:** the stick click above 2 kHz on snare and tom is
  6-10 dB under the recordings; the snare's 63 Hz band is 12 dB over; the
  cymbal has almost nothing above 11 kHz; the hi-hat is more tonal than its
  recordings, and its clash level is fitted to them; the tabla matches the
  recordings' tin stroke only; the gong's high bands bloom about half as
  much as the recorded tam-tams'; the mridangam's thom lacks its recording's
  300-500 Hz; the kendang's kempyang is dominated by its (1,1) mode and by
  the bem ringing through the shared air; the teponaztli was measured against
  other slit drums only.
- **Not played:** aftertouch does nothing, and a stroke's position comes
  from its knob, not from the keyboard. The pitch wheel's range is fixed at
  two semitones.
- **One velocity per slot.** Velocity moves a slot's targets, not one
  stroke's, so strokes landing on a slot together take the last one's.
- No plug-in front end, so no editor screenshot.

## Build

Initialize the shared DSP dependency with `git submodule update --init
--recursive` before building.

CMake 3.22 or newer and a C++20 compiler; the engine itself is C++17.

```sh
cmake -S . -B build-dsp -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-dsp --parallel 2
ctest --test-dir build-dsp -L unit --output-on-failure
```

`Perec.Engine` checks the key map, that every knob reaches the ringing object
or the next stroke as `PerecModels.h` says, model changes, block-size
invariance, the kits, MIDI, the pitch wheel's pitch on new and ringing
strokes, that velocity and the mod wheel move every target as a hand would,
odd sample rates and that nothing allocates while playing;
`Perec.ParameterReach` that every control of the eight-slot device reaches
held and new strokes after long play; `Perec.Levels`
(`audio`) that every model's calibration still holds. `Perec.ParameterMatrix`
(`fuzz`) and `Perec.DspFuzz` (Clang, `-DPEREC_BUILD_FUZZER=ON`) push every
control to its extremes and the engine's input to garbage.
`build-dsp/RenderPerec all <dir>` renders every model's preview and a tour
of its knobs.

## Licensing

Perec is source-available under the PolyForm Noncommercial License 1.0.0
with an additional permission for official builds; see [LICENSE](LICENSE) and
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
