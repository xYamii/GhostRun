#pragma once
#include <d3d9.h>
#include <cstdio>
#include "Models.h"

namespace ghost
{
class Overlay
{
    struct Vertex { float x,y,z,w; DWORD color; };
    Vertex triangles[8192];
    Vertex surface[24576*3];
    Vertex projected[16384];
    Position positions[16384];
    unsigned count = 0;
    static constexpr DWORD cyan = 0xD552F5DE;

    void line(float x, float y, float u, float v, float width, DWORD c)
    {
        const float dx = u-x, dy = v-y;
        const float length = std::sqrt(dx*dx+dy*dy);
        if (!(length > 0 && length < 32000) || count+6 > 8192)
            return;
        const float a = -dy*width/(2*length), b = dx*width/(2*length);
        const Vertex p{x+a,y+b,0,1,c}, q{x-a,y-b,0,1,c};
        const Vertex r{u-a,v-b,0,1,c}, s{u+a,v+b,0,1,c};
        for (Vertex point : {p,q,r,p,r,s})
            triangles[count++] = point;
    }

    // Five columns per glyph, low bit at the top. One screen pixel per stroke.
    void text(float x, float y, const char* str, DWORD color)
    {
        static constexpr BYTE glyphs[][5] = {
            {62,65,65,65,62},{0,66,127,64,0},{66,97,81,73,70},{34,65,73,73,54},
            {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},
            {54,73,73,73,54},{38,73,73,73,62},
            {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
            {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
            {0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
            {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
            {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
            {63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},{99,20,8,20,99},
            {3,4,120,4,3},{97,81,73,69,67},{0,0,36,0,0},{0,0,64,0,0}
        };
        for (; *str; ++str, x+=7)
        {
            const char ch = *str;
            const int index = ch >= '0' && ch <= '9' ? ch-'0' :
                ch >= 'A' && ch <= 'Z' ? 10+ch-'A' : ch == ':' ? 36 : ch == '.' ? 37 : -1;
            if (index < 0)
                continue;
            for (int col=0; col<5; ++col)
            {
                const auto bits = glyphs[index][col];
                for (int row=0; row<7; )
                {
                    if (!(bits & (1 << row))) { ++row; continue; }
                    const int first = row;
                    while (bits & (1 << row))
                        ++row;
                    line(x+col,y+first-.5f,x+col,y+row-.5f,1,color);
                }
            }
        }
    }

    void ghostWire(const Sample& s)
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
                line(p.x,p.y,q.x,q.y,2.5f,cyan);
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
                          const D3DMATRIX& projection)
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
            const auto color=D3DCOLOR_ARGB(unsigned(145*fade),unsigned(18+88*light),
                unsigned(90+160*light),unsigned(126+128*light));
            p.color=q.color=r.color=color;
            surface[n++]=p;
            surface[n++]=q;
            surface[n++]=r;
        }
        return n;
    }

public:
    void draw(IDirect3DDevice9* dev, const Replay& replay, DWORD now,
              const Sample& player, const Sample* ghost, bool hud, const Models& models)
    {
        count = 0;
        unsigned vertices=0;
        bool depth=false;
        if (ghost)
        {
            D3DMATRIX projection{};
            depth=SUCCEEDED(dev->GetTransform(D3DTS_PROJECTION,&projection)) &&
                projection._34==1.f && projection._43<0 && projection._33>=1.f;
            if (!depth)
                projection={};
            vertices=buildSurface(models,*ghost,player,projection);
            if (!vertices)
                ghostWire(*ghost);
        }
        if (hud)
        {
            line(18,40,282,40,50,0xC0101924);
            line(18,40,20,40,50,cyan);
            const auto time = replay.elapsed(now);
            char buf[64];
            sprintf_s(buf,"GHOSTRUN  %s  %02lu:%02lu.%03lu",
                replay.mode == Replay::Recording ? "REC" :
                replay.mode == Replay::Playing ? "PLAY" : "READY",
                time/60000,time/1000%60,time%1000);
            text(27,23,buf,cyan);
            sprintf_s(buf,"%s %u   AREA %u   HP %.0f  %s",player.riding ? "VEH" : "PED",
                unsigned(player.model),unsigned(player.area),player.health,
                vertices ? (depth ? "MESH" : "FLAT") : ghost ? "WIRE" : "");
            text(27,37,buf,0xFFFFFFFF);
            text(27,51,"F5 REC STOP   F6 PLAY STOP   F7 HUD",0xFFBAD0DF);
        }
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
