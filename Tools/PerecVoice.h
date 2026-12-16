// The engine as the shared demo renderer plays it (PresetDemoRenderer.h):
// an eight-slot Perec with a factory kit, for every tool that renders MIDI
// through it.
#pragma once

#include "DSP/PerecPresets.h"
#include "PresetDemoRenderer.h"

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

class PerecVoice final : public protocodus::demos::Voice {
public:
    PerecVoice(const perec::Kit& kit, double sampleRate) : engine(std::make_unique<perec::Engine>(8)) {
        engine->Prepare(sampleRate);
        perec::LoadKit(*engine, kit);
    }

    // Notes go to the engine as a host hands them over (a stroke ignores
    // its note-off, the pedal and the wheels); anything else in a phrase is
    // an error, not a silently dropped event.
    void Midi(const std::uint8_t* bytes, int size) override {
        const int kind = bytes[0] & 0xF0;
        if (kind != 0x80 && kind != 0x90 && kind != 0xB0 && kind != 0xE0)
            throw std::runtime_error("unsupported MIDI message " + std::to_string(bytes[0]));
        engine->Midi(bytes, size);
    }

    void Render(float* left, float* right, int frames) override { engine->Process(left, right, frames); }

private:
    std::unique_ptr<perec::Engine> engine;
};
