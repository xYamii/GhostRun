#pragma once
#include "Live.h"
#include "core/ui/Font.h"

namespace ghost::iii
{
// Called in Render2dStuff, after GTA has set vertex alpha and disabled
// depth writes and culling. Only untextured, non-interactive geometry.
class Overlay
{
    struct Vertex { float x,y,z,w; DWORD color; float u,v; };
    static_assert(sizeof(Vertex)==28);
    Vertex list[1500];
    int count{};
    HudFont<36> font;
    int screenWidth{},screenHeight{};
    void quad(Position a,Position b,Position c,Position d,DWORD color)
    {
        if (count+6>int(std::size(list))) flush();
        for (auto v:{a,b,c,a,c,d}) list[count++]={v.x,v.y,0,1,color,0,0};
    }
    static bool screen(Position world,Position& p)
    {
        using Project=bool(__cdecl*)(const Position&,Position*,float*,float*,bool);
        float w{},h{};
        return reinterpret_cast<Project>(project)(world,&p,&w,&h,true) &&
            p.z>1 && std::abs(p.x)<32000 && std::abs(p.y)<32000;
    }
public:
    static constexpr DWORD amber=0xFFFFB648, white=0xFFF4F7FA, muted=0xFFA9B8C6;
    bool begin()
    {
        if (!read(width,screenWidth) || !read(height,screenHeight) ||
            screenWidth<480 || screenHeight<320 || !font.init(16,FW_SEMIBOLD)) return false;
        reinterpret_cast<int(__cdecl*)(int,int)>(renderState)(1,0);
        return true;
    }
    void flush()
    {
        if (count) reinterpret_cast<int(__cdecl*)(int,const Vertex*,int)>(primitive)(3,list,count);
        count=0;
    }
    void rect(int x,int y,int w,int h,DWORD color)
    {
        const float l=x-.5f,t=y-.5f,r=l+w,b=t+h;
        quad({l,t},{r,t},{r,b},{l,b},color);
    }
    void text(int x,int y,const char* value,DWORD color=white)
    {
        auto span=[&](int a,int b,int w,int h,DWORD c){ rect(a,b,w,h,c); };
        font.draw(x,y,value,color,span);
    }
    void tag(int x,int y,const char* value,DWORD color)
    {
        const int half=font.width(value)/2;
        rect(x-half-7,y-11,half*2+14,22,0xD4111820);
        text(x-half,y,value,color);
    }

    // Tapered boxes in the recorded local coordinate system. No model
    // streaming or game entities are needed, even for distant peers.
    void drawGhost(const Sample& s,const Sample& viewer,const char* name,DWORD rgb)
    {
        if (!bounded(viewer.position+s.position*-1,300)) return;
        auto point=[&](float x,float y,float z,Position& p) {
            return screen(s.position+s.right*x+s.forward*y+s.up*z,p);
        };
        auto box=[&](float x,float y,float z,float w,float d,float h,float taper) {
            Position p[8]{};
            for (int i=0;i<8;++i)
            {
                const float f=i<4 ? 1.f : taper;
                if (!point(x+(i&1 ? w : -w)*f,y+(i&2 ? d : -d)*f,z+(i<4 ? 0:h),p[i])) return;
            }
            quad(p[0],p[1],p[5],p[4],0x38000000|rgb);
            quad(p[2],p[3],p[7],p[6],0x74000000|rgb);
            quad(p[0],p[2],p[6],p[4],0x52000000|rgb);
            quad(p[1],p[3],p[7],p[5],0x52000000|rgb);
            quad(p[4],p[5],p[7],p[6],0x90000000|rgb);
        };
        if (s.riding)
        {
            box(0,0,-.38f,.9f,2.f,.68f,.95f);
            box(0,-.2f,.3f,.83f,1.26f,.58f,.7f);
            for (float x:{-.84f,.84f})
                for (float y:{-1.3f,1.3f}) box(x,y,-.55f,.13f,.29f,.51f,1);
        }
        else
        {
            box(0,0,-.15f,.15f,.13f,.69f,1.34f);
            box(0,0,.57f,.13f,.13f,.3f,.86f);
            for (float sign:{-1.f,1.f})
            {
                box(sign*.106f,0,-.95f,.081f,.1f,.8f,1.18f);
                box(sign*.273f,0,-.1f,.06f,.077f,.6f,1.22f);
            }
        }
        Position p{};
        if (point(0,0,1.28f,p) && p.x>=0 && p.x<screenWidth && p.y>12 && p.y<screenHeight)
            tag(int(p.x),int(p.y),name,0xFF000000|rgb);
    }
    void status(const Live& live,const Replay& replay,DWORD now,bool hud)
    {
        if (live.notice && now-live.noticeAt<5000) tag(screenWidth/2,screenHeight-52,live.notice,amber);
        const int seconds=live.lobby.countdown(now,live.seat());
        if (seconds>=0)
        {
            const char* labels[]={"GO","1","2","3"};
            tag(screenWidth/2,screenHeight/3,labels[seconds],amber);
        }
        if (!hud) return;
        int y=24;
        auto row=[&](const char* value,DWORD color) {
            rect(16,y-11,font.width(value)+20,22,0xD4111820);
            text(26,y,value,color);
            y+=23;
        };
        row(live.connecting() ? "CONNECTING" : live.board.finish[0] ? live.board.finish :
            live.lobby.active() || live.net.online() ? live.lobby.label() : "GHOSTRUN III     F6",amber);
        if (replay.mode!=Replay::Idle)
        {
            char time[16],line[40];
            formatTime(replay.elapsed(now),time);
            sprintf_s(line,"%s   %s",replay.mode==Replay::Playing ? "PLAY" : "REC",time);
            row(line,white);
        }
        if (live.board.count>1)
            for (unsigned i=0;i<live.board.count;++i)
            {
                const auto& r=live.board.rows[i];
                char runner[16]{},time[16]{},line[64]{};
                runnerLabel(live.board.names,r.slot,runner);
                formatTime(r.progress.split,time);
                sprintf_s(line,"%u   %s    %s",i+1,runner,r.offline ? "OFFLINE" :
                    r.progress.completed ? time : "RACING");
                row(line,r.slot==live.seat() ? amber : white);
            }
    }
    void menu(int focus,const char* const* rows,int size,const char* hint)
    {
        const int x=screenWidth/2-210,y=screenHeight/2-(size*24+76)/2;
        rect(x,y,420,size*24+76,0xF3111820);
        rect(x,y,4,size*24+76,amber);
        text(x+18,y+20,"GHOSTRUN III     /     NEXT MISSION",amber);
        for (int i=0;i<size;++i)
        {
            const int middle=y+51+i*24;
            if (focus==i) rect(x+10,middle-12,400,24,0xFF384554);
            text(x+18,middle,rows[i],focus==i ? amber : white);
        }
        text(x+18,y+size*24+56,hint,muted);
    }
};
}
