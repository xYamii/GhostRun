#pragma once
#include "core/WindowsApi.h"
#pragma comment(lib,"gdi32.lib")

namespace ghost
{
// Cache antialiased glyph coverage once. The D3D overlay draws the resulting
// horizontal spans, so there is no device-dependent font texture to reset.
template<int side>
class HudFont
{
    struct Glyph { BYTE width; BYTE pixels[side][side]; };
    Glyph glyphs[95]{};
    int height{};
public:
    bool init(int size,int weight=FW_NORMAL,const wchar_t* family=L"Segoe UI")
    {
        if (height) return true;
        HDC dc=CreateCompatibleDC(nullptr);
        if (!dc) return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=side;
        info.bmiHeader.biHeight=-side;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        void* data{};
        HBITMAP image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        HFONT font=CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,family);
        if (image && data && font)
        {
            auto oldImage=SelectObject(dc,image);
            auto oldFont=SelectObject(dc,font);
            SetTextColor(dc,RGB(255,255,255));
            SetBkColor(dc,0);
            RECT cell{0,0,side,side};
            TEXTMETRICW metrics{};
            if (GetTextMetricsW(dc,&metrics) && metrics.tmHeight<=side)
            {
                height=metrics.tmHeight;
                for (int i=0;i<95;++i)
                {
                    const wchar_t c=wchar_t(i+32);
                    SIZE extent{};
                    GetTextExtentPoint32W(dc,&c,1,&extent);
                    auto& glyph=glyphs[i];
                    glyph.width=BYTE(extent.cx>0 && extent.cx<side ? extent.cx : side-1);
                    ExtTextOutW(dc,0,0,ETO_OPAQUE,&cell,&c,1,nullptr);
                    GdiFlush();
                    for (int y=0;y<height;++y)
                        for (int x=0;x<glyph.width;++x)
                            glyph.pixels[y][x]=BYTE(static_cast<DWORD*>(data)[y*side+x]&255);
                }
            }
            SelectObject(dc,oldFont);
            SelectObject(dc,oldImage);
        }
        if (font) DeleteObject(font);
        if (image) DeleteObject(image);
        DeleteDC(dc);
        return height!=0;
    }
    int width(const char* text) const
    {
        int result=0;
        for (;*text;++text)
            if (*text>=32 && *text<=126) result+=glyphs[*text-32].width;
        return result;
    }
    template<class Rect>
    void draw(int x,int middle,const char* text,DWORD color,Rect& rect) const
    {
        for (;*text;++text)
        {
            if (*text<32 || *text>126) continue;
            const auto& g=glyphs[*text-32];
            for (int y=0;y<height;++y)
                for (int i=0;i<g.width;)
                {
                    const int start=i;
                    const BYTE alpha=g.pixels[y][i++];
                    while (i<g.width && g.pixels[y][i]==alpha) ++i;
                    if (alpha)
                        rect(x+start,middle-height/2+y,i-start,1,
                            (color&0xFFFFFF)|(((color>>24)*alpha/255)<<24));
                }
            x+=g.width;
        }
    }
};
}
