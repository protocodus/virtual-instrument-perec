// RenderPerec: renders Perec's model previews, parameter tours and the
// single strokes the measurements read.
//
//   RenderPerec all <dir>                  every preview, tour and probe stroke
//   RenderPerec preview <slug> <out.wav>   the model's preview phrase
//   RenderPerec tour <slug> <out.wav>      each parameter at 0, default, 1
//   RenderPerec hit <slug> <out.wav> <velocity> [p1 p2 p3 p4] [--dry]
//   RenderPerec cpu                        realtime factor per model and four slots
//
// 48 kHz, 24-bit stereo WAV, block size 64, fixed seeds: the same build
// renders the same bytes.

#include "DSP/PerecEngine.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace perec;

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 64;

// A fresh engine with `model` in slot `slot` at its default parameters.
std::unique_ptr<Engine> MakeEngine(int slot, Model model)
{
    auto engine = std::make_unique<Engine>(4);
    engine->Prepare(kRate);
    engine->SetModel(slot, model);
    for (int p = 0; p < kParams; ++p)
        engine->SetParam(slot, p, Info(model).params[p].def);
    return engine;
}

bool WriteWav(const std::string& path, const std::vector<float>& left, const std::vector<float>& right)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    const std::uint32_t frames = static_cast<std::uint32_t>(left.size());
    const std::uint32_t dataBytes = frames * 6;
    auto u32 = [&](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + dataBytes);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);
    u16(2);
    u32(48000);
    u32(48000 * 6);
    u16(6);
    u16(24);
    std::fwrite("data", 1, 4, f);
    u32(dataBytes);
    std::vector<unsigned char> buf(dataBytes);
    for (std::uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < 2; ++c)
        {
            const double x = (c == 0 ? left[i] : right[i]);
            const double clipped = x > 1.0 ? 1.0 : (x < -1.0 ? -1.0 : x);
            std::int32_t v = static_cast<std::int32_t>(clipped * 8388607.0 + (clipped >= 0 ? 0.5 : -0.5));
            buf[i * 6 + c * 3 + 0] = static_cast<unsigned char>(v & 0xff);
            buf[i * 6 + c * 3 + 1] = static_cast<unsigned char>((v >> 8) & 0xff);
            buf[i * 6 + c * 3 + 2] = static_cast<unsigned char>((v >> 16) & 0xff);
        }
    std::fwrite(buf.data(), 1, buf.size(), f);
    std::fclose(f);
    return true;
}

Model ModelFromSlug(const std::string& slug)
{
    for (int m = 0; m < kModelCount; ++m)
        if (slug == Info(static_cast<Model>(m)).slug)
            return static_cast<Model>(m);
    return Model::Empty;
}

int ParamIndex(Model model, const std::string& name)
{
    for (int p = 0; p < kParams; ++p)
        if (name == Info(model).params[p].name)
            return p;
    std::fprintf(stderr, "unknown parameter %s for %s\n", name.c_str(), Info(model).slug);
    std::exit(2);
}

// A preview: tempo, length, and a phrase of tokens. "beat:velocity" strikes
// slot 1; "beat:velocity:Param=value[,Param=value]" sets parameters on the
// same instrument just before the stroke (as automation or CV would), so a
// hand drum changes stroke on the one drum and a hi-hat closes on its ring.
struct Preview
{
    Model model;
    double bpm;
    double seconds;
    const char* phrase;
};

