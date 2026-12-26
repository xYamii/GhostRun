#pragma once
#include "core/ui/BuildLabel.h"

namespace ghost
{
inline constexpr char modVersion[]="0.0.12-alfa";
struct BuildLabel : ModuleLabel
{
    BuildLabel(HMODULE module,unsigned protocol) :
        ModuleLabel("GhostRunSA",modVersion,module,protocol) {}
};
}
