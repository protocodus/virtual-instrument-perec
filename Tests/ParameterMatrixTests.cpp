// U4 parameter-extremes matrix and U11 parameter reach for Perec's engine,
// through the shared portfolio matrix (Tests/ParameterMatrix.h is a
// byte-identical copy of the master; change it in reason-rack-extensions).
// The device is the eight-slot engine as a front end drives it: normalised
// controls in PerecControls.h's order, MIDI at its sample. The four-slot
// device is the same engine with fewer slots. Its mod wheel is held full:
// the phrases send no CC 1, and a wheel at rest would leave every Mod amount
// silent.

#include "DSP/PerecPresets.h"
#include "ParameterMatrix.h"

#include <cstring>
#include <memory>
#include <string>

namespace {

using namespace perec;
using protocodus::matrix::Case;
using protocodus::matrix::Event;
using protocodus::matrix::Limits;
using protocodus::matrix::Parameter;
using protocodus::matrix::Reach;
using protocodus::matrix::ReachRule;

constexpr int kSlots = 8;
constexpr int kCount = ControlCount(kSlots);

class PerecDevice final : public protocodus::matrix::Device
{
public:
    PerecDevice() : engine_(std::make_unique<Engine>(kSlots)) { Load(0); }

    std::vector<Parameter> Parameters() const override
    {
        std::vector<Parameter> list;
        for (int i = 0; i < kCount; ++i)
        {
            std::string id;
            if (i < kSlots * kPerSlot)
                id = "slot" + std::to_string(i / kPerSlot + 1) + "_" + kSlotControlSuffix[i % kPerSlot];
            else if (i < AmountBase(kSlots))
                id = kDeviceControlId[i - kSlots * kPerSlot];
            else
            {
                const int a = i - AmountBase(kSlots);
                id = "slot" + std::to_string(a / kAmountsPerSlot + 1) + "_" + kTargetSuffix[a % kAmountsPerSlot / kAmounts] +
                     "_" + kAmountSuffix[a % kAmounts];
            }
            list.push_back({id, i < kSlots * kPerSlot && i % kPerSlot == kModel ? kModelSteps : 0, Default(i)});
        }
        return list;
    }

    int PresetCount() const override { return kKitCount; }

    void Prepare(double sampleRate, int) override
    {
        engine_->Prepare(sampleRate);
        engine_->SetModWheel(1.0);
        Apply();
    }

    void LoadPreset(int index) override { Load(index); }

    float GetParameter(std::size_t index) const override { return static_cast<float>(values_[index]); }

    void SetParameter(std::size_t index, float normalised) override
    {
        values_[index] = normalised;
        SetControl(*engine_, static_cast<int>(index), normalised);
    }

    void Process(float* left, float* right, int frames, const Event* events, int eventCount) override
    {
        int done = 0;
        for (int e = 0; e < eventCount; ++e)
        {
            if (events[e].offset > done)
            {
                engine_->Process(left + done, right + done, events[e].offset - done);
                done = events[e].offset;
            }
            engine_->Midi(events[e].bytes, events[e].size);
        }
        if (frames > done)
            engine_->Process(left + done, right + done, frames - done);
    }

    std::vector<std::uint8_t> SaveState() override
    {
        std::vector<std::uint8_t> state(sizeof values_);
        std::memcpy(state.data(), values_, sizeof values_);
        return state;
    }

    void RestoreState(const std::vector<std::uint8_t>& state) override
    {
        if (state.size() != sizeof values_)
            return;
        std::memcpy(values_, state.data(), sizeof values_);
        Apply();
    }

    Limits LimitsFor(const Case&) const override
    {
        Limits limits;
        limits.ceiling = protocodus::OutputStage<2>::kCeiling + 1.0e-6f;
        // A stroke has no note-off: every model rings out as struck, a gong
        // or a bowl for tens of seconds, so no silence is due (the tail must
        // still not grow); and a clave or a closed hat has died long before
        // the held window, so silence there is no fault. Perec.Engine and
        // the reach test's probes show every slot sounding.
        limits.releaseSeconds = -1.0;
        limits.soundsWhileHeld = false;
        return limits;
    }

