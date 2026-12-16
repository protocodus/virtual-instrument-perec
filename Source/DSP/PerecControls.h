#pragma once

// Perec's controls, shared by every front end. Front ends store and automate
// normalised 0..1 positions; SetControl() hands them to the engine. A
// device of `slots` slots has each slot's controls in turn, then its own:
//
//   slot N (from 1):  slotN_model, slotN_knob1 .. slotN_knob4, slotN_level, slotN_pan
//   the device:       room, volume
//
// A knob means what the slot's model says it does (PerecModels.h). Never
// rename or reuse an id, and append new controls at the end: saved sessions
// and Rack patches recall by them.

#include "PerecEngine.h"
#include "PerecModels.h"

namespace perec {

enum SlotControl : int { kModel, kKnob1, kKnob2, kKnob3, kKnob4, kLevel, kPan, kPerSlot };
enum DeviceControl : int { kRoom, kVolume, kDeviceControls };

constexpr const char* kSlotControlSuffix[kPerSlot] = {"model", "knob1", "knob2", "knob3",
                                                      "knob4", "level", "pan"};
constexpr const char* kDeviceControlId[kDeviceControls] = {"room", "volume"};

constexpr int ControlCount(int slots) noexcept { return slots * kPerSlot + kDeviceControls; }

// The model switch has a step per model and Empty, last.
constexpr int kModelSteps = kModelCount + 1;

constexpr double ModelToNormalized(Model m) noexcept
{
    return static_cast<double>(static_cast<int>(m)) / static_cast<double>(kModelSteps - 1);
}

inline Model ModelFromNormalized(double n) noexcept
{
    n = pmath::IsFinite(n) ? pmath::Clamp(n, 0.0, 1.0) : 1.0;
    return static_cast<Model>(static_cast<int>(pmath::Floor(n * (kModelSteps - 1) + 0.5)));
}

// Level and Volume at 0.75 play at unity (Engine::FaderGain); Room is the
// engine's own default.
constexpr double kDefaultLevel = 0.75, kDefaultPan = 0.5, kDefaultRoom = 0.22, kDefaultVolume = 0.75;

// Real time: sets control `index` of the engine's layout from its normalised
// position. An index outside the layout is ignored.
inline void SetControl(Engine& engine, int index, double n) noexcept
{
    const int slots = engine.Slots();
    if (index < 0 || index >= ControlCount(slots))
        return;
    n = pmath::IsFinite(n) ? pmath::Clamp(n, 0.0, 1.0) : 0.0;
    if (index >= slots * kPerSlot)
    {
        if (index - slots * kPerSlot == kRoom)
            engine.SetRoom(n);
        else
            engine.SetVolume(n);
        return;
    }
    const int slot = index / kPerSlot;
    switch (index % kPerSlot)
    {
    case kModel: engine.SetModel(slot, ModelFromNormalized(n)); break;
    case kLevel: engine.SetLevel(slot, n); break;
    case kPan: engine.SetPan(slot, n); break;
    default: engine.SetParam(slot, index % kPerSlot - kKnob1, n); break;
    }
}

} // namespace perec
