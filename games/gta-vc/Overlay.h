#pragma once
#include <cstdio>
#include "Models.h"
#include "Hud.h"
#include "Radar.h"
#include "Start.h"
#include "Draw2d.h"

namespace ghost
{
class Overlay
{
    using Vertex=im2d::Vertex;
    using Projection=im2d::Projection;
    Hud panel;
    static constexpr unsigned limit=131064;
    Vertex triangles[limit];
    Vertex surface[24576*3];
    Vertex projected[16384];
    Position positions[16384];
    unsigned count = 0;
    static constexpr DWORD wire = 0xD5FF70C8;
    float flat{};       // screen depth of the interface
    int width{},height{};

    void line(float x, float y, float u, float v, float thick, DWORD c)
    {
        const float dx = u-x, dy = v-y;
        const float length = std::sqrt(dx*dx+dy*dy);
        if (!(length > 0 && length < 32000) || count+6 > limit)
            return;
        const float a = -dy*thick/(2*length), b = dx*thick/(2*length);
        const Vertex p{x+a,y+b,flat,1,c,0,0}, q{x-a,y-b,flat,1,c,0,0};
        const Vertex r{u-a,v-b,flat,1,c,0,0}, s{u+a,v+b,flat,1,c,0,0};
        for (Vertex point : {p,q,r,p,r,s})
            triangles[count++] = point;
    }

    // The shared HUD is drawn in San Andreas colours. Map each one to the
    // Vice City palette and keep its opacity.
    static DWORD tint(DWORD c)
    {
        static constexpr DWORD map[][2]={
            {0x76F1D9,0xFF70C8}, {0xF9FCFF,0xFFF1FB}, {0xB5C9D8,0xC9B0DC}, {0xFFBB91,0xFFC46B},
            {0xFFD66E,0xFFD870}, {0x0D1621,0x1A0A2A}, {0x101924,0x1E0C30}, {0x1E393F,0x55204F},
            {0x22404A,0x4B2168}, {0x2D4351,0x6A3380}, {0x152731,0x32134A}, {0x93A9BA,0xA98FBF},
            {0x6E808C,0x86709A}, {0x3F2E1E,0x513418}, {0x5A3F25,0x6B4520}, {0xFFB23F,0xFF70C8},
            {0x76E04A,0x7DE5F5}, {0x18110C,0x26082F},
        };
        for (const auto& pair:map)
            if ((c&0xFFFFFF)==pair[0]) return (c&0xFF000000)|pair[1];
        return c;
    }

    void rect(int x,int y,int w,int h,DWORD c)
    {
        if (count+6>limit) return;
        c=tint(c);
        // Pretransformed vertices use pixel centers at integer coordinates.
        const float l=x-.5f,t=y-.5f,r=l+w,b=t+h;
        const Vertex p{l,t,flat,1,c,0,0}, q{r,t,flat,1,c,0,0}, u{r,b,flat,1,c,0,0}, v{l,b,flat,1,c,0,0};
        for (auto vertex:{p,q,u,p,u,v}) triangles[count++]=vertex;
    }

