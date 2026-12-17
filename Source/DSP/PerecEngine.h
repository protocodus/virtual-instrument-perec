#pragma once

// Perec: four or eight slots, each holding one percussion model or nothing,
// played from the keyboard. Every octave repeats the slots from C: with
// four, C plays slot 1, C# slot 2, D slot 3, D# slot 4, E slot 1 again and
// so on; with eight, C to G play slots 1 to 8 and G# to B slots 1 to 4. A
// key whose slot is empty plays the nearest filled slot before it, wrapping
// from slot 1 to the last, so every key sounds while any slot is filled.
//
// Each slot keeps two instruments. A new model, or parameters that make a
// different object (a new size or tuning), is built at the slot's next
// stroke in the instrument that is not playing, while the one that was
// rings out; every other parameter reaches the ringing object at once. An
// instrument that has rung out below -140 dBFS is let go, so a silent slot
// costs nothing, and its next stroke builds it afresh.
//
// Each of a slot's six targets (its four knobs, Level and Pan) can follow
// the velocity of the slot's last stroke and the mod wheel, as a mod matrix
// adds its sources:
//
//   knob + vel * velocity + mod * wheel,   held to 0..1,
//
// with velocity (MIDI's over 127) and the wheel from 0 to 1 and the amounts
// from -1 to 1, so at rest the knob plays as set. A knob moved that way
// acts as if turned by hand: on the ringing object or from the next stroke,
// as PerecModels.h says. Level and Pan moved by a stroke's velocity take
// that stroke's value at once, so its attack is not heard at the last
// stroke's level; moved any other way, they glide. The pitch wheel bends
// every slot, ringing or not, by up to two semitones.
// Nothing here allocates after construction.

#include "PerecInstruments.h"
#include "PerecParts.h"

#include "ProtocodusDSP/Dynamics/OutputStage.h"
#include "ProtocodusDSP/Reverbs/StudioRoom.h"

#include <cstdint>
#include <memory>

namespace perec {

class Engine
{
public:
    static constexpr int kMaxSlots = 8;
    // A slot's modulation targets: its knobs, then Level and Pan.
    static constexpr int kTargets = kParams + 2;
    static constexpr int kLevelTarget = kParams, kPanTarget = kParams + 1;
    // The pitch wheel's range either way: MIDI's customary default.
    static constexpr double kBendSemitones = 2.0;

    // Setup: `slots` is 4 or 8. Allocates every slot's two instruments
    // (about 2 MB a slot) and computes the Bessel table.
    explicit Engine(int slots);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Setup: silences every slot. Models and parameters are kept.
    void Prepare(double sampleRate);

    int Slots() const noexcept { return slots_; }

    // Real time. A model or a parameter that makes another object is heard
    // from the slot's next stroke. A new model keeps the slot's parameters:
    // the front end sets the ones it wants.
    void SetModel(int slot, Model model) noexcept;
    void SetParam(int slot, int param, double value01) noexcept;
    // Level: 0 is off, 0.75 unity, 1 +5 dB (a fader's square law). Pan: 0
    // left, 0.5 centre, 1 right; it balances the slot's own stereo image.
    void SetLevel(int slot, double value01) noexcept;
    void SetPan(int slot, double value01) noexcept;
    // The room's level against the close mics (0 dry, 1 equal).
    void SetRoom(double value01) noexcept
    {
        if (pmath::IsFinite(value01))
            Glide(wet_, pmath::Clamp(value01, 0.0, 1.0));
    }
    // The output level before the output stage, as a slot's Level.
    void SetVolume(double value01) noexcept
    {
        if (pmath::IsFinite(value01))
            Glide(volume_, FaderGain(value01));
    }

    // How far target `target` (kTargets) of `slot` follows the stroke's
    // velocity and the mod wheel: -1 to 1 of the target's whole range.
    void SetVelocityAmount(int slot, int target, double amount) noexcept;
    void SetModAmount(int slot, int target, double amount) noexcept;
    // The performance wheels. Mod wheel: 0 to 1. Pitch bend: -1 (two
    // semitones down) to 1 (two up), 0 at rest; it glides over a few
    // milliseconds, so a host's steps do not click.
    void SetModWheel(double value01) noexcept;
    void SetPitchBend(double bipolar) noexcept;

    Model SlotModel(int slot) const noexcept { return slot_[slot].model; }
    // A knob as set, before velocity and the mod wheel move it.
    double Param(int slot, int param) const noexcept { return slot_[slot].knob[param]; }

