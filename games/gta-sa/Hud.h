#pragma once
#include "core/WindowsApi.h"
#include <cstdio>
#include <cstring>
#include "Replay.h"
#include "Missions.h"
#include "Menu.h"
#include "TitleMenu.h"
#include "core/ui/Hud.h"
#include "Gestures.h"
#include "DisplayEditor.h"

namespace ghost
{

// A race list's progress for the runner board: races finished per seat
// out of the list's length, in place of the current leg's own goal.
struct ListProgress
{
    BYTE total{};
    BYTE done[8]{};
    DWORD time[8]{};    // ms over the races in done, kept across races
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
    int countdown=-1;
    const ListProgress* list{};
};

class Hud : public SharedHud
{
public:
    static constexpr int editorWidth=330,editorHeight=74+26*DisplayEditor::Count;
    template<class Rect>
    void drawEditor(const DisplayEditor& editor,const HudStyle& style,const GhostOpacity& opacity,
                    const GhostColor& color,Rect rect)
    {
        if (!editor.open || !normal.init(14) || !clock.init(17)) return;
        rect(0,0,editorWidth,editorHeight,0xF40D1621);
        rect(0,0,editorWidth,2,mint);
        clock.draw(14,20,"HUD and ghost colour",white,rect);
        for (int i=0;i<DisplayEditor::Count;++i)
        {
            const int y=38+26*i;
            const bool chosen=i==editor.row;
            const char* name{};
            char value[24]{},shown[32]{};
            DisplayEditor::describe(i,style,opacity,color,name,value);
            if (chosen) rect(6,y,editorWidth-12,24,mint);
            const DWORD ink=chosen ? 0xFF0D1621 : white;
            normal.draw(14,y+12,name,ink,rect);
            sprintf_s(shown,chosen && *value ? "<  %s  >" : "%s",value);
            normal.draw(editorWidth-14-normal.width(shown),y+12,shown,ink,rect);
            if (i!=DisplayEditor::Hue) continue;
            // The whole hue range, with a taller block at the selection.
            for (int hue=0;hue<36;++hue)
            {
                const bool here=color.values[GhostColor::Hue]==hue*10;
                rect(128+3*hue,y+(here ? 3 : 8),3,here ? 18 : 8,GhostColor::shade(hue*10,
                    color.values[GhostColor::Saturation],color.values[GhostColor::Brightness]));
            }
        }
        const char* hint=editor.row==DisplayEditor::Hue && color.automatic() ? "Auto uses your seat's colour in the room." :
            editor.row>=DisplayEditor::Hue && editor.row<DisplayEditor::Done ? "This is how other runners see you." :
            "Arrows change values. Backspace closes.";
        normal.draw(14,editorHeight-18,hint,muted,rect);
    }
    template<class Rect,class Quad>
    void drawWheel(const GestureWheel& wheel,Rect rect,Quad quad)
    {
        if (!wheel.open || !normal.init(14) || !clock.init(17)) return;
        auto arc=[&](float start,float end,float inner,float outer,DWORD color,int slices) {
            for (int j=0;j<slices;++j)
            {
                const float a=start+(end-start)*j/slices,b=start+(end-start)*(j+1)/slices;
                const float x=std::sin(a),y=-std::cos(a),u=std::sin(b),v=-std::cos(b);
                quad(inner*x,inner*y,outer*x,outer*y,outer*u,outer*v,inner*u,inner*v,color);
            }
        };
        auto label=[&](Font& font,int x,int y,const char* text,DWORD color) {
            font.draw(x-font.width(text)/2,y,text,color,rect);
        };
        const auto step=GestureWheel::step;
        for (int i=0;i<GestureWheel::count;++i)
        {
            const float a=i*step,left=a-step*.48f,right=a+step*.48f;
            const bool chosen=wheel.choice==i;
            arc(left,right,76,chosen ? 172.f : 165.f,chosen ? mint : 0xED102331,16);
            arc(left,right,76,79,chosen ? white : 0xFF376374,16);
            label(clock,int(121*std::sin(a)),int(-121*std::cos(a)),gestures[wheel.index(i)].label,chosen ? 0xFF0D1621 : white);
        }
        arc(0,step*GestureWheel::count,0,71,0xF40D1621,64);
        char heading[32]{};
        sprintf_s(heading,"%s   %d/%d",gesturePages[wheel.page],wheel.page+1,GestureWheel::pages);
        label(normal,0,-20,heading,mint);
        label(clock,0,0,wheel.choice<0 ? "Select" : "Release F7",white);
        label(normal,0,21,"Backspace  Cancel",muted);
        rect(-170,181,340,24,0xED102331);
        rect(-15,186,1,14,0xFF376374);
        label(normal,-93,193,"Mouse or Left / Right",white);
        label(normal,78,193,"Pages   Wheel / Up / Down",mint);
    }

