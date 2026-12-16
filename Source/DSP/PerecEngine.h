#pragma once

#include "OutputStage.h"
#include "PerecControls.h"
#include "PerecPresets.h"

#include <array>
#include <cstdint>

namespace perec {

class Engine {
public:
    static constexpr int kMaxVoices = 16;

    Engine() noexcept = default;

    void Prepare(double sampleRate) noexcept;
    void Reset() noexcept;

    void SetControls(const Controls& controls) noexcept;
    [[nodiscard]] const Controls& GetControls() const noexcept { return controls_; }
    void LoadPreset(int index) noexcept;

    void Midi(const std::uint8_t* bytes, int size) noexcept;
    void Render(float* left, float* right, int frames) noexcept;

    [[nodiscard]] float OutputCeiling() const noexcept { return outputStage_.Ceiling(); }

private:
    struct Voice {
        int note = -1;
        float velocity = 0.0f;
        float env = 0.0f;
        double phase = 0.0;
        std::uint64_t age = 0;
        bool held = false;
        bool active = false;
    };

    void NoteOn(int note, int velocity) noexcept;
    void NoteOff(int note) noexcept;

    std::array<Voice, kMaxVoices> voices_ {};
    protocodus::dsp::dynamics::OutputStage<2> outputStage_;
    Controls controls_ {};
    double sampleRate_ = 48000.0;
    double pitchBendSemitones_ = 0.0;
    std::uint64_t nextAge_ = 1;
    bool sustainPedal_ = false;
};

} // namespace perec
