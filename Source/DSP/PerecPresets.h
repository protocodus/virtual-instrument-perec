#pragma once

#include "PerecControls.h"

#include <array>

namespace perec {

struct Preset {
    const char* name;
    Controls controls;
};

inline constexpr std::array<Preset, 1> kPresets {{
    { "Init", Controls{} }
}};

} // namespace perec
