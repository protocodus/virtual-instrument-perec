#pragma once

// One Perec instrument: the physical object a slot holds. It is a single
// object, as the real one is: a new stroke lands on whatever is still
// ringing, and two strikers (two hands or sticks) alternate so rolls and
// flams land as they would.

#include "PerecModels.h"
#include "PerecParts.h"

#include <cstddef>
#include <cstdint>

namespace perec {

class Instrument
{
public:
    virtual ~Instrument() = default;
    // Builds the object for these parameters (kParams values, 0..1). Real
    // time, and the costliest call here: up to 0.2 ms for a large drum at
    // 48 kHz on the development machine. `bessel` must outlive the object.
    virtual void Prepare(double sampleRate, std::uint32_t seed, const double* params, const BesselTable& bessel) = 0;
    // Applies the parameters to the ringing object and returns true; or
    // returns false and changes nothing when they describe another object (a
    // new size or tuning), which only a new Prepare builds.
    virtual bool Update(const double* params) = 0;
    virtual void Strike(double velocity01) = 0;
    // The player's pitch bend, a frequency ratio (1: none): every resonance
    // the object tunes moves by it, ringing or not, keeping its phase and
    // amplitude. A newly prepared object is unbent.
    virtual void Bend(double ratio) = 0;
    // Adds one sample of dry stereo output.
    virtual void Process(double& left, double& right) = 0;
};

// The storage one instrument of any model needs (bytes, a multiple of 8;
// every instrument is aligned as a double at most).
std::size_t InstrumentBytes() noexcept;

// Constructs `model` (not Empty) in `storage`, which holds InstrumentBytes()
// bytes aligned to 8; the caller destroys it with ~Instrument(). Nothing is
// allocated. Call Prepare before anything else.
Instrument* Construct(Model model, void* storage) noexcept;

} // namespace perec
