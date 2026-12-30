#pragma once
#include "Menu.h"

namespace ghost
{
// Adjusts the HUD and ghost colours over live gameplay, opened from F6.
// The caller applies changes every frame and saves them once on close.
struct DisplayEditor
{
    enum Row { Size, Opacity, Background, Corner, Ghosts, Character, Hue, Saturation, Brightness, Emotes, Done, Count };
    static_assert(int(Ghosts)==int(HudStyle::Count) && int(Emotes)-int(Character)+1==int(GhostLook::Count));
    bool open{};
    int row{};

    bool previewsGhost() const { return open && row>=Ghosts && row<Emotes; }
    // Expects keys with repeat already applied. False once it closes.
    bool update(unsigned pressed,HudStyle& style,GhostOpacity& opacity,GhostLook& look)
    {
        if (!open) return false;
        if ((pressed&(KeyBack|KeyMenu)) || ((pressed&KeyEnter) && row==Done)) return open=false;
        row=(row+int(bool(pressed&KeyDown))-int(bool(pressed&KeyUp))+Count)%Count;
        const int direction=int(bool(pressed&KeyRight))-int(bool(pressed&KeyLeft));
        if (!direction || row==Done) return true;
        if (row<Ghosts) style.change(row,direction);
        else if (row==Ghosts) opacity.change(direction);
        else look.change(row-Character,direction);
        return true;
    }
    static void describe(int row,const HudStyle& style,const GhostOpacity& opacity,const GhostLook& look,
                         const char*& name,char (&value)[24])
    {
        name=row<Ghosts ? HudStyle::labels[row] : row==Ghosts ? "Other ghosts" :
            row==Done ? "Done" : GhostLook::labels[row-Character];
        value[0]=0;
        if (row==Corner) strcpy_s(value,HudStyle::corners[style.values[row]]);
        else if (row<Ghosts) sprintf_s(value,"%d%%",style.values[row]);
        else if (row==Ghosts) sprintf_s(value,"%u%%",opacity.percent);
        else if (row!=Done) look.describe(row-Character,value);
    }
};
}