const Preview kPreviews[] = {
    {Model::Kick, 100, 4.6, "0:112 1:98 1.75:70 2.5:104 3:96 4:116 5.5:82 6:122"},
    {Model::Snare, 96, 5.0, "0.5:40 1:110 1.75:34 2.25:46 3:116 3.5:30 3.75:62 4.5:42 5:112 5.75:40 6.5:38 6.97:58 7:122"},
    {Model::Tom, 100, 4.0, "0:100 0.5:88 1:106 1.5:84 2:112 2.25:70 2.5:96 3:122"},
    {Model::HiHat, 105, 4.8,
     "0:104:Open=0.1 0.5:58 1:96 1.5:56 2:102 2.5:60 3:100 3.5:96:Open=0.75 4:100:Open=0.1 4.5:58 5:96 5.5:56 6:104 6.5:60 7:98:Open=0.7 7.5:90:Open=0.05"},
    {Model::Cymbal, 100, 6.0, "0:120 4:88 6:112"},
    {Model::Conga, 100, 5.0,
     "0:88:Stroke=0.0 1:108:Stroke=1.0 1.5:58:Stroke=0.45 2:80:Stroke=0.0 3:100:Stroke=0.45 3.5:112 4:86:Stroke=0.0 5:110:Stroke=1.0 5.5:58:Stroke=0.45 6:80:Stroke=0.0 7:104:Stroke=0.45 7.5:116"},
    {Model::Bongo, 112, 4.6,
     "0:92:Stroke=0.45 0.5:52:Stroke=0.55 1:88:Stroke=0.45 1.5:104:Stroke=1.0 2:90:Stroke=0.45 2.5:50:Stroke=0.55 3:94:Stroke=0.45 3.5:110:Stroke=1.0 4:92:Stroke=0.45 4.5:52:Stroke=0.55 5:88:Stroke=0.45 5.5:104:Stroke=1.0 6:90:Stroke=0.45 6.5:50:Stroke=0.55 7:94:Stroke=0.45 7.5:116:Stroke=1.0"},
    {Model::Darbuka, 100, 5.0,
     "0:110:Stroke=0.0 0.5:92:Stroke=0.5 1.5:88 2:106:Stroke=0.0 3:94:Stroke=0.5 3.5:96:Stroke=1.0 3.75:60:Stroke=0.5 4:112:Stroke=0.0 4.5:92:Stroke=0.5 5.5:88 6:108:Stroke=0.0 7:96:Stroke=0.5 7.25:58 7.5:84 7.75:100:Stroke=1.0"},
    {Model::Taiko, 92, 5.4, "0:116 1:100 1.5:84 2:118 3:106 3.5:90 4:124"},
    {Model::Tabla, 112, 4.6,
     "0:100:Stroke=1.0 0.5:82:Stroke=0.5 1:86 1.5:96:Stroke=1.0 2:100 2.5:82:Stroke=0.5 3:86 3.5:96:Stroke=1.0 4:102 4.5:90:Stroke=0.0 5:86 5.5:98:Stroke=1.0 6:110"},
    {Model::Cajon, 100, 5.0,
     "0:106:Stroke=0.0 1:112:Stroke=0.9 1.5:42:Stroke=0.6 2:96:Stroke=0.0 2.5:82 3:116:Stroke=0.9 3.75:46:Stroke=0.6 4:106:Stroke=0.0 5:112:Stroke=0.9 5.5:42:Stroke=0.6 6:96:Stroke=0.0 6.5:84 7:118:Stroke=0.9 7.5:60:Stroke=0.6 7.75:72"},
    {Model::FrameDrum, 100, 5.0,
     "0:106:Stroke=0.0 1:82:Stroke=1.0 1.5:62 2:100:Stroke=0.0 3:86:Stroke=1.0 3.5:70 3.75:52 4:106:Stroke=0.0 5:84:Stroke=1.0 5.5:64 6:100:Stroke=0.0 7:90:Stroke=1.0 7.5:74"},
    {Model::Triangle, 120, 5.6,
     "0:70:Damp=0.75 0.5:50 1:68 1.5:50 2:70 2.5:50 3:72 3.5:96:Damp=0.0 5:68:Damp=0.75 5.5:50 6:70 6.5:52 7:104:Damp=0.0"},
    {Model::ChineseGong, 60, 7.0, "0:112"},
    {Model::Shaker, 100, 4.6,
     "0:104 0.25:52 0.5:76 0.75:52 1:100 1.25:50 1.5:74 1.75:52 2:104 2.25:52 2.5:76 2.75:52 3:100 3.25:50 3.5:74 3.75:52 4:104 4.25:52 4.5:76 4.75:52 5:100 5.25:50 5.5:74 5.75:52 6:104 6.25:52 6.5:76 6.75:52 7:110"},
    {Model::Claves, 100, 4.8, "0:104 0.75:100 1.5:106 2.5:102 3:108 4:104 4.75:100 5.5:106 6.5:102 7:110"},
    {Model::Woodblock, 100, 4.4, "0:100 0.5:68 1:100 1.5:70 2:106 2.75:80 3:112 4:100 4.5:70 5:102 5.75:84 6:116"},
    // A velocity of 0 changes the parameters without a stroke, so a squeeze
    // or a covered mouth bends the note that is ringing.
    {Model::Udu, 96, 6.0,
     "0:104:Stroke=0.0,Mouth=0.0 0.5:0:Mouth=0.8 1:84:Stroke=1.0 1.5:70 1.75:78 2:100:Stroke=0.0,Mouth=0.0 2.75:0:Mouth=0.6 3:86:Stroke=1.0 3.5:74 4:106:Stroke=0.0,Mouth=0.0 4.5:0:Mouth=0.8 5:84:Stroke=1.0 5.5:72 5.75:80 6:102:Stroke=0.0,Mouth=0.0 7:110:Stroke=0.0,Mouth=0.0 7.5:0:Mouth=0.9"},
    {Model::Teponaztli, 100, 4.8,
     "0:104:Tongue=0.0 0.5:84:Tongue=1.0 1:96:Tongue=0.0 1.5:90:Tongue=1.0 1.75:70 2:102:Tongue=0.0 3:96:Tongue=1.0 3.5:84:Tongue=0.0 4:104:Tongue=0.0 4.5:84:Tongue=1.0 5:96:Tongue=0.0 5.5:90:Tongue=1.0 5.75:70 6:110:Tongue=0.0"},    // Thom, nam, dhin and the closed thi and tha, then a dheem on both heads.
    {Model::Mridangam, 100, 5.0,
     "0:104:Head=0.0,Stroke=0.0 0.5:90:Head=1.0 1:96 1.5:80:Stroke=1.0 1.75:76 2:100:Head=0.0,Stroke=0.0 2.5:92:Head=1.0 3:84:Stroke=1.0 3.5:96:Head=0.0 4:106:Head=0.5,Stroke=0.0 4.5:90:Head=1.0 5:96 5.5:80:Stroke=1.0 5.75:76 6:100:Head=0.0,Stroke=0.0 6.5:88:Head=1.0 7:110:Head=0.5"},
    {Model::Kanjira, 108, 5.0,
     "0:104:Stroke=0.2,Press=0.0 0.5:0:Press=0.6 1:78:Stroke=0.9,Press=0.0 1.5:72 2:100:Stroke=0.2 2.75:84:Stroke=0.9 3:96:Stroke=0.2 3.5:0:Press=0.4 4:104:Press=0.0 4.5:0:Press=0.6 5:78:Stroke=0.9,Press=0.0 5.5:72 6:100:Stroke=0.2 6.75:84:Stroke=0.9 7:110:Stroke=0.2 7.5:0:Press=0.8"},
    {Model::SingingBowl, 60, 8.0, "0:100"},
    {Model::Kendang, 112, 4.6,
     "0:104:Head=0.0,Stroke=0.2 0.5:84:Head=1.0 1:80 1.5:98:Head=0.0 2:96:Head=1.0,Stroke=0.9 2.5:84:Stroke=0.2 3:104:Head=0.0 3.5:82:Head=1.0 4:104:Head=0.0 4.5:84:Head=1.0 5:80 5.5:98:Head=0.0 6:96:Head=1.0,Stroke=0.9 6.5:84:Stroke=0.2 7:110:Head=0.0"},
    {Model::Maguare, 80, 6.0, "0:112:Log=0.0 1:100:Log=1.0 1.5:96 2:110:Log=0.0 3:100:Log=1.0 4:114:Log=0.0 5.5:104:Log=1.0 6:116:Log=0.0"},
};

