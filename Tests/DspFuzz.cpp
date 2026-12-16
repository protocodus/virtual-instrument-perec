// U4 input fuzzing of the JUCE-free engine through the shared portfolio
// harness (Tests/FuzzHarness.h is a byte-identical copy of the master; change
// it in reason-rack-extensions). Every input starts from a fresh engine, so a
// saved crash replays alone; commands and rendered frames are bounded
// whatever the input length.
#include "DSP/PerecPresets.h"
#include "FuzzHarness.h"

#include <cmath>
#include <memory>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace protocodus::fuzz;
    Input input {data, size};

    auto engine = std::make_unique<perec::Engine>(input.Byte() & 1 ? 8 : 4);
    engine->Prepare(input.Rate());
    perec::LoadKit(*engine, perec::kKits[input.Pick(perec::kKitCount)]);
    const int controls = perec::ControlCount(engine->Slots());

    constexpr std::size_t maxFrames = 512;
    Sentinels<maxFrames> block;
    for (int command = 0; command < 64 && !input.Empty(); ++command)
    {
        switch (input.Pick(6))
        {
        case 0:
        { // any channel message, including truncated ones
            const std::uint8_t bytes[3] = {input.Byte(), input.Byte(), input.Byte()};
            engine->Midi(bytes, static_cast<int>(input.Pick(4)));
            break;
        }
        case 1:
        case 2: // a stroke, twice as often as the rest; out of range included
            engine->NoteOn(static_cast<int>(input.Byte()) - 64, static_cast<int>(input.Byte()) - 64);
            break;
        case 3: // one control, from its normalised position: any float
            perec::SetControl(*engine, static_cast<int>(input.Pick(static_cast<std::size_t>(controls) + 2)) - 1,
                              input.Scalar());
            break;
        case 4: // the engine's own setters, raw
            switch (input.Pick(5))
            {
            case 0: engine->SetModel(static_cast<int>(input.Pick(10)) - 1, static_cast<perec::Model>(input.Pick(30) - 2)); break;
            case 1: engine->SetParam(static_cast<int>(input.Pick(10)) - 1, static_cast<int>(input.Pick(6)) - 1, input.Scalar() * 4.0); break;
            case 2: engine->SetLevel(static_cast<int>(input.Pick(10)) - 1, input.Scalar() * 4.0); break;
            case 3: engine->SetPan(static_cast<int>(input.Pick(10)) - 1, input.Scalar() * 4.0); break;
            default: engine->SetRoom(input.Scalar() * 4.0); break;
            }
            break;
        default:
            perec::LoadKit(*engine, perec::kKits[input.Pick(perec::kKitCount)]);
            break;
        }
        const auto frames = 1 + input.Word() % maxFrames;
        block.Arm();
        engine->Process(block.Left(), block.Right(), static_cast<int>(frames));
        block.Check(frames);
        // The output stage's peak limiter holds every sample at -1.5 dBFS,
        // to the few ulps its float gain can add (the matrix's 1e-6).
        constexpr float ceiling = protocodus::OutputStage<2>::kCeiling + 1.0e-6f;
        for (std::size_t i = 0; i < frames; ++i)
            Require(std::fabs(block.Left()[i]) <= ceiling && std::fabs(block.Right()[i]) <= ceiling);
        Require(engine->LiveInstruments() >= 0 && engine->LiveInstruments() <= 2 * engine->Slots());
    }
    return 0;
}
