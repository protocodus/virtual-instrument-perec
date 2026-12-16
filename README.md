# Perec

Perec is a Rack-first virtual instrument being built as a Rack Extension for
Reason. This repository holds the initial canonical JUCE-free C++17 DSP
scaffold (`Source/DSP/`), its build tools, and its verification suite; a
plug-in front end is not built yet, and this repository has no release.

## Audio demos

The Init demo renders the scaffold's initial polyphonic voice through the
shared output stage. `Tools/write_preset_midi.py` generates the MIDI source in
`Docs/audio/midi/`.

<!-- audio-demos-begin -->

| # | Preset | Demo | Length | Peak |
| --- | --- | --- | --- | --- |
| 1 | Init | [01-init.wav](Docs/audio/01-init.wav) | 8.9 s | -6.3 dBFS |

<!-- audio-demos-end -->

`build-dsp/RenderPerecPresetDemos Docs/audio/midi <out-dir>` renders the demos
at 48 kHz 24-bit stereo and writes `demos.json`, from which `python3
Tools/update_readme_blocks.py demos --readme README.md --manifest
<out-dir>/demos.json` updates the table above.

## Version history

### Unreleased — Initial canonical scaffold

- Initial Rack-first (P4) canonical repository scaffold with
  `External/ProtocodusDSP`, `PerecDSP`, `PerecDSPCxx17`, parameter-matrix
  reach/extremes checks, libFuzzer harness, and demo rendering pipeline.

---

## How it works

`Source/DSP/PerecEngine.*` exposes a C++17, JUCE-free polyphonic engine
(`Level` and `Release` controls in `Source/DSP/PerecControls.h`, factory bank
in `Source/DSP/PerecPresets.h`) driving `ProtocodusDSP` math primitives and the
portfolio's `Source/DSP/OutputStage.h`.

## Known gaps

- Engine DSP is currently a minimal sine-oscillator scaffold awaiting
  instrument-specific sound design and physics.
- No Rack Extension adapter or JUCE plug-in front end exists yet.

## Build

```sh
cmake -S . -B build-dsp -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DPEREC_REQUIRE_PYTHON_TESTS=ON
cmake --build build-dsp --parallel
ctest --test-dir build-dsp -L '^unit$' --no-tests=error --output-on-failure
```

## Licensing

Perec is source-available under the PolyForm Noncommercial License 1.0.0 with
an additional permission for official Protocodus builds; see
[LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
