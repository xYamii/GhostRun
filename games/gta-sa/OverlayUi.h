#pragma once
#include "FrontDraw.h"
#include "core/ui/Font.h"
#include <memory>

namespace ghost::ui
{
// RenderWare uses ABGR, D3D9 uses ARGB. Share the actual menu palette.
constexpr DWORD argb(DWORD c)
{
    return (c&0xFF00FF00) | ((c&255)<<16) | ((c>>16)&255);
}
constexpr DWORD ink=argb(front::ink),accent=argb(front::tangerine),cream=argb(front::cream),
    peach=argb(front::peach),secondary=argb(front::muted),positive=argb(front::sage),
    warning=argb(front::honey),danger=argb(front::coral),rule=argb(front::line),
    panel=argb(front::panel),row=argb(front::rowFill);

struct Scale
{
    float x,y;
    Scale(float k=1) : x(k),y(k) {}
    Scale(float horizontal,float vertical) : x(horizontal),y(vertical) {}
    Scale operator*(float k) const { return {x*k,y*k}; }
};

// Compensate only for unequal stretch. A larger monitor or a uniformly
// scaled window alone does not change the shape of the letters.
inline Scale pixelShape(int w,int h,int clientW,int clientH)
{
    if (w<640 || h<448 || clientW<320 || clientH<240) return {};
    const float ratio=(float(clientW)/w)/(float(clientH)/h);
    if (ratio<.5f || ratio>2.f || std::abs(ratio-1.f)<.015f) return {};
    if (ratio>1) return {1,(std::min)(ratio,h/448.f)};
    return {(std::min)(1/ratio,w/500.f),1};
}

inline Scale menuScale(int w,int h,Scale shape={})
{
    const float k=std::clamp((std::min)(w/540.f,h/800.f),1.f,3.f);
    return shape*(std::min)({k,w/(500*shape.x),h/(448*shape.y)});
}

// Only layout coordinates are scaled. A glyph is always rasterized and
// submitted at its final pixel height, even at fractional screen scales.
template<class Fill>
struct Canvas
{
    Fill& pixels;
    Scale scale;
    Hotspots* hits{};
    int dx{},dy{};
    int px(float n) const { return int(std::round(n*scale.x)); }
    int py(float n) const { return int(std::round(n*scale.y)); }
    void operator()(int x,int y,int w,int h,DWORD c) const
    {
        if (w<=0 || h<=0) return;
        // Keep single-pixel dividers visible at compact HUD sizes.
        pixels(dx+px(float(x)),dy+py(float(y)),px(float(x+w))-px(float(x)),
            (std::max)(1,py(float(y+h))-py(float(y))),c);
    }
    void rect(front::Rect r,DWORD c) const
    {
        pixels(dx+px(r.x),dy+py(r.y),px(r.x+r.w)-px(r.x),py(r.y+r.h)-py(r.y),argb(c));
    }
    void spot(int x,int y,int w,int h,Hotspots::Kind kind,int index=0,unsigned keys=0) const
    {
        if (hits) hits->add(dx+px(float(x)),dy+py(float(y)),px(float(x+w))-px(float(x)),
            py(float(y+h))-py(float(y)),kind,index,keys);
    }
    void selection(int x,int y,int w,int h,bool active,bool moving=false) const
    {
        (*this)(x,y,w,h,active ? moving ? warning : accent : row);
        if (active) (*this)(x,y,3,h,cream);
    }
};

class Type
{
    std::unique_ptr<HudFont<96>> face;
    float scale=1;
    int size{},emWidth{};
public:
    bool prepare(Scale k,int points,int weight=FW_SEMIBOLD,float minimumEm=13.f)
    {
        scale=k.x;
        const float base=(std::min)(k.x,k.y);
        const float em=std::clamp(base*points,minimumEm,67.f)/base;
        const int wanted=(std::min)(67,int(std::round(k.y*em)));
        const int widthPx=(std::min)(67,int(std::round(k.x*em)));
        if (size==wanted && emWidth==widthPx) return true;
        face.reset(new(std::nothrow) HudFont<96>);
        size=0;
        if (widthPx!=wanted && base*em<19 && weight==FW_SEMIBOLD) weight=FW_BOLD;
        if (!face || !face->init(wanted,weight,L"Segoe UI",base*em<24 ? 4 : 2,widthPx)) return false;
        size=wanted;
        emWidth=widthPx;
        return true;
    }
    int width(const char* text) const { return int(std::ceil(face->width(text)/scale)); }
    template<class Fill>
    void draw(int x,int y,const char* text,DWORD color,const Canvas<Fill>& canvas) const
    {
        face->draw(canvas.dx+canvas.px(float(x)),canvas.dy+canvas.py(float(y)),text,color,canvas.pixels);
    }
    template<class Fill>
    void line(int x,int y,int space,const char* text,DWORD color,const Canvas<Fill>& canvas,bool right=false) const
    {
        if (!text || !*text || space<=0) return;
        char clipped[128]{};
        if (width(text)>space)
        {
            strncpy_s(clipped,text,_TRUNCATE);
            size_t n=strlen(clipped);
            while (n>=4 && width(clipped)>space) memcpy(clipped+(--n)-3,"...",4);
            if (width(clipped)>space) return;
            text=clipped;
        }
        draw(right ? x+space-width(text) : x,y,text,color,canvas);
    }
};

struct MenuFonts
{
    Type body,label,title;
    bool prepare(Scale scale)
    {
        return body.prepare(scale,14) && label.prepare(scale,16) && title.prepare(scale,22,FW_BOLD);
    }
};

inline front::Mark actionIcon(MainMenu::Item item,const MenuContext& c)
{
    using M=MainMenu;
    using I=front::Mark;
    switch (item)
    {
    case M::Ready: return c.ready ? I::Tick : I::Box;
    case M::Hud: return c.hud ? I::Tick : I::Box;
    case M::Details: return c.details ? I::Tick : I::Box;
    case M::Record: return c.recording ? I::Stop : I::Flag;
    case M::Play: return c.playing ? I::Stop : I::Play;
    case M::Stop: case M::Cancel: return I::Stop;
    case M::Start: case M::Reset: case M::Demo: return I::Play;
    case M::Finish: return I::Flag;
    case M::Leave: return I::Exit;
    case M::Adjust: case M::SetupItem: return I::Edit;
    case M::Results: case M::CopyCode: return I::List;
    case M::Create: return I::Plus;
    default: return I::Next;
    }
}
}
