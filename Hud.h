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
        // The setup view is 60 px shorter: three retired rows are hidden.
        const int height=menu.editingOrder ? 460 : 400;
        rect(x,y,w,height,0xF10D1621);
        rect(x,y,2,height,mint);
        clock.draw(x+14,y+18,menu.editingOrder ? "Mission order" : "Practice segment",white,rect);
        right(18,menu.editingOrder ? "F6   Back to setup" : "F4   Close",muted);
        rect(x+14,y+35,w-28,1,0xFF2D4351);
        const bool edit=!menu.guest && !menu.locked;
        if (menu.editingOrder)
        {
            const auto list=menu.draft.story();
            char where[48]{};
            sprintf_s(where,"%d of %u",list.count ? menu.step+1 : 0,unsigned(list.count));
            label(53,menu.draft.order.count ? "Custom splits" : "Story range",mint);
            right(53,where,muted);
            constexpr int page=12;
            const int start=std::clamp(menu.step-page/2,0,(std::max)(0,int(list.count)-page));
            if (!list.count) label(84,"No automatic splits in this range.",muted);
            for (int i=start;i<list.count && i<start+page;++i)
            {
                const int row=80+(i-start)*21;
                const bool focus=i==menu.step;
                if (focus)
                {
                    rect(x+7,y+row-10,w-14,21,0xFF1E393F);
                    rect(x+7,y+row-10,2,21,mint);
                }
                char n[12]{},id[12]{};
                sprintf_s(n,"%02d",i+1);
                sprintf_s(id,"%03u",unsigned(list.ids[i]));
                label(row,n,focus ? mint : muted);
                label(row,storyMission(list.ids[i])->title,white,47);
                right(row,id,muted);
            }
            rect(x+14,y+331,w-28,1,0xFF2D4351);
            const auto warning=menu.orderWarning();
            label(348,warning ? warning : !Route(menu.draft).autoFinish ?
                "Range ends manually. Edits use timed splits." :
                "Only steps with an automatic split appear here.",warning ? 0xFFFFBB91 : muted);
            label(372,edit ? "Up / Down   Select     Left / Right   Change" :
                "Up / Down   Review     Shift   Jump 10",white);
            if (edit)
            {
                label(393,"Ctrl + Up / Down   Move     Shift   Jump 10",white);
                label(414,"F5   Add after     F7   Remove     Ctrl+F7   Reset",white);
            }
            label(441,edit ? "F6   Return to setup to apply your changes" :
                menu.locked ? "Race in progress. Order locked." : "Only the host can edit the order.",mint);
            return;
        }
        rect(x+14,y+159,w-28,1,0xFF2D4351);
        for (int i=0;i<SegmentMenu::fields;++i)
        {
            if (Conditions::hidden(i)) continue;
            const int row=48+20*((i+1)%SegmentMenu::fields)+(i>=8 && i!=SegmentMenu::sourceField ? 8 : 0)-
                (i>=6 && i!=SegmentMenu::sourceField ? 60 : 0);
            const bool focus=edit && menu.field==i;
            if (focus)
            {
                rect(x+7,y+row-10,w-14,21,0xFF1E393F);
                rect(x+7,y+row-10,2,21,mint);
            }
            static constexpr const char* labels[]={
                "Route","Start","Finish","","","","Health","Armour",
                "Loadout","Handgun","Shotgun","SMG","Assault rifle","Rifle","Save"
            };
            static_assert(std::size(labels)==SegmentMenu::fields);
            label(row,i==2 && menu.draft.activity ? "Goal" :
                i==2 && menu.draft.order.count ? "Splits" : labels[i],focus ? mint : muted);
            if (i==SegmentMenu::sourceField)
            {
                char text[48]="2025  /  V1";
                if (menu.draft.source)
                {
                    if (menu.guest) strcpy_s(text,"Host copy");
                    else sprintf_s(text,"My slot %u",unsigned(menu.draft.source));
                    const auto& id=menu.draft.hash;
                    if (id!=SaveHash{})
                    {
                        char suffix[16]{};
                        sprintf_s(suffix,"   %02X%02X%02X%02X",id[0],id[1],id[2],id[3]);
                        strcat_s(text,suffix);
                    }
                }
                label(row,text,white,84);
                if (menu.guest) right(row,"Host",muted);
                else if (menu.locked) right(row,"Locked",muted);
                continue;
            }
            if (i>=3)
            {
                char value[48]{};
                menu.draft.settings.describe(i,value);
                label(row,value,white,112);
                if (i==8) right(row,"Ammo",muted);
                if (i>=9 && menu.draft.settings.items[i-9].type)
                {
                    char ammo[12]{};
                    sprintf_s(ammo,"%u",unsigned(menu.draft.settings.items[i-9].ammo));
                    right(row,ammo,focus ? mint : white);
                }
                continue;
            }
            if (!i)
            {
                label(row,menu.draft.activity ? goals[menu.draft.activity].name :
                    menu.draft.satchel ? "Satchel" : "Main",white,84);
                continue;
            }
            if (i==1 && menu.draft.source && (menu.draft.activity || menu.draft.order.count))
            {
                label(row,"From selected save",white,84);
                continue;
            }
            if (i==2 && menu.draft.order.count)
            {
                char summary[48]{};
                sprintf_s(summary,"Custom   %u",unsigned(menu.draft.order.count));
                label(row,summary,white,84);
                right(row,"F6   View order",mint);
                continue;
            }
            if (i==2 && menu.draft.activity==RaceWin)
            {
                const auto* event=raceEvent(menu.draft.last);
                label(row,event ? event->title : "Any race win",white,84);
                continue;
            }
            if (i==2 && menu.draft.activity)
            {
                char goal[48]{};
                const char* unit=goals[menu.draft.activity].unit;
                if (menu.draft.last==1)
                    sprintf_s(goal,"1 %s",menu.draft.activity==Trucking ? "delivery" :
                        menu.draft.activity==Taxi ? "fare" : menu.draft.activity==Courier ? "run" :
                        menu.draft.activity==RaceWin ? "win" : "level");
                else sprintf_s(goal,"%u %s",unsigned(menu.draft.last),unit);
                label(row,goal,white,84);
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
        rect(x+14,y+293,w-28,1,0xFF2D4351);
        label(309,edit ? "Up / Down   Select     Left / Right   Change" :
              menu.locked ? "Segment selection is locked during a race." :
              menu.draft.source ? "Request the save, then confirm to use slot 8." :
              "F11 accepts these settings for the next GO.",muted);
        label(328,menu.draft.order.count ? menu.orderWarning() :
            edit && menu.field==SegmentMenu::sourceField ? "Choose V1 or a copy of your own slot 1 to 7." :
            edit && menu.field>=9 ? "Ammo steps    Ctrl  1     Shift  10     Both  100" :
            edit && menu.field==8 ? "Choose a preset or edit the five slots below." :
            menu.draft.activity==RaceWin ? "Left / Right: event. First win splits. Ctrl+F9: repeat." :
            menu.draft.first && !Route(menu.draft).autoFinish ? "F6   Mission order     Ctrl+F9   Manual finish" :
            menu.draft.first && !menu.draft.activity ? "F6   View or edit mission order" :
            menu.online ? "Start settings apply at GO." :
            "Offline settings apply after loading slot 8.",muted);
        rect(x+8,y+343,w-16,26,0xFF152731);
        char download[48]{};
        if (menu.downloaded>=0) sprintf_s(download,"Receiving save   %d%%",menu.downloaded);
        label(356,menu.mismatch ? "Incompatible setup" : menu.locked ? "Race in progress" : !menu.draft.first ? "No segment selected" :
            menu.draft.source && menu.guest && menu.downloaded<100 ?
                (menu.downloaded<0 ? "F11   Request host save" : download) :
            menu.draft.source && menu.online && !menu.guest ? "Ctrl+F11   Share save and prepare slot 8" :
            menu.guest ? "F11   Prepare local slot 8" : "F11   Set segment and prepare slot 8",mint);
        label(383,menu.message(),menu.result==saves::Result::None ||
            menu.result==saves::Result::Loaded ? muted : 0xFFFFBB91);
    }

    template<class Rect>
    void tag(int x,int y,const char* name,Rect rect)
    {
        if (!normal.init(14) || !name || !name[0]) return;
        const auto w=normal.width(name);
        rect(x-w/2-5,y-10,w+10,20,0xD3101924);
        normal.draw(x-w/2,y,name,mint,rect);
    }

    template<class Rect>
    void drawPanel(const Replay& replay,DWORD now,const Sample& player,const char* render,
               const char* network,const char* race,Rect rect,const Board* board=nullptr,
               WeaponChoice equipped={})
    {
        if (!normal.init(14) || !clock.init(17)) return;
        struct Row { const HudFont* font; const char* left; const char* right; DWORD color; };
        Row rows[8]{};
        int count=0,width=network && *network ? 266 : 218;
        auto add=[&](const HudFont& font,const char* left,const char* right,DWORD color) {
            rows[count++]={&font,left,right,color};
            const int needed=font.width(left)+normal.width(right)+38;
            if (width<needed) width=needed;
        };
        char primary[64]{}, take[48]{}, stats[64]{}, rounds[32]{};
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
            sprintf_s(stats,"%s %u    AREA %u    HP %.0f    ARM %.0f",player.riding ? "VEH" : "PED",
                unsigned(player.model),unsigned(player.area),player.health,player.armour);
            add(normal,stats,render,white);
            for (const auto& w:weapons)
                if (w.type==equipped.type)
                {
                    sprintf_s(rounds,"%u total",unsigned(equipped.ammo));
                    add(normal,w.name,rounds,muted);
                    break;
                }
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
            // Widen the runner column for names, keeping the panel on screen.
            char whos[8][32]{};
            int whoWidth=normal.width("Runner");
            for (unsigned i=0;i<board->count;++i)
            {
                char name[16]{};
                runnerLabel(board->names,board->rows[i].slot,name);
                sprintf_s(whos[i],"%s  %u/%u",name,unsigned(board->rows[i].progress.completed),board->route.count);
                whoWidth=(std::max)(whoWidth,normal.width(whos[i]));
            }
            const int extra=(std::min)(52,(std::max)(0,27+whoWidth+10-96));
            const int w=(width<318 ? 318 : width)+extra;
            const int tx=96+extra;
            for (unsigned i=0;i<board->count;++i)
            {
                char name[16]{};
                runnerLabel(board->names,board->rows[i].slot,name);
                for (int n=int(strlen(name));n>1 && 27+normal.width(whos[i])>tx-10;--n)
                    sprintf_s(whos[i],"%.*s..  %u/%u",n-1,name,
                        unsigned(board->rows[i].progress.completed),board->route.count);
            }
            rect(16,top,w,28+20*board->count+(board->early ? 21 : 0),0xDB0D1621);
            normal.draw(27,top+12,"Runner",muted,rect);
            normal.draw(tx,top+12,board->route.activity ? "Activity" : "Mission",muted,rect);
            normal.draw(16+w-10-normal.width("Last split"),top+12,"Last split",muted,rect);
            for (unsigned i=0;i<board->count;++i)
            {
                const auto& row=board->rows[i];
                const auto& p=row.progress;
                const int y=top+33+20*i;
                const DWORD ink=row.offline ? muted : row.slot==board->local ? mint : white;
                char task[96]{}, split[32]{};
                const char* who=whos[i];
                if (row.offline) strcpy_s(task,"Offline");
                else if (p.manual) strcpy_s(task,"Manual finish");
                else if (p.completed==board->route.count)
                    strcpy_s(task,board->route.autoFinish ? "Finished" : "Ctrl+F9 to finish");
                else sprintf_s(task,"%s%s",p.active ? "" : "Next: ",board->route.steps[p.completed]->title);
                if (p.completed || p.manual)
                    sprintf_s(split,"%02lu:%02lu.%03lu",p.split/60000,p.split/1000%60,p.split%1000);
                else strcpy_s(split,"--:--.---");
                const int edge=16+w-10-normal.width(split);
                char gap[16]{};
                if (row.gap>0)
                {
                    const DWORD g=DWORD(row.gap);
                    if (g<60000) sprintf_s(gap,"+%lu.%03lu",g/1000,g%1000);
                    else sprintf_s(gap,"+%lu:%02lu.%lu",g/60000,g/1000%60,g%1000/100);
                }
                const int gapX=edge-(gap[0] ? normal.width(gap)+8 : 0);
                while (normal.width(task)>gapX-tx-10 && strlen(task)>4)
                    memcpy(task+strlen(task)-4,"...",4);
                if (gap[0]) normal.draw(gapX,y,gap,0xFFFFBB91,rect);
                normal.draw(27,y,who,ink,rect);
                normal.draw(tx,y,task,ink,rect);
                normal.draw(edge,y,split,ink,rect);
            }
            if (board->early)
            {
                char warning[48]{};
                sprintf_s(warning,"Passed %03u early. Check order in F4 / F6.",unsigned(board->early));
                normal.draw(27,top+33+20*board->count,warning,0xFFFFBB91,rect);
            }
        }

    }
};
}