    ReachRule ReachFor(std::size_t index, float value) const override
    {
        ReachRule rule;
        const int i = static_cast<int>(index);
        if (i >= kSlots * kPerSlot && i < AmountBase(kSlots))
            return rule; // Room and Volume act on everything sounding.
        // An amount follows the rule of the control it moves, its target.
        const bool amount = i >= AmountBase(kSlots);
        const int a = i - AmountBase(kSlots);
        const int slot = amount ? a / kAmountsPerSlot : i / kPerSlot;
        const int target = a % kAmountsPerSlot / kAmounts;
        const int control = !amount ? i % kPerSlot
                            : target < kParams ? kKnob1 + target
                            : target == Engine::kLevelTarget ? kLevel : kPan;
        const Model model = ModelFromNormalized(values_[slot * kPerSlot + kModel]);
        // An amount sweeps its target's whole range: the target starts at
        // the end the amount moves it away from. A Level amount then plays
        // the Level from 1 to the held chord's velocity (100) or the
        // probes' loudest (127) times the amount, the wheel being full.
        const double from = value < 0.5f ? 1.0 : 0.0;
        const double played = !amount ? value : from + (2.0 * value - 1.0) * (a % kAmounts == kVel ? 100.0 / 127.0 : 1.0);
        const double loudest = !amount ? value : from + (2.0 * value - 1.0);
        // Every key plays the slot under test: the reach phrase's keys would
        // otherwise reach only some of the slots. A value that silences the
        // slot would leave T nothing but digital silence, against which the
        // run's last ring and room tail are all the difference; the slot
        // four along then holds claves, every probe chord strikes both (the
        // probes' keys fall on each of the eight pairs' two slots), and T
        // holds the claves alone. Claves are over within 0.2 s, so they mask
        // neither the held window nor the probes' tails.
        const bool silences = (control == kModel && ModelFromNormalized(value) == Model::Empty) ||
                              (control == kLevel && pmath::Min(played, loudest) <= 0.0);
        const int companion = (slot + kSlots / 2) % kSlots;
        for (int s = 0; s < kSlots; ++s)
            if (s != slot)
                rule.with.push_back({static_cast<std::size_t>(s * kPerSlot + kModel),
                                     static_cast<float>(ModelToNormalized(silences && s == companion ? Model::Claves
                                                                                                     : Model::Empty))});
        const auto knob = [&](int k) { return static_cast<std::size_t>(slot * kPerSlot + kKnob1 + k); };
        if (amount)
            rule.with.push_back({static_cast<std::size_t>(slot * kPerSlot + control), static_cast<float>(from)});
        const bool ringingKnob = control >= kKnob1 && control <= kKnob4 && Info(model).params[control - kKnob1].ringing;

        if (control == kModel)
        {
            rule.reach = Reach::NewNotes;
            rule.reason = "a model is built at the slot's next stroke, and the one sounding rings out as struck";
        }
        else if (control >= kKnob1 && control <= kKnob4 && !ringingKnob)
        {
            rule.reach = Reach::NewNotes;
            rule.reason = std::string(Info(model).name) + "'s " + Info(model).params[control - kKnob1].name +
                          " makes another object or shapes the stroke, so it is heard from the next stroke "
                          "(PerecModels.h; Perec.Engine holds every knob to it)";
        }
        else if (model == Model::HiHat && control != kKnob1)
        {
            // A closed hat is over within 0.3 s, before the change; open
            // (Open = 1) it is still at -17 dB 0.6 s after the stroke.
            rule.with.push_back({knob(0), 1.0f});
        }
        else if (model == Model::Shaker && control != kKnob2)
        {
            // A shake of the default length is over before the change; at
            // its longest (Shake = 1) its tail, -65 dB 0.6 s after the
            // stroke, still carries into the held window.
            rule.with.push_back({knob(1), 1.0f});
        }
        if (model == Model::Cymbal && control == kKnob2)
            rule.history = "Wash is the plate's nonlinear coupling, and probe 1 strikes a plate still ringing from "
                           "the long play (T60 6-10 s), whose energy the old Wash had spread up its modes";
        return rule;
    }

private:
    float Default(int index) const
    {
        double values[kCount];
        KitControls(kKits[0], kSlots, values);
        return static_cast<float>(values[index]);
    }

    void Load(int kit)
    {
        KitControls(kKits[kit], kSlots, values_);
        Apply();
    }

    void Apply()
    {
        for (int i = 0; i < kCount; ++i)
            SetControl(*engine_, i, values_[i]);
    }

    std::unique_ptr<Engine> engine_;
    double values_[kCount] {};
};

} // namespace

int main(int argc, char** argv)
{
    return protocodus::matrix::Main(argc, argv, [] { return std::make_unique<PerecDevice>(); });
}
