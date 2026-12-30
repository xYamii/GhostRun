#pragma once
#include "Font.h"
#include "Menu.h"
#include "core/racing/Results.h"

namespace ghost
{
class SharedHud
{
protected:
    using Font=HudFont<24>;
    Font normal,clock;
    HudFont<52> big;
    HudFont<104> digits;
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
    template<class Rect>
    void drawCountdown(int width,int height,int step,Rect rect)
    {
        if (step<0 || step>3 || !digits.init(72,FW_HEAVY,L"Impact")) return;
        const char* text=step==3 ? "3" : step==2 ? "2" : step==1 ? "1" : "GO!";
        const DWORD ink=step ? 0xFFFFB23F : 0xFF76E04A;
        // Scale endpoints together to keep adjacent runs of pixels joined.
        const int unit=(std::max)(540,(std::min)(height,width));
        const int left=(width-digits.width(text)*unit/540)/2;
        const int stroke=(std::max)(2,unit/180);
        auto draw=[&](DWORD color,int border,int offset) {
            auto span=[&](int x,int y,int w,int h,DWORD rgba) {
                const int x0=x*unit/540,y0=y*unit/540;
                rect(left+x0-border+offset,height/2+y0-border+offset,
                    (x+w)*unit/540-x0+2*border,(y+h)*unit/540-y0+2*border,rgba);
            };
            digits.draw(0,0,text,color,span);
        };
        draw(0xE0000000,stroke,stroke);
        draw(0xFF18110C,stroke,0);
        draw(ink,0,0);
    }
    bool details{};
    // Set by the overlay while a menu is open; tests leave it empty.
    Hotspots* spots{};
    template<class MainMenu,class Rect>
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
    template<class FinishFeed,class Rect>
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
        char countdown[64]{};
        const char* close="F6   Close        F6 > Show results";
        if (feed.secondsLeft)
        {
            sprintf_s(countdown,"Closes in %lu s       F6   Close",feed.secondsLeft);
            close=countdown;
        }
        normal.draw(center-normal.width(close)/2,top+h-18,close,muted,rect);
    }

    template<class Rect>
    void tag(int x,int y,const char* name,Rect rect,DWORD color=mint)
    {
        if (!normal.init(14) || !name || !name[0]) return;
        const auto w=normal.width(name);
        rect(x-w/2-5,y-10,w+10,20,0xD3101924);
        normal.draw(x-w/2,y,name,color,rect);
    }

};
}