    template<class Rect>
    void drawNewGame(int width,int height,const Segment& plan,int step,Rect rect)
    {
        if (width<320 || height<240 || !plan.newGame() || !clock.init(17)) return;
        if (step!=0)
        {
            char goal[48]{},line[96]{};
            plan.goalLabel(goal);
            sprintf_s(line,"%s   /   %s",plan.activityName(),goal);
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
            const bool races=menu.raceList(),chiliad=menu.draft.customChiliad();
            clock.draw(x+14,y+18,chiliad ? "Chiliad courses" : races ? "Race list" : "Mission order",white,rect);
            right(18,"Backspace   Back",muted);
            spot(x+w-14-normal.width("Backspace   Back"),y+8,normal.width("Backspace   Back"),21,Hotspots::Keys,0,KeyBack);
            rect(x+14,y+35,w-28,1,0xFF2D4351);
            const auto list=races ? menu.draft.order : menu.draft.story();
            char where[48]{};
            sprintf_s(where,"%d of %u",list.count ? menu.step+1 : 0,unsigned(list.count));
            label(53,races ? "Races in order" : menu.draft.order.count ? "Custom splits" : menu.draft.splitLabel(),mint);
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
                const auto* race=menu.tournament() ? tournament::course(list.ids[i]-1) : nullptr;
                const auto* hill=chiliad ? challenge::course(list.ids[i]) : nullptr;
                if (race) strcpy_s(id,tournament::venueShort[race->venue]);
                else if (races) sprintf_s(id,"%03u",unsigned(list.ids[i]));
                else if (const int save=saveForSplit(list.ids[i])) sprintf_s(id,"%03d",save);
                label(row,n,focus ? accent : muted);
                label(row,hill ? hill->title : race ? race->name : races ? "Unknown race" : storyMission(list.ids[i])->title,white,47);
                right(row,focus && grabbed ? "Moving" : id,focus && grabbed ? amber : muted);
            }
            rect(x+14,y+331,w-28,1,0xFF2D4351);
            const auto warning=menu.orderWarning();
            tournament::Preview art{};
            char preview[48]{};
            if (menu.tournament() && list.count && tournament::preview(list.ids[menu.step]-1,art))
                sprintf_s(preview,"%s  %s   Preview unavailable",art.dictionary,art.texture);
            if (chiliad) label(348,"Choosing a course already on the list swaps the two.",muted);
            else if (races) label(348,preview,muted);
            else label(348,warning ? warning : !Route(menu.draft).autoFinish ?
                "Range ends manually. Edits use timed splits." :
                "Only steps with an automatic split appear here.",warning ? amber : muted);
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
                label(424,chiliad ? "Insert   Add missing course     Delete   Remove" :
                    races ? "Insert   Add copy     Delete   Remove     Ctrl+Del   Only this" :
                    "Insert   Add after     Delete   Remove",muted);
            }
            else label(374,"Up / Down   Review     Shift   Jump 10",white);
            label(447,edit ? "Back to setup, then Enter there to apply." :
                menu.locked ? "Race in progress. Order locked." : "Only the host can edit the order.",mint);
            return;
        }
        // Rows in SegmentMenu::layout order, with a gap before the start
        // settings and before the loadout.
        int rows[SegmentMenu::fields]{};
        // Six weapon rows per page keep the setup panel inside 640x480.
        const bool second=menu.field>=15 && menu.field<SegmentMenu::sourceField;
        int next=48;
        for (int f:SegmentMenu::layout)
        {
            if (menu.hidden(f) || (f>=9 && f<SegmentMenu::sourceField && (f>=15)!=second)) continue;
            if (f==6 || f==8) next+=f==6 ? 9 : 3;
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
            "Loadout"
        };
        for (int i:SegmentMenu::layout)
        {
            const int row=rows[i];
            if (!row) continue;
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
            label(row,i==SegmentMenu::orderField ? (menu.raceList() ? "Races" : "Order") :
                i==SegmentMenu::sourceField ? "Save" : i>=9 ? loadoutSlots[i-9].name :
                i==2 && menu.draft.activity ? "Goal" :
                i==2 && menu.draft.order.count ? "Splits" : labels[i],name);
            if (i==SegmentMenu::orderField)
            {
                if (!menu.hasOrder()) { label(row,"Mission routes only",0xFF6E808C,84); continue; }
                char text[48]{};
                const auto list=menu.draft.story();
                if (menu.draft.customChiliad()) menu.draft.chiliadLabel(text);
                else if (menu.tournament())
                {
                    const auto* first=tournament::course(menu.draft.leg(0));
                    sprintf_s(text,"%u   %.30s%s",menu.draft.legs(),first ? first->name : "",
                        menu.draft.legs()>1 ? " ..." : "");
                }
                else if (menu.draft.order.count) sprintf_s(text,"Custom   %u splits",unsigned(list.count));
                else sprintf_s(text,"%s   %u splits",menu.draft.dlcMissions() ? "DLC" : "Story",unsigned(list.count));
                label(row,text,white,84);
                if (focus) rightOf(edit ? "Enter   Edit" : "Enter   View",mint);
                continue;
            }
            if (i==SegmentMenu::sourceField)
            {
                char text[48]{};
                if (!menu.draft.source)
                {
                    menu.builtinLabel(text);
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
                if (i==8)
                    button(x+edge-50,y+row,second ? "1-6" : "7-12",Hotspots::Field,second ? 9 : 15,0,rect);
                if (i>=9 && loadoutSlots[i-9].ammo && menu.draft.settings.items[i-9].type)
                {
                    char ammo[12]{};
                    sprintf_s(ammo,"%u",unsigned(menu.draft.settings.items[i-9].ammo));
                    rightOf(ammo,focus ? mint : white);
                }
                continue;
            }
            if (!i)
            {
                label(row,menu.draft.activityName(),white,84);
                continue;
            }
            if (i==1 && menu.truckLevels())
            {
                char level[24]{};
                sprintf_s(level,"Level %u",1u+menu.draft.settings.truckOffset);
                label(row,level,white,84);
                continue;
            }
            if (i==1 && menu.draft.source && menu.draft.order.count)
            {
                label(row,"From selected save",white,84);
                continue;
            }
            if (i==2 && !menu.draft.activity && menu.draft.order.count)
            {
                char summary[48]{};
                sprintf_s(summary,"Custom   %u",unsigned(menu.draft.order.count));
                label(row,summary,white,84);
                continue;
            }
            if (i==2 && menu.draft.activity==RaceWin)
            {
                label(row,raceGoalName(menu.draft.last),white,84);
                continue;
            }
            if (i==2 && menu.draft.activity)
            {
                char goal[48]{};
                menu.draft.goalLabel(goal);
                label(row,goal,white,84);
                continue;
            }
            const int id=i==1 ? menu.draft.first : menu.draft.last;
            if (id==1) { label(row,"001   Big Smoke",white,84); continue; }
            const auto* cp=lookup(menu.draft.satchel!=0,id);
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
            menu.draft.newGame() ? "New Game   Opening cutscene and skips count." :
            f==SegmentMenu::orderField && menu.raceList() ? (edit ? "Enter   Edit the race list" : "Enter   See every race") :
            f==SegmentMenu::orderField && menu.hasOrder() ? (edit && menu.draft.order.count ?
                "Enter   Edit order     Delete   Reset split order" : "Enter   See every split in order") :
            edit && f==SegmentMenu::sourceField && menu.draft.activity && !menu.draft.source ?
                "Shift + Left / Right to choose a checkpoint" :
            edit && f==SegmentMenu::sourceField ? "Left for custom packs. Right for slots 1 to 7." :
            edit && f>=9 && f<SegmentMenu::sourceField ? (loadoutSlots[f-9].ammo ?
                "Left / Right   Weapon     Shift + Left / Right   Ammo 10" : "Left / Right   Item") :
            edit && f==8 ? "Choose a preset or edit the 12 slots below." :
            order ? order :
            menu.draft.activity==Challenges ? challenge::hint(menu.draft.last) :
            menu.draft.activity==RaceWin ? "First win splits. Repeat wins use Finish now in F6." :
            menu.tournament() ? "Races run back to back. Automatic launch is in development." :
            menu.draft.first && !Route(menu.draft).autoFinish ? "Use Finish now in F6 during the race." :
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
            menu.online ? "Enter   Share save and prepare slot 8" : "Enter   Set segment and prepare slot 8",mint);
        label(bottom+92,menu.message(),menu.result==saves::Result::None ||
            menu.result==saves::Result::Loaded ? muted : amber);
    }

