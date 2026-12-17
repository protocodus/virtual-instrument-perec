#include "PerecEngine.h"

#include "PerecLevels.h"
#include "PerecMath.h"

#include <array>

namespace perec {

namespace {
// A drum room: 6 x 5 m, 3 m high, 0.45 s in the bass (estimate: a small
// live room of the kind percussion is recorded in).
constexpr protocodus::dsp::reverbs::Room kDrumRoom {6.0, 5.0, 3.0, 0.45};

// An instrument is let go once its output has stayed below -140 dBFS for
// 0.1 s at 48 kHz.
constexpr double kQuiet = 1.0e-7;
constexpr int kQuietSamples = 4800;

// The bend glides to the wheel with this time constant, smooth under a
// host's once-a-block steps and quick enough to follow a hand, retuning
// every mode a step every kBendInterval samples (1.3 ms at 48 kHz, too
// short to hear as steps). A moving wheel then costs about a tenth more
// CPU on the heaviest kits; a step every 16 samples cost two fifths
// (development container, 2026-12-17). A wheel held still costs nothing.
constexpr double kBendSeconds = 0.004;
constexpr int kBendInterval = 64;

// An object's seed draws each stroke's small variation of place and
// force. A slot's first object takes its slot's seed; each later one moves
// on by the golden-ratio step, since a slot that has rung out is built anew
// on its next stroke and with the same seed would repeat its first stroke's
// variation exactly: strokes after a rest came out bit-identical, where the
// one object the models were chosen on varied every stroke.
std::uint32_t BuildSeed(int slot, std::uint32_t build)
{
    return 1000u + 77u * static_cast<std::uint32_t>(slot) + 0x9E3779B9u * build;
}
} // namespace

Engine::Engine(int slots) : slots_(slots == 8 ? 8 : 4)
{
    cellBytes_ = InstrumentBytes();
    const std::size_t doubles = cellBytes_ / sizeof(double);
    storage_.reset(new double[doubles * 2 * static_cast<std::size_t>(slots_)]());
    bessel_.reset(new BesselTable);
    bessel_->Compute();
    for (int s = 0; s < kMaxSlots; ++s)
        for (int p = 0; p < kParams; ++p)
            slot_[s].knob[p] = slot_[s].params[p] = 0.5;
}

Engine::~Engine()
{
    for (int s = 0; s < slots_; ++s)
        for (Cell& c : slot_[s].cell)
            Release(c);
}

void Engine::Prepare(double sampleRate)
{
    // A rate no host plays at is taken as 48 kHz; the rest are held to the
    // range the models are designed for.
    fs_ = pmath::IsFinite(sampleRate) && sampleRate > 0.0 ? pmath::Clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
    for (int s = 0; s < slots_; ++s)
    {
        for (Cell& c : slot_[s].cell)
            Release(c);
        slot_[s].stale = false;
        slot_[s].builds = 0;
    }
    room_.Prepare(kDrumRoom, fs_);
    room_.SetSeparation(0.6);
    // The later reflections start after the room's mean free path.
    preSamples_ = pmath::Min(kPreDelay - 1, static_cast<int>(kDrumRoom.MeanFreePath() / 343.0 * fs_));
    for (double& x : preDelay_)
        x = 0.0;
    preHead_ = 0;
    output_.Prepare(fs_);
    glideSamples_ = pmath::Max(1, static_cast<int>(kGlideSeconds * fs_ + 0.5));
    bendCoef_ = 1.0 - pmath::Exp(-kBendInterval / (fs_ * kBendSeconds));
    bendNow_ = bendTarget_;
    bendClock_ = 0;
    // A front end's setup after Prepare takes effect at once again.
    played_ = false;
}

void Engine::Release(Cell& cell) noexcept
{
    if (cell.object)
        cell.object->~Instrument();
    cell.object = nullptr;
    cell.model = Model::Empty;
    cell.quiet = 0;
}

void Engine::Build(int slot, int cell) noexcept
{
    Slot& s = slot_[slot];
    Cell& c = s.cell[cell];
    Release(c);
    void* storage = storage_.get() + (static_cast<std::size_t>(slot) * 2 + static_cast<std::size_t>(cell)) * (cellBytes_ / sizeof(double));
    c.object = Construct(s.model, storage);
    c.object->Prepare(fs_, BuildSeed(slot, s.builds++), s.params, *bessel_);
    c.model = s.model;
    if (bendNow_ != 1.0)
        c.object->Bend(bendNow_);
    c.gain = kLevelGain[static_cast<int>(s.model)];
    for (CloseMic& m : c.mic)
    {
        m = CloseMic();
        m.Prepare(fs_, MicDistance(s.model));
    }
}

void Engine::SetModel(int slot, Model model) noexcept
{
    if (slot < 0 || slot >= slots_ || static_cast<int>(model) < 0 || static_cast<int>(model) > kModelCount)
        return;
    slot_[slot].model = model;
}

void Engine::SetParam(int slot, int param, double value01) noexcept
{
    if (slot < 0 || slot >= slots_ || param < 0 || param >= kParams || !pmath::IsFinite(value01))
        return;
    slot_[slot].knob[param] = pmath::Clamp(value01, 0.0, 1.0);
    Modulate(slot);
}

void Engine::SetLevel(int slot, double value01) noexcept
{
    if (slot < 0 || slot >= slots_ || !pmath::IsFinite(value01))
        return;
    slot_[slot].levelSet = pmath::Clamp(value01, 0.0, 1.0);
    Modulate(slot);
}

void Engine::SetPan(int slot, double value01) noexcept
{
    if (slot < 0 || slot >= slots_ || !pmath::IsFinite(value01))
        return;
    slot_[slot].panSet = pmath::Clamp(value01, 0.0, 1.0);
    Modulate(slot);
}

void Engine::SetVelocityAmount(int slot, int target, double amount) noexcept
{
    if (slot < 0 || slot >= slots_ || target < 0 || target >= kTargets || !pmath::IsFinite(amount))
        return;
    slot_[slot].vel[target] = pmath::Clamp(amount, -1.0, 1.0);
    Modulate(slot);
}

void Engine::SetModAmount(int slot, int target, double amount) noexcept
{
    if (slot < 0 || slot >= slots_ || target < 0 || target >= kTargets || !pmath::IsFinite(amount))
        return;
    slot_[slot].mod[target] = pmath::Clamp(amount, -1.0, 1.0);
    Modulate(slot);
}

void Engine::SetModWheel(double value01) noexcept
{
    if (!pmath::IsFinite(value01))
        return;
    const double v = pmath::Clamp(value01, 0.0, 1.0);
    if (v == wheel_)
        return;
    wheel_ = v;
    for (int s = 0; s < slots_; ++s)
        Modulate(s);
}

void Engine::SetPitchBend(double bipolar) noexcept
{
    if (!pmath::IsFinite(bipolar))
        return;
    bendTarget_ = pmath::Exp(pmath::Clamp(bipolar, -1.0, 1.0) * kBendSemitones / 12.0 * 0.69314718055994531);
    if (!played_ && bendNow_ != bendTarget_)
    {
        bendNow_ = bendTarget_;
        ApplyBend();
    }
}

void Engine::ApplyBend() noexcept
{
    for (int s = 0; s < slots_; ++s)
        for (Cell& c : slot_[s].cell)
            if (c.object)
                c.object->Bend(bendNow_);
}

void Engine::Modulate(int slot, bool stroke) noexcept
{
    Slot& s = slot_[slot];
    const auto played = [&](double set, int target) {
        return pmath::Clamp(set + s.vel[target] * s.velocity + s.mod[target] * wheel_, 0.0, 1.0);
    };
    bool changed = false;
    for (int p = 0; p < kParams; ++p)
    {
        const double v = played(s.knob[p], p);
        changed = changed || v != s.params[p];
        s.params[p] = v;
    }
    // An instrument of another model (the slot was emptied or changed and
    // not struck since) is never struck again unless the model comes back:
    // then it must be built anew with these parameters.
    if (changed)
    {
        Cell& c = s.cell[s.active];
        if (!c.object || c.model != s.model || s.stale || !c.object->Update(s.params))
            s.stale = true;
    }
    const double level = FaderGain(played(s.levelSet, kLevelTarget)), pan = played(s.panSet, kPanTarget);
    if (level != s.level || pan != s.pan)
    {
        s.level = level;
        s.pan = pan;
        UpdatePan(s, stroke);
    }
}

void Engine::UpdatePan(Slot& s, bool stroke) noexcept
{
    const double left = s.level * pmath::Min(1.0, 2.0 * (1.0 - s.pan)), right = s.level * pmath::Min(1.0, 2.0 * s.pan);
    if (stroke)
    {
        s.left = Gain {left, left};
        s.right = Gain {right, right};
        return;
    }
    Glide(s.left, left);
    Glide(s.right, right);
}

void Engine::Glide(Gain& gain, double target) noexcept
{
    gain.target = target;
    if (!played_ || target == gain.value)
    {
        gain.value = target;
        gain.remaining = 0;
        return;
    }
    gain.remaining = glideSamples_;
    gain.step = (target - gain.value) / glideSamples_;
}

int Engine::ResolveSlot(int key) const noexcept
{
    const int own = KeySlot(key);
    for (int back = 0; back < slots_; ++back)
    {
        const int s = (own - back + slots_) % slots_;
        if (slot_[s].model != Model::Empty)
            return s;
    }
    return -1;
}

void Engine::NoteOn(int key, int velocity) noexcept
{
    const int s = ResolveSlot(key);
    if (s < 0 || velocity <= 0)
        return;
    Slot& slot = slot_[s];
    // The stroke's velocity moves the targets that follow it before it lands.
    slot.velocity = pmath::Clamp(velocity / 127.0, 0.0, 1.0);
    Modulate(s, true);
    if (slot.stale || slot.cell[slot.active].model != slot.model)
    {
        slot.active ^= 1;
        Build(s, slot.active);
        slot.stale = false;
    }
    slot.cell[slot.active].object->Strike(slot.velocity);
}

void Engine::Midi(const std::uint8_t* bytes, int size) noexcept
{
    if (size < 3)
        return;
    switch (bytes[0] & 0xF0)
    {
    case 0x90: NoteOn(bytes[1] & 0x7F, bytes[2] & 0x7F); break;
    case 0xB0:
        if ((bytes[1] & 0x7F) == 1)
            SetModWheel((bytes[2] & 0x7F) / 127.0);
        break;
    case 0xE0:
    {
        // 14 bits, 8192 at rest; both ends reach the full two semitones.
        const int value = (bytes[1] & 0x7F) | (bytes[2] & 0x7F) << 7;
        SetPitchBend(value < 8192 ? (value - 8192) / 8192.0 : (value - 8192) / 8191.0);
        break;
    }
    default: break;
    }
}

int Engine::LiveInstruments() const noexcept
{
    int n = 0;
    for (int s = 0; s < slots_; ++s)
        for (const Cell& c : slot_[s].cell)
            n += c.object ? 1 : 0;
    return n;
}

void Engine::Process(float* left, float* right, int frames) noexcept
{
    Process(left, right, frames, nullptr, nullptr);
}

void Engine::Process(float* left, float* right, int frames, float* const* directLeft,
                     float* const* directRight) noexcept
{
    played_ = true;
    for (int i = 0; i < frames; ++i)
    {
        if (bendNow_ != bendTarget_ && ++bendClock_ >= kBendInterval)
        {
            bendClock_ = 0;
            bendNow_ += bendCoef_ * (bendTarget_ - bendNow_);
            if (pmath::Abs(bendTarget_ - bendNow_) < 1.0e-6)
                bendNow_ = bendTarget_;
            ApplyBend();
        }
        double l = 0.0, r = 0.0;
        for (int s = 0; s < slots_; ++s)
        {
            Slot& slot = slot_[s];
            const double gainLeft = slot.left.Next(), gainRight = slot.right.Next();
            float* const dl = directLeft ? directLeft[s] : nullptr;
            float* const dr = directRight ? directRight[s] : nullptr;
            const bool direct = dl || dr;
            double ownLeft = 0.0, ownRight = 0.0;
            for (int k = 0; k < 2; ++k)
            {
                Cell& c = slot.cell[k];
                if (!c.object)
                    continue;
                double sl = 0.0, sr = 0.0;
                c.object->Process(sl, sr);
                const double ol = c.gain * c.mic[0].Process(sl);
                const double orr = c.gain * c.mic[1].Process(sr);
                // The main mix adds every cell in turn, as it always has, so
                // a device without direct outputs renders the same samples.
                if (direct)
                {
                    ownLeft += gainLeft * ol;
                    ownRight += gainRight * orr;
                }
                else
                {
                    l += gainLeft * ol;
                    r += gainRight * orr;
                }
                // Every instrument is let go once it has rung out, so a
                // silent slot costs nothing; the slot's next stroke builds
                // its model afresh, which sounds as the old one would have
                // (Perec.Engine's Knobs holds a built object to that).
                c.quiet = pmath::Abs(ol) + pmath::Abs(orr) < kQuiet ? c.quiet + 1 : 0;
                if (c.quiet >= kQuietSamples)
                    Release(c);
            }
            if (dl)
                dl[i] = static_cast<float>(ownLeft);
            if (dr)
                dr[i] = static_cast<float>(ownRight);
        }
        preHead_ = (preHead_ + 1) % kPreDelay;
        preDelay_[preHead_] = 0.5 * (l + r);
        const double late = preDelay_[(preHead_ - preSamples_ + kPreDelay) % kPreDelay];
        double wl = 0.0, wr = 0.0;
        room_.Process(late, wl, wr);
        const double wet = wet_.Next(), volume = volume_.Next();
        std::array<float, 2> frame {static_cast<float>(volume * (l + wet * wl)), static_cast<float>(volume * (r + wet * wr))};
        output_.Process(frame);
        left[i] = frame[0];
        right[i] = frame[1];
    }
}

} // namespace perec
