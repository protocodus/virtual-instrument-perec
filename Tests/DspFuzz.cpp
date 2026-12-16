#include "FuzzHarness.h"
#include "DSP/PerecEngine.h"

#include <memory>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace protocodus::fuzz;
    Input input { data, size };
    auto engine = std::make_unique<perec::Engine>();
    engine->Prepare(input.Rate());
    perec::Controls controls;
    Sentinels<256> block;

    const auto render = [&](std::size_t frames) {
        block.Arm();
        engine->Render(block.Left(), block.Right(), static_cast<int>(frames));
        block.Check(frames);
    };

    for (int command = 0; command < 64 && !input.Empty(); ++command) {
        switch (input.Pick(6)) {
            case 0:
                controls.level = input.Scalar();
                break;
            case 1:
                controls.release = input.Scalar();
                break;
            case 2:
                engine->LoadPreset(static_cast<int>(input.Byte()) - 4);
                controls = engine->GetControls();
                break;
            case 3:
                engine->Reset();
                break;
            case 4: {
                const std::uint8_t message[3] { input.Byte(), input.Byte(), input.Byte() };
                engine->Midi(message, 1 + static_cast<int>(input.Pick(3)));
                break;
            }
            default:
                engine->Prepare(input.Rate());
                break;
        }
        engine->SetControls(controls);
        render(1 + input.Pick(256));
    }
    return 0;
}
