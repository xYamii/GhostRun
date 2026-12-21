#pragma once
#include "FrontDraw.h"

namespace ghost::front
{
// US 1.0 CFont and CSprite2d, within CMenuManager::DrawBackground.
// GTA keeps ownership of the backdrop, font atlas and cursor.
struct NativeCanvas
{
    const Viewport view;
    unsigned queued{};
    static void flush() { reinterpret_cast<void(__cdecl*)()>(0x71A210)(); }
    NativeCanvas(int width,int height) : view(width,height)
    {
        flush();
        reinterpret_cast<void(__cdecl*)(float)>(0x719500)(255.f); // alpha
        reinterpret_cast<void(__cdecl*)(float)>(0x719420)(0); // slant
        reinterpret_cast<void(__cdecl*)(int)>(0x719610)(1); // left
        reinterpret_cast<void(__cdecl*)(float)>(0x7194D0)(float(width));
        reinterpret_cast<void(__cdecl*)(bool,bool)>(0x7195C0)(false,false);
        reinterpret_cast<void(__cdecl*)(bool)>(0x7195B0)(true);
        reinterpret_cast<void(__cdecl*)(short)>(0x719570)(0);
        reinterpret_cast<void(__cdecl*)(short)>(0x719590)(0);
    }
    ~NativeCanvas() { flush(); }
    void rect(Rect b,DWORD color) const
    {
        struct Box { float left,bottom,right,top; };
        Box box{view.x(b.x),view.y(b.y+b.h),view.x(b.x+b.w),view.y(b.y)};
        reinterpret_cast<void(__cdecl*)(const Box&,const DWORD&)>(0x727B60)(box,color);
    }
    void text(float x,float y,float maxWidth,float size,Face face,DWORD color,const char* value,bool right=false)
    {
        if (!*value || maxWidth<=0) return;
        char clean[128]{};
        // Never feed user-supplied format codes to the native text parser.
        size_t n=0;
        for (;value[n] && n<sizeof(clean)-1;++n)
            clean[n]=value[n]>=' ' && value[n]<'~' ? value[n] : '-';
        if (queued+n+64>768) { flush(); queued=0; }
        queued+=unsigned(n)+64;
        const auto scale=reinterpret_cast<void(__cdecl*)(float,float)>(0x719380);
        reinterpret_cast<void(__cdecl*)(short)>(0x719490)(short(face));
        reinterpret_cast<void(__cdecl*)(DWORD)>(0x719430)(color);
        const float w=view.sx*size*(face==Gothic ? .043f : face==Body ? .028f : .033f);
        const float h=view.sy*size*.055f;
        scale(w,h);
        float length=reinterpret_cast<float(__cdecl*)(const char*,bool,bool)>(0x71A0E0)(clean,true,false);
        if (length>maxWidth*view.sx)
        {
            scale(w*maxWidth*view.sx/length,h);
            length=maxWidth*view.sx;
        }
        reinterpret_cast<void(__cdecl*)(float,float,const char*)>(0x71A700)(
            view.x(x)-(right ? length : 0),view.y(y-size*.58f),clean);
    }
};
}
