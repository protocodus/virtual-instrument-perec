// Renders the README demos (README G3) from the committed phrases in
// Docs/audio/midi, each through the factory kit its file names, on the
// eight-slot engine. The contract and the fixed rate, block size and seed
// live in the shared PresetDemoRenderer.h.

#include "PerecVoice.h"

#include <memory>

int main(int argc, char** argv) {
    protocodus::demos::Instrument instrument;
    instrument.name = "Perec";
    for (const perec::Kit& kit : perec::kKits)
        instrument.presets.push_back(kit.name);
    // The output stage's limiter holds every sample at -1.5 dBFS.
    instrument.ceiling = protocodus::OutputStage<2>::kCeiling + 1.0e-6f;
    // U7: three times the slowest demo's median, 05-asia at 0.189x realtime
    // on one thread of the development container, 2026-12-16 (GCC 13.3,
    // Release). No CI run exists yet: re-pin from the runner's first.
    instrument.cpuBudget = 0.57;
    // Every model is built from fixed seeds per slot, so the seed is not used.
    instrument.open = [](std::size_t kit, double sampleRate, int, std::uint32_t) {
        return std::make_unique<PerecVoice>(perec::kKits[kit], sampleRate);
    };
    return protocodus::demos::Main(argc, argv, instrument);
}
