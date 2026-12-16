#include "PresetDemoRenderer.h"
#include "DSP/PerecEngine.h"

#include <memory>

namespace {

class PerecVoice final : public protocodus::demos::Voice {
public:
    PerecVoice(std::size_t preset, double rate)
    {
        engine_.Prepare(rate);
        engine_.LoadPreset(static_cast<int>(preset));
    }

    void Midi(const std::uint8_t* bytes, int size) override { engine_.Midi(bytes, size); }
    void Render(float* left, float* right, int frames) override { engine_.Render(left, right, frames); }

private:
    perec::Engine engine_;
};

} // namespace

int main(int argc, char** argv)
{
    protocodus::demos::Instrument instrument;
    instrument.name = "Perec";
    for (const auto& preset : perec::kPresets)
        instrument.presets.emplace_back(preset.name);
    instrument.cpuBudget = 0.50;
    instrument.open = [](std::size_t preset, double rate, int, std::uint32_t) {
        return std::make_unique<PerecVoice>(preset, rate);
    };
    return protocodus::demos::Main(argc, argv, instrument);
}