const Preview& PreviewFor(Model m)
{
    for (const Preview& p : kPreviews)
        if (p.model == m)
            return p;
    std::fprintf(stderr, "no preview\n");
    std::exit(2);
}

struct Event
{
    int sample;
    int velocity;
    int param[kParams];
    double value[kParams];
    int changes;
};

std::vector<Event> ParsePhrase(Model model, const Preview& pv)
{
    std::vector<Event> events;
    std::string text = pv.phrase;
    std::size_t pos = 0;
    while (pos < text.size())
    {
        while (pos < text.size() && text[pos] == ' ')
            ++pos;
        if (pos >= text.size())
            break;
        const std::size_t end = text.find(' ', pos);
        const std::string tok = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        pos = end == std::string::npos ? text.size() : end + 1;
        Event e {};
        const std::size_t c1 = tok.find(':');
        const std::size_t c2 = tok.find(':', c1 + 1);
        const double beat = std::atof(tok.substr(0, c1).c_str());
        e.velocity = std::atoi(tok.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1).c_str());
        e.sample = static_cast<int>(beat * 60.0 / pv.bpm * kRate + 0.5) + static_cast<int>(0.05 * kRate);
        if (c2 != std::string::npos)
        {
            std::string sets = tok.substr(c2 + 1);
            std::size_t p = 0;
            while (p < sets.size())
            {
                const std::size_t comma = sets.find(',', p);
                const std::string kv = sets.substr(p, comma == std::string::npos ? std::string::npos : comma - p);
                const std::size_t eq = kv.find('=');
                e.param[e.changes] = ParamIndex(model, kv.substr(0, eq));
                e.value[e.changes] = std::atof(kv.substr(eq + 1).c_str());
                ++e.changes;
                p = comma == std::string::npos ? sets.size() : comma + 1;
            }
        }
        events.push_back(e);
    }
    return events;
}

