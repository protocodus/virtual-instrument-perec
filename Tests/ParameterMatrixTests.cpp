#include "ParameterMatrix.h"
#include "DSP/PerecEngine.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace {

using protocodus::matrix::Parameter;

class PerecDevice final : public protocodus::matrix::Device {
public:
    std::vector<Parameter> Parameters() const override
    {
        const perec::Controls d;
        return {
            { "Level", 0, d.level },
            { "Release", 0, d.release }
        };
    }

    int PresetCount() const override { return static_cast<int>(perec::kPresets.size()); }

    void Prepare(double rate, int) override { engine_.Prepare(rate); }

    void LoadPreset(int index) override { engine_.LoadPreset(index); }

    float GetParameter(std::size_t i) const override
    {
        const auto& c = engine_.GetControls();
        return i == 0 ? c.level : c.release;
    }

    void SetParameter(std::size_t i, float v) override
    {
        auto c = engine_.GetControls();
        if (i == 0)
            c.level = v;
        else
            c.release = v;
        engine_.SetControls(c);
    }

    void Process(float* l, float* r, int frames, const protocodus::matrix::Event* events, int count) override
    {
        int done = 0;
        for (int e = 0; e <= count; ++e) {
            const int until = e < count ? events[e].offset : frames;
            if (until > done)
                engine_.Render(l + done, r + done, until - done);
            done = std::max(done, until);
            if (e < count)
                engine_.Midi(events[e].bytes, events[e].size);
        }
    }

    std::vector<std::uint8_t> SaveState() override
    {
        std::vector<std::uint8_t> state(2 * sizeof(float));
        for (std::size_t i = 0; i < 2; ++i) {
            const float v = GetParameter(i);
            std::memcpy(&state[i * sizeof(v)], &v, sizeof(v));
        }
        return state;
    }

    void RestoreState(const std::vector<std::uint8_t>& state) override
    {
        for (std::size_t i = 0; i < 2 && (i + 1) * sizeof(float) <= state.size(); ++i) {
            float v = 0.0f;
            std::memcpy(&v, &state[i * sizeof(v)], sizeof(v));
            SetParameter(i, v);
        }
    }

    protocodus::matrix::Limits LimitsFor(const protocodus::matrix::Case& c) const override
    {
        protocodus::matrix::Limits limits;
        limits.soundsWhileHeld = c.values[0] > 0.0f;
        return limits;
    }

private:
    perec::Engine engine_;
};

} // namespace

int main(int argc, char** argv)
{
    protocodus::matrix::Options options;
    return protocodus::matrix::Main(argc, argv, [] { return std::make_unique<PerecDevice>(); }, options);
}
