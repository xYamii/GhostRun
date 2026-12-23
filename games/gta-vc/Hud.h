#pragma once
#include "core/WindowsApi.h"
#include <cstdio>
#include <cstring>
#include "Replay.h"
#include "Missions.h"
#include "Menu.h"
#include "TitleMenu.h"
#include "core/ui/Hud.h"

namespace ghost
{

// What the overlay shows besides the HUD panel.
struct MenuView
{
    const MainMenu* main{};
    const MenuContext* context{};
    const SegmentMenu* segment{};
    const FinishFeed* feed{};
    Hotspots* spots{};
    const Pointer* pointer{};
    int countdown=-1;
};

class Hud : public SharedHud
{
public:
    template<class Rect>
    void drawNewGame(int width,int height,const Segment& plan,int step,Rect rect)
    {
        if (width<320 || height<240 || !plan.newGame() || !clock.init(17)) return;
        if (step!=0)
        {
            char line[96]{};
            sprintf_s(line,"Finish   /   %s",checkpointName(plan.last));
            fit(clock,line,width-32);
            auto center=[&](int y,const char* text,DWORD color) {
                const int x=(width-clock.width(text))/2;
                clock.draw(x+1,y+1,text,0xFF000000,rect);
                clock.draw(x,y,text,color,rect);
            };
            const int y=height/2-(std::max)(82,height/7);
            center(y,"GHOSTRUN   /   NEW GAME",amber);
            center(y+24,line,white);
            if (step<0) center(height/2,"Waiting for runners...",muted);
        }
        drawCountdown(width,height,step,rect);
    }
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
                sprintf_s(id,"%02u",unsigned(list.ids[i]));
                label(row,n,focus ? accent : muted);
                label(row,storyMission(list.ids[i])->title,white,47);
                right(row,focus && grabbed ? "Moving" : id,focus && grabbed ? amber : muted);
            }
            rect(x+14,y+331,w-28,1,0xFF2D4351);
            const auto warning=menu.orderWarning();
            label(348,warning ? warning : "Only steps with an automatic split appear here.",warning ? amber : muted);
            if (edit && grabbed)
            {
                int bx=button(x+14,y+376,"Up",Hotspots::Keys,0,KeyUp,rect);
                bx=button(bx,y+376,"Down",Hotspots::Keys,0,KeyDown,rect);
                button(bx,y+376,"Drop here",Hotspots::Keys,0,KeyEnter,rect,0xFF5A3F25);
                label(404,"Up / Down   Move selection     Enter   Drop",muted);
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
        int rows[SegmentMenu::fields]{};
        int next=48;
        for (int f=0;f<SegmentMenu::fields;++f)
        {
            if (menu.hidden(f)) continue;
            if (f==SegmentMenu::healthField) next+=12;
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
        static constexpr const char* labels[]={"Save","Start","Finish","Order","Health","Armour"};
        static_assert(std::size(labels)==SegmentMenu::fields);
        for (int i=0;i<SegmentMenu::fields;++i)
        {
            if (menu.hidden(i)) continue;
            const int row=rows[i];
            const bool order=i==SegmentMenu::orderField;
            const bool focus=menu.field==i && !menu.skipped(i);
            if (focus) focusBar(row,mint);
            // A click selects a row (the Order row opens); the focused row
            // gets < and > buttons, and right-aligned text moves left of them.
            spot(x+7,y+row-10,w-14,21,Hotspots::Field,i,order ? unsigned(KeyEnter) : 0u);
            int edge=w-14;
            if (focus && edit && !order)
            {
                button(x+w-66,y+row,"<",Hotspots::Field,i,KeyLeft,rect);
                button(x+w-34,y+row,">",Hotspots::Field,i,KeyRight,rect);
                edge=w-72;
            }
            auto rightOf=[&](const char* text,DWORD color) { label(row,text,color,edge-normal.width(text)); };
            label(row,labels[i],menu.skipped(i) ? 0xFF6E808C : focus ? mint : muted);
            char text[96]{};
            if (order)
            {
                sprintf_s(text,"%s   %u splits",menu.draft.order.count ? "Custom" : "Story",unsigned(menu.draft.story().count));
                if (focus) rightOf(edit ? "Enter   Edit" : "Enter   View",mint);
            }
            else if (i==SegmentMenu::sourceField)
            {
                if (menu.draft.newGame()) strcpy_s(text,"New Game");
                else if (!menu.draft.first) strcpy_s(text,"Awaiting host");
                else if (menu.draft.source==packSource) strcpy_s(text,menu.packLabel());
                else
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
                fit(normal,text,w-175);
                if (menu.guest) rightOf("Host",muted);
                else if (menu.locked) rightOf("Locked",muted);
            }
            else if (i>=SegmentMenu::healthField)
            {
                char value[48]{};
                menu.draft.settings.describe(i==SegmentMenu::armourField,value);
                strcpy_s(text,value);
            }
            else if (menu.draft.order.count) strcpy_s(text,"Set by the custom order");
            else if (i==SegmentMenu::startField && menu.draft.newGame()) strcpy_s(text,"Opening cutscene");
            else
            {
                const int id=i==SegmentMenu::startField ? menu.draft.first : menu.draft.last;
                if (!id) { label(row,"Awaiting host",muted,84); continue; }
                sprintf_s(text,"%02d   %s",id,checkpointName(id));
                fit(normal,text,edge-88);
            }
            label(row,text,white,84);
        }
        rect(x+14,y+bottom,w-28,1,0xFF2D4351);
        const int f=menu.field;
        label(bottom+16,edit ? "Up / Down   Select     Left / Right   Change     Shift   x10" :
              menu.locked ? "Segment selection is locked during a race." :
              menu.draft.source ? "The save is written to slot 8. Load it to race." :
              "Enter accepts these settings for the next GO.",muted);
        const char* order=menu.draft.order.count ? menu.orderWarning() : nullptr;
        label(bottom+35,
            menu.draft.newGame() ? "New Game   Opening cutscene and skips count." :
            f==SegmentMenu::orderField && menu.hasOrder() ? (edit && menu.draft.order.count ?
                "Enter   Edit order     Delete   Back to story order" : "Enter   See every split in order") :
            edit && f==SegmentMenu::sourceField ? "Left for New Game and packs. Right for slots 1 to 7." :
            order ? order :
            menu.online ? "Start settings apply at GO." :
            "Offline settings apply after loading slot 8.",order && !(f==SegmentMenu::orderField) ? amber : muted);
        rect(x+8,y+bottom+50,w-16,26,0xFF152731);
        spot(x+8,y+bottom+50,w-16,26,Hotspots::Apply);
        char download[48]{};
        if (menu.downloaded>=0) sprintf_s(download,"Downloading host's save   %d%%",menu.downloaded);
        label(bottom+63,menu.mismatch ? "Incompatible setup" : menu.locked ? "Race in progress" :
            !menu.draft.first ? "No segment selected" :
            menu.draft.newGame() ? (menu.guest ? "New Game" :
                menu.online ? "Enter   Share route" : "Enter   Select route") :
            menu.draft.source && menu.guest && menu.downloaded<100 ?
                (menu.downloaded<0 || !menu.autoApply ? "Enter   Download host's save to slot 8" : download) :
            menu.draft.source==packSource && !menu.guest ? (menu.online ? "Enter   Share pack entry" : "Enter   Apply pack entry") :
            menu.draft.source && menu.online && !menu.guest ? "Enter   Share my save and prepare slot 8" :
            menu.guest ? "Enter   Download host's save" :
            "Enter   Prepare slot 8",mint);
        label(bottom+92,menu.message(),menu.result==saves::Result::None ||
            menu.result==saves::Result::Loaded ? muted : amber);
    }

    template<class Rect>
    void drawPanel(const Replay& replay,DWORD now,const Sample& player,const char* render,
               const char* network,const char* race,Rect rect,const Board* board=nullptr)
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
        char primary[64]{}, take[48]{}, stats[64]{};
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
            const auto done=[&](unsigned i) { return unsigned(board->rows[i].progress.completed); };
            const unsigned total=board->route.count;
            for (unsigned i=0;i<board->count;++i)
            {
                char name[16]{};
                runnerLabel(board->names,board->rows[i].slot,name);
                sprintf_s(whos[i],"%s  %u/%u",name,done(i),total);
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
                    sprintf_s(whos[i],"%.*s..  %u/%u",n-1,name,done(i),total);
            }
            rect(16,top,w,28+20*board->count+(board->early ? 21 : 0),0xDB0D1621);
            normal.draw(27,top+12,"Runner",muted,rect);
            normal.draw(tx,top+12,"Mission",muted,rect);
            const char* splitHead="Last split";
            normal.draw(16+w-10-normal.width(splitHead),top+12,splitHead,muted,rect);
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
                const LONG rowGap=row.gap;
                const int edge=16+w-10-normal.width(split);
                char gap[16]{};
                if (rowGap>0)
                {
                    const DWORD g=DWORD(rowGap);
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
                sprintf_s(warning,"Passed %02u early. Check segment setup.",unsigned(board->early));
                normal.draw(27,top+33+20*board->count,warning,0xFFFFBB91,rect);
            }
        }

    }
};
}