    int KeySlot(int key) const noexcept { return ((key % 12) + 12) % 12 % slots_; }
    // The slot a key plays: its own, or the nearest filled one before it;
    // -1 when every slot is empty.
    int ResolveSlot(int key) const noexcept;

    // A stroke: velocity 1 to 127 (outside it, clamped; 0 plays nothing).
    // A stroke has no note-off: every model rings out as struck.
    void NoteOn(int key, int velocity) noexcept;
    // A MIDI message as a host hands it over, on any channel: note-ons
    // strike, pitch bend bends, CC 1 is the mod wheel; everything else is
    // ignored.
    void Midi(const std::uint8_t* bytes, int size) noexcept;
    void Process(float* left, float* right, int frames) noexcept;
    // As above, with each slot's own output: a slot whose `directLeft` and
    // `directRight` buffers are given (arrays of Slots() pointers, either
    // array may be null) leaves the main mix and the room, and is written
    // there instead, every frame: after its Level and Pan, before the room,
    // Volume and the output stage, so without the main output's Latency().
    // A slot with a null buffer plays in the main mix.
    void Process(float* left, float* right, int frames, float* const* directLeft,
                 float* const* directRight) noexcept;
    int Latency() const noexcept { return output_.DelaySamples(); }

    // Instruments that are sounding or still ringing out, for tests.
    int LiveInstruments() const noexcept;

    // A default stroke at velocity 127 of every model peaks here at 48 kHz,
    // before the room and the output stage (PerecLevels.h).
    static constexpr double kCalibratedPeak = 0.5;
    static double FaderGain(double value01) noexcept
    {
        const double x = pmath::Clamp(value01, 0.0, 1.0) / 0.75;
        return x * x;
    }

private:
    // A gain that moves to a new value along a straight line of kGlideSeconds
    // once the engine has played, so a Level, Pan, Room or Volume moved
    // while something rings does not step (a host's automation arrives as
    // steps, once a block). Set before the first Process, it is there at once.
    struct Gain
    {
        double value = 1.0, target = 1.0, step = 0.0;
        int remaining = 0;
        double Next() noexcept
        {
            if (remaining > 0 && --remaining == 0)
                value = target;
            else if (remaining > 0)
                value += step;
            return value;
        }
    };
    static constexpr double kGlideSeconds = 0.0025;
    void Glide(Gain& gain, double target) noexcept;

    struct Cell
    {
        Instrument* object = nullptr;
        Model model = Model::Empty;
        double gain = 0.0;
        CloseMic mic[2];
        int quiet = 0;
    };
    struct Slot
    {
        Model model = Model::Empty;
        // As set; as played (after velocity and the mod wheel).
        double knob[kParams] {}, params[kParams] {};
        double levelSet = 0.75, panSet = 0.5;
        double vel[kTargets] {}, mod[kTargets] {};
        // The last stroke's velocity, 0 to 1; none before the first.
        double velocity = 0.0;
        // The playing instrument no longer matches the parameters.
        bool stale = false;
        int active = 0;
        // Objects built for this slot since Prepare (Build's seed).
        std::uint32_t builds = 0;
        Cell cell[2];
        Gain left, right;
        double level = 1.0, pan = 0.5;
    };

    void Build(int slot, int cell) noexcept;
    void Release(Cell& cell) noexcept;
    // Moves the slot's gains to its Level and Pan: at once for a stroke,
    // else in a glide.
    void UpdatePan(Slot& slot, bool stroke = false) noexcept;
    // Plays the slot's targets as velocity and the mod wheel move them.
    void Modulate(int slot, bool stroke = false) noexcept;
    void ApplyBend() noexcept;

    int slots_ = 4;
    double fs_ = 48000.0;
    std::size_t cellBytes_ = 0;
    std::unique_ptr<double[]> storage_;
    std::unique_ptr<BesselTable> bessel_;
    Slot slot_[kMaxSlots];

    protocodus::dsp::reverbs::DiffuseField room_;
    static constexpr int kPreDelay = 1024;
    double preDelay_[kPreDelay] {};
    int preHead_ = 0, preSamples_ = 480;
    Gain wet_ {0.22, 0.22}, volume_;
    int glideSamples_ = 120;
    bool played_ = false;
    double wheel_ = 0.0;
    double bendNow_ = 1.0, bendTarget_ = 1.0, bendCoef_ = 1.0;
    int bendClock_ = 0;
    protocodus::OutputStage<2> output_;
};

} // namespace perec
