#include "DSP/PerecEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++gFailures;
    }
}

void CheckRatesAndBlockSizes()
{
    for (const double rate : { 8000.0, 48000.0, 192000.0 }) {
        for (const int blockSize : { 1, 64, 4096 }) {
            perec::Engine engine;
            perec::Controls pre;
            pre.level = 0.8f;
            pre.release = 0.25f;
            engine.SetControls(pre);
            engine.Prepare(rate);

            const std::uint8_t on[3] { 0x90, 60, 100 };
            engine.Midi(on, 3);

            std::vector<float> left(static_cast<std::size_t>(blockSize));
            std::vector<float> right(static_cast<std::size_t>(blockSize));
            float peak = 0.0f;
            const int totalFrames = static_cast<int>(rate * 0.25);
            for (int done = 0; done < totalFrames; done += blockSize) {
                const int n = std::min(blockSize, totalFrames - done);
                engine.Render(left.data(), right.data(), n);
                for (int i = 0; i < n; ++i) {
                    Check(std::isfinite(left[static_cast<std::size_t>(i)]), "left output is finite");
                    Check(std::isfinite(right[static_cast<std::size_t>(i)]), "right output is finite");
                    peak = std::max(peak, std::max(std::fabs(left[static_cast<std::size_t>(i)]),
                                                   std::fabs(right[static_cast<std::size_t>(i)])));
                }
            }
            Check(peak > 0.01f && peak <= engine.OutputCeiling(), "note sounds within ceiling");
        }
    }
}

void CheckSanitization()
{
    perec::Engine engine;
    engine.Prepare(std::numeric_limits<double>::quiet_NaN());

    perec::Controls bad;
    bad.level = std::numeric_limits<float>::quiet_NaN();
    bad.release = std::numeric_limits<float>::infinity();
    engine.SetControls(bad);
    Check(std::isfinite(engine.GetControls().level) && engine.GetControls().level >= 0.0f
              && engine.GetControls().level <= 1.0f,
          "NaN level sanitized");
    Check(std::isfinite(engine.GetControls().release) && engine.GetControls().release >= 0.0f
              && engine.GetControls().release <= 1.0f,
          "Inf release sanitized");

    bad.level = 1.0e20f;
    bad.release = -1.0e20f;
    engine.SetControls(bad);
    Check(engine.GetControls().level == 1.0f, "hot level clamped");
    Check(engine.GetControls().release == 0.0f, "negative release clamped");

    const std::uint8_t on[3] { 0x90, 64, 127 };
    engine.Midi(on, 3);
    std::array<float, 256> left {};
    std::array<float, 256> right {};
    engine.Render(left.data(), right.data(), 256);
    for (int i = 0; i < 256; ++i) {
        Check(std::isfinite(left[static_cast<std::size_t>(i)])
                  && std::isfinite(right[static_cast<std::size_t>(i)]),
              "rendered samples stay finite after extreme controls");
    }
}

void CheckResetEquivalenceAndSilence()
{
    constexpr double kRate = 48000.0;
    constexpr int kFrames = 256;

    perec::Engine fresh;
    fresh.Prepare(kRate);
    fresh.LoadPreset(0);

    perec::Engine reused;
    reused.Prepare(kRate);
    reused.LoadPreset(0);
    const std::uint8_t on[3] { 0x90, 67, 110 };
    const std::uint8_t off[3] { 0x80, 67, 0 };
    reused.Midi(on, 3);
    std::array<float, kFrames> lTmp {};
    std::array<float, kFrames> rTmp {};
    for (int b = 0; b < 20; ++b)
        reused.Render(lTmp.data(), rTmp.data(), kFrames);
    reused.Midi(off, 3);
    for (int b = 0; b < 200; ++b)
        reused.Render(lTmp.data(), rTmp.data(), kFrames);

    // After a release tail drains (0.60 s max + output stage delay), output must return to silence.
    float tailPeak = 0.0f;
    for (int i = 0; i < kFrames; ++i)
        tailPeak = std::max(tailPeak, std::max(std::fabs(lTmp[static_cast<std::size_t>(i)]),
                                               std::fabs(rTmp[static_cast<std::size_t>(i)])));
    Check(tailPeak == 0.0f, "post-release tail drains to silence");

    reused.Reset();
    fresh.Midi(on, 3);
    reused.Midi(on, 3);

    std::array<float, kFrames> lFresh {};
    std::array<float, kFrames> rFresh {};
    std::array<float, kFrames> lReused {};
    std::array<float, kFrames> rReused {};
    for (int b = 0; b < 10; ++b) {
        fresh.Render(lFresh.data(), rFresh.data(), kFrames);
        reused.Render(lReused.data(), rReused.data(), kFrames);
        Check(std::memcmp(lFresh.data(), lReused.data(), sizeof(lFresh)) == 0,
              "Reset matches fresh left channel bit-for-bit");
        Check(std::memcmp(rFresh.data(), rReused.data(), sizeof(rFresh)) == 0,
              "Reset matches fresh right channel bit-for-bit");
    }
}

} // namespace

int main()
{
    CheckRatesAndBlockSizes();
    CheckSanitization();
    CheckResetEquivalenceAndSilence();
    return gFailures == 0 ? 0 : 1;
}
