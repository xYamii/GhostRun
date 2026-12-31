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
    bool init(int size,int weight=FW_NORMAL,const wchar_t* family=L"Segoe UI",int samples=1,int emWidth=0)
    {
        if (height) return true;
        if (samples<1 || samples>4) return false;
        // Optional supersampling keeps small type smooth even when desktop
        // font smoothing is disabled. Only the final coverage is cached.
        if (!emWidth) emWidth=size;
        if (emWidth<=0 || size<=0 || emWidth>side || size>side) return false;
        // A window can present non-square pixels. Sample the larger axis
        // at full resolution, then integrate each output pixel separately.
        const int em=(emWidth>size ? emWidth : size)*samples;
        const int pitch=side*samples;
        HDC dc=CreateCompatibleDC(nullptr);
        if (!dc) return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=pitch;
        info.bmiHeader.biHeight=-pitch;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        void* data{};
        HBITMAP image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        HFONT font=CreateFontW(-em,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,family);
        if (image && data && font)
        {
            auto oldImage=SelectObject(dc,image);
            auto oldFont=SelectObject(dc,font);
            SetTextColor(dc,RGB(255,255,255));
            SetBkColor(dc,0);
            TEXTMETRICW metrics{};
            if (GetTextMetricsW(dc,&metrics) && metrics.tmHeight<=pitch)
            {
                height=(metrics.tmHeight*size+em-1)/em;
                int xs[side+1]{},ys[side+1]{};
                for (int i=0;i<=side;++i)
                {
                    xs[i]=(i*em+emWidth/2)/emWidth;
                    ys[i]=(i*em+size/2)/size;
                }
                for (int index=0;index<95;++index)
                {
                    const wchar_t c=wchar_t(index+32);
                    SIZE extent{};
                    GetTextExtentPoint32W(dc,&c,1,&extent);
                    auto& glyph=glyphs[index];
                    if (extent.cx<=0 || extent.cx>pitch) continue;
                    glyph.width=BYTE((extent.cx*emWidth+em/2)/em);
                    RECT cell{0,0,xs[glyph.width],ys[height]};
                    ExtTextOutW(dc,0,0,ETO_OPAQUE,&cell,&c,1,nullptr);
                    GdiFlush();
                    for (int y=0;y<height;++y)
                        for (int x=0;x<glyph.width;++x)
                        {
                            unsigned sum=0;
                            const auto* src=static_cast<DWORD*>(data);
                            for (int v=ys[y];v<ys[y+1] && v<pitch;++v)
                                for (int u=xs[x];u<xs[x+1] && u<pitch;++u) sum+=src[v*pitch+u]&255;
                            glyph.pixels[y][x]=BYTE(sum/((ys[y+1]-ys[y])*(xs[x+1]-xs[x])));
                        }
                    // A point-sampled stretch repeats whole columns or rows.
                    // Blend just 1/16 from each neighbour on that axis so
                    // thin strokes keep their contrast after presentation.
                    if (emWidth!=size)
                    {
                        const bool horizontal=emWidth<size;
                        const int length=horizontal ? glyph.width : height;
                        for (int line=0;line<(horizontal ? height : glyph.width);++line)
                        {
                            auto pixel=[&](int i)->BYTE& {
                                return horizontal ? glyph.pixels[line][i] : glyph.pixels[i][line];
                            };
                            int previous=0;
                            for (int i=0;i<length;++i)
                            {
                                const int here=pixel(i),next=i+1<length ? pixel(i+1) : 0;
                                pixel(i)=BYTE((previous+14*here+next+8)/16);
                                previous=here;
                            }
                        }
                    }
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
