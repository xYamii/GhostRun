#pragma once
#include "FrontDraw.h"
#include "Telemetry.h"

namespace ghost::front
{
// CFont and CSprite2d of the Japanese build, inside the frontend's draw.
// GTA keeps ownership of the backdrop and the font atlas.
struct NativeCanvas
{
    const Viewport view;
    unsigned queued{};
    static void call(uintptr_t fn) { reinterpret_cast<void(__cdecl*)()>(fn)(); }
    template<class T> static void set(uintptr_t fn,T value) { reinterpret_cast<void(__cdecl*)(T)>(fn)(value); }
    static void flush() { call(vc::code::fontFlush); }
    NativeCanvas(int width,int height) : view(width,height)
    {
        flush();
        set(vc::code::fontAlpha,255.f);
        set(vc::code::fontSlant,0.f);
        set(vc::code::fontWrap,float(width)*2);
        set(vc::code::fontShadow,int(0));
        call(vc::code::fontLeft);
        call(vc::code::fontNoBack);
        call(vc::code::fontPropOn);
    }
    ~NativeCanvas() { flush(); }
    void rect(Rect b,DWORD color) const
    {
        struct Box { float left,bottom,right,top; };
        const Box box{view.x(b.x),view.y(b.y+b.h),view.x(b.x+b.w),view.y(b.y)};
        reinterpret_cast<void(__cdecl*)(const Box&,const DWORD&)>(vc::code::drawRect)(box,color);
    }
    void text(float x,float y,float maxWidth,float size,Face face,DWORD color,const char* value,bool right=false)
    {
        if (!*value || maxWidth<=0) return;
        // Never feed user-supplied format codes to the native text parser.
        wchar_t clean[128]{};
        size_t n=0;
        for (;value[n] && n<std::size(clean)-1;++n)
            clean[n]=value[n]>=' ' && value[n]<'~' ? value[n] : '-';
        // PrintString skips a line that begins with an asterisk.
        if (clean[0]=='*') clean[0]='-';
        if (queued+n>400) { flush(); queued=0; }
        queued+=unsigned(n);
        const auto scale=reinterpret_cast<void(__cdecl*)(float,float)>(vc::code::fontScale);
        // The Japanese atlas keeps its readable Latin letters in one face.
        set(vc::code::fontStyle,2);
        set(vc::code::fontColor,static_cast<const DWORD*>(&color));
        const float w=view.sx*size*(face==Body ? .031f : .036f);
        const float h=view.sy*size*.055f;
        scale(w,h);
        float length=reinterpret_cast<float(__cdecl*)(const wchar_t*,bool)>(vc::code::fontWidth)(clean,true);
        // The game draws spaces wider than it measures them.
        for (const wchar_t* c=clean;*c;++c) if (*c==L' ') length+=view.sx*size*.14f;
        if (length>maxWidth*view.sx)
        {
            scale(w*maxWidth*view.sx/length,h);
            length=maxWidth*view.sx;
        }
        reinterpret_cast<void(__cdecl*)(float,float,const wchar_t*)>(vc::code::fontPrint)(
            view.x(x)-(right ? length : 0),view.y(y-size*.58f),clean);
    }
};
}
