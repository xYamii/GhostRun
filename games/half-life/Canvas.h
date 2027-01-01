#pragma once
#include "core/WindowsApi.h"
#include <GL/gl.h>
#include <string>
#include <vector>

// Draws panels and smooth text over the finished frame with the game's own OpenGL.
// The engine's functions can only add light, so they cannot make a dark panel.
// Every state the engine relies on is saved and restored.
namespace ghost::hl
{
class Canvas
{
    struct Functions
    {
#define GHOST_GL(name) decltype(&::gl##name) name{};
#define GHOST_GL_ALL(use) use(PushAttrib) use(PopAttrib) use(Disable) use(Enable) use(BlendFunc) use(Color4f) \
    use(Begin) use(End) use(Vertex2f) use(TexCoord2f) use(GenTextures) use(BindTexture) use(TexImage2D) \
    use(TexParameteri) use(TexEnvi) use(PixelStorei) use(GetIntegerv) use(MatrixMode) use(PushMatrix) \
    use(PopMatrix) use(LoadIdentity) use(Ortho) use(Viewport) use(PixelTransferf)
        GHOST_GL_ALL(GHOST_GL)
        decltype(&::wglGetCurrentContext) context{};
        bool load()
        {
            const HMODULE module=GetModuleHandleW(L"opengl32.dll");     // absent in software mode
            if (!module) return false;
            bool ok=true;
            const auto get=[&](const char* name) { const auto p=GetProcAddress(module,name); ok=ok && p; return p; };
#define GHOST_GL_GET(name) name=reinterpret_cast<decltype(name)>(get("gl" #name));
            GHOST_GL_ALL(GHOST_GL_GET)
            context=reinterpret_cast<decltype(context)>(get("wglGetCurrentContext"));
            return ok;
        }
#undef GHOST_GL
#undef GHOST_GL_GET
#undef GHOST_GL_ALL
    } gl;
    static constexpr int side=1024, first=32, glyphs=95;
    bool loaded{}, usable{};
    HGLRC made{};
    GLuint texture{};
    int size{}, cell{};
    int widths[glyphs]{}, left[glyphs]{}, top[glyphs]{};

    bool makeFont(int height)
    {
        // GDI draws the letters into a bitmap, which becomes one texture.
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),side,-side,1,32,BI_RGB,0,0,0,0,0};
        void* bits{};
        const HDC dc=CreateCompatibleDC(nullptr);
        const HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        const HFONT font=CreateFontW(-height,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,ANSI_CHARSET,OUT_TT_PRECIS,
            CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        bool ok=dc && bitmap && font;
        if (ok)
        {
            const auto oldBitmap=SelectObject(dc,bitmap), oldFont=SelectObject(dc,font);
            SetTextColor(dc,RGB(255,255,255));
            SetBkColor(dc,0);
            TEXTMETRICW metrics{};
            GetTextMetricsW(dc,&metrics);
            cell=metrics.tmHeight;
            int x=2, y=2;
            for (int i=0;i<glyphs && ok;++i)
            {
                const char c=char(first+i);
                SIZE extent{};
                GetTextExtentPoint32A(dc,&c,1,&extent);
                if (x+extent.cx+4>side) { x=2; y+=cell+4; }
                ok=y+cell+2<=side;
                TextOutA(dc,x,y,&c,1);
                widths[i]=extent.cx;
                left[i]=x;
                top[i]=y;
                x+=extent.cx+4;
            }
            GdiFlush();
            std::vector<BYTE> alpha(size_t(side)*side);
            for (size_t i=0;i<alpha.size();++i) alpha[i]=static_cast<const BYTE*>(bits)[i*4+1];
            if (ok)
            {
                gl.GenTextures(1,&texture);
                gl.BindTexture(GL_TEXTURE_2D,texture);
                gl.PixelStorei(GL_UNPACK_ALIGNMENT,1);
                gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                gl.TexImage2D(GL_TEXTURE_2D,0,GL_ALPHA8,side,side,0,GL_ALPHA,GL_UNSIGNED_BYTE,alpha.data());
                gl.PixelStorei(GL_UNPACK_ALIGNMENT,4);
            }
            SelectObject(dc,oldBitmap);
            SelectObject(dc,oldFont);
        }
        if (font) DeleteObject(font);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return ok;
    }
    static int glyph(char c) { return c>=first && c<first+glyphs ? c-first : '?'-first; }

public:
    struct Color { float r,g,b,a; };

    // False when OpenGL is not in use. Pair a true result with end().
    bool begin(int width,int height)
    {
        if (!loaded) { loaded=true; usable=gl.load(); }
        if (!usable || !gl.context()) return false;
        gl.PushAttrib(GL_ALL_ATTRIB_BITS);
        gl.MatrixMode(GL_PROJECTION);
        gl.PushMatrix();
        gl.LoadIdentity();
        gl.Ortho(0,width,height,0,-1,1);
        gl.MatrixMode(GL_MODELVIEW);
        gl.PushMatrix();
        gl.LoadIdentity();
        const int wanted=(std::max)(12,height/42);
        // Changing the video mode makes a new context, and textures are lost with the old one.
        if (made!=gl.context() || size!=wanted)
        {
            made=gl.context();
            size=wanted;
            if (!makeFont(size)) { end(); usable=false; return false; }
        }
        gl.Disable(GL_DEPTH_TEST);
        gl.Disable(GL_ALPHA_TEST);
        gl.Disable(GL_CULL_FACE);
        gl.Disable(GL_FOG);
        gl.Enable(GL_BLEND);
        gl.BlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        gl.TexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
        return true;
    }
    void end()
    {
        gl.MatrixMode(GL_MODELVIEW);
        gl.PopMatrix();
        gl.MatrixMode(GL_PROJECTION);
        gl.PopMatrix();
        gl.PopAttrib();
    }
    int line() const { return cell; }
    void box(int x,int y,int w,int h,Color c) const
    {
        gl.Disable(GL_TEXTURE_2D);
        gl.Color4f(c.r,c.g,c.b,c.a);
        gl.Begin(GL_QUADS);
        gl.Vertex2f(float(x),float(y));
        gl.Vertex2f(float(x+w),float(y));
        gl.Vertex2f(float(x+w),float(y+h));
        gl.Vertex2f(float(x),float(y+h));
        gl.End();
    }
    int measure(const std::string& s) const { int w=0; for (char c:s) w+=widths[glyph(c)]; return w; }
    // Shortens text that does not fit.
    std::string fit(std::string s,int width) const
    {
        if (measure(s)<=width) return s;
        while (!s.empty() && measure(s+"...")>width) s.pop_back();
        return s+"...";
    }
    void text(int x,int y,const std::string& s,Color c) const
    {
        gl.Enable(GL_TEXTURE_2D);
        gl.BindTexture(GL_TEXTURE_2D,texture);
        gl.Color4f(c.r,c.g,c.b,c.a);
        gl.Begin(GL_QUADS);
        for (char ch:s)
        {
            const int i=glyph(ch);
            const float u=float(left[i])/side, v=float(top[i])/side, w=float(widths[i]), h=float(cell);
            const float px=float(x), py=float(y);
            gl.TexCoord2f(u,v);
            gl.Vertex2f(px,py);
            gl.TexCoord2f(u+w/side,v);
            gl.Vertex2f(px+w,py);
            gl.TexCoord2f(u+w/side,v+h/side);
            gl.Vertex2f(px+w,py+h);
            gl.TexCoord2f(u,v+h/side);
            gl.Vertex2f(px,py+h);
            x+=widths[i];
        }
        gl.End();
    }
};
}
