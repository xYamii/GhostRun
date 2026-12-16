#pragma once
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "Replay.h"
#include "Missions.h"
#pragma comment(lib,"gdi32.lib")

namespace ghost
{
// Cache antialiased glyph coverage once. The D3D overlay draws the resulting
// horizontal spans, so there is no device-dependent font texture to reset.
class HudFont
{
    static constexpr int side=24;
    struct Glyph { BYTE width; BYTE pixels[side][side]; };
    Glyph glyphs[95]{};
    int height{};
public:
    bool init(int size)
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
        HFONT font=CreateFontW(-size,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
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

class Hud
{
    HudFont normal,clock;
    static constexpr DWORD mint=0xFF76F1D9, white=0xFFF9FCFF, muted=0xFFB5C9D8;
public:
    bool details{};
    template<class Rect>
    void drawMenu(const SegmentMenu& menu,Rect rect)
    {
        if (!normal.init(14) || !clock.init(17)) return;
        const int x=16,y=15,w=350;
        auto label=[&](int row,const char* text,DWORD color,int left=14) {
            normal.draw(x+left,y+row,text,color,rect);
        };
        auto right=[&](int row,const char* text,DWORD color) {
            label(row,text,color,w-14-normal.width(text));
        };
        rect(x,y,w,365,0xF10D1621);
        rect(x,y,2,365,mint);
        clock.draw(x+14,y+18,"Practice segment",white,rect);
        right(18,"F4   Close",muted);
        rect(x+14,y+35,w-28,1,0xFF2D4351);
        const bool edit=!menu.guest && !menu.locked;
        for (int i=0;i<8;++i)
        {
            const int row=53+27*i;
            const bool focus=edit && menu.field==i;
            if (focus)
            {
                rect(x+7,y+row-12,w-14,25,0xFF1E393F);
                rect(x+7,y+row-12,2,25,mint);
            }
            static constexpr const char* labels[]={
                "Route","Start","Finish","Clock","Weather","After GO","Health","Armour"
            };
            label(row,labels[i],focus ? mint : muted);
            if (i>=3)
            {
                char value[48]{};
                menu.draft.settings.describe(i,value);
                label(row,value,white,84);
                continue;
            }
            if (!i)
            {
                label(row,menu.draft.satchel ? "Satchel" : "Main",white,84);
                right(row,menu.guest ? "Host selection" : menu.locked ? "Locked" : "2025  /  V1",muted);
                continue;
            }
            const auto* cp=lookup(menu.draft.satchel!=0,i==1 ? menu.draft.first : menu.draft.last);
            if (!cp) { label(row,"Awaiting host",muted,84); continue; }
            char title[120]{};
            sprintf_s(title,"%03d   %s",cp->number,cp->name);
            if (title[6]>='a' && title[6]<='z') title[6]-=32;
            while (normal.width(title)>w-102)
            {
                const auto n=strlen(title);
                if (n<5) break;
                memcpy(title+n-4,"...",4);
            }
            label(row,title,white,84);
        }
        rect(x+14,y+258,w-28,1,0xFF2D4351);
        label(274,edit ? "Up / Down   Select     Left / Right   Change" :
              menu.guest ? "F11 accepts these settings for the next GO." :
              "Segment selection is locked during a race.",muted);
        label(293,menu.draft.first && !Route(menu.draft).autoFinish ? "Manual finish: no mission pass at this step." :
            edit ? "Shift: 10 steps or 1 hour. Applied at GO." :
            "Use your own local save pack.",muted);
        rect(x+8,y+308,w-16,26,0xFF152731);
        label(321,menu.locked ? "Race in progress" : !menu.draft.first ? "No segment selected" :
            menu.guest ? "F11   Prepare local slot 8" : "F11   Set segment and prepare slot 8",mint);
        label(348,menu.message(),menu.result==saves::Result::None ||
            menu.result==saves::Result::Loaded ? muted : 0xFFFFBB91);
    }

    template<class Rect>
    void tag(int x,int y,int runner,Rect rect)
    {
        if (!normal.init(14)) return;
        char name[]{'P',char('0'+runner),0};
        const auto w=normal.width(name);
        rect(x-w/2-5,y-10,w+10,20,0xD3101924);
        normal.draw(x-w/2,y,name,mint,rect);
    }

    template<class Rect>
    void drawPanel(const Replay& replay,DWORD now,const Sample& player,const char* render,
               const char* network,const char* race,Rect rect,const Board* board=nullptr)
    {
        if (!normal.init(14) || !clock.init(17)) return;
        struct Row { const HudFont* font; const char* left; const char* right; DWORD color; };
        Row rows[6]{};
        int count=0,width=network && *network ? 266 : 218;
        auto add=[&](const HudFont& font,const char* left,const char* right,DWORD color) {
            rows[count++]={&font,left,right,color};
            const int needed=font.width(left)+normal.width(right)+38;
            if (width<needed) width=needed;
        };
        char primary[64]{}, take[48]{}, stats[64]{};
        const bool online=network && *network;
        const bool racing=race && *race;
        const bool active=replay.mode!=Replay::Idle;
        if (racing)
        {
            strcpy_s(primary,race);
            auto hint=strstr(primary,"  CTRL");
            if (!hint) hint=strstr(primary,"  F9 CANCEL");
            if (!hint) hint=strstr(primary,"  F10");
            if (hint) { *hint=0; hint+=2; }
            add(strchr(primary,':') || !strncmp(primary,"START",5) ? clock : normal,
                primary,hint ? hint : "",white);
        }
        if (online) add(normal,network,racing ? "F8 LEAVE" : "",mint);
        if (active || (!online && replay.duration()))
        {
            const auto t=replay.elapsed(now);
            sprintf_s(take,"%s   %02lu:%02lu.%03lu",replay.mode==Replay::Recording ?
                "REC" : replay.mode==Replay::Playing ? "PLAY" : "LAST TAKE",
                t/60000,t/1000%60,t%1000);
            add(online ? normal : clock,take,replay.mode==Replay::Recording ?
                "F5 STOP" : replay.mode==Replay::Playing ? "F6 STOP" : "F6 PLAY",mint);
        }
        if (!count) add(normal,"GHOSTRUN","F4 SETUP   F5 REC   F8 LAN",mint);
        if (details)
        {
            sprintf_s(stats,"%s %u    AREA %u    HP %.0f",player.riding ? "VEH" : "PED",
                unsigned(player.model),unsigned(player.area),player.health);
            add(normal,stats,render,white);
            if (board && board->diagnostic[0]) add(normal,board->diagnostic,"",muted);
            add(normal,"F5 REC    F6 PLAY    F7 HUD","SHIFT F7",muted);
        }
        if (board && board->count && width<318) width=318;
        const int height=10+count*21;
        rect(16,15,width,height,0xDB0D1621);
        rect(16,15,2,height,mint);
        for (int i=0;i<count;++i)
        {
            const auto& row=rows[i];
            const int y=30+21*i;
            row.font->draw(27,y,row.left,row.color,rect);
            normal.draw(16+width-10-normal.width(row.right),y,row.right,muted,rect);
        }
        if (board && board->count)
        {
            const int top=15+height+3;
            const int w=width<318 ? 318 : width;
            rect(16,top,w,28+20*board->count,0xDB0D1621);
            normal.draw(27,top+12,"Runner",muted,rect);
            normal.draw(96,top+12,"Mission",muted,rect);
            normal.draw(16+w-10-normal.width("Last split"),top+12,"Last split",muted,rect);
            for (unsigned i=0;i<board->count;++i)
            {
                const auto& row=board->rows[i];
                const auto& p=row.progress;
                const int y=top+33+20*i;
                const DWORD ink=row.offline ? muted : row.slot==board->local ? mint : white;
                char who[16]{}, task[96]{}, split[32]{};
                sprintf_s(who,"P%d  %u/%u",row.slot+1,unsigned(p.completed),board->route.count);
                if (row.offline) strcpy_s(task,"Offline");
                else if (p.completed==board->route.count)
                    strcpy_s(task,board->route.autoFinish ? "Finished" : "Manual finish");
                else sprintf_s(task,"%s%s",p.active ? "" : "Next: ",board->route.steps[p.completed]->title);
                if (p.completed)
                    sprintf_s(split,"%02lu:%02lu.%03lu",p.split/60000,p.split/1000%60,p.split%1000);
                else strcpy_s(split,"--:--.---");
                const int edge=16+w-10-normal.width(split);
                while (normal.width(task)>edge-106 && strlen(task)>4)
                    memcpy(task+strlen(task)-4,"...",4);
                const int tx=96;
                normal.draw(27,y,who,ink,rect);
                normal.draw(tx,y,task,ink,rect);
                normal.draw(edge,y,split,ink,rect);
            }
        }

    }
};
}