    template<class Rect>
    void drawPanel(const Replay& replay,DWORD now,const Sample& player,const char* render,
               const char* network,const char* race,Rect rect,const Board* board=nullptr,
               EquippedWeapon equipped={},const ListProgress* list=nullptr)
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
            char time[16]{};
            formatTime(replay.elapsed(now),time);
            sprintf_s(take,"%s   %s",replay.mode==Replay::Recording ?
                "REC" : replay.mode==Replay::Playing ? "PLAY" : "LAST TAKE",time);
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
                    if (w.slot>=2 && w.slot<=9) sprintf_s(rounds,"%u total",unsigned(equipped.ammo));
                    add(normal,w.name,rounds,muted);
                    break;
                }
            if (board && board->diagnostic[0]) add(normal,board->diagnostic,"",muted);
        }
        if (board && board->count && width<318) width=318;
        const int height=10+count*21;
        rect(16,15,width,height,HudStyle::panelFill);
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
            const char* heading=nullptr;
            const auto done=[&](unsigned i) {
                return list && list->total ? unsigned(list->done[board->rows[i].slot&7]) :
                    unsigned(board->rows[i].progress.completed);
            };
            const unsigned total=list && list->total ? list->total : board->route.count;
            for (unsigned i=0;i<board->count;++i)
            {
                char name[16]{};
                runnerLabel(board->names,board->rows[i].slot,name);
                sprintf_s(whos[i],"%s  %u/%u",name,done(i),total);
                whoWidth=(std::max)(whoWidth,normal.width(whos[i]));
                if (!heading) heading=board->subHeading(board->rows[i]);
            }
            const int extra=(std::min)(52,(std::max)(0,27+whoWidth+10-96));
            // Leave room for the test name even when the runner has a gap.
            const int minWidth=board->route.school ? 440 : heading ? 374 : 318;
            const int sx=96+extra;
            const int subWidth=heading ? (std::max)(normal.width(heading),normal.width("000/000"))+12 : 0;
            const int w=(std::max)(width,minWidth)+extra+subWidth;
            const int tx=sx+subWidth;
            for (unsigned i=0;i<board->count;++i)
            {
                char name[16]{};
                runnerLabel(board->names,board->rows[i].slot,name);
                for (int n=int(strlen(name));n>1 && 27+normal.width(whos[i])>sx-10;--n)
                    sprintf_s(whos[i],"%.*s..  %u/%u",n-1,name,done(i),total);
            }
            rect(16,top,w,28+20*board->count+(board->early ? 21 : 0),HudStyle::panelFill);
            normal.draw(27,top+12,"Runner",muted,rect);
            if (heading) normal.draw(sx,top+12,heading,muted,rect);
            normal.draw(tx,top+12,board->route.school ? "Challenge" : board->route.activity ? "Activity" : "Mission",muted,rect);
            const bool listed=list && list->total;
            const char* splitHead=listed ? "Total" : "Last split";
            normal.draw(16+w-10-normal.width(splitHead),top+12,splitHead,muted,rect);
            // A list compares totals among runners with as many races done.
            const auto lead=[&](unsigned i) {
                const BYTE slot=board->rows[i].slot&7;
                DWORD best=list->time[slot];
                for (unsigned j=0;j<board->count;++j)
                {
                    const BYTE other=board->rows[j].slot&7;
                    if (list->done[other]==list->done[slot]) best=(std::min)(best,list->time[other]);
                }
                return LONG(list->time[slot]-best);
            };
            for (unsigned i=0;i<board->count;++i)
            {
                const auto& row=board->rows[i];
                const auto& p=row.progress;
                const int y=top+33+20*i;
                const DWORD ink=row.offline ? muted : row.slot==board->local ? mint : white;
                char task[96]{}, split[16]{};
                const char* who=whos[i];
                if (row.progress.dnf) strcpy_s(task,"DNF");
                else if (row.offline) strcpy_s(task,"Offline");
                else if (p.manual) strcpy_s(task,"Manual finish");
                else if (p.completed==board->route.count)
                    strcpy_s(task,board->route.autoFinish ? "Finished" : "Finish now in F6");
                else if (board->route.activity==UniqueStunts && board->route.count==70)
                    sprintf_s(task,"Landed %u/69",unsigned(p.completed));
                else sprintf_s(task,"%s%s",p.active ? "" : "Next: ",board->task(row));
                const BYTE seat=row.slot&7;
                if (listed && list->done[seat])
                    formatTime(list->time[seat],split);
                else if (!listed && (p.completed || p.manual))
                    formatTime(p.split,split);
                else strcpy_s(split,"--:--.---");
                const LONG rowGap=listed ? (list->done[seat] ? lead(i) : 0) : row.gap;
                const int edge=16+w-10-normal.width(split);
                char gap[16]{};
                if (rowGap>0) formatGap(DWORD(rowGap),gap);
                const int gapX=edge-(gap[0] ? normal.width(gap)+8 : 0);
                while (normal.width(task)>gapX-tx-10 && strlen(task)>4)
                    memcpy(task+strlen(task)-4,"...",4);
                if (gap[0]) normal.draw(gapX,y,gap,0xFFFFBB91,rect);
                normal.draw(27,y,who,ink,rect);
                if (heading)
                {
                    const auto sub=board->progressFor(row);
                    char value[8]="-";
                    if (sub.total) sprintf_s(value,"%u/%u",unsigned(sub.done),unsigned(sub.total));
                    normal.draw(sx,y,value,sub.total ? ink : muted,rect);
                }
                normal.draw(tx,y,task,ink,rect);
                normal.draw(edge,y,split,ink,rect);
            }
            if (board->early)
            {
                char warning[48]{};
                const auto* mission=storyMission(board->early);
                sprintf_s(warning,"Passed %.28s early.",mission ? mission->title : "a mission");
                normal.draw(27,top+33+20*board->count,warning,0xFFFFBB91,rect);
            }
        }

    }
};
}
