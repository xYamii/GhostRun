#pragma once
#include "Menu.h"

namespace ghost
{
// Adjusts the HUD and ghost colours over live gameplay, opened from F6.
// The caller applies changes every frame and saves them once on close.
struct DisplayEditor
{
    enum Row { Size, Opacity, Background, Corner, Ghosts, Hue, Saturation, Brightness, Done, Count };
    static_assert(int(Ghosts)==int(HudStyle::Count) && int(Brightness)-int(Hue)+1==int(GhostColor::Count));
    bool open{};
    int row{};

    bool previewsGhost() const { return open && row>=Ghosts && row<Done; }
    // Expects keys with repeat already applied. False once it closes.
    bool update(unsigned pressed,HudStyle& style,GhostOpacity& opacity,GhostColor& color)
    {
        if (!open) return false;
        if ((pressed&(KeyBack|KeyMenu)) || ((pressed&KeyEnter) && row==Done)) return open=false;
        row=(row+int(bool(pressed&KeyDown))-int(bool(pressed&KeyUp))+Count)%Count;
        const int direction=int(bool(pressed&KeyRight))-int(bool(pressed&KeyLeft));
        if (!direction || row==Done) return true;
        if (row<Ghosts) style.change(row,direction);
        else if (row==Ghosts) opacity.change(direction);
        else color.change(row-Hue,direction);
        return true;
    }
    static void describe(int row,const HudStyle& style,const GhostOpacity& opacity,const GhostColor& color,
                         const char*& name,char (&value)[24])
    {
        static constexpr const char* ghosts[]={"Other ghosts","My ghost colour","Saturation","Brightness","Done"};
        name=row<Ghosts ? HudStyle::labels[row] : ghosts[row-Ghosts];
        value[0]=0;
        if (row==Corner) strcpy_s(value,HudStyle::corners[style.values[row]]);
        else if (row<Ghosts) sprintf_s(value,"%d%%",style.values[row]);
        else if (row==Ghosts) sprintf_s(value,"%u%%",opacity.percent);
        else if (row!=Done && color.automatic()) strcpy_s(value,row==Hue ? "Auto" : "-");
        else if (row==Hue) sprintf_s(value,"%d/36",color.values[GhostColor::Hue]/10+1);
        else if (row!=Done) sprintf_s(value,"%d%%",color.values[row-Hue]);
    }
};
}
