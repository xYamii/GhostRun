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
#include "OverlayUi.h"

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
    ui::MenuFonts menuFonts;
    ui::Type panelBody,panelClock;
    ui::Scale menuScale() const { return spots ? ui::menuScale(spots->width,spots->height,pixels) : ui::Scale{}; }
public:
    ui::Scale pixels{};
    template<class Fill>
    void drawMain(const MainMenu& menu,const MenuContext& c,DWORD now,const char* network,const char* race,Fill fill)
    {
        const auto k=menuScale();
        if (!menuFonts.prepare(k)) return;
        ui::Canvas<Fill> canvas{fill,k,spots};
        const auto& body=menuFonts.body;
        const int x=16,y=15,w=442;
        const int available=int((spots ? spots->height : 480)/k.y)-2*y;
        int groups=0;
        auto starts=[&](int i) {
            return !i || menu.section(menu.items[i])!=menu.section(menu.items[i-1]);
        };
        for (int i=0;i<menu.count;++i) groups+=starts(i);
        const bool online=network && *network, racing=race && *race;
        const int lines=int(online)+int(racing);
        const bool compact=available<118+22*lines+menu.count*30+groups*27;
        const int header=(compact ? 40 : 54)+lines*(compact ? 18 : 22);
        const int footer=compact ? 46 : 65;
        const int room=available-header-footer;
        const int group=compact ? (room>=groups*20+menu.count*20 ? 20 : 0) : 27;
        const int step=(std::min)(compact ? 28 : 36,(room-groups*group)/(std::max)(1,menu.count));
        const int bottom=y+header+menu.count*step+groups*group;
        canvas(x,y,w,bottom-y+footer,ui::panel);
        const int center=y+(compact ? 19 : 26);
        front::logo(canvas,x+14.f,float(center-11),.7f);
        menuFonts.title.draw(x+56,center,"GhostRun",ui::cream,canvas);
        body.draw(x+170,center,menu.quick ? "Quick menu" : "Menu",ui::peach,canvas);
        body.line(x+w-110,center,94,"F6   Close",ui::secondary,canvas,true);
        canvas.spot(x+w-110,center-15,100,30,Hotspots::Keys,0,KeyMenu);
        int status=y+header-(compact ? 13 : 17);
        if (racing)
        {
            body.line(x+16,status,w-32,race,ui::cream,canvas);
            status-=compact ? 18 : 22;
        }
        if (online) body.line(x+16,status,w-32,network,ui::peach,canvas);
        canvas(x+12,y+header-2,w-24,1,ui::rule);
        canvas(x+12,y+header-3,32,2,ui::accent);
        int top=y+header;
        for (int i=0;i<menu.count;++i)
        {
            const auto item=menu.items[i];
            if (group && starts(i))
            {
                const char* sections[]={"Room","Race","Ghost","Display"};
                body.draw(x+16,top+group/2,sections[menu.section(item)],ui::accent,canvas);
                top+=group;
            }
            const int mid=top+step/2;
            const bool focus=i==menu.focus;
            canvas.selection(x+12,top,w-24,step-(step>=23 ? 2 : 1),focus);
            canvas.spot(x+12,top,w-24,step,Hotspots::Row,i,item);
            const auto mark=ui::actionIcon(item,c);
            const DWORD icon=focus ? front::ink : mark==front::Mark::Tick ? front::sage :
                mark==front::Mark::Stop || mark==front::Mark::Exit ? front::coral : front::tangerine;
            front::symbol(canvas,mark,x+30.f,float(mid),icon,step>=26 ? 1.65f : 1.25f);
            const char* name{};
            char value[40]{};
            menu.describe(item,c,now,name,value);
            const auto& label=step>=25 ? menuFonts.label : body;
            const int left=x+48,end=x+w-25;
            const int split=(std::min)(left+label.width(name)+16,end-96);
            label.line(left,mid,*value ? split-left-10 : end-left,name,focus ? ui::ink : ui::cream,canvas);
            const bool failed=item==MainMenu::Prepare && (c.prepareError || c.progress==-2);
            body.line(split,mid,end-split,value,focus ? ui::ink : failed ? ui::danger : ui::peach,canvas,true);
            top+=step;
        }
        canvas(x+12,bottom+4,w-24,1,ui::rule);
        const bool issue=menu.focused()==MainMenu::Prepare && (c.prepareError || c.progress==-2);
        body.line(x+16,bottom+(compact ? 15 : 22),w-32,menu.hint(c),issue ? ui::danger : ui::cream,canvas);
        const int keys=bottom+footer-(compact ? 13 : 19);
        body.draw(x+16,keys,"Up / Down    Move      Enter    Select",ui::secondary,canvas);
        body.line(x+w-156,keys,140,"Backspace    Close",ui::peach,canvas,true);
    }

    static constexpr int editorWidth=396,editorHeight=108+28*DisplayEditor::Count;
    // The display editor is drawn right after the live preview. If the two
    // panels cannot sit side by side, scroll the options at the opposite edge.
    int previewWidth{},previewHeight{};
    struct EditorLayout { int left,top,rows; };
    static constexpr int editorSize(int rows)
    {
        return rows==DisplayEditor::Count ? editorHeight : rows==1 ? 64 : 90+28*rows;
    }
    EditorLayout editorLayout(int width,int height,ui::Scale k,int corner) const
    {
        const int space=width-int(std::round(k.x*editorWidth));
        const int left=corner==1 || corner==2 ? 16 : space-16;
        const int room=int((height-previewHeight-38)/k.y);
        const bool overlap=space<previewWidth+48;
        const int rows=!overlap || room>=editorHeight ? int(DisplayEditor::Count) :
            std::clamp((room-90)/28,1,int(DisplayEditor::Count)-1);
        const int remaining=height-int(std::round(k.y*editorSize(rows)));
        return {left,overlap ? (corner>=2 ? 10 : remaining-10) : remaining/2,rows};
    }
    template<class Fill>
    void drawEditor(const DisplayEditor& editor,const HudStyle& style,const GhostOpacity& opacity,
                    const GhostLook& color,Fill fill,ui::Scale k={},int rows=DisplayEditor::Count)
    {
        if (!editor.open || !menuFonts.prepare(k)) return;
        ui::Canvas<Fill> canvas{fill,k};
        const auto& body=menuFonts.body;
        const int height=editorSize(rows);
        canvas(0,0,editorWidth,height,ui::panel);
        const bool scroll=rows<DisplayEditor::Count;
        if (rows>1)
        {
            front::logo(canvas,14,13,.7f);
            menuFonts.title.draw(56,24,"HUD and ghost",ui::cream,canvas);
            char status[32]="F6   Close";
            if (scroll) sprintf_s(status,"%d / %d    F6   Close",editor.row+1,int(DisplayEditor::Count));
            body.line(230,24,150,status,ui::peach,canvas,true);
            canvas(12,46,editorWidth-24,1,ui::rule);
            canvas(12,45,32,2,ui::accent);
        }
        const int start=std::clamp(editor.row-rows/2,0,int(DisplayEditor::Count)-rows);
        for (int i=start;i<start+rows;++i)
        {
            const int gap=scroll ? 0 : (i>=DisplayEditor::Ghosts ? 8 : 0)+(i==DisplayEditor::Done ? 8 : 0);
            const int y=rows==1 ? 6 : 54+28*(i-start)+gap;
            const bool chosen=i==editor.row;
            const char* name{};
            char value[24]{};
            DisplayEditor::describe(i,style,opacity,color,name,value);
            canvas.selection(12,y,editorWidth-24,26,chosen);
            body.draw(24,y+13,name,chosen ? ui::ink : ui::cream,canvas);
            if (chosen && *value)
            {
                front::symbol(canvas,front::Mark::Back,244,float(y+13),front::ink);
                front::symbol(canvas,front::Mark::Next,368,float(y+13),front::ink);
            }
            body.line(chosen ? 236 : 230,y+13,chosen ? 118 : 142,value,chosen ? ui::ink : ui::peach,canvas,true);
            if (i!=DisplayEditor::Hue) continue;
            for (int hue=0;hue<36;++hue)
            {
                const bool here=color.values[GhostLook::Hue]==hue*10;
                canvas(146+2*hue,y+(here ? 4 : 9),2,here ? 18 : 8,GhostLook::shade(hue*10,
                    color.values[GhostLook::Saturation],color.values[GhostLook::Brightness]));
            }
        }
        const char* hint=editor.row>=DisplayEditor::Character && editor.row<DisplayEditor::Done ?
            color.hint(editor.row-DisplayEditor::Character) :
            "Arrows change values. Backspace closes.";
        body.line(16,height-18,editorWidth-32,rows==1 ? "Up / Down    Select     Left / Right    Change     F6    Close" :
            hint,ui::secondary,canvas);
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
            const auto* text=wheel.label(i);
            const bool chosen=text && wheel.choice==i;
            arc(left,right,76,chosen ? 172.f : 165.f,chosen ? mint : text ? 0xED102331 : 0x70102331,16);
            if (!text) continue;
            arc(left,right,76,79,chosen ? white : 0xFF376374,16);
            label(clock,int(121*std::sin(a)),int(-121*std::cos(a)),text,chosen ? 0xFF0D1621 : white);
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
    template<class Fill>
    void drawMenu(const SegmentMenu& menu,Fill fill,bool grabbed=false)
    {
        const auto k=menuScale();
        if (!menuFonts.prepare(k)) return;
        ui::Canvas<Fill> rect{fill,k,spots};
        const auto& body=menuFonts.body;
        const auto& headline=menuFonts.label;
        constexpr int x=16,w=454;
        const int available=spots ? int(spots->height/k.y) : 492;
        const int y=available<492 ? 5 : 15;
        int selected=-1;
        auto label=[&](int row,const char* text,DWORD color,int left=14) {
            body.line(x+left,y+row,w-left-14,text,row==selected ? ui::ink : color,rect);
        };
        auto right=[&](int row,const char* text,DWORD color) {
            label(row,text,color,w-14-body.width(text));
        };
        auto focusBar=[&](int row,DWORD color) {
            selected=row;
            rect.selection(x+7,y+row-10,w-14,20,true,color==ui::warning);
        };
        auto button=[&](int left,int mid,const char* text,Hotspots::Kind kind,int index,unsigned keys,
                         const auto& canvas,DWORD bg=ui::row) {
            const int width=body.width(text)+18;
            canvas(left,mid-9,width,18,bg);
            body.draw(left+9,mid,text,ui::cream,canvas);
            canvas.spot(left,mid-9,width,18,kind,index,keys);
            return left+width+6;
        };
        const bool edit=!menu.guest && !menu.locked;
        if (menu.editingOrder)
        {
            const int page=available<472 ? 11 : 12;
            const int cut=(12-page)*21,height=462-cut;
            rect(x,y,w,height,ui::panel);
            rect(x+14,y+34,32,2,ui::accent);
            const bool races=menu.raceList(),chiliad=menu.draft.customChiliad();
            headline.draw(x+14,y+18,chiliad ? "Chiliad courses" : races ? "Race list" : "Mission order",ui::cream,rect);
            right(18,"Backspace   Back",ui::secondary);
            rect.spot(x+w-14-body.width("Backspace   Back"),y+8,body.width("Backspace   Back"),21,Hotspots::Keys,0,KeyBack);
            rect(x+14,y+35,w-28,1,ui::rule);
            const auto list=races ? menu.draft.order : menu.draft.story();
            char where[48]{};
            sprintf_s(where,"%d of %u",list.count ? menu.step+1 : 0,unsigned(list.count));
            label(53,races ? "Races in order" : menu.draft.order.count ? "Custom splits" : menu.draft.splitLabel(),ui::accent);
            right(53,where,ui::secondary);
            const int start=std::clamp(menu.step-page/2,0,(std::max)(0,int(list.count)-page));
            if (!list.count) label(84,"No automatic splits in this range.",ui::secondary);
            for (int i=start;i<list.count && i<start+page;++i)
            {
                const int row=80+(i-start)*21;
                const bool focus=i==menu.step;
                rect.spot(x+7,y+row-10,w-14,21,Hotspots::Step,i);
                const DWORD accent=focus && grabbed ? ui::warning : ui::accent;
                if (focus) focusBar(row,accent);
                else rect.selection(x+7,y+row-10,w-14,20,false);
                char n[12]{},id[12]{};
                sprintf_s(n,"%02d",i+1);
                const auto* race=menu.tournament() ? tournament::course(list.ids[i]-1) : nullptr;
                const auto* hill=chiliad ? challenge::course(list.ids[i]) : nullptr;
                if (race) strcpy_s(id,tournament::venueShort[race->venue]);
                else if (races) sprintf_s(id,"%03u",unsigned(list.ids[i]));
                else if (const int save=saveForSplit(list.ids[i])) sprintf_s(id,"%03d",save);
                label(row,n,focus ? accent : ui::secondary);
                label(row,hill ? hill->title : race ? race->name : races ? "Unknown race" : storyMission(list.ids[i])->title,ui::cream,47);
                right(row,focus && grabbed ? "Moving" : id,focus && grabbed ? ui::warning : ui::secondary);
            }
            rect(x+14,y+331-cut,w-28,1,ui::rule);
            const auto warning=menu.orderWarning();
            tournament::Preview art{};
            char preview[48]{};
            if (menu.tournament() && list.count && tournament::preview(list.ids[menu.step]-1,art))
                sprintf_s(preview,"%s  %s   Preview unavailable",art.dictionary,art.texture);
            if (chiliad) label(348-cut,"Choosing a course already on the list swaps the two.",ui::secondary);
            else if (races) label(348-cut,preview,ui::secondary);
            else label(348-cut,warning ? warning : !Route(menu.draft).autoFinish ?
                "Range ends manually. Edits use timed splits." :
                "Only steps with an automatic split appear here.",warning ? ui::warning : ui::secondary);
            if (edit && grabbed)
            {
                int bx=button(x+14,y+376-cut,"Up",Hotspots::Keys,0,KeyUp,rect);
                bx=button(bx,y+376-cut,"Down",Hotspots::Keys,0,KeyDown,rect);
                button(bx,y+376-cut,"Drop here",Hotspots::Keys,0,KeyEnter,rect,ui::row);
                label(404-cut,"Up / Down   Move selection     Enter   Drop",ui::secondary);
            }
            else if (edit)
            {
                int bx=button(x+14,y+376-cut,"Move",Hotspots::Keys,0,KeyEnter,rect);
                bx=button(bx,y+376-cut,"<",Hotspots::Keys,0,KeyLeft,rect);
                bx=button(bx,y+376-cut,">",Hotspots::Keys,0,KeyRight,rect);
                bx=button(bx,y+376-cut,"Add after",Hotspots::Keys,0,KeyInsert,rect);
                button(bx,y+376-cut,"Remove",Hotspots::Keys,0,KeyDelete,rect);
                label(404-cut,"Enter   Move     Left / Right   Change     Shift   x10",ui::secondary);
                label(424-cut,chiliad ? "Insert   Add missing course     Delete   Remove" :
                    races ? "Insert   Add copy     Delete   Remove     Ctrl+Del   Only this" :
                    "Insert   Add after     Delete   Remove",ui::secondary);
            }
            else label(374-cut,"Up / Down   Review     Shift   Jump 10",ui::cream);
            label(447-cut,edit ? "Back to setup, then Enter there to apply." :
                menu.locked ? "Race in progress. Order locked." : "Only the host can edit the order.",ui::accent);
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
        const bool shortScreen=available<472;
        const int bottom=next+(shortScreen ? -4 : 4), height=bottom+(shortScreen ? 102 : 118);
        rect(x,y,w,height,ui::panel);
        rect(x+14,y+34,32,2,ui::accent);
        headline.draw(x+14,y+18,"Segment setup",ui::cream,rect);
        right(18,"Backspace   Back",ui::secondary);
        rect.spot(x+w-14-body.width("Backspace   Back"),y+8,body.width("Backspace   Back"),21,Hotspots::Keys,0,KeyBack);
        rect(x+14,y+35,w-28,1,ui::rule);
        if (rows[6]) rect(x+14,y+rows[6]-17,w-28,1,ui::rule);
        static constexpr const char* labels[]={
            "Route","Start","Finish","","","","Health","Armour",
            "Loadout"
        };
        for (int i:SegmentMenu::layout)
        {
            const int row=rows[i];
            if (!row) continue;
            const bool focus=menu.field==i && !menu.skipped(i);
            if (focus) focusBar(row,ui::accent);
            else rect.selection(x+7,y+row-10,w-14,19,false);
            // A click selects a row (the Order row opens); the focused row
            // gets < and > buttons, and right-aligned text moves left of them.
            rect.spot(x+7,y+row-10,w-14,21,Hotspots::Field,i,i==SegmentMenu::orderField ? unsigned(KeyEnter) : 0u);
            int edge=w-14;
            if (focus && edit && i!=SegmentMenu::orderField)
            {
                button(x+w-66,y+row,"<",Hotspots::Field,i,KeyLeft,rect);
                button(x+w-34,y+row,">",Hotspots::Field,i,KeyRight,rect);
                edge=w-72;
            }
            auto rightOf=[&](const char* text,DWORD color) { label(row,text,color,edge-body.width(text)); };
            const DWORD name=menu.skipped(i) ? ui::secondary : ui::peach;
            label(row,i==SegmentMenu::orderField ? (menu.raceList() ? "Races" : "Order") :
                i==SegmentMenu::sourceField ? "Save" : i>=9 ? loadoutSlots[i-9].name :
                i==2 && menu.draft.activity ? "Goal" :
                i==2 && menu.draft.order.count ? "Splits" : labels[i],name);
            if (i==SegmentMenu::orderField)
            {
                if (!menu.hasOrder()) { label(row,"Mission routes only",ui::secondary,84); continue; }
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
                body.line(x+84,y+row,w-(focus ? 194 : 100),text,focus ? ui::ink : ui::cream,rect);
                if (focus) rightOf(edit ? "Enter   Edit" : "Enter   View",ui::accent);
                continue;
            }
            if (i==SegmentMenu::sourceField)
            {
                char text[48]{};
                if (!menu.draft.source) menu.builtinLabel(text);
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
                body.line(x+84,y+row,w-175,text,focus ? ui::ink : ui::cream,rect);
                if (menu.guest) rightOf("Host",ui::secondary);
                else if (menu.locked) rightOf("Locked",ui::secondary);
                continue;
            }
            if (i>=3)
            {
                char value[48]{};
                menu.draft.settings.describe(i,value);
                label(row,value,ui::cream,112);
                if (i==8)
                    button(x+edge-50,y+row,second ? "1-6" : "7-12",Hotspots::Field,second ? 9 : 15,0,rect);
                if (i>=9 && loadoutSlots[i-9].ammo && menu.draft.settings.items[i-9].type)
                {
                    char ammo[12]{};
                    sprintf_s(ammo,"%u",unsigned(menu.draft.settings.items[i-9].ammo));
                    rightOf(ammo,focus ? ui::accent : ui::cream);
                }
                continue;
            }
            if (!i)
            {
                label(row,menu.draft.activityName(),ui::cream,84);
                continue;
            }
            if (i==1 && menu.truckLevels())
            {
                char level[24]{};
                sprintf_s(level,"Level %u",1u+menu.draft.settings.truckOffset);
                label(row,level,ui::cream,84);
                continue;
            }
            if (i==1 && menu.draft.source && menu.draft.order.count)
            {
                label(row,"From selected save",ui::cream,84);
                continue;
            }
            if (i==2 && !menu.draft.activity && menu.draft.order.count)
            {
                char summary[48]{};
                sprintf_s(summary,"Custom   %u",unsigned(menu.draft.order.count));
                label(row,summary,ui::cream,84);
                continue;
            }
            if (i==2 && menu.draft.activity==RaceWin)
            {
                label(row,raceGoalName(menu.draft.last),ui::cream,84);
                continue;
            }
            if (i==2 && menu.draft.activity)
            {
                char goal[48]{};
                menu.draft.goalLabel(goal);
                label(row,goal,ui::cream,84);
                continue;
            }
            const int id=i==1 ? menu.draft.first : menu.draft.last;
            if (id==1) { label(row,"001   Big Smoke",ui::cream,84); continue; }
            const auto* cp=lookup(menu.draft.satchel!=0,id);
            if (!cp) { label(row,"Awaiting host",ui::secondary,84); continue; }
            char title[120]{};
            sprintf_s(title,"%03d   %s",cp->number,cp->name);
            if (title[6]>='a' && title[6]<='z') title[6]-=32;
            while (body.width(title)>edge-88)
            {
                const auto n=strlen(title);
                if (n<5) break;
                memcpy(title+n-4,"...",4);
            }
            label(row,title,ui::cream,84);
        }
        rect(x+14,y+bottom,w-28,1,ui::rule);
        const int f=menu.field;
        label(bottom+16,edit ? "Up / Down   Select     Left / Right   Change     Shift   x10" :
              menu.locked ? "Segment selection is locked during a race." :
              menu.draft.source ? "One click downloads the save and writes slot 8." :
              "Enter accepts these settings for the next GO.",ui::secondary);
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
            "Offline settings apply after loading slot 8.",order && !(f==SegmentMenu::orderField) ? ui::warning : ui::secondary);
        rect(x+8,y+bottom+50,w-16,26,ui::row);
        rect.spot(x+8,y+bottom+50,w-16,26,Hotspots::Apply);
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
            menu.online ? "Enter   Share save and prepare slot 8" : "Enter   Set segment and prepare slot 8",ui::accent);
        label(bottom+(shortScreen ? 89 : 92),menu.message(),menu.result==saves::Result::None ||
            menu.result==saves::Result::Loaded ? ui::secondary : ui::warning);
    }

    template<class Fill>
    void drawPanel(const Replay& replay,DWORD now,const Sample& player,const char* render,
               const char* network,const char* race,Fill fill,const Board* board=nullptr,
               EquippedWeapon equipped={},const ListProgress* list=nullptr,
               const HudStyle& style={},int screenWidth=640,int screenHeight=480)
    {
        if (screenWidth<320 || screenHeight<240) return;
        const int runners=board ? board->count : 0;
        const int tableRows=runners ? runners+int(board->early!=0) : 0;
        const char* heading=nullptr;
        for (int i=0;i<runners && !heading;++i) heading=board->subHeading(board->rows[i]);
        const int minWidth=runners ? (heading ? 534 : 470) : details ? 350 : 260;
        // Even a full standings board leaves one setting visible at the
        // opposite edge. The preview and gameplay use the same size.
        const int reserve=int(std::ceil(editorSize(1)*ui::menuScale(screenWidth,screenHeight,pixels).y))+5;
        const int minHeight=(details ? 154 : 85)+(runners ? 30+22*tableRows : 0);
        // Avoid expanding a full board beyond the viewport at the minimum size.
        const ui::Scale shape{std::clamp((screenWidth-32)/(HudStyle::minimumScale*minWidth),1.f,pixels.x),
            std::clamp((screenHeight-30-reserve)/(HudStyle::minimumScale*minHeight),1.f,pixels.y)};
        const float scale=style.scale(screenWidth,screenHeight,int(std::ceil(minWidth*shape.x)),
            int(std::ceil(minHeight*shape.y)),reserve);
        const auto k=shape*scale;
        // Below the default size let the type shrink more slowly than the
        // padding. Leave at least two pixels between the smallest rows.
        const float compact=(std::max)(0.f,(HudStyle::defaultScale-scale)/
            (HudStyle::defaultScale-HudStyle::minimumScale));
        const float minEm=13.f-3.f*compact;
        const int minRow=int(std::ceil((minEm+2)/scale));
        const int rowHeight=(std::max)(23,minRow),tableRow=(std::max)(22,minRow);
        const int header=(std::max)(25,minRow+3);
        const int tableHeight=runners ? header+5+tableRow*tableRows : 0;
        if (!panelBody.prepare(k,14,FW_SEMIBOLD,minEm) || !panelClock.prepare(k,18,FW_BOLD,minEm)) return;
        const auto& body=panelBody;
        const auto& headline=panelClock;
        auto paint=[&](int x,int y,int w,int h,DWORD c) { fill(x,y,w,h,style.color(c)); };
        ui::Canvas<decltype(paint)> rect{paint,k};
        struct Row { const ui::Type* font; const char* left; const char* right; DWORD color; };
        Row rows[8]{};
        int count=0,width=network && *network ? 266 : 218;
        auto add=[&](const ui::Type& font,const char* left,const char* right,DWORD color) {
            rows[count++]={&font,left,right,color};
            width=(std::max)(width,font.width(left)+body.width(right)+38);
        };
        char primary[128]{}, take[48]{}, stats[64]{}, rounds[32]{};
        const bool online=network && *network;
        const bool racing=race && *race;
        const bool active=replay.mode!=Replay::Idle;
        if (racing)
        {
            strncpy_s(primary,race,_TRUNCATE);
            auto hint=strstr(primary,"  F9");
            if (!hint) hint=strstr(primary,"  F10");
            if (hint) { *hint=0; hint+=2; }
            add(strchr(primary,':') || !strncmp(primary,"START",5) ? headline : body,
                primary,hint ? hint : "",ui::cream);
        }
        if (online) add(body,network,"F6 MENU",ui::peach);
        if (active || (!online && replay.duration()))
        {
            char time[16]{};
            formatTime(replay.elapsed(now),time);
            sprintf_s(take,"%s   %s",replay.mode==Replay::Recording ?
                "REC" : replay.mode==Replay::Playing ? "PLAY" : "LAST TAKE",time);
            add(online ? body : headline,take,online ? "" : "F6 MENU",ui::peach);
        }
        if (!count) add(body,"GHOSTRUN","ESC   /   F6 MENU",ui::peach);
        if (details)
        {
            sprintf_s(stats,"%s %u    AREA %u    HP %.0f    ARM %.0f",player.riding ? "VEH" : "PED",
                unsigned(player.model),unsigned(player.area),player.health,player.armour);
            add(body,stats,render,ui::cream);
            for (const auto& w:weapons)
                if (w.type==equipped.type)
                {
                    if (w.slot>=2 && w.slot<=9) sprintf_s(rounds,"%u total",unsigned(equipped.ammo));
                    add(body,w.name,rounds,ui::secondary);
                    break;
                }
            if (board && board->diagnostic[0]) add(body,board->diagnostic,"",ui::secondary);
        }
        char names[8][16]{},progress[8][16]{};
        int whoWidth=body.width("Runner");
        for (int i=0;i<runners;++i)
        {
            const auto& runner=board->rows[i];
            runnerLabel(board->names,runner.slot,names[i]);
            const unsigned done=list && list->total ? list->done[runner.slot&7] : runner.progress.completed;
            const unsigned total=list && list->total ? list->total : board->route.count;
            sprintf_s(progress[i],"%u/%u",done,total);
            whoWidth=(std::max)(whoWidth,body.width(names[i])+8+body.width(progress[i]));
        }
        // Leave room for progress, split and gap even at the text floor.
        const float columnScale=(std::max)(1.f,(minEm/13.f)*(HudStyle::defaultScale/scale));
        const auto column=[&](int n) { return int(std::ceil(n*columnScale)); };
        const int sx=27+std::clamp(whoWidth,72,column(136))+12;
        const int subWidth=heading ? (std::max)(body.width(heading),body.width("000/000"))+12 : 0;
        const int tx=sx+subWidth;
        if (runners) width=(std::max)(width,tx+column(board->route.school ? 336 : 280));
        const int w=(std::min)(width,int((screenWidth-33)/k.x));
        const int height=12+count*rowHeight,top=15+height+3;
        const int corner=style.values[HudStyle::Corner];
        previewWidth=rect.px(float(16+w))-rect.px(16);
        previewHeight=rect.py(float(runners ? top+tableHeight : 15+height))-rect.py(15);
        const int edgeX=corner==1 || corner==2 ? screenWidth-16-previewWidth : 16;
        const int edgeY=corner>=2 ? screenHeight-15-previewHeight : 15;
        rect.dx=edgeX-rect.px(16);
        rect.dy=edgeY-rect.py(15);
        rect(16,15,w,height,HudStyle::panelFill);
        rect(16,15,3,height,ui::accent);
        for (int i=0;i<count;++i)
        {
            const auto& row=rows[i];
            const int y=21+rowHeight/2+rowHeight*i;
            const int rhs=16+w-11-body.width(row.right);
            row.font->line(28,y,rhs-35,row.left,row.color,rect);
            body.draw(rhs,y,row.right,ui::secondary,rect);
        }
        if (runners)
        {
            rect(16,top,w,tableHeight,HudStyle::panelFill);
            const int titleY=top+(header+1)/2;
            body.draw(27,titleY,"Runner",ui::peach,rect);
            if (heading) body.draw(sx,titleY,heading,ui::peach,rect);
            body.draw(tx,titleY,board->route.school ? "Challenge" : board->route.activity ? "Activity" : "Mission",ui::peach,rect);
            const bool listed=list && list->total;
            const char* splitHead=listed ? "Total" : "Last split";
            body.draw(16+w-10-body.width(splitHead),titleY,splitHead,ui::peach,rect);
            rect(27,top+header,w-22,1,ui::rule);
            const int firstY=top+header+1+tableRow/2;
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
                const int y=firstY+tableRow*i;
                const DWORD ink=row.offline ? ui::secondary : row.slot==board->local ? ui::accent : ui::cream;
                char task[96]{}, split[16]{};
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
                const int edge=16+w-10-body.width(split);
                char gap[16]{};
                if (rowGap>0) formatGap(DWORD(rowGap),gap);
                const int gapX=edge-(gap[0] ? body.width(gap)+8 : 0);
                if (gap[0]) body.draw(gapX,y,gap,ui::warning,rect);
                const int progressX=sx-12-body.width(progress[i]);
                body.line(27,y,progressX-33,names[i],ink,rect);
                body.draw(progressX,y,progress[i],ink,rect);
                if (heading)
                {
                    const auto sub=board->progressFor(row);
                    char value[8]="-";
                    if (sub.total) sprintf_s(value,"%u/%u",unsigned(sub.done),unsigned(sub.total));
                    body.draw(sx,y,value,sub.total ? ink : ui::secondary,rect);
                }
                body.line(tx,y,gapX-tx-8,task,ink,rect);
                body.draw(edge,y,split,ink,rect);
            }
            if (board->early)
            {
                char warning[48]{};
                const auto* mission=storyMission(board->early);
                sprintf_s(warning,"Passed %.28s early.",mission ? mission->title : "a mission");
                body.line(27,firstY+tableRow*board->count,w-22,warning,ui::warning,rect);
            }
        }

    }
};
}
