#pragma once
#include <d3d9.h>
#include <cstdio>
#include "Models.h"
#include "Hud.h"
#include "Start.h"
#include "games/gta-common/Markers.h"

namespace ghost
{
class Overlay
{
    struct Vertex { float x,y,z,w; DWORD color; };
    Hud panel;
    static constexpr unsigned limit=131064;
    Vertex triangles[limit];
    Vertex surface[24576*3];
    Vertex projected[16384];
    Position positions[16384];
    unsigned count = 0;
    static constexpr DWORD cyan = 0xD552F5DE;

    void line(float x, float y, float u, float v, float width, DWORD c)
    {
        const float dx = u-x, dy = v-y;
        const float length = std::sqrt(dx*dx+dy*dy);
        if (!(length > 0 && length < 32000) || count+6 > limit)
            return;
        const float a = -dy*width/(2*length), b = dx*width/(2*length);
        const Vertex p{x+a,y+b,0,1,c}, q{x-a,y-b,0,1,c};
        const Vertex r{u-a,v-b,0,1,c}, s{u+a,v+b,0,1,c};
        for (Vertex point : {p,q,r,p,r,s})
            triangles[count++] = point;
    }

    void rect(int x,int y,int w,int h,DWORD c)
    {
        if (count+6>limit) return;
        // Pretransformed D3D9 vertices use pixel centers at integer coordinates.
        const float l=x-.5f,t=y-.5f,r=l+w,b=t+h;
        const Vertex p{l,t,0,1,c}, q{r,t,0,1,c}, u{r,b,0,1,c}, v{l,b,0,1,c};
        for (auto vertex:{p,q,u,p,u,v}) triangles[count++]=vertex;
    }

    void ghostWire(const Sample& s,DWORD color)
    {
        using Project = bool (__cdecl*)(const Position&, Position*, float*, float*, bool, bool);
        auto project = reinterpret_cast<Project>(0x70CE30);
        auto point = [&](Position local, Position& screen) {
            Position world = s.position+s.right*local.x+s.forward*local.y+s.up*local.z;
            float w{}, h{};
            return project(world,&screen,&w,&h,true,true) && screen.z > 0.5f;
        };
        auto edge = [&](Position a, Position b) {
            Position p{}, q{};
            if (point(a,p) && point(b,q))
                line(p.x,p.y,q.x,q.y,2.5f,color);
        };
        if (!s.riding)
        {
            edge({0,0,-.15f},{0,0,.62f});
            for (float sign : {-1.f,1.f})
            {
                edge({0,0,-.15f},{sign*.2f,0,-.95f});
                edge({0,0,.4f},{sign*.36f,0,-.05f});
                edge({0,0,.85f},{sign*.14f,0,.7f});
                edge({0,0,.55f},{sign*.14f,0,.7f});
            }
            edge({0,0,.4f},{0,.4f,.4f});
            return;
        }
        const bool bike = s.model == 481 || s.model == 509 || s.model == 510;
        const float x = bike ? .24f : .91f, y = bike ? .88f : 2.f;
        for (float sign : {-1.f,1.f})
        {
            for (float z : {-.36f,.42f})
            {
                edge({sign*x,-y,z},{sign*x,y,z});
                edge({-x,sign*y,z},{x,sign*y,z});
            }
            for (float side : {-x,x})
                edge({side,sign*y,-.36f},{side,sign*y,.42f});
            edge({sign*x,0,.42f},{0,y,.42f});
        }
    }

