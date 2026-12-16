#include "PerecEngine.h"

#include "ProtocodusDSP/Math/Builtins.h"
#include "ProtocodusDSP/Math/FastMath.h"

namespace perec {
namespace {

namespace dspmath = protocodus::dsp::math;

constexpr double kMinSampleRate = 8000.0;
constexpr double kMaxSampleRate = 192000.0;
constexpr double kDefaultSampleRate = 48000.0;
constexpr double kAttackSeconds = 0.005;
constexpr double kMinReleaseSeconds = 0.01;
constexpr double kReleaseSpanSeconds = 0.59;
constexpr double kOutputTrim = 0.18;

[[nodiscard]] float SanitizeUnit(float value, float fallback) noexcept
{
    if (!dspmath::IsFinite(value))
        return fallback;
    return dspmath::Clamp(value, 0.0f, 1.0f);
}

[[nodiscard]] double SanitizeSampleRate(double sampleRate) noexcept
{
    if (!dspmath::IsFinite(sampleRate) || sampleRate <= 0.0)
        return kDefaultSampleRate;
    return dspmath::Clamp(sampleRate, kMinSampleRate, kMaxSampleRate);
}

} // namespace

void Engine::Prepare(double sampleRate) noexcept
{
    sampleRate_ = SanitizeSampleRate(sampleRate);
    outputStage_.Prepare(sampleRate_);
    Reset();
}

void Engine::Reset() noexcept
{
    for (auto& voice : voices_)
        voice = Voice{};
    pitchBendSemitones_ = 0.0;
    nextAge_ = 1;
    sustainPedal_ = false;
    outputStage_.Reset();
}

void Engine::SetControls(const Controls& controls) noexcept
{
    const Controls defaults;
    controls_.level = SanitizeUnit(controls.level, defaults.level);
    controls_.release = SanitizeUnit(controls.release, defaults.release);
}

void Engine::LoadPreset(int index) noexcept
{
    if (index < 0 || index >= static_cast<int>(kPresets.size()))
        return;
    SetControls(kPresets[static_cast<std::size_t>(index)].controls);
}

void Engine::NoteOn(int note, int velocity) noexcept
{
    Voice* target = nullptr;
    for (auto& voice : voices_) {
        if (!voice.active) {
            target = &voice;
            break;
        }
    }
    if (target == nullptr) {
        for (auto& voice : voices_) {
            if (!voice.held && (target == nullptr || voice.env < target->env))
                target = &voice;
        }
    }
    if (target == nullptr) {
        target = &voices_[0];
        for (auto& voice : voices_) {
            if (voice.age < target->age)
                target = &voice;
        }
    }

    target->note = note;
    target->velocity = static_cast<float>(velocity) / 127.0f;
    target->env = 0.0f;
    target->phase = 0.0;
    target->age = nextAge_++;
    target->held = true;
    target->active = true;
}

void Engine::NoteOff(int note) noexcept
{
    for (auto& voice : voices_) {
        if (voice.active && voice.note == note)
            voice.held = false;
    }
}

void Engine::Midi(const std::uint8_t* bytes, int size) noexcept
{
    if (bytes == nullptr || size < 2)
        return;

    const int type = bytes[0] & 0xF0;
    const int data1 = bytes[1] & 0x7F;
    const int data2 = size >= 3 ? (bytes[2] & 0x7F) : 0;

    if (type == 0x90) {
        if (size < 3)
            return;
        if (data2 > 0)
            NoteOn(data1, data2);
        else
            NoteOff(data1);
    } else if (type == 0x80) {
        NoteOff(data1);
    } else if (type == 0xB0 && size >= 3) {
        if (data1 == 64) {
            sustainPedal_ = data2 >= 64;
        } else if (data1 == 120) {
            for (auto& voice : voices_)
                voice = Voice{};
        } else if (data1 == 123) {
            sustainPedal_ = false;
            for (auto& voice : voices_)
                voice.held = false;
        }
    } else if (type == 0xE0 && size >= 3) {
        const int raw = data1 | (data2 << 7);
        pitchBendSemitones_ = 2.0 * static_cast<double>(raw - 8192) / 8192.0;
    }
}

void Engine::Render(float* left, float* right, int frames) noexcept
{
    if (frames <= 0)
        return;

    const float attackStep = static_cast<float>(1.0 / (kAttackSeconds * sampleRate_));
    const double releaseSeconds = kMinReleaseSeconds + kReleaseSpanSeconds * static_cast<double>(controls_.release);
    const float releaseStep = static_cast<float>(1.0 / (releaseSeconds * sampleRate_));
    const double levelGain = kOutputTrim * static_cast<double>(controls_.level);

    for (int i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (auto& voice : voices_) {
            if (!voice.active)
                continue;

            if (voice.held || sustainPedal_) {
                voice.env = dspmath::Min(1.0f, voice.env + attackStep);
            } else {
                voice.env = dspmath::Max(0.0f, voice.env - releaseStep);
                if (voice.env <= 0.0f) {
                    voice.active = false;
                    continue;
                }
            }

            const double semitones = static_cast<double>(voice.note - 69) + pitchBendSemitones_;
            const double freq = 440.0 * dspmath::Exp2(semitones / 12.0);
            voice.phase += freq / sampleRate_;
            if (voice.phase >= 1.0)
                voice.phase -= dspmath::Floor(voice.phase);

            const double sample = dspmath::SinTurns(voice.phase);
            sum += sample * static_cast<double>(voice.velocity) * static_cast<double>(voice.env);
        }

        const float mono = static_cast<float>(sum * levelGain);
        std::array<float, 2> frame { mono, mono };
        outputStage_.Process(frame);
        if (left != nullptr)
            left[i] = frame[0];
        if (right != nullptr)
            right[i] = frame[1];
    }
}

} // namespace perec
