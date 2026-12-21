#pragma once
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "Replay.h"
#include "Missions.h"
#include "Menu.h"
#include "TitleMenu.h"
#include "Results.h"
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
    bool init(int size,int weight=FW_NORMAL)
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

// What the overlay shows besides the HUD panel.
struct MenuView
{
    const MainMenu* main{};
    const MenuContext* context{};
    const SegmentMenu* segment{};
    const FinishFeed* feed{};
    Hotspots* spots{};
    const Pointer* pointer{};

};

class Hud
{
    using Font=HudFont<24>;
    Font normal,clock;
    HudFont<52> big;
    static constexpr DWORD mint=0xFF76F1D9, white=0xFFF9FCFF, muted=0xFFB5C9D8,
        amber=0xFFFFBB91, gold=0xFFFFD66E;
    // A small push button that the pointer can click.
    template<class Rect>
    int button(int x,int y,const char* text,Hotspots::Kind kind,int index,unsigned keys,Rect& rect,
               DWORD fill=0xFF22404A)
    {
        const int w=normal.width(text)+18;
        rect(x,y-10,w,21,fill);
        normal.draw(x+9,y,text,white,rect);
        spot(x,y-10,w,21,kind,index,keys);
        return x+w+6;
    }
    void spot(int x,int y,int w,int h,Hotspots::Kind kind,int index=0,unsigned keys=0)
    {
        if (spots) spots->add(x,y,w,h,kind,index,keys);
    }
    template<int side>
    static void fit(const HudFont<side>& font,char* text,int pixels)
    {
        size_t n=strlen(text);
        while (n>3 && font.width(text)>pixels)
        {
            --n;
            memcpy(text+n-3,"...",4);
        }
    }
public:
    bool details{};
    // Set by the overlay while a menu is open; tests leave it empty.
    Hotspots* spots{};
    template<class Rect>
    void drawVersion(int width,int height,const char* text,Rect rect)
    {
        // SpeedrunSilentPatch starts at (10, 448-18) in GTA menu coordinates.
        const int x=width*10/640, middle=height-height*32/448;
        const int scale=1+height/1440;
        const bool large=height/scale>=900;
        Font& font=large ? clock : normal;
        if (!font.init(large ? 17 : 14) || x+scale*(font.width(text)+1)>width) return;
        auto span=[&](int left,int top,int w,int h,DWORD color) {
            rect(x+scale*left,middle+scale*top,w*scale,h*scale,color);
        };
        font.draw(1,1,text,0xCC000000,span);
        font.draw(0,0,text,0xDCDCDCDC,span);
    }
    template<class Rect>
    void drawMenu(const SegmentMenu& menu,Rect rect,bool grabbed=false)
    {
        if (!normal.init(14) || !clock.init(17)) return;
        const int x=16,y=15,w=380;
        auto label=[&](int row,const char* text,DWORD color,int left=14) {
            normal.draw(x+left,y+row,text,color,rect);
        };
        auto right=[&](int row,const char* text,DWORD color) {
            label(row,text,color,w-14-normal.width(text));
        };
        auto focusBar=[&](int row,DWORD color) {
            rect(x+7,y+row-10,w-14,21,color==mint ? 0xFF1E393F : 0xFF3F2E1E);
            rect(x+7,y+row-10,2,21,color);
        };
        const bool edit=!menu.guest && !menu.locked;
        if (menu.editingOrder)
        {
            constexpr int page=12, height=462;
            rect(x,y,w,height,0xF10D1621);
            rect(x,y,2,height,mint);
            clock.draw(x+14,y+18,"Mission order",white,rect);
            right(18,"Backspace   Back",muted);
            spot(x+w-14-normal.width("Backspace   Back"),y+8,normal.width("Backspace   Back"),21,Hotspots::Keys,0,KeyBack);
            rect(x+14,y+35,w-28,1,0xFF2D4351);
            const auto list=menu.draft.story();
            char where[48]{};
            sprintf_s(where,"%d of %u",list.count ? menu.step+1 : 0,unsigned(list.count));
            label(53,menu.draft.order.count ? "Custom splits" : "Story order",mint);
            right(53,where,muted);
            const int start=std::clamp(menu.step-page/2,0,(std::max)(0,int(list.count)-page));
            if (!list.count) label(84,"No automatic splits in this range.",muted);
            for (int i=start;i<list.count && i<start+page;++i)
            {
                const int row=80+(i-start)*21;
                const bool focus=i==menu.step;
                spot(x+7,y+row-10,w-14,21,Hotspots::Step,i);
                const DWORD accent=focus && grabbed ? amber : mint;
                if (focus) focusBar(row,accent);
                char n[12]{},id[12]{};
                sprintf_s(n,"%02d",i+1);
                sprintf_s(id,"%03u",unsigned(list.ids[i]));
                label(row,n,focus ? accent : muted);
                label(row,storyMission(list.ids[i])->title,white,47);
                right(row,focus && grabbed ? "Moving" : id,focus && grabbed ? amber : muted);
            }
            rect(x+14,y+331,w-28,1,0xFF2D4351);
            const auto warning=menu.orderWarning();
            label(348,warning ? warning : !Route(menu.draft).autoFinish ?
                "Range ends manually. Edits use timed splits." :
                "Only steps with an automatic split appear here.",warning ? amber : muted);
            if (edit && grabbed)
            {
                int bx=button(x+14,y+376,"Up",Hotspots::Keys,0,KeyUp,rect);
                bx=button(bx,y+376,"Down",Hotspots::Keys,0,KeyDown,rect);
                button(bx,y+376,"Drop here",Hotspots::Keys,0,KeyEnter,rect,0xFF5A3F25);
                label(404,"Up / Down   Move this mission     Enter   Drop",muted);
            }
            else if (edit)
            {
                int bx=button(x+14,y+376,"Move",Hotspots::Keys,0,KeyEnter,rect);
                bx=button(bx,y+376,"<",Hotspots::Keys,0,KeyLeft,rect);
                bx=button(bx,y+376,">",Hotspots::Keys,0,KeyRight,rect);
                bx=button(bx,y+376,"Add after",Hotspots::Keys,0,KeyInsert,rect);
                button(bx,y+376,"Remove",Hotspots::Keys,0,KeyDelete,rect);
                label(404,"Enter   Move     Left / Right   Change     Shift   x10",muted);
                label(424,"Insert   Add after     Delete   Remove",muted);
            }
            else label(374,"Up / Down   Review     Shift   Jump 10",white);
            label(447,edit ? "Back to setup, then Enter there to apply." :
                menu.locked ? "Race in progress. Order locked." : "Only the host can edit the order.",mint);
            return;
        }
        // Rows in SegmentMenu::layout order, with a gap before the start
        // settings and before the loadout.
        int rows[SegmentMenu::fields]{};
        int next=48;
        for (int f:SegmentMenu::layout)
        {
            if (menu.hidden(f)) continue;
            if (f==6 || f==8) next+=f==6 ? 12 : 6;
            rows[f]=next;
            next+=20;
        }
        const int bottom=next+4, height=bottom+118;
        rect(x,y,w,height,0xF10D1621);
        rect(x,y,2,height,mint);
        clock.draw(x+14,y+18,"Segment setup",white,rect);
        right(18,"Backspace   Back",muted);
        spot(x+w-14-normal.width("Backspace   Back"),y+8,normal.width("Backspace   Back"),21,Hotspots::Keys,0,KeyBack);
        rect(x+14,y+35,w-28,1,0xFF2D4351);
        rect(x+14,y+rows[6]-17,w-28,1,0xFF2D4351);
        static constexpr const char* labels[]={
            "Route","Start","Finish","","","","Health","Armour",
            "Loadout","Handgun","Shotgun","SMG","Assault rifle","Rifle","Save","Order"
        };
        static_assert(std::size(labels)==SegmentMenu::fields);
        for (int i:SegmentMenu::layout)
        {
            if (menu.hidden(i)) continue;
            const int row=rows[i];
            const bool focus=menu.field==i && !menu.skipped(i);
            if (focus) focusBar(row,mint);
            // A click selects a row (the Order row opens); the focused row
            // gets < and > buttons, and right-aligned text moves left of them.
            spot(x+7,y+row-10,w-14,21,Hotspots::Field,i,i==SegmentMenu::orderField ? unsigned(KeyEnter) : 0u);
            int edge=w-14;
            if (focus && edit && i!=SegmentMenu::orderField)
            {
                button(x+w-66,y+row,"<",Hotspots::Field,i,KeyLeft,rect);
                button(x+w-34,y+row,">",Hotspots::Field,i,KeyRight,rect);
                edge=w-72;
            }
            auto rightOf=[&](const char* text,DWORD color) { label(row,text,color,edge-normal.width(text)); };
            const DWORD name=menu.skipped(i) ? 0xFF6E808C : focus ? mint : muted;
            label(row,i==2 && menu.draft.activity ? "Goal" :
                i==2 && menu.draft.order.count ? "Splits" : labels[i],name);
            if (i==SegmentMenu::orderField)
            {
                if (!menu.hasOrder()) { label(row,"Story routes only",0xFF6E808C,84); continue; }
                char text[48]{};
                const auto list=menu.draft.story();
                if (menu.draft.order.count) sprintf_s(text,"Custom   %u splits",unsigned(list.count));
                else sprintf_s(text,"Story   %u splits",unsigned(list.count));
                label(row,text,white,84);
                if (focus) rightOf(edit ? "Enter   Edit" : "Enter   View",mint);
                continue;
            }
            if (i==SegmentMenu::sourceField)
            {
                char text[48]{};
                if (!menu.draft.source)
                {
                    menu.v1Label(text);
                    fit(normal,text,w-175);
                }
                else if (menu.draft.source==packSource)
                {
                    strcpy_s(text,menu.packLabel());
                    fit(normal,text,w-175);
                }
                else if (menu.draft.source)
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
                if (menu.guest) rightOf("Host",muted);
                else if (menu.locked) rightOf("Locked",muted);
                continue;
            }
            if (i>=3)
            {
                char value[48]{};
                menu.draft.settings.describe(i,value);
                label(row,value,white,112);
                if (i==8) rightOf("Ammo",muted);
                if (i>=9 && menu.draft.settings.items[i-9].type)
                {
                    char ammo[12]{};
                    sprintf_s(ammo,"%u",unsigned(menu.draft.settings.items[i-9].ammo));
                    rightOf(ammo,focus ? mint : white);
                }
                continue;
            }
            if (!i)
            {
                label(row,menu.draft.activity ? goals[menu.draft.activity].name :
                    menu.draft.satchel ? "Satchel" : "Main",white,84);
                continue;
            }
            if (i==1 && menu.draft.source && menu.draft.order.count)
            {
                label(row,"From selected save",white,84);
                continue;
            }
            if (i==2 && menu.draft.order.count)
            {
                char summary[48]{};
                sprintf_s(summary,"Custom   %u",unsigned(menu.draft.order.count));
                label(row,summary,white,84);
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
            while (normal.width(title)>edge-88)
            {
                const auto n=strlen(title);
                if (n<5) break;
                memcpy(title+n-4,"...",4);
            }
            label(row,title,white,84);
        }
        rect(x+14,y+bottom,w-28,1,0xFF2D4351);
        const int f=menu.field;
        label(bottom+16,edit ? "Up / Down   Select     Left / Right   Change     Shift   x10" :
              menu.locked ? "Segment selection is locked during a race." :
              menu.draft.source ? "One click downloads the save and writes slot 8." :
              "Enter accepts these settings for the next GO.",muted);
        const char* order=menu.draft.order.count ? menu.orderWarning() : nullptr;
        label(bottom+35,
            f==SegmentMenu::orderField && menu.hasOrder() ? (edit && menu.draft.order.count ?
                "Enter   Edit order     Delete   Back to story order" : "Enter   See every split in order") :
            edit && f==SegmentMenu::sourceField && menu.draft.activity && !menu.draft.source ?
                "Shift + Left / Right to choose a V1 save" :
            edit && f==SegmentMenu::sourceField ? "Left from V1 for packs. Right for slots 1 to 7." :
            edit && f>=9 && f<=13 ? "Left / Right   Weapon     Shift + Left / Right   Ammo 10" :
            edit && f==8 ? "Choose a preset or edit the five slots below." :
            order ? order :
            menu.draft.activity==RaceWin ? "First win splits. Repeat wins use Finish now in F6." :
            menu.draft.first && !Route(menu.draft).autoFinish ? "Use Finish now in F6 during the race." :
            menu.online ? "Start settings apply at GO." :
            "Offline settings apply after loading slot 8.",order && !(f==SegmentMenu::orderField) ? amber : muted);
        rect(x+8,y+bottom+50,w-16,26,0xFF152731);
        spot(x+8,y+bottom+50,w-16,26,Hotspots::Apply);
        char download[48]{};
        if (menu.downloaded>=0) sprintf_s(download,"Downloading host's save   %d%%",menu.downloaded);
        label(bottom+63,menu.mismatch ? "Incompatible setup" : menu.locked ? "Race in progress" :
            !menu.draft.first ? "No segment selected" :
            menu.draft.source && menu.guest && menu.downloaded<100 ?
                (menu.downloaded<0 || !menu.autoApply ? "Enter   Download host's save to slot 8" : download) :
            menu.draft.source==packSource && !menu.guest ? (menu.online ? "Enter   Share pack entry" : "Enter   Apply pack entry") :
            menu.draft.source && menu.online && !menu.guest ? "Enter   Share my save and prepare slot 8" :
            menu.guest ? "Enter   Download host's save" :
            menu.online ? "Enter   Share V1 and prepare slot 8" : "Enter   Set segment and prepare slot 8",mint);
        label(bottom+92,menu.message(),menu.result==saves::Result::None ||
            menu.result==saves::Result::Loaded ? muted : amber);
    }

    template<class Rect>
    void drawMain(const MainMenu& menu,const MenuContext& c,DWORD now,const char* network,const char* race,Rect rect)
    {
        if (!normal.init(14) || !clock.init(17)) return;
        const int x=16,y=15,w=380;
        auto label=[&](int row,const char* text,DWORD color,int left=14) {
            normal.draw(x+left,y+row,text,color,rect);
        };
        auto right=[&](int row,const char* text,DWORD color) {
            label(row,text,color,w-14-normal.width(text));
        };
        int sections=0;
        for (int i=0;i<menu.count;++i)
            if (!i || MainMenu::section(menu.items[i])!=MainMenu::section(menu.items[i-1])) ++sections;
        const bool status=(network && *network) || (race && *race);
        const int normalHeight=(status ? 92 : 56)+menu.count*22+sections*30-6+82;
        const bool compact=spots && y+normalHeight>spots->height;
        const int rowHeight=compact ? 18 : 22;
        const int sectionHeight=compact ? 23 : 30;
        const int top=compact ? (status ? 76 : 40) : (status ? 92 : 56);
        const int bottom=top+menu.count*rowHeight+sections*sectionHeight-6;
        const int height=bottom+(compact ? 55 : 82);
        rect(x,y,w,height,0xF10D1621);
        rect(x,y,2,height,mint);
        clock.draw(x+14,y+18,menu.quick ? "GhostRun   Quick menu" : "GhostRun",white,rect);
        right(18,"F6   Close",muted);
        spot(x+w-14-normal.width("F6   Close"),y+8,normal.width("F6   Close"),21,Hotspots::Keys,0,KeyMenu);
        rect(x+14,y+35,w-28,1,0xFF2D4351);
        if (status)
        {
            char line[96]{};
            strcpy_s(line,network && *network ? network : "Offline");
            fit(normal,line,w-28);
            label(compact ? 47 : 54,line,mint);
            if (race && *race)
            {
                strcpy_s(line,race);
                fit(normal,line,w-28);
                label(compact ? 65 : 74,line,white);
            }
        }
        int row=top;
        for (int i=0;i<menu.count;++i)
        {
            const auto item=menu.items[i];
            if (!i || MainMenu::section(item)!=MainMenu::section(menu.items[i-1]))
            {
                row+=i ? sectionHeight-14 : 8;
                char head[16]{};
                strcpy_s(head,MainMenu::sectionName(MainMenu::section(item)));
                for (char& ch:head) if (ch>='a' && ch<='z') ch-=32;
                label(row,head,0xFF93A9BA);
                row+=14;
            }
            row+=rowHeight/2;
            const bool focus=i==menu.focus;
            spot(x+7,y+row-rowHeight/2,w-14,rowHeight,Hotspots::Row,i,item);
            if (focus)
            {
                rect(x+7,y+row-rowHeight/2,w-14,rowHeight,0xFF1E393F);
                rect(x+7,y+row-rowHeight/2,2,rowHeight,mint);
            }
            const char* name{};
            char value[40]{};
            menu.describe(item,c,now,name,value);
            label(row,name,focus ? mint : white);
            if (value[0])
            {
                fit(normal,value,w-38-normal.width(name));
                const bool error=item==MainMenu::Prepare && (c.prepareError || c.progress==-2);
                right(row,value,error ? amber : muted);
            }
            row+=rowHeight/2;
        }
        rect(x+14,y+bottom+8,w-28,1,0xFF2D4351);
        const bool issue=menu.focused()==MainMenu::Prepare && (c.prepareError || c.progress==-2);
        label(bottom+(compact ? 21 : 26),menu.hint(c),issue ? amber : muted);
        label(bottom+(compact ? 40 : 48),"Mouse or Up / Down + Enter     Backspace   Close",white);
        if (!compact) label(bottom+68,menu.quick ? "Esc > GhostRun for rooms and setup" :
            c.link!=MenuContext::Online ? "Choose a room to race with friends." :
            c.hostOnly ? "F10   Start countdown" :
            c.running ? "Race in progress" : c.racing ? "F9   Cancel countdown" :
            c.host ? "F9   Ready     F10   Start countdown" : "F9   Ready",muted);
    }

    // The menu's mouse pointer: an arrow with a dark outline.
    template<class Rect>
    void drawPointer(const Pointer& p,Rect rect)
    {
        for (int i=0;i<15;++i)
        {
            const int width=i<11 ? i+1 : 11-(i-10)*2;
            if (width<1) break;
            rect(p.x,p.y+i,width+2,1,0xFF0D1621);
            if (width>1) rect(p.x+1,p.y+i,width-1,1,white);
        }
        rect(p.x,p.y+15,3,1,0xFF0D1621);
    }

    // Finish banner, other runners' finishes and the final table.
    template<class Rect>
    void drawFeed(const FinishFeed& feed,DWORD now,int width,int height,bool hud,Rect rect)
    {
        if (!normal.init(14) || !clock.init(17) || !big.init(34,FW_SEMIBOLD)) return;
        if (width<640) width=640;
        if (height<480) height=480;
        const int center=width/2;
        if (hud && !feed.shown)
        {
            int row=18;
            for (const auto& toast:feed.toasts)
            {
                if (!toast.text[0] || now-toast.at>=FinishFeed::toastMs) continue;
                const int w=normal.width(toast.text)+28;
                rect(center-w/2,row,w,26,0xE30D1621);
                rect(center-w/2,row,2,26,mint);
                normal.draw(center-w/2+16,row+13,toast.text,white,rect);
                row+=30;
            }
            if (feed.bannerVisible(now))
            {
                const int w=420, h=118, top=height*22/100;
                rect(center-w/2,top,w,h,0xEB0D1621);
                rect(center-w/2,top,w,3,mint);
                const char* title="FINISHED";
                big.draw(center-big.width(title)/2,top+34,title,mint,rect);
                clock.draw(center-clock.width(feed.bannerTime)/2,top+72,feed.bannerTime,white,rect);
                normal.draw(center-normal.width(feed.bannerPlace)/2,top+97,feed.bannerPlace,muted,rect);
            }
        }
        if (!feed.results || !feed.shown) return;
        const int w=520, rowH=30, n=int(feed.lineCount);
        const int h=118+rowH*n;
        const int left=center-w/2, top=(std::max)(40,height/2-h/2);
        rect(left,top,w,h,0xF20D1621);
        rect(left,top,w,3,mint);
        big.draw(left+24,top+34,"Results",white,rect);
        normal.draw(left+w-24-normal.width(feed.title),top+36,feed.title,muted,rect);
        const int head=top+70;
        normal.draw(left+24,head,"Place",muted,rect);
        normal.draw(left+92,head,"Runner",muted,rect);
        normal.draw(left+w-170-normal.width("Time"),head,"Time",muted,rect);
        normal.draw(left+w-24-normal.width("Gap"),head,"Gap",muted,rect);
        rect(left+16,head+12,w-32,1,0xFF2D4351);
        for (int i=0;i<n;++i)
        {
            const auto& line=feed.lines[i];
            const int y=head+12+rowH*i+rowH/2+2;
            if (line.local) rect(left+8,y-rowH/2+2,w-16,rowH-4,0xFF1E393F);
            const DWORD ink=line.dnf ? muted : line.place==1 ? gold : line.local ? mint : white;
            char place[8]{}, time[16]{}, gap[16]{};
            strcpy_s(place,line.dnf ? "DNF" : ordinal(line.place));
            if (!line.dnf)
            {
                formatTime(line.time,time);
                if (line.gap) formatGap(line.gap,gap);
                else strcpy_s(gap,"-");
            }
            char name[24]{};
            const char* suffix=line.manual && !line.dnf ? "   manual" : "";
            strcpy_s(name,line.name);
            fit(clock,name,w-272-clock.width(time)-clock.width(suffix));
            strcat_s(name,suffix);
            clock.draw(left+24,y,place,ink,rect);
            clock.draw(left+92,y,name,ink,rect);
            if (!line.dnf)
            {
                clock.draw(left+w-170-clock.width(time),y,time,ink,rect);
                normal.draw(left+w-24-normal.width(gap),y,gap,line.gap ? amber : muted,rect);
            }
        }
        const char* close="F6   Close        F6 > Show results";
        normal.draw(center-normal.width(close)/2,top+h-18,close,muted,rect);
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
        struct Row { const Font* font; const char* left; const char* right; DWORD color; };
        Row rows[8]{};
        int count=0,width=network && *network ? 266 : 218;
        auto add=[&](const Font& font,const char* left,const char* right,DWORD color) {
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
            auto hint=strstr(primary,"  F9");
            if (!hint) hint=strstr(primary,"  F10");
            if (hint) { *hint=0; hint+=2; }
            add(strchr(primary,':') || !strncmp(primary,"START",5) ? clock : normal,
                primary,hint ? hint : "",white);
        }
        if (online) add(normal,network,"F6 MENU",mint);
        if (active || (!online && replay.duration()))
        {
            const auto t=replay.elapsed(now);
            sprintf_s(take,"%s   %02lu:%02lu.%03lu",replay.mode==Replay::Recording ?
                "REC" : replay.mode==Replay::Playing ? "PLAY" : "LAST TAKE",
                t/60000,t/1000%60,t%1000);
            add(online ? normal : clock,take,online ? "" : "F6 MENU",mint);
        }
        if (!count) add(normal,"GHOSTRUN","ESC   /   F6 MENU",mint);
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
                    strcpy_s(task,board->route.autoFinish ? "Finished" : "Finish now in F6");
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
                sprintf_s(warning,"Passed %03u early. Check segment setup.",unsigned(board->early));
                normal.draw(27,top+33+20*board->count,warning,0xFFFFBB91,rect);
            }
        }

    }
};
}
