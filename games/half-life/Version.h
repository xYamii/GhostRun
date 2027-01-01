#pragma once
#include "core/ui/BuildLabel.h"

namespace ghost
{
inline constexpr char modVersion[]="0.0.2-alfa";
struct BuildLabel : ModuleLabel
{
    // No room protocol yet, so the label shows p0.
    explicit BuildLabel(HMODULE module) : ModuleLabel("GhostRunHL",modVersion,module,0) {}
};
}