// Renders `seconds` of slot 1 holding `model` with the given parameters and
// events; drops the output stage's look-ahead so stroke times are exact.
void Render(Model model, const double* params, const std::vector<Event>& events, double seconds,
            std::vector<float>& left, std::vector<float>& right, bool dry = false)
{
    auto enginePtr = MakeEngine(0, model);
    Engine& engine = *enginePtr;
    if (dry)
        engine.SetRoom(0.0);
    for (int p = 0; p < kParams; ++p)
        engine.SetParam(0, p, params[p]);
    const int latency = engine.Latency();
    const int total = static_cast<int>(seconds * kRate);
    left.assign(total, 0.0f);
    right.assign(total, 0.0f);
    std::vector<float> bl(kBlock), br(kBlock);
    std::size_t next = 0;
    int written = -latency;
    for (int start = 0; written < total; start += kBlock)
    {
        int n = kBlock;
        // Split the block at each event so strokes land on their sample.
        int offset = 0;
        while (offset < n)
        {
            int until = n;
            while (next < events.size() && events[next].sample <= start + offset)
            {
                const Event& e = events[next];
                for (int c = 0; c < e.changes; ++c)
                    engine.SetParam(0, e.param[c], e.value[c]);
                engine.NoteOn(60, e.velocity);
                ++next;
            }
            if (next < events.size() && events[next].sample < start + n)
                until = events[next].sample - start;
            const int len = until - offset;
            engine.Process(bl.data() + offset, br.data() + offset, len);
            offset = until;
        }
        for (int i = 0; i < n; ++i, ++written)
            if (written >= 0 && written < total)
            {
                left[written] = bl[i];
                right[written] = br[i];
            }
    }
}

void Defaults(Model model, double* p)
{
    for (int i = 0; i < kParams; ++i)
        p[i] = Info(model).params[i].def;
}

bool RenderPreview(Model model, const std::string& path)
{
    const Preview& pv = PreviewFor(model);
    double p[kParams];
    Defaults(model, p);
    std::vector<float> l, r;
    Render(model, p, ParsePhrase(model, pv), pv.seconds, l, r);
    return WriteWav(path, l, r);
}

double TourWindow(Model m)
{
    switch (m)
    {
    case Model::ChineseGong: return 1.8;
    case Model::Cymbal: return 1.3;
    case Model::Triangle: return 1.2;
    case Model::SingingBowl: return 2.0;
    case Model::Maguare: return 1.2;
    case Model::Udu: return 0.9;
    case Model::Kick:
    case Model::Taiko:
    case Model::Tom: return 0.9;
    default: return 0.7;
    }
}

bool RenderTour(Model model, const std::string& path)
{
    const double window = TourWindow(model);
    std::vector<float> all, allR;
    for (int param = 0; param < kParams; ++param)
        for (int step = 0; step < 3; ++step)
        {
            double p[kParams];
            Defaults(model, p);
            p[param] = step == 0 ? 0.0 : (step == 1 ? p[param] : 1.0);
            std::vector<Event> ev(1);
            ev[0] = Event {static_cast<int>(0.02 * kRate), 100, {}, {}, 0};
            std::vector<float> l, r;
            Render(model, p, ev, window, l, r);
            // A 30 ms fade closes each window: an edit, not the engine.
            const int fade = static_cast<int>(0.03 * kRate);
            for (int i = 0; i < fade; ++i)
            {
                const float g = static_cast<float>(i) / fade;
                l[l.size() - 1 - i] *= g;
                r[r.size() - 1 - i] *= g;
            }
            all.insert(all.end(), l.begin(), l.end());
            allR.insert(allR.end(), r.begin(), r.end());
        }
    return WriteWav(path, all, allR);
}

bool RenderHit(Model model, const std::string& path, int velocity, const double* p, double seconds, bool dry)
{
    std::vector<Event> ev(1);
    ev[0] = Event {static_cast<int>(0.02 * kRate), velocity, {}, {}, 0};
    std::vector<float> l, r;
    Render(model, p, ev, seconds, l, r, dry);
    return WriteWav(path, l, r);
}

