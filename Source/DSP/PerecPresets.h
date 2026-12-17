#pragma once

// The factory kits every front end and the demo renderer read. A kit fills
// eight slots; its first four stand alone as the four-slot device's kit, so
// each half is ordered with that in mind. Kits are named for what they hold,
// never after a player or a record.

#include "PerecControls.h"

namespace perec {

struct SlotPreset
{
    Model model = Model::Empty;
    double knob[kParams] = {-1.0, -1.0, -1.0, -1.0}; // -1: the model's default
    double level = kDefaultLevel;
    double pan = kDefaultPan;
};

struct Kit
{
    const char* name;
    SlotPreset slot[Engine::kMaxSlots];
    double room = kDefaultRoom;
    double volume = kDefaultVolume;
};

constexpr double kDef = -1.0; // a knob at the model's default

// Each kit's Volume puts its demo's loud passages (the 90th percentile of
// 400 ms RMS) at -22 dBFS, so the bank plays at one level; measured on the
// demos of 2026-12-16.

// Pans are the drummer's view: hi-hat left, floor tom right.
constexpr Kit kKits[] = {
    {"Studio Kit",
     {{Model::Kick},
      {Model::Snare},
      {Model::HiHat, {kDef, kDef, kDef, kDef}, 0.7, 0.35},
      {Model::Tom, {0.25, 0.6, kDef, kDef}, kDefaultLevel, 0.6},
      {Model::Tom, {0.9, 0.4, kDef, kDef}, kDefaultLevel, 0.7},
      {Model::Cymbal, {0.35, 0.6, 0.85, kDef}, 0.7, 0.3},
      {Model::Cymbal, {0.9, 0.2, 0.55, 0.1}, 0.7, 0.7},
      {Model::Shaker, {kDef, kDef, kDef, kDef}, 0.65, 0.6}},
     0.22, 0.71},
    {"Latin",
     {{Model::Conga, {kDef, kDef, kDef, kDef}, kDefaultLevel, 0.6},
      {Model::Bongo, {kDef, kDef, kDef, kDef}, kDefaultLevel, 0.4},
      {Model::Claves, {kDef, kDef, kDef, kDef}, 0.7, 0.55},
      {Model::Shaker, {kDef, kDef, kDef, kDef}, 0.65, 0.35},
      {Model::Conga, {0.35, kDef, kDef, 0.9}, kDefaultLevel, 0.7},
      {Model::Cajon},
      {Model::Woodblock, {kDef, kDef, kDef, kDef}, 0.7, 0.45},
      {Model::Triangle, {kDef, kDef, kDef, kDef}, 0.65, 0.65}},
     0.25, 0.93},
    {"Middle East",
     {{Model::Darbuka},
      {Model::Darbuka, {kDef, 1.0, kDef, kDef}, 0.7, 0.55},
      {Model::FrameDrum, {0.8, kDef, kDef, 1.0}, 0.7, 0.35},
      {Model::FrameDrum, {kDef, kDef, kDef, 0.0}, kDefaultLevel, 0.6},
      {Model::Darbuka, {0.75, kDef, kDef, 1.0}, kDefaultLevel, 0.45},
      {Model::Darbuka, {0.75, 1.0, kDef, 1.0}, 0.7, 0.45},
      {Model::FrameDrum, {0.2, kDef, kDef, kDef}, kDefaultLevel, 0.65},
      {Model::Triangle, {0.1, kDef, kDef, kDef}, 0.6, 0.4}},
     0.25, 0.81},
    {"India",
     {{Model::Mridangam, {kDef, 0.0, kDef, kDef}, kDefaultLevel, 0.45},
      {Model::Mridangam, {kDef, 1.0, kDef, kDef}, kDefaultLevel, 0.55},
      {Model::Kanjira, {kDef, kDef, kDef, kDef}, 0.7, 0.35},
      {Model::Tabla, {kDef, 1.0, kDef, kDef}, kDefaultLevel, 0.6},
      {Model::Tabla, {kDef, 0.0, kDef, kDef}, kDefaultLevel, 0.6},
      {Model::Kanjira, {kDef, 1.0, kDef, kDef}, 0.7, 0.35},
      {Model::Mridangam, {kDef, 1.0, 1.0, kDef}, kDefaultLevel, 0.55},
      {Model::Shaker, {kDef, kDef, 1.0, kDef}, 0.6, 0.65}},
     0.18, 0.85},
    {"Asia",
     {{Model::Taiko, {0.9, kDef, kDef, kDef}},
      {Model::Taiko, {0.1, 0.6, kDef, kDef}, kDefaultLevel, 0.4},
      {Model::Kendang, {kDef, 0.0, kDef, kDef}, kDefaultLevel, 0.6},
      {Model::Kendang, {kDef, 1.0, kDef, kDef}, kDefaultLevel, 0.65},
      {Model::ChineseGong, {kDef, kDef, kDef, kDef}, 0.7, 0.35},
      {Model::SingingBowl, {kDef, kDef, kDef, kDef}, 0.7, 0.65},
      {Model::Woodblock, {kDef, kDef, kDef, kDef}, 0.65, 0.45},
      {Model::Taiko, {kDef, kDef, kDef, 1.0}, kDefaultLevel, 0.55}},
     0.35, 0.82},
    {"Africa and the Americas",
     {{Model::Udu},
      {Model::Udu, {kDef, 1.0, kDef, kDef}, kDefaultLevel, 0.45},
      {Model::Teponaztli, {kDef, kDef, kDef, kDef}, kDefaultLevel, 0.6},
      {Model::Shaker, {kDef, kDef, kDef, kDef}, 0.65, 0.35},
      {Model::Maguare, {kDef, kDef, kDef, kDef}, kDefaultLevel, 0.4},
      {Model::Maguare, {1.0, kDef, kDef, kDef}, kDefaultLevel, 0.6},
      {Model::Claves, {kDef, kDef, kDef, kDef}, 0.7, 0.55},
      {Model::Teponaztli, {kDef, kDef, 1.0, kDef}, kDefaultLevel, 0.65}},
     0.25, 0.71},
    {"Metals",
     {{Model::Triangle, {kDef, kDef, kDef, kDef}, 0.7, 0.6},
      {Model::SingingBowl},
      {Model::ChineseGong, {kDef, kDef, kDef, kDef}, 0.7, 0.45},
      {Model::HiHat, {kDef, kDef, kDef, kDef}, 0.7, 0.35},
      {Model::Cymbal, {kDef, kDef, kDef, kDef}, 0.7, 0.65},
      {Model::Triangle, {1.0, kDef, kDef, 0.7}, 0.7, 0.4},
      {Model::SingingBowl, {0.9, kDef, kDef, kDef}, kDefaultLevel, 0.55},
      {Model::Cymbal, {kDef, kDef, 0.0, kDef}, 0.7, 0.7}},
     0.3, 0.75},
    {"Woods",
     {{Model::Claves, {kDef, kDef, kDef, kDef}, 0.7, 0.55},
      {Model::Woodblock, {kDef, kDef, kDef, kDef}, 0.7, 0.45},
      {Model::Teponaztli},
      {Model::Cajon},
      {Model::Maguare},
      {Model::Woodblock, {0.8, kDef, kDef, kDef}, 0.7, 0.6},
      {Model::Claves, {0.2, kDef, kDef, kDef}, 0.7, 0.4},
      {Model::Shaker, {kDef, kDef, kDef, kDef}, 0.6, 0.65}},
     0.2, 0.85},
};

constexpr int kKitCount = static_cast<int>(sizeof kKits / sizeof kKits[0]);

// The normalised position of every control of a `slots`-slot device playing
// `kit`: its first `slots` slots, then its room and volume, then the
// slots' amounts.
inline void KitControls(const Kit& kit, int slots, double* out) noexcept
{
    for (int s = 0; s < slots; ++s)
    {
        const SlotPreset& p = kit.slot[s];
        double* c = out + s * kPerSlot;
        c[kModel] = ModelToNormalized(p.model);
        for (int k = 0; k < kParams; ++k)
        {
            const double def = p.model == Model::Empty ? 0.5 : Info(p.model).params[k].def;
            c[kKnob1 + k] = p.knob[k] >= 0.0 ? p.knob[k] : def;
        }
        c[kLevel] = p.level;
        c[kPan] = p.pan;
    }
    out[slots * kPerSlot + kRoom] = kit.room;
    out[slots * kPerSlot + kVolume] = kit.volume;
    // No factory kit moves anything with velocity or the mod wheel.
    for (int i = AmountBase(slots); i < ControlCount(slots); ++i)
        out[i] = kDefaultAmount;
}

// Setup or real time: plays `kit` on the engine's slots.
inline void LoadKit(Engine& engine, const Kit& kit) noexcept
{
    double values[ControlCount(Engine::kMaxSlots)];
    KitControls(kit, engine.Slots(), values);
    for (int i = 0; i < ControlCount(engine.Slots()); ++i)
        SetControl(engine, i, values[i]);
}

} // namespace perec
