#pragma once
#include "Segment.h"
#include "core/ui/ActionMenu.h"

namespace ghost
{
struct MenuText
{
    static constexpr bool liveDisplay=false;
    static constexpr const char* prepare="Prepare slot 8";
    static constexpr const char* share="Share my save + prepare slot 8";
    static constexpr const char* load="Done: load slot 8";
    static constexpr const char* downloadHint="Saves the host's game to slot 8. Trusted hosts only.";
    static constexpr const char* shareHint="Offers your save to the room and writes slot 8.";
    static constexpr const char* prepareHint="Writes the segment's save to slot 8 for loading.";
    static constexpr const char* loadHint="The host can start the prepared segment with F10.";
    static constexpr const char* readyHint="Wait for the segment to sync, then press F9.";
    static constexpr const char* detailsHint="Show health, armour and split diagnostics.";
    static constexpr const char* hudHint="Toggle the timer, standings and ghost tags.";
};
using MainMenu=ActionMenu<SegmentMenu,MenuText>;
}