    void ghostWire(const Sample& s,const Projection& projection)
    {
        auto point = [&](Position local, Position& screen) {
            float z{};
            return projection.point(s.position+s.right*local.x+s.forward*local.y+s.up*local.z,screen,z);
        };
        auto edge = [&](Position a, Position b) {
            Position p{}, q{};
            if (point(a,p) && point(b,q))
                line(p.x,p.y,q.x,q.y,2.5f,wire);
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
        const bool bike = vc::bike(s.model);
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
                          const Projection& projection)
    {
        const Transform *a{}, *b{};
        const Mesh* mesh=models.resolve(s,a,b);
        if (!mesh)
            return 0;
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
            float z{};
            projected[i]={};
            if (projection.point(positions[i],screen,z))
                projected[i]={screen.x,screen.y,z,1/screen.z,0,0,0};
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
            // Neon pink in the shade, cyan where the light falls.
            const auto color=(DWORD(145*fade)<<24)|(DWORD(236-150*light)<<16)|
                (DWORD(70+165*light)<<8)|DWORD(190+60*light);
            p.color=q.color=r.color=color;
            surface[n++]=p;
            surface[n++]=q;
            surface[n++]=r;
        }
        return n;
    }

public:
    // Room roster for ghost tags. Empty names fall back to P1 through P8.
    RunnerNames names{};
    void (*gameHud)(){};    // draws the game's HUD once per frame
    void toggleDetails() { panel.details=!panel.details; }
    bool detailsOn() const { return panel.details; }
    void drawNewGame(const Segment& plan,int step)
    {
        if (!begin()) return;
        panel.drawNewGame(width,height,plan,step,[&](int x,int y,int w,int h,DWORD c) { rect(x,y,w,h,c); });
        submit(0,false);
    }
    void drawVersion(const char* text)
    {
        if (!begin() || height<400) return;
        panel.drawVersion(width,height,text,[&](int x,int y,int w,int h,DWORD c) { rect(x,y,w,h,c); });
        submit(0,false);
    }
    // The game draws its own cursor before our pages, so draw another on top.
    void drawCursor(int x,int y)
    {
        if (!begin()) return;
        Pointer p{};
        p.x=x;
        p.y=y;
        panel.drawPointer(p,[&](int l,int t,int w,int h,DWORD c) { rect(l,t,w,h,c); });
        submit(0,false);
    }
    void drawRadar(const radar::Markers& markers,DWORD now)
    {
        if (!begin()) return;
        radar::draw(markers,now,[&](radar::Point a,radar::Point b,radar::Point c,DWORD color) {
            if (count+3>limit) return;
            for (auto p:{a,b,c}) triangles[count++]={p.x,p.y,flat,1,color,0,0};
        });
        submit(0,false);
    }
    void draw(const Replay& replay, DWORD now,
              const Sample& player, const Sample* ghost, bool hud, const Models& models,
              const char* network=nullptr, int runner=0, const char* race=nullptr,
              const MenuView* view=nullptr, const Board* board=nullptr)
    {
        if (!begin()) return;
        unsigned vertices=0;
        const Projection projection;
        if (ghost)
        {
            vertices=buildSurface(models,*ghost,player,projection);
            if (!vertices) ghostWire(*ghost,projection);
        }
        // Ghosts belong to the world, so they go under the game's HUD. Its
        // radar pass reuses the triangle list: submit before letting it draw.
        submit(vertices,projection.depth);
        if (view && gameHud) gameHud();
        count=0;
        auto fill=[this](int x,int y,int w,int h,DWORD c){ rect(x,y,w,h,c); };
        const auto* main=view ? view->main : nullptr;
        panel.spots=view && view->spots && main && main->open() ? view->spots : nullptr;
        if (view && view->spots)
        {
            view->spots->clear();
            view->spots->width=width;
            view->spots->height=height;
        }
        if (main && main->page==MainMenu::Setup && view->segment && view->segment->visible)
            panel.drawMenu(*view->segment,fill,main->grabbed);
        else if (main && main->page==MainMenu::Main && view->context)
            panel.drawMain(*main,*view->context,now,network,race,fill);
        else if (hud)
            panel.drawPanel(replay,now,player,vertices ? (projection.depth ? "MESH" : "FLAT") :
                ghost ? "WIRE" : "",network,race,fill,board);
        if (view && view->feed && !(main && main->open()))
            panel.drawFeed(*view->feed,now,width,height,hud,fill);
        if (view && view->countdown>=0 && !(main && main->open()))
            panel.drawCountdown(width,height,view->countdown,fill);
        if (panel.spots && view->pointer)
            panel.drawPointer(*view->pointer,fill);
        panel.spots=nullptr;
        if (ghost && runner>0 && runner<=8)
        {
            Position anchor=ghost->position, screen{};
            anchor.z+=ghost->riding ? 1.65f : 1.2f;
            float z{};
            if (projection.point(anchor,screen,z) &&
                screen.x>0 && screen.y>0 && screen.x<16384 && screen.y<16384)
            {
                char label[16]{};
                runnerLabel(names,runner-1,label);
                panel.tag(int(std::round(screen.x)),int(std::round(screen.y)),label,fill);
            }
        }
        submit(0,false);
    }
private:
    bool begin()
    {
        count=0;
        int w{},h{};
        if (!readAt(vc::data::width,0,w) || !readAt(vc::data::height,0,h) || w<320 || h<240 || w>16384 || h>16384)
            return false;
        width=w;
        height=h;
        flat=im2d::nearest();
        return true;
    }
    void submit(unsigned vertices,bool depth)
    {
        if (!count && !vertices) return;
        if (vertices)
        {
            im2d::begin(depth);
            im2d::triangles(surface,vertices);
        }
        im2d::begin(false);
        im2d::triangles(triangles,count);
    }
};
}
