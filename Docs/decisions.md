# Decisions

Choices the measurements could not close, newest first: what was decided,
what each candidate was, which the owner chose and what that licensed. A
choice made by ear is recorded as made by ear.

## 2026-12-16 — The metals' bloom may lose energy but never gain it

A measurement settled the mechanism; the one audible change it makes, the
open hi-hat's tail, the owner chose by ear (below).

`Perec.ParameterMatrix` found a hi-hat struck at velocity 127 with every
knob at its top that rang on at a level for a second instead of decaying
(pairs#192 and three like it, the tail 5.5 dB over the held window). Struck
alone it did the same for about half of the slot seeds, and the shipping
open hi-hat (Open at 1, velocity 100) never finished: after half a second it
held at -48 dB RMS for as long as it was rendered. The cubic coupling that
blooms the cymbal, hi-hat and gong is stepped explicitly, and its work
along a step misses the potential's change by a third-order term. Rendered
at 96, 192 and 384 kHz, the same open hat decays at about 35 dB per second
for every seed tried: the hold is the 48 kHz step's error, not the model.

Remedies measured:

- An energy-conserving step (a scalar auxiliary variable, Ducceschi and
  Bilbao 2022) cannot gain energy, but its auxiliary variable drifted from
  the potential it stands for: left alone it held a soft cymbal stroke's
  early level and over-coupled the tail (8-16 kHz up to 50 dB louder at
  2 s); relaxed toward the potential it lagged and under-coupled it (8-16
  kHz 5-25 dB quieter). Either changed the cymbal's shimmer the owner chose.
- Kept: the explicit step, with its error counted exactly each step (the
  four projections, and the damped modes' share of the force's work), and
  whatever it has created on balance taken back every 16 samples by
  scaling the coupled modes together until the step's energy (each mode's
  q / gen plus the potential at both ends of the step) has fallen by exactly
  that much (`ModalObject::BalanceNonlinear`). A stroke whose step loses
  energy is rendered exactly as before.
- Two forms of that balance were dropped on measurement. Restarting the
  count after each removal took back every positive swing of the step's
  oscillating error: the open hat then lost 84 dB per second. Taking the
  excess from the modes' share alone also took the potential's fall with
  it, up to 40 % of a hard-struck hat's energy at once.

Against the 192 kHz render, averaged over 12 slot seeds (RMS of 100 ms at
0.4, 0.9, 1.4 and 1.9 s, relative): the open hat 49.1, 29.6, 11.6, -5.7 for
48.6, 29.8, 12.6, -3.8 (shipping 54.1, 41.4, 29.9, 18.7); every knob at its
top at velocity 127, 49.2, 28.6, 9.1, -9.5 for 48.3, 29.1, 11.6, -4.9
(shipping 60.2, 48.4, 34.2, 17.9). Cymbal and gong strokes are unchanged in
those averages.

Of the 120 frozen keeper renders fourteen moved, all metals. The gong's and
the hi-hat's strokes differ by 23 dB or more under the signal. The cymbal's
bloom is chaotic: its strokes and phrases differ by 6-8 dB under the signal
with whole-file energy within 0.2 dB, octave bands within 1.6 dB below 1 kHz
and up to 9 dB in 100 ms windows above, against the shipping cymbal's own
0.9 and 6.7 dB between velocity 126 and 127. The hi-hat tour's open stroke
ends 2 to 8 dB lower half a second after it; the preview barely changes.
`PerecLevels.h` moved the cymbal's gain by 0.03 dB.

Listening: A (the ring-on hat as first committed) against B (this fix), one
open stroke, the tour and the preview, sent to the owner on 2026-12-16. The
owner chose B by ear the same day: the open hat decays. That licenses the
balance as it stands, for the cymbal and the gong too; it does not make the
192 kHz figures above a calibration.

## 2026-12-16 — A damper moved on a ringing mode keeps its amplitude

Not a choice by ear: a measurement settled it. `Perec.ParameterMatrix` found
a hi-hat (every knob at its top) whose tail swelled 5.5 dB above the held
window when its pedal and stick were automated together. A ringing mode's
decay was changed by replacing its pole radius and leaving the resonator's
two past samples as they were; read with the new radius they are another
oscillation, off by about (r' - r) / sin(w) of the amplitude, and a pedal
moved block by block added that up into energy the plates never had.
`ModalObject::SetT60` now carries the state over with the shared library's
`RetuneDirectResonatorState`, as a retune already did. Of the 120 frozen
keeper renders only three previews moved: the hi-hat's (the same level in
every 100 ms window, the difference at most -40 dBFS), the tabla's (62 dB
under the signal) and the triangle's (64 dB under).

## 2026-12-16 — Behaviour the engine adds to the kept models

Settled when the prototype became this engine, each by the design rather
than by ear; the models' own strokes are unchanged.

- A model change, or a knob that describes another object, is built at the
  slot's next stroke while the old object rings out, instead of cutting it:
  a struck object is not silenced by choosing another. The claves',
  woodblock's and maguaré's previews, which change those knobs between
  strokes, differ from the prototype's for this reason.
- The kanjira's Press and the udu's Mouth reach the ringing object, and a
  new object is built as the hand already holds it (pressed, or covered).
- An object that has rung out below -140 dBFS for 0.1 s is let go, and its
  next stroke builds it afresh. The renders that reach that point differ by
  one 24-bit step at most.

## 2026-12-16 — The 24 models, chosen by ear in four rounds

What was decided: which models Perec ships. Each round rendered every
candidate's preview phrase and a tour of its four knobs (the Artifact
"Perec previews"), and the owner kept the ones that convinced them by ear.
A kept model was then frozen: every later round was checked to leave its
renders bit-identical.

- **Round 1** (20 models, measured against acoustics literature only): kept
  the kick, conga, bongo, cajón, frame drum, triangle, shaker, claves and
  woodblock.
- **Round 2** (the other eleven reworked against recordings,
  [reference recordings](research/reference-recordings-2026-12-16.md)): kept
  the snare, tom, hi-hat, cymbal, darbuka, taiko and tabla.
- **Round 3** (eight African, Native American and Mesoamerican instruments
  added at the owner's request, and the djembe, cowbell, Chinese gong and
  China cymbal reworked): kept the udu, teponaztli and Chinese gong.
- **Round 4** (seven from India, Asia, Australia and Amazonia added at the
  owner's request, the djembe and darbuka reworked again): kept the
  mridangam, kanjira, singing bowl, kendang and maguaré, and the round-2
  darbuka over round 4's.

Not kept: djembe, cowbell, China cymbal, talking drum, balafon, mbira,
shekere, powwow drum, water drum, bonang and clapsticks. These choices were
made by ear and license only the models as they were heard; each model's
constants carry their own sources beside the code, and no constant was set
to make a difference audible.