int CpuReport()
{
    // Each model alone playing its preview, then four slots of the heaviest
    // models struck together every 125 ms. Development-machine figures.
    std::printf("model,realtime_factor,worst_block_percent\n");
    for (int m = 0; m < kModelCount; ++m)
    {
        const Model model = static_cast<Model>(m);
        const Preview& pv = PreviewFor(model);
        auto enginePtr = MakeEngine(0, model);
        Engine& engine = *enginePtr;
        std::vector<Event> events = ParsePhrase(model, pv);
        const int total = static_cast<int>(pv.seconds * kRate);
        std::vector<float> l(kBlock), r(kBlock);
        std::size_t next = 0;
        double busy = 0.0, worst = 0.0;
        for (int start = 0; start < total; start += kBlock)
        {
            while (next < events.size() && events[next].sample < start + kBlock)
            {
                for (int c = 0; c < events[next].changes; ++c)
                    engine.SetParam(0, events[next].param[c], events[next].value[c]);
                engine.NoteOn(60, events[next].velocity);
                ++next;
            }
            const auto t0 = std::chrono::steady_clock::now();
            engine.Process(l.data(), r.data(), kBlock);
            const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            busy += dt;
            worst = dt > worst ? dt : worst;
        }
        std::printf("%s,%.4f,%.2f\n", Info(model).slug, busy / pv.seconds, 100.0 * worst / (kBlock / kRate));
    }
    const Model heavy[4] = {Model::ChineseGong, Model::Cymbal, Model::HiHat, Model::Snare};
    auto enginePtr = MakeEngine(0, heavy[0]);
    Engine& engine = *enginePtr;
    for (int s = 1; s < 4; ++s)
    {
        engine.SetModel(s, heavy[s]);
        for (int p = 0; p < kParams; ++p)
            engine.SetParam(s, p, Info(heavy[s]).params[p].def);
    }
    const double seconds = 6.0;
    const int total = static_cast<int>(seconds * kRate);
    std::vector<float> l(kBlock), r(kBlock);
    double busy = 0.0, worst = 0.0;
    for (int start = 0; start < total; start += kBlock)
    {
        if (start % 6000 < kBlock)
            for (int s = 0; s < 4; ++s)
                engine.NoteOn(60 + s, 110);
        const auto t0 = std::chrono::steady_clock::now();
        engine.Process(l.data(), r.data(), kBlock);
        const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        busy += dt;
        worst = dt > worst ? dt : worst;
    }
    std::printf("four-slots-gong-cymbal-hihat-snare,%.4f,%.2f\n", busy / seconds, 100.0 * worst / (kBlock / kRate));
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: RenderPerec all|preview|tour|hit|cpu ...\n");
        return 2;
    }
    const std::string mode = argv[1];
    if (mode == "cpu")
        return CpuReport();
    if (mode == "all" && argc >= 3)
    {
        const std::string dir = argv[2];
        for (int m = 0; m < kModelCount; ++m)
        {
            const Model model = static_cast<Model>(m);
            char num[8];
            std::snprintf(num, sizeof num, "%02d", m + 1);
            const std::string stem = dir + "/" + num + "-" + Info(model).slug;
            if (!RenderPreview(model, stem + ".wav") || !RenderTour(model, stem + "-params.wav"))
                return 1;
            std::printf("%s\n", stem.c_str());
        }
        return 0;
    }
    if ((mode == "preview" || mode == "tour") && argc >= 4)
    {
        const Model model = ModelFromSlug(argv[2]);
        if (model == Model::Empty)
            return 2;
        return (mode == "preview" ? RenderPreview(model, argv[3]) : RenderTour(model, argv[3])) ? 0 : 1;
    }
    if (mode == "hit" && argc >= 5)
    {
        const Model model = ModelFromSlug(argv[2]);
        if (model == Model::Empty)
            return 2;
        double p[kParams];
        Defaults(model, p);
        bool dry = false;
        int given = 0;
        for (int i = 5; i < argc; ++i)
        {
            if (std::strcmp(argv[i], "--dry") == 0)
                dry = true;
            else if (given < kParams)
                p[given++] = std::atof(argv[i]);
        }
        const double seconds = model == Model::ChineseGong ? 8.0 : 4.0;
        return RenderHit(model, argv[3], std::atoi(argv[4]), p, seconds, dry) ? 0 : 1;
    }
    std::fprintf(stderr, "bad arguments\n");
    return 2;
}
