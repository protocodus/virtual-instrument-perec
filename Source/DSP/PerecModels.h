#pragma once

// Perec's model catalogue: every model, its four knobs, their defaults and
// what their ends mean. Every front end and tool reads this table. A model's
// place in Model is its id in saved sessions and Rack patches: add new
// models at the end, never reorder or reuse one.

namespace perec {

constexpr int kParams = 4;

enum class Model : int
{
    Kick,
    Snare,
    Tom,
    HiHat,
    Cymbal,
    Conga,
    Bongo,
    Cajon,
    Darbuka,
    FrameDrum,
    Tabla,
    Mridangam,
    Kanjira,
    Kendang,
    Taiko,
    Udu,
    Triangle,
    ChineseGong,
    SingingBowl,
    Claves,
    Woodblock,
    Teponaztli,
    Maguare,
    Shaker,
    Count,
    Empty = Count
};

constexpr int kModelCount = static_cast<int>(Model::Count);

struct ParamInfo
{
    const char* name;
    double def;      // 0..1
    const char* low; // what the left end does
    const char* high;
    // true: a change reaches the object already ringing (Instrument::Update).
    // false: it is heard from the slot's next stroke, because it makes
    // another object (a size, a tuning) or shapes how the stroke is made.
    // Perec.Engine holds every knob to this.
    bool ringing = false;
};

struct ModelInfo
{
    const char* name;
    const char* slug;
    const char* family;
    ParamInfo params[kParams];
};

constexpr ModelInfo kModelInfo[kModelCount] = {
    {"Kick drum", "kick", "Drum kit",
     {{"Tune", 0.45, "39 Hz", "78 Hz"},
      {"Muffle", 0.45, "open, boomy", "pillow on the head", true},
      {"Beater", 0.3, "felt", "hard plastic"},
      {"Reso head", 0.6, "removed", "full head, no port"}}},
    {"Snare drum", "snare", "Drum kit",
     {{"Tune", 0.5, "loose", "tight"},
      {"Snares", 0.6, "snares off", "loose, long buzz", true},
      {"Muffle", 0.15, "open ring", "heavily dampened", true},
      {"Position", 0.2, "centre", "near the rim", true}}},
    {"Tom", "tom", "Drum kit",
     {{"Size", 0.4, "10 in rack", "16 in floor"},
      {"Tune", 0.5, "low", "high"},
      {"Muffle", 0.25, "open ring", "dampened", true},
      {"Stick", 0.15, "hickory stick", "felt mallet"}}},
    {"Hi-hat", "hihat", "Drum kit",
     {{"Open", 0.1, "closed", "open", true},
      {"Tune", 0.5, "15 in, dark", "13 in, bright"},
      {"Stick", 0.25, "tip", "shank", true},
      {"Weight", 0.5, "thin", "heavy"}}},
    {"Cymbal", "cymbal", "Drum kit",
     {{"Size", 0.5, "14 in", "22 in"},
      {"Wash", 0.5, "dry, ride-like", "trashy bloom", true},
      {"Position", 0.8, "bell", "edge"},
      {"Stick", 0.2, "stick tip", "soft mallet", true}}},
    {"Conga", "conga", "Latin",
     {{"Tune", 0.5, "low", "high"},
      {"Stroke", 0.45, "bass (palm)", "slap"},
      {"Damp", 0.0, "free", "hand on the head", true},
      {"Size", 0.5, "quinto", "tumba"}}},
    {"Bongo", "bongo", "Latin",
     {{"Tune", 0.5, "low", "high"},
      {"Stroke", 0.45, "bass (palm)", "slap"},
      {"Damp", 0.0, "free", "hand on the head", true},
      {"Size", 0.3, "macho", "hembra"}}},
    {"Cajon", "cajon", "Latin",
     {{"Tune", 0.5, "low", "high"},
      {"Stroke", 0.3, "bass (centre)", "slap (top edge)", true},
      {"Damp", 0.0, "free", "hand on the tapa", true},
      {"Snares", 0.6, "none", "loud buzz", true}}},
    {"Darbuka", "darbuka", "Middle Eastern",
     {{"Tune", 0.5, "low", "high"},
      {"Stroke", 0.0, "doum", "slap (ka)"},
      {"Damp", 0.0, "free", "hand on the head", true},
      {"Body", 0.6, "clay", "aluminium", true}}},
    {"Frame drum", "frame-drum", "Middle Eastern",
     {{"Tune", 0.5, "low", "high"},
      {"Stroke", 0.5, "dum (centre)", "tek (rim)"},
      {"Damp", 0.0, "free", "hand on the head", true},
      {"Jingles", 0.55, "bendir, none", "tambourine"}}},
    {"Tabla", "tabla", "Indian",
     {{"Tune", 0.5, "low", "high"},
      {"Stroke", 0.5, "tun (open centre)", "na (rim, damped)", true},
      {"Damp", 0.0, "free", "hand on the head", true},
      {"Syahi", 0.9, "plain head", "fully loaded"}}},
    {"Mridangam", "mridangam", "South Indian",
     {{"Tune", 0.5, "tonic B", "tonic E"},
      {"Head", 1.0, "thoppi (bass)", "valanthalai (treble)"},
      {"Stroke", 0.0, "open", "closed"},
      {"Paste", 0.7, "bare thoppi", "full paste"}}},
    {"Kanjira", "kanjira", "South Indian",
     {{"Tune", 0.5, "damp skin, deep", "dry skin, high"},
      {"Stroke", 0.3, "centre", "rim"},
      {"Press", 0.0, "fingers off", "pressed a fifth up", true},
      {"Jingle", 0.5, "none", "loud"}}},
    {"Kendang", "kendang", "Javanese",
     {{"Tune", 0.5, "low", "high"},
      {"Head", 0.0, "bem (large)", "kempyang (small)"},
      {"Stroke", 0.2, "open", "slap"},
      {"Damp", 0.0, "free", "hand on the head", true}}},
    {"Taiko", "taiko", "Japanese",
     {{"Size", 0.5, "shime", "o-daiko"},
      {"Tune", 0.5, "low", "high"},
      {"Bachi", 0.5, "light, soft", "heavy, hard"},
      {"Strike", 0.12, "centre", "edge"}}},
    {"Udu", "udu", "West African",
     {{"Size", 0.5, "small pot", "large pot"},
      {"Stroke", 0.1, "palm on the side hole", "fingers on the belly", true},
      {"Mouth", 0.0, "top open", "top covered", true},
      {"Damp", 0.0, "ringing", "held in the lap", true}}},
    {"Triangle", "triangle", "Orchestral",
     {{"Size", 0.4, "6 in", "10 in"},
      {"Beater", 0.4, "light", "heavy"},
      {"Position", 0.35, "inside the corner", "middle of the side"},
      {"Damp", 0.0, "ringing", "choked by hand", true}}},
    {"Chinese gong", "chinese-gong", "Chinese",
     {{"Size", 0.6, "small", "large"},
      {"Mallet", 0.35, "soft", "hard", true},
      {"Shimmer", 0.55, "clean", "roaring bloom", true},
      {"Bend", 0.5, "pitch falls", "pitch rises", true}}},
    {"Singing bowl", "singing-bowl", "Himalayan",
     {{"Size", 0.4, "small, high", "large, deep"},
      {"Striker", 0.6, "suede-covered", "bare wood"},
      {"Beat", 0.4, "steady", "wobbling"},
      {"Damp", 0.0, "on a cushion", "held in the fingers", true}}},
    {"Claves", "claves", "Latin",
     {{"Pitch", 0.5, "low", "high"},
      {"Wood", 0.6, "soft wood", "rosewood"},
      {"Grip", 0.4, "loose, ringing", "tight, dry", true},
      {"Position", 0.5, "centre", "near the end"}}},
    {"Woodblock", "woodblock", "Orchestral",
     {{"Pitch", 0.5, "low", "high"},
      {"Wood", 0.5, "soft", "hard"},
      {"Stick", 0.2, "hard stick", "rubber mallet"},
      {"Position", 0.4, "centre", "over the slot"}}},
    {"Teponaztli", "teponaztli", "Mesoamerican",
     {{"Pitch", 0.4, "low", "high"},
      {"Interval", 0.6, "a whole tone", "a fifth"},
      {"Tongue", 0.0, "low tongue", "high tongue"},
      {"Mallet", 0.3, "rubber tip", "bare wood"}}},
    {"Maguare", "maguare", "Amazonian",
     {{"Log", 0.0, "female (large)", "male (small)"},
      {"Mallet", 0.2, "soft rubber head", "hard rubber head"},
      {"Position", 0.3, "middle of the lip", "near the slit's end"},
      {"Damp", 0.0, "ringing", "lip held", true}}},
    {"Shaker", "shaker", "Hand percussion",
     {{"Grains", 0.5, "few", "many", true},
      {"Shake", 0.45, "short tick", "long shake", true},
      {"Shell", 0.35, "plastic egg", "metal tube", true},
      {"Size", 0.5, "small", "large", true}}},
};

constexpr const ModelInfo& Info(Model m) noexcept { return kModelInfo[static_cast<int>(m)]; }

// Where each model's close mic sits (m); 0 is an overhead or room mic far
// enough that proximity adds nothing.
constexpr double MicDistance(Model m) noexcept
{
    switch (m)
    {
    case Model::Kick: return 0.08;
    case Model::Snare: return 0.05;
    case Model::Tom: return 0.06;
    case Model::HiHat: return 0.15;
    case Model::Conga: return 0.12;
    case Model::Bongo: return 0.10;
    case Model::Darbuka: return 0.12;
    case Model::Taiko: return 0.5;
    case Model::Tabla: return 0.12;
    case Model::Cajon: return 0.10;
    case Model::FrameDrum: return 0.15;
    case Model::Shaker: return 0.20;
    case Model::Claves: return 0.20;
    case Model::Woodblock: return 0.15;
    case Model::Udu: return 0.15;
    case Model::Teponaztli: return 0.20;
    case Model::Mridangam: return 0.12;
    case Model::Kanjira: return 0.15;
    case Model::Kendang: return 0.15;
    case Model::SingingBowl: return 0.25;
    case Model::Maguare: return 0.5;
    default: return 0.0;
    }
}

} // namespace perec
