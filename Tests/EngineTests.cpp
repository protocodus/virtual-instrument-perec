// The models, the slots and the key map: what every knob reaches and when,
// that a ringing object is the one a stroke would build, the kits and
// controls, and the bounds a host may push.

#include "DSP/PerecControls.h"
#include "DSP/PerecEngine.h"
#include "DSP/PerecInstruments.h"
#include "DSP/PerecPresets.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

// Counts heap allocations while `counting` is set, to show the real-time
// calls allocate nothing. GCC pairs the replaced operator new with the
// free() in the replaced delete once both are inlined, and warns of a
// mismatch that is not one.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
namespace {
std::atomic<bool> counting {false};
std::atomic<int> allocations {0};
} // namespace

void* operator new(std::size_t size)
{
    if (counting)
        ++allocations;
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace perec;

int failures = 0;

void Check(bool ok, const std::string& what)
{
    if (!ok)
    {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

constexpr double kRate = 48000.0;
constexpr float kCeiling = protocodus::OutputStage<2>::kCeiling + 1.0e-6f;

// A stroke, or a control change, at a sample.
struct Event
{
    int at;
    int key = -1;      // >= 0: a stroke on this key
    int velocity = 100;
    int control = -1;  // >= 0: SetControl(control, value)
    double value = 0.0;
};

struct Audio
{
    std::vector<float> left, right;
};

// Renders `frames` in blocks of at most `block`, each event at its sample.
Audio Play(Engine& e, const std::vector<Event>& events, int frames, int block = 64)
{
    Audio a;
    a.left.assign(static_cast<std::size_t>(frames), 0.0f);
    a.right.assign(static_cast<std::size_t>(frames), 0.0f);
    std::size_t next = 0;
    for (int done = 0; done < frames;)
    {
        while (next < events.size() && events[next].at <= done)
        {
            const Event& ev = events[next++];
            if (ev.control >= 0)
                SetControl(e, ev.control, ev.value);
            if (ev.key >= 0)
                e.NoteOn(ev.key, ev.velocity);
        }
        int n = std::min(block, frames - done);
        if (next < events.size())
            n = std::min(n, events[next].at - done);
        e.Process(a.left.data() + done, a.right.data() + done, n);
        done += n;
    }
    return a;
}

std::unique_ptr<Engine> Fresh(int slots, const Kit& kit = kKits[0])
{
    auto e = std::make_unique<Engine>(slots);
    e->Prepare(kRate);
    LoadKit(*e, kit);
    return e;
}

double Peak(const Audio& a, std::size_t from = 0, std::size_t to = std::numeric_limits<std::size_t>::max())
{
    double peak = 0.0;
    const std::size_t end = std::min(to, a.left.size());
    for (std::size_t i = from; i < end; ++i)
        peak = std::max({peak, std::fabs(static_cast<double>(a.left[i])), std::fabs(static_cast<double>(a.right[i]))});
    return peak;
}

// The largest difference between two renders over [from, to), in dB of
// b's peak there; -400 when they are identical.
double DifferenceDb(const Audio& a, const Audio& b, std::size_t from, std::size_t to)
{
    double diff = 0.0;
    const std::size_t end = std::min(to, a.left.size());
    for (std::size_t i = from; i < end; ++i)
        diff = std::max({diff, std::fabs(static_cast<double>(a.left[i]) - b.left[i]),
                         std::fabs(static_cast<double>(a.right[i]) - b.right[i])});
    const double peak = Peak(b, from, to);
    return diff > 0.0 && peak > 0.0 ? 20.0 * std::log10(diff / peak) : -400.0;
}

bool Same(const Audio& a, const Audio& b)
{
    return a.left == b.left && a.right == b.right;
}

std::string Name(Model m, int knob)
{
    return std::string(Info(m).name) + " " + Info(m).params[knob].name;
}

// C plays slot 1, C# slot 2 and on through the slots, in every octave; an
// empty slot's keys play the nearest filled slot before it.
void KeyMap()
{
    auto four = std::make_unique<Engine>(4);
    auto eight = std::make_unique<Engine>(8);
    for (int key = 0; key < 128; ++key)
    {
        Check(four->KeySlot(key) == key % 12 % 4, "four slots: key " + std::to_string(key));
        Check(eight->KeySlot(key) == key % 12 % 8, "eight slots: key " + std::to_string(key));
    }
    Check(four->KeySlot(-1) == 3 && eight->KeySlot(-1) == 3, "a negative key is B");
    Check(eight->KeySlot(67) == 7 && eight->KeySlot(68) == 0 && eight->KeySlot(71) == 3,
          "eight slots: G plays slot 8, G# to B slots 1 to 4");

    Engine& e = *four;
    e.Prepare(kRate);
    Check(e.ResolveSlot(60) == -1, "every slot empty: no key plays");
    e.SetModel(2, Model::Claves);
    for (int key = 0; key < 128; ++key)
        Check(e.ResolveSlot(key) == 2, "one filled slot plays on every key");
    e.SetModel(0, Model::Kick);
    Check(e.ResolveSlot(60) == 0 && e.ResolveSlot(61) == 0, "C# (slot 2 empty) plays slot 1");
    Check(e.ResolveSlot(62) == 2 && e.ResolveSlot(63) == 2, "D# (slot 4 empty) plays slot 3");
    e.SetModel(0, Model::Empty);
    e.SetModel(3, Model::Shaker);
    Check(e.ResolveSlot(60) == 3 && e.ResolveSlot(61) == 3, "C and C# wrap back to slot 4");
}

// Every knob does what PerecModels.h says: a ringing knob reaches the
// object already sounding, and every other is heard from the next stroke.
// And an object a change reaches as it rings is the object a stroke would
// build with that change: no setting depends on the order it was set in.
void Knobs()
{
    std::unique_ptr<BesselTable> bessel(new BesselTable);
    bessel->Compute();
    const std::size_t doubles = InstrumentBytes() / sizeof(double);
    std::unique_ptr<double[]> a(new double[doubles]()), b(new double[doubles]());
    for (int m = 0; m < kModelCount; ++m)
    {
        const Model model = static_cast<Model>(m);
        double def[kParams];
        for (int q = 0; q < kParams; ++q)
            def[q] = Info(model).params[q].def;
        for (int q = 0; q < kParams; ++q)
        {
            bool built = false;
            double ringingDb = -400.0;
            for (double v : {0.0, 0.3, 0.7, 1.0})
            {
                double p[kParams];
                std::copy(def, def + kParams, p);
                p[q] = v;
                // Changed 50 ms into a stroke, against the stroke unchanged.
                Instrument* x = Construct(model, a.get());
                Instrument* y = Construct(model, b.get());
                x->Prepare(kRate, 1077, def, *bessel);
                y->Prepare(kRate, 1077, def, *bessel);
                x->Strike(0.8);
                y->Strike(0.8);
                bool live = true;
                double diff = 0.0, peak = 0.0;
                for (int i = 0; i < 48000; ++i)
                {
                    if (i == 2400)
                        live = x->Update(p);
                    double l = 0.0, r = 0.0, l2 = 0.0, r2 = 0.0;
                    x->Process(l, r);
                    y->Process(l2, r2);
                    if (i >= 2400)
                    {
                        diff = std::max({diff, std::fabs(l - l2), std::fabs(r - r2)});
                        peak = std::max({peak, std::fabs(l2), std::fabs(r2)});
                    }
                }
                x->~Instrument();
                y->~Instrument();
                built = built || !live;
                if ((v == 0.0 || v == 1.0) && v != def[q] && diff > 0.0)
                    ringingDb = std::max(ringingDb, 20.0 * std::log10(diff / peak));
                if (!live)
                    continue;

                // Built at the defaults and given p, then left to settle, a
                // stroke must sound as one built with p, to the bit.
                x = Construct(model, a.get());
                y = Construct(model, b.get());
                x->Prepare(kRate, 1077, def, *bessel);
                x->Update(p);
                y->Prepare(kRate, 1077, p, *bessel);
                for (int i = 0; i < 96000; ++i)
                {
                    double l = 0.0, r = 0.0;
                    x->Process(l, r);
                    l = r = 0.0;
                    y->Process(l, r);
                }
                x->Strike(0.8);
                y->Strike(0.8);
                bool same = true;
                for (int i = 0; i < 24000 && same; ++i)
                {
                    double l = 0.0, r = 0.0, l2 = 0.0, r2 = 0.0;
                    x->Process(l, r);
                    y->Process(l2, r2);
                    same = l == l2 && r == r2;
                }
                x->~Instrument();
                y->~Instrument();
                Check(same, Name(model, q) + " at " + std::to_string(v) + ": changed while built differs from built with it");
            }
            // The classification's bar: a ringing knob moves the ringing
            // object by more than -60 dB of its peak.
            const bool ringing = !built && ringingDb > -60.0;
            Check(ringing == Info(model).params[q].ringing,
                  Name(model, q) + (ringing ? " reaches the ringing object" : " waits for the next stroke") +
                      " (" + std::to_string(static_cast<int>(ringingDb)) + " dB), against PerecModels.h");
        }
    }
}

// Through the engine, every knob of every model moved to either end is
// heard on the next stroke, and on a held stroke only when it is ringing.
void KnobsReachTheEngine()
{
    for (int m = 0; m < kModelCount; ++m)
    {
        const Model model = static_cast<Model>(m);
        for (int q = 0; q < kParams; ++q)
        {
            const double def = Info(model).params[q].def;
            const double far = def < 0.5 ? 1.0 : 0.0;
            const int knob = kKnob1 + q;
            const std::vector<Event> strokes {{0, 60, 100}, {24000, 60, 100}};
            auto plain = Fresh(4);
            plain->SetModel(0, model);
            for (int k = 0; k < kParams; ++k)
                plain->SetParam(0, k, Info(model).params[k].def);
            const Audio r = Play(*plain, strokes, 48000);

            auto moved = Fresh(4);
            moved->SetModel(0, model);
            for (int k = 0; k < kParams; ++k)
                moved->SetParam(0, k, Info(model).params[k].def);
            std::vector<Event> events = strokes;
            events.insert(events.begin() + 1, Event {2400, -1, 0, knob, far});
            const Audio t = Play(*moved, events, 48000);

            const double held = DifferenceDb(t, r, 2400, 24000);
            const double next = DifferenceDb(t, r, 24000, 48000);
            Check(next > -40.0, Name(model, q) + " is not heard on the next stroke (" + std::to_string(next) + " dB)");
            if (!Info(model).params[q].ringing)
                Check(held < -60.0, Name(model, q) + " changes a stroke already sounding (" + std::to_string(held) + " dB)");
        }
    }
}

// A new model is heard from the slot's next stroke, while the old one rings
// out beside it and is let go once silent.
void ModelChange()
{
    auto e = Fresh(4);
    for (int s = 1; s < 4; ++s)
        e->SetModel(s, Model::Empty);
    e->SetModel(0, Model::Claves);
    Play(*e, {{0, 60, 120}}, 4800);
    Check(e->LiveInstruments() == 1, "one stroke, one instrument");
    e->SetModel(0, Model::ChineseGong);
    Check(e->LiveInstruments() == 1, "a new model waits for the next stroke");
    const Audio a = Play(*e, {{0, 60, 120}}, 480);
    Check(e->LiveInstruments() == 2, "the old model rings out beside the new");
    Check(Peak(a) > 0.0, "the new model sounds");
    Play(*e, {}, 3 * 48000);
    Check(e->LiveInstruments() == 1, "the old model is let go once it has rung out, the gong rings on");

    e->SetModel(0, Model::Kick);
    Play(*e, {{0, 60, 120}}, 4800);
    e->SetModel(0, Model::Empty);
    Play(*e, {}, 5 * 48000);
    Check(e->LiveInstruments() == 1, "an emptied slot lets its kick go once it has rung out");
    const Audio silent = Play(*e, {{0, 60, 127}}, 4800);
    Check(Peak(silent) < 0.01, "every slot empty: a key strikes nothing");

    // A slot that has rung out costs nothing until struck, and its next
    // stroke sounds as the first did.
    auto quiet = Fresh(4);
    const Audio first = Play(*quiet, {{0, 60, 100}}, 24000);
    Play(*quiet, {}, 10 * 48000);
    Check(quiet->LiveInstruments() == 0, "a kick that has rung out is let go");
    Check(DifferenceDb(Play(*quiet, {{0, 60, 100}}, 24000), first, 0, 24000) < -100.0,
          "a slot built again sounds as it did");

    // Emptied while ringing, a knob changed, then the model back: the next
    // stroke is built with the knob, not the old object struck again.
    auto f = Fresh(4);
    auto g = Fresh(4);
    for (Engine* x : {f.get(), g.get()})
    {
        for (int s = 1; s < 4; ++s)
            x->SetModel(s, Model::Empty);
        x->SetModel(0, Model::Tom);
    }
    Play(*f, {{0, 60, 100}}, 2400);
    f->SetModel(0, Model::Empty);
    f->SetParam(0, 1, 0.9);
    f->SetModel(0, Model::Tom);
    g->SetParam(0, 1, 0.9);
    const Audio fa = Play(*f, {{48000, 60, 100}}, 96000);
    const Audio ga = Play(*g, {{48000 + 2400, 60, 100}}, 96000 + 2400);
    Audio gs;
    gs.left.assign(ga.left.begin() + 2400, ga.left.end());
    gs.right.assign(ga.right.begin() + 2400, ga.right.end());
    // Only the first stroke's ring, still sounding in f, tells them apart
    // (-51 dB); the old object struck again would differ by the tuning.
    Check(DifferenceDb(fa, gs, 48000 + 24000, 96000) < -40.0, "a knob changed while the slot was empty reaches its next stroke");
}

// Any block cutting, and a second engine, give the same samples.
void Partitions()
{
    std::vector<Event> phrase;
    for (int i = 0; i < 32; ++i)
        phrase.push_back({i * 3001, 60 + (i * 5) % 12, 40 + (i * 37) % 88});
    phrase.push_back({20000, -1, 0, kPerSlot * 2 + kKnob2, 0.9});
    phrase.push_back({40000, -1, 0, kPerSlot * 5 + kModel, ModelToNormalized(Model::Udu)});
    phrase.push_back({50000, -1, 0, ControlCount(8) - 2, 0.6});
    std::sort(phrase.begin(), phrase.end(), [](const Event& a, const Event& b) { return a.at < b.at; });
    const int frames = 120000;
    auto reference = Fresh(8);
    const Audio r = Play(*reference, phrase, frames, 64);
    Check(Peak(r) > 0.01, "the partition phrase sounds");
    for (int block : {1, 7, 256, 4096})
    {
        auto e = Fresh(8);
        Check(Same(Play(*e, phrase, frames, block), r), "block size " + std::to_string(block) + " changes the samples");
    }
}

// The kits and controls agree: a kit's normalised controls play its models
// and knobs, and a model's switch position names it back.
void KitsAndControls()
{
    for (int m = 0; m <= kModelCount; ++m)
        Check(ModelFromNormalized(ModelToNormalized(static_cast<Model>(m))) == static_cast<Model>(m),
              "model " + std::to_string(m) + " round-trips its switch position");
    Check(ModelFromNormalized(std::numeric_limits<double>::quiet_NaN()) == Model::Empty, "a NaN model is Empty");
    for (const Kit& kit : kKits)
        for (int slots : {4, 8})
        {
            auto e = Fresh(slots, kit);
            for (int s = 0; s < slots; ++s)
            {
                Check(e->SlotModel(s) == kit.slot[s].model, std::string(kit.name) + ": slot model");
                for (int q = 0; q < kParams && kit.slot[s].model != Model::Empty; ++q)
                {
                    const double want = kit.slot[s].knob[q] >= 0.0 ? kit.slot[s].knob[q]
                                                                    : Info(kit.slot[s].model).params[q].def;
                    Check(e->Param(s, q) == want, std::string(kit.name) + ": slot knob");
                }
            }
            // Every slot of the kit sounds.
            std::vector<Event> strokes;
            for (int s = 0; s < slots; ++s)
                strokes.push_back({s * 24000, 60 + s, 110});
            const Audio a = Play(*e, strokes, slots * 24000);
            for (int s = 0; s < slots; ++s)
                Check(Peak(a, static_cast<std::size_t>(s) * 24000, static_cast<std::size_t>(s + 1) * 24000) > 0.003,
                      std::string(kit.name) + ": slot " + std::to_string(s + 1) + " sounds");
        }
}

// A slot given its own output leaves the main mix and the room and plays
// there, dry, after its Level and Pan; the other slots' mix is unchanged.
void DirectOutputs()
{
    constexpr int kFrames = 48000;
    struct Render
    {
        Audio main, own;
    };
    // Slot 1 (key 60) on its own output, struck at velocity 120, in blocks
    // of `block`.
    const auto play = [](Engine& e, int key, int block) {
        Render out;
        for (Audio* a : {&out.main, &out.own})
        {
            a->left.assign(kFrames, 0.0f);
            a->right.assign(kFrames, 0.0f);
        }
        e.NoteOn(key, 120);
        for (int done = 0; done < kFrames; done += block)
        {
            const int n = std::min(block, kFrames - done);
            float* l[Engine::kMaxSlots] {};
            float* r[Engine::kMaxSlots] {};
            l[0] = out.own.left.data() + done;
            r[0] = out.own.right.data() + done;
            e.Process(out.main.left.data() + done, out.main.right.data() + done, n, l, r);
        }
        return out;
    };
    auto a = Fresh(4);
    const Render x = play(*a, 60, 64);
    Check(Peak(x.own) > 0.01, "direct: slot 1 plays on its own output");
    Check(Peak(x.main) == 0.0, "direct: slot 1 leaves the main mix and the room");

    auto b = Fresh(4);
    SetControl(*b, ControlCount(4) - 2, 1.0);
    SetControl(*b, ControlCount(4) - 1, 0.2);
    Check(Same(play(*b, 60, 64).own, x.own), "direct: Room and Volume do not reach a direct output");

    auto c = Fresh(4);
    SetControl(*c, kLevel, 0.4);
    Check(Peak(play(*c, 60, 64).own) < 0.5 * Peak(x.own), "direct: the slot's Level reaches its output");

    for (int block : {1, 7, 4096})
    {
        auto e = Fresh(4);
        Check(Same(play(*e, 60, block).own, x.own), "direct: block size " + std::to_string(block) + " changes the samples");
    }

    // Slot 2 (key 61) in the main mix, with slot 1 direct, plays exactly as
    // it does with no direct outputs at all.
    auto d = Fresh(4);
    auto f = Fresh(4);
    const Render y = play(*d, 61, 64);
    const Audio z = Play(*f, {{0, 61, 120}}, kFrames);
    Check(Peak(y.own) == 0.0, "direct: another slot's stroke stays off slot 1's output");
    Check(Same(y.main, z), "direct: the main mix of the other slots is unchanged");
}

// Notes on any channel strike; note-offs, a velocity of 0 and other
// messages do nothing.
// A Level or Volume moved while a slot rings glides there over 2.5 ms
// instead of stepping: Volume to 0 a tenth of a second into a kick leaves the
// output most of its level for the glide's first quarter, then nothing.
void GainsGlide()
{
    constexpr int kAt = 4800, kFrames = 9600;
    const int lookAhead = Fresh(4)->Latency();
    const int glide = static_cast<int>(0.0025 * kRate + 0.5);
    for (const int control : {ControlCount(4) - kDeviceControls + kVolume, static_cast<int>(kLevel)})
    {
        auto steady = Fresh(4), moved = Fresh(4);
        const Audio a = Play(*steady, {{0, 60, 120}}, kFrames);
        Event change {kAt};
        change.control = control;
        change.value = 0.0;
        const Audio b = Play(*moved, {{0, 60, 120}, change}, kFrames);
        Check(Same(Audio {{a.left.begin(), a.left.begin() + kAt + lookAhead}, {a.right.begin(), a.right.begin() + kAt + lookAhead}},
                   Audio {{b.left.begin(), b.left.begin() + kAt + lookAhead}, {b.right.begin(), b.right.begin() + kAt + lookAhead}}),
              "a glide leaves the samples before it as they were");
        double kept = 0.0, had = 0.0;
        for (int i = kAt + lookAhead; i < kAt + lookAhead + glide / 4; ++i)
        {
            kept += b.left[static_cast<std::size_t>(i)] * b.left[static_cast<std::size_t>(i)];
            had += a.left[static_cast<std::size_t>(i)] * a.left[static_cast<std::size_t>(i)];
        }
        Check(had > 0.0 && kept > 0.7 * 0.7 * had, "a gain moved to 0 glides instead of stepping");
        // Only Volume silences everything: the room still rings with what
        // the slot gave it before its Level fell.
        if (control != kLevel)
            Check(Peak(b, static_cast<std::size_t>(kAt + lookAhead + glide), static_cast<std::size_t>(kFrames)) < 1.0e-6,
                  "the glide ends at its target");
    }
}

void MidiInput()
{
    auto a = Fresh(4);
    auto b = Fresh(4);
    const std::uint8_t on[3] = {0x95, 60, 100}, off[3] = {0x80, 60, 0}, zero[3] = {0x90, 61, 0},
                       cc[3] = {0xB0, 64, 127}, bend[3] = {0xE0, 0, 127};
    a->Midi(on, 3);
    b->NoteOn(60, 100);
    a->Midi(off, 3);
    a->Midi(zero, 3);
    a->Midi(cc, 3);
    a->Midi(bend, 3);
    a->Midi(on, 2);
    const Audio x = Play(*a, {}, 24000), y = Play(*b, {}, 24000);
    Check(Same(x, y), "MIDI: a note-on strikes and nothing else plays");
}

// Whatever a host or a fuzzer sends, the output is finite and under the
// ceiling, and the real-time calls allocate nothing.
void Bounds()
{
    for (double rate : {8000.0, 44100.0, 96000.0, 192000.0, 384000.0, 0.0, -1.0,
                        std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
    {
        auto e = std::make_unique<Engine>(8);
        e->Prepare(rate);
        LoadKit(*e, kKits[0]);
        std::vector<Event> strokes;
        for (int s = 0; s < 8; ++s)
            strokes.push_back({s * 500, 60 + s, 127});
        const Audio a = Play(*e, strokes, 48000);
        bool finite = true;
        for (std::size_t i = 0; i < a.left.size(); ++i)
            finite = finite && std::isfinite(a.left[i]) && std::isfinite(a.right[i]);
        Check(finite && Peak(a) > 0.01 && Peak(a) <= kCeiling, "rate " + std::to_string(rate) + ": finite, sounding, under the ceiling");
    }

    // Every model, every knob at 1, levels and volume full, struck at once.
    for (int first = 0; first < kModelCount; first += 8)
    {
        auto e = Fresh(8);
        for (int s = 0; s < 8; ++s)
        {
            e->SetModel(s, static_cast<Model>(std::min(first + s, kModelCount - 1)));
            for (int q = 0; q < kParams; ++q)
                e->SetParam(s, q, 1.0);
            e->SetLevel(s, 1.0);
        }
        e->SetVolume(1.0);
        e->SetRoom(1.0);
        std::vector<Event> strokes;
        for (int s = 0; s < 8; ++s)
            strokes.push_back({0, 60 + s, 127});
        const Audio a = Play(*e, strokes, 96000);
        Check(Peak(a) <= kCeiling, "every knob full: under the ceiling");
    }

    // Raw nonsense into every setter is ignored or held to range.
    auto e = Fresh(8);
    auto clean = Fresh(8);
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    for (int s = -1; s <= 8; ++s)
    {
        for (int q = -1; q <= kParams; ++q)
        {
            e->SetParam(s, q, nan);
            e->SetParam(s, q, inf);
        }
        e->SetLevel(s, nan);
        e->SetPan(s, -inf);
        e->SetModel(s, static_cast<Model>(99));
        e->SetModel(s, static_cast<Model>(-3));
    }
    e->SetRoom(nan);
    e->SetVolume(inf);
    SetControl(*e, -1, 0.5);
    SetControl(*e, ControlCount(8), 0.5);
    std::vector<Event> strokes;
    for (int s = 0; s < 8; ++s)
        strokes.push_back({s * 1000, 60 + s, 127});
    strokes.push_back({9000, -5, 300});
    strokes.push_back({9500, 400, -2});
    Check(Same(Play(*e, strokes, 24000), Play(*clean, strokes, 24000)), "nonsense to the setters changes nothing");

    // Strokes, knob changes, model changes and rendering allocate nothing.
    auto r = Fresh(8);
    Play(*r, {{0, 60}}, 64);
    allocations = 0;
    counting = true;
    for (int i = 0; i < 64; ++i)
    {
        SetControl(*r, (i * 11) % ControlCount(8), (i % 5) / 4.0);
        r->NoteOn(60 + i % 12, 100);
        float l[64], rr[64];
        r->Process(l, rr, 64);
    }
    counting = false;
    Check(allocations == 0, "the real-time calls allocate (" + std::to_string(allocations.load()) + ")");
}

} // namespace

int main()
{
    KeyMap();
    Knobs();
    KnobsReachTheEngine();
    ModelChange();
    Partitions();
    KitsAndControls();
    DirectOutputs();
    GainsGlide();
    MidiInput();
    Bounds();
    std::printf("%s: %d failure%s\n", failures ? "FAIL" : "PASS", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