    unsigned buildSurface(const Models& models, const Sample& s, const Sample& player,
                          const D3DMATRIX& projection,const GhostOpacity& opacity,DWORD tint)
    {
        const Transform *a{}, *b{};
        const Mesh* mesh=models.resolve(s,a,b);
        if (!mesh)
            return 0;
        using Project = bool (__cdecl*)(const Position&, Position*, float*, float*, bool, bool);
        const auto project = reinterpret_cast<Project>(0x70CE30);
        Transform pose{s.right,s.forward,s.up,s.position};
        const auto delta = player.position + s.position * -1;
        const auto distance = std::sqrt(dot(delta,delta));
        const float fade = distance < 3.f ? .22f+.26f*distance : 1.f;
        for (size_t i=0; i<mesh->vertices.size(); ++i)
        {
            auto p=deform(*mesh,i,a);
            if (a!=b)
                p=p*(1-s.blend)+deform(*mesh,i,b)*s.blend;
            positions[i]=pose.point(p);
            Position screen{};
            float w{}, h{};
            projected[i]={};
            if (!project(positions[i],&screen,&w,&h,true,true) ||
                !(screen.z>.5f && std::abs(screen.x)<65536 && std::abs(screen.y)<65536))
                continue;
            const float inv=1/screen.z;
            const float z=projection._33+projection._43*inv;
            projected[i]={screen.x,screen.y,z,inv,0};
        }
        unsigned n=0;
        for (const auto& f : mesh->faces)
        {
            auto p=projected[f.a], q=projected[f.b], r=projected[f.c];
            if (!p.w || !q.w || !r.w)
                continue;
            // Screen Y increases downwards. Cull back faces before blending.
            if ((q.x-p.x)*(r.y-p.y)-(q.y-p.y)*(r.x-p.x)>=0)
                continue;
            auto u=positions[f.b]+positions[f.a]*-1;
            auto v=positions[f.c]+positions[f.a]*-1;
            Position normal{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
            const float length=std::sqrt(dot(normal,normal));
            if (!(length>0))
                continue;
            const float light=.5f+.5f*dot(normal,{.36f,-.48f,.8f})/length;
            const float shade=.56f+.44f*light;
            const auto color=tint ? D3DCOLOR_ARGB(unsigned(145*fade),unsigned(((tint>>16)&255)*shade),
                unsigned(((tint>>8)&255)*shade),unsigned((tint&255)*shade)) :
                D3DCOLOR_ARGB(unsigned(145*fade),unsigned(18+88*light),
                    unsigned(90+160*light),unsigned(126+128*light));
            p.color=q.color=r.color=opacity.scale(color);
            surface[n++]=p;
            surface[n++]=q;
            surface[n++]=r;
        }
        return n;
    }

public:
    static DWORD runnerColor(int seat)
    {
        return seat && seat>=-radar::capacity && seat<=radar::capacity ? radar::colors[std::abs(seat)-1] : 0;
    }
    // Room roster for ghost tags. Empty names fall back to P1 through P8.
    RunnerNames names{};
    GhostOpacity remoteOpacity;
    HudStyle style;
    void toggleDetails() { panel.details=!panel.details; }
    bool detailsOn() const { return panel.details; }
    void drawWheel(IDirect3DDevice9* dev,const GestureWheel& wheel)
    {
        D3DVIEWPORT9 port{};
        if (FAILED(dev->GetViewport(&port)) || !port.Width || !port.Height) return;
        const float k=(std::min)({port.Width/380.f,port.Height/430.f,2.f});
        const float cx=port.X+port.Width*.5f,cy=port.Y+port.Height*.5f;
        count=0;
        panel.drawWheel(wheel,[&](int x,int y,int w,int h,DWORD color) {
            const int l=int(cx+k*x),t=int(cy+k*y);
            rect(l,t,int(cx+k*(x+w))-l,int(cy+k*(y+h))-t,color);
        },[&](float x,float y,float a,float b,float u,float v,float r,float s,DWORD color) {
            if (count+6>limit) return;
            auto vertex=[&](float px,float py) { return Vertex{cx+k*px,cy+k*py,0,1,color}; };
            const auto p=vertex(x,y),q=vertex(u,v);
            for (auto point:{p,vertex(a,b),q,p,q,vertex(r,s)}) triangles[count++]=point;
        });
        submit(dev,0,false);
    }
    void drawEditor(IDirect3DDevice9* dev,const DisplayEditor& editor,const GhostColor& color)
    {
        D3DVIEWPORT9 port{};
        if (FAILED(dev->GetViewport(&port)) || !port.Width || !port.Height) return;
        const float k=(std::min)({port.Width/float(Hud::editorWidth+40),port.Height/float(Hud::editorHeight+40),
            (std::max)(1.f,port.Height/900.f)});
        // Stay on the other side of the screen from the HUD being adjusted.
        const int corner=style.values[HudStyle::Corner];
        const float left=port.X+(corner==1 || corner==2 ? 20 : port.Width-20-k*Hud::editorWidth);
        const float top=port.Y+(port.Height-k*Hud::editorHeight)/2;
        count=0;
        panel.drawEditor(editor,style,remoteOpacity,color,[&](int x,int y,int w,int h,DWORD c) {
            const int l=int(left+k*x),t=int(top+k*y);
            rect(l,t,int(left+k*(x+w))-l,int(top+k*(y+h))-t,c);
        });
        submit(dev,0,false);
    }
    void drawNewGame(IDirect3DDevice9* dev,const Segment& plan,int step)
    {
        D3DVIEWPORT9 port{};
        if (FAILED(dev->GetViewport(&port))) return;
        count=0;
        panel.drawNewGame(int(port.Width),int(port.Height),plan,step,[&](int x,int y,int w,int h,DWORD c) {
            rect(int(port.X)+x,int(port.Y)+y,w,h,c);
        });
        submit(dev,0,false);
    }
    void drawVersion(IDirect3DDevice9* dev,const char* text)
    {
        D3DVIEWPORT9 port{};
        if (FAILED(dev->GetViewport(&port)) || port.Width<320 || port.Height<400) return;
        count=0;
        panel.drawVersion(int(port.Width),int(port.Height),text,[&](int x,int y,int w,int h,DWORD c) {
            rect(int(port.X)+x,int(port.Y)+y,w,h,c);
        });
        submit(dev,0,false);
    }
    void draw(IDirect3DDevice9* dev, const Replay& replay, DWORD now,
              const Sample& player, const Sample* ghost, bool hud, const Models& models,
              const char* network=nullptr, int runner=0, const char* race=nullptr,
              const MenuView* view=nullptr, const Board* board=nullptr,
              DWORD tint=0, GhostOpacity ownOpacity={})
    {
        count = 0;
        // A negative seat is a remote model drawn without a name tag.
        const auto opacity=runner ? remoteOpacity : ownOpacity;
        if (!opacity.percent) return;
        unsigned vertices=0;
        bool depth=false;
        if (ghost)
        {
            D3DMATRIX projection{};
            depth=SUCCEEDED(dev->GetTransform(D3DTS_PROJECTION,&projection)) &&
                projection._34==1.f && projection._43<0 && projection._33>=1.f;
            if (!depth)
                projection={};
            vertices=buildSurface(models,*ghost,player,projection,opacity,tint);
            if (!vertices)
                ghostWire(*ghost,opacity.scale(tint ? (tint&0xFFFFFF)|0xD5000000 : cyan));
        }
        auto fill=[this](int x,int y,int w,int h,DWORD c){ rect(x,y,w,h,c); };
        const auto* main=view ? view->main : nullptr;
        D3DVIEWPORT9 port{};
        if (FAILED(dev->GetViewport(&port)) || !port.Width || !port.Height) port.Width=1280, port.Height=720;
        panel.spots=view && view->spots && main && main->open() ? view->spots : nullptr;
        if (view && view->spots)
        {
            view->spots->clear();
            view->spots->width=int(port.Width);
            view->spots->height=int(port.Height);
        }
        if (main && main->page==MainMenu::Setup && view->segment && view->segment->visible)
            panel.drawMenu(*view->segment,fill,main->grabbed);
        else if (main && main->page==MainMenu::Main && view->context)
            panel.drawMain(*main,*view->context,now,network,race,fill);
        else if (hud && port.Width>32 && port.Height>30)
        {
            const unsigned first=count;
            int width=1,height=1;
            auto panelFill=[&](int x,int y,int w,int h,DWORD c) {
                width=(std::max)(width,x+w-16);
                height=(std::max)(height,y+h-15);
                rect(x,y,w,h,style.color(c));
            };
            panel.drawPanel(replay,now,player,vertices ? (depth ? "MESH" : "FLAT") :
                ghost ? "WIRE" : "",network,race,panelFill,board,
                panel.details ? equippedWeapon() : EquippedWeapon{},view ? view->list : nullptr);
            const auto layout=style.layout(float(port.Width),float(port.Height),float(width),float(height));
            for (unsigned i=first;i<count;++i)
            {
                auto& v=triangles[i];
                v.x=port.X+std::round(layout.x+(v.x-15.5f)*layout.scale)-.5f;
                v.y=port.Y+std::round(layout.y+(v.y-14.5f)*layout.scale)-.5f;
            }
        }
        if (view && view->feed && !(main && main->open()))
            panel.drawFeed(*view->feed,now,int(port.Width),int(port.Height),hud,fill);
        if (view && view->countdown>=0 && !(main && main->open()))
            panel.drawCountdown(int(port.Width),int(port.Height),view->countdown,fill);
        if (panel.spots && view->pointer)
            panel.drawPointer(*view->pointer,fill);
        panel.spots=nullptr;
        if (ghost && runner>0 && runner<=8)
        {
            using Project = bool (__cdecl*)(const Position&, Position*, float*, float*, bool, bool);
            Position anchor=ghost->position, screen{};
            anchor.z+=ghost->riding ? 1.65f : 1.2f;
            float w{},h{};
            if (reinterpret_cast<Project>(0x70CE30)(anchor,&screen,&w,&h,true,true) &&
                screen.z>.5f && screen.x>0 && screen.y>0 && screen.x<16384 && screen.y<16384)
            {
                char label[16]{};
                runnerLabel(names,runner-1,label);
                panel.tag(int(std::round(screen.x)),int(std::round(screen.y)),label,
                    [&](int x,int y,int w,int h,DWORD c){ fill(x,y,w,h,opacity.scale(c)); },tint);
            }
        }
        submit(dev,vertices,depth);
    }
private:
    void submit(IDirect3DDevice9* dev,unsigned vertices,bool depth)
    {
        if (!count && !vertices)
            return;
        IDirect3DStateBlock9* state{};
        if (FAILED(dev->CreateStateBlock(D3DSBT_ALL,&state)))
            return;
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        dev->SetTexture(0,nullptr);
        dev->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
        dev->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
        dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
        dev->SetRenderState(D3DRS_ZENABLE,FALSE);
        dev->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
        dev->SetRenderState(D3DRS_FOGENABLE,FALSE);
        dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
        dev->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
        dev->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
        dev->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
        if (vertices)
        {
            dev->SetRenderState(D3DRS_ZENABLE,depth ? D3DZB_TRUE : D3DZB_FALSE);
            dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
            dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,vertices/3,surface,sizeof(Vertex));
            dev->SetRenderState(D3DRS_ZENABLE,FALSE);
        }
        if (count)
            dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,count/3,triangles,sizeof(Vertex));
        state->Apply();
        state->Release();
    }
};
}
