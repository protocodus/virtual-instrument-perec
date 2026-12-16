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

    Model SlotModel(int slot) const noexcept { return slot_[slot].model; }
    double Param(int slot, int param) const noexcept { return slot_[slot].params[param]; }

    int KeySlot(int key) const noexcept { return ((key % 12) + 12) % 12 % slots_; }
    // The slot a key plays: its own, or the nearest filled one before it;
    // -1 when every slot is empty.
    int ResolveSlot(int key) const noexcept;

    // A stroke: velocity 1 to 127 (outside it, clamped; 0 plays nothing).
    // A stroke has no note-off: every model rings out as struck.
    void NoteOn(int key, int velocity) noexcept;
    // A MIDI message as a host hands it over: note-ons strike, on any
    // channel; everything else is ignored.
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
        double params[kParams] {};
        // The playing instrument no longer matches the parameters.
        bool stale = false;
        int active = 0;
        Cell cell[2];
        Gain left, right;
        double level = 1.0, pan = 0.5;
    };

    void Build(int slot, int cell) noexcept;
    void Release(Cell& cell) noexcept;
    void UpdatePan(Slot& slot) noexcept;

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
    protocodus::OutputStage<2> output_;
};

} // namespace perec
