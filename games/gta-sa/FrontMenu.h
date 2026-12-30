#pragma once
#include "PauseMenu.h"

namespace ghost::front
{
// Geometry in GTA's 640 x 448 design space. The native cursor uses pixels.
struct Viewport
{
    float sx,sy,offset;
    Viewport(int width,int height) :
        sx((std::min)(width/640.f,height/360.f)),sy(height/448.f),offset((width-640*sx)/2) {}
    float x(float u) const { return offset+u*sx; }
    float y(float v) const { return v*sy; }
};
struct Rect
{
    float x,y,w,h;
    bool contains(float u,float v) const { return u>=x && u<x+w && v>=y && v<y+h; }
};
enum class Mark { None, Play, Plus, List, Flag, Lock, Back, Exit, Tick, Box, Edit, Next, Stop };
struct Row
{
    Rect box{};
    Mark mark{};
    bool arrows{},disabled{};
    char label[96]{},value[80]{};
    void set(const char* line)
    {
        strcpy_s(label,line);
        if (auto split=strstr(label,"   "))
        {
            *split=0;
            strcpy_s(value,split+3);
        }
    }
    int direction(float x) const
    {
        if (!arrows) return 0;
        const float right=box.x+box.w;
        if (x>=right-32) return 1;
        if (x>=right-304 && x<right-272) return -1;
        return 0;
    }
};
struct Hit { int row=-1,direction{}; };
struct Page
{
    using T=TitleMenu;
    using P=PauseMenu;
    using B=LobbyBrowser;
    Row rows[9]{};
    int back{},selected{},editor=-1;
    bool lobby{},missions{},directory{},profile{},paged{},home{},grid{},players{};
    const T& form;
    const char* heading;
    const char* hint;
    Page(const T& t,const P* p=nullptr) : form(t),heading(p ? p->heading() : t.heading()),
        hint(p ? p->hint : t.prompt())
    {
        back=(p ? p->rows() : t.rows())-1;
        selected=p ? p->row : t.row;
        const bool setup=p ? p->page==P::Setup : t.page>=T::Setup;
        missions=setup && t.page==T::Picker;
        directory=p ? p->page==P::Directory : t.page==T::Directory;
        profile=p ? p->page==P::Profile : t.page==T::Profile;
        const auto& b=t.browser;
        const bool list=directory && b.page==B::List;
        paged=(list && b.pages()>1) || (missions && t.picker.count>MissionPicker::pageSize);
        lobby=p ? p->page==P::Home && p->online : t.page==T::Room && !t.busy;
        home=p ? p->page==P::Home && !p->online && p->count>=4 : t.page==T::Home;
        players=p ? p->page==P::Players : t.page==T::Players;
        grid=lobby && back>=2;
        if ((directory && b.editing()) || (missions && t.picker.editing()) ||
            (profile && t.profile.editing())) editor=selected;
        for (int i=0;i<=back;++i)
        {
            auto& r=rows[i];
            const char* line=p ? p->label(i) : t.label(i);
            r.set(line);
            if (i==back)
            {
                r.box={34,392,158,28};
                r.mark=Mark::Back;
                continue;
            }
            if (grid)
                r.box={34.f+290*(i%2),266.f+29*(i/2),282,26};
            else
            {
                const float step=(missions || list || back>6) ? 34.f : back>4 ? 42.f : 51.f;
                const float y=(missions || list || back>6) ? 101.f : back>4 ? 114.f : 128.f;
                r.box={34,y+i*step,572,step-5};
            }
            if (profile)
            {
                if (i<T::lookRow) r.mark=Mark::Edit;
                else r.arrows=true;
            }
            else if (home)
            {
                if (i<2) r.mark=i ? Mark::List : Mark::Plus;
                else if (strstr(line,"Private")) r.mark=Mark::Lock;
                else r.mark=i==2 ? Mark::Flag : Mark::Next;
                if (i<2) strcpy_s(r.value,i ? "Find a race" : "Host a race");
                else if ((p && p->items[i]==P::ShowProfile) || (!p && i==3))
                    strcpy_s(r.value,"Nickname / Ghost");
            }
            else if (directory)
            {
                if (const auto* item=b.listing(i))
                {
                    strcpy_s(r.label,item->header.name);
                    sprintf_s(r.value,"%u / 8",item->players);
                    r.mark=item->header.locked ? Mark::Lock : Mark::Next;
                    r.disabled=item->players>=lan::capacity || !list;
                }
                else if ((list && !i) || (b.page==B::Create && i==2)) r.arrows=true;
                else if (list && paged && i==back-1)
                {
                    strcpy_s(r.label,"Page");
                    sprintf_s(r.value,"%d / %d",b.pageNumber(),b.pages());
                    r.arrows=true;
                }
                else if (list) r.mark=Mark::List;
                else if (i==back-1) r.mark=Mark::Play;
                else r.mark=i ? Mark::Lock : Mark::Edit;
                if (b.busy()) r.disabled=true;
            }
            else if (missions)
            {
                if (!i) r.mark=Mark::Edit;
                else if (paged && i==back-1) { strcpy_s(r.label,"Page"); r.arrows=true; }
                else r.mark=Mark::Flag;
            }
            else if (setup)
            {
                const auto f=t.setupItem(i);
                if (t.page==T::Setup && f==7) r.mark=Mark::Play;
                else if ((t.page==T::Setup && (f==8 || (f==3 && t.editor.tournament()) ||
                    (f==4 && t.editor.draft.customChiliad()))) || (t.page==T::Advanced && f!=6) ||
                    (t.page==T::ConditionsPage && i==T::moreRow))
                    r.mark=Mark::Next;
                else if (t.page==T::OrderPage && i>=2)
                {
                    r.mark=Mark::Next;
                    if (t.editor.draft.customChiliad() && i!=7)
                        r.disabled=!t.host || (i==4 && t.editor.draft.order.count==challenge::courseCount) ||
                            ((i==5 || i==6) && t.editor.draft.order.count==1);
                }
                else
                {
                    const bool search=t.searchable(f);
                    r.disabled=(!t.host && !(t.page==T::OrderPage && !i)) ||
                        (t.page==T::Setup && t.editor.draft.newGame() && f==0) ||
                        (search && t.editor.skipped(f-1)) ||
                        (t.page==T::Advanced && t.editor.draft.source==packSource);
                    r.arrows=!r.disabled;
                    if (search) r.mark=Mark::Flag;
                }
            }
            else if (!players && !(p && p->page==P::Results))
            {
                if (lobby)
                {
                    if ((p && p->items[i]==P::ShowPlayers) || (!p && t.roomItem(i)==T::PlayersAction))
                    {
                        strcpy_s(r.label,"Players");
                        r.value[0]=0;
                        r.mark=Mark::List;
                    }
                    if ((p && p->items[i]==MainMenu::SetupItem) || (!p && t.roomItem(i)==T::SegmentAction))
                    {
                        r.value[0]=0;
                        r.mark=Mark::Flag;
                    }
                }
                if (!strncmp(line,"Start ",6) || !strncmp(line,"Reset ",6)) r.mark=Mark::Play;
                if (!strncmp(line,"Waiting",7)) r.disabled=true;
                if (!strcmp(line,"Ready")) r.mark=Mark::Box;
                if (!strcmp(line,"Unready")) r.mark=Mark::Tick;
                if (!strncmp(line,"Stop ",5)) r.mark=Mark::Stop;
                if (!strncmp(line,"Leave ",6)) r.mark=Mark::Exit;
                if (!strcmp(r.value,"On") || !strcmp(r.value,"Off"))
                    r.mark=!strcmp(r.value,"On") ? Mark::Tick : Mark::Box;
                if (p && p->page==P::Options && p->items[i]>=P::Opacity) r.arrows=true;
                else if (r.mark==Mark::None) r.mark=Mark::Next;
            }
        }
    }
    Hit hit(float x,float y) const
    {
        for (int i=0;i<=back;++i)
            if (rows[i].box.contains(x,y)) return {i,rows[i].direction(x)};
        return {};
    }
    int move(int row,int dx,int dy) const
    {
        if (!grid) return (row+dy+back+1)%(back+1);
        if (dx) return row<back && (row^1)<back ? row^1 : row;
        if (row==back) return dy>0 ? 0 : back-1;
        const int next=row+2*dy;
        return next>=0 && next<back ? next : back;
    }
};

struct Event
{
    int row{},direction{},turn{};
    bool activate{},back{},start{},paste{},commit{};
};

// Only pointer movement takes focus away from the keyboard. In particular
// a click that opens another page cannot activate its first item as well.
struct Navigation
{
    enum Key : unsigned { Up=1,Down=2,Left=4,Right=8,Accept=16,Cancel=32,Click=64,
                          Secondary=128,Start=256,Paste=512,Prior=1024,Next=2048 };
    unsigned previous=~0u;
    DWORD changed{};
    bool repeating{};
    Event input(const Page& page,unsigned keys,DWORD now,float x,float y,bool moved,int wheel)
    {
        Event e{page.selected};
        unsigned pressed=keys&~previous;
        const unsigned arrows=keys&(Up|Down|Left|Right);
        if (previous!=keys || !arrows) { changed=now; repeating=false; }
        else if (now-changed>=(repeating ? 95u : 350u))
        {
            // Holding a horizontal key must not repeat actions such as
            // removing a split or resetting the custom order.
            pressed|=arrows&(Up|Down);
            if (page.grid || page.paged || page.rows[page.selected].arrows)
                pressed|=arrows&(Left|Right);
            repeating=true;
            changed=now;
        }
        previous=keys;
        if ((pressed&Secondary) || (page.editor<0 && (pressed&Cancel))) { e.back=true; return e; }
        const Hit over=page.hit(x,y);
        if (pressed&Click)
        {
            if (page.editor>=0 && page.editor==over.row) return e;
            e.commit=page.editor>=0;
            if (over.row<0) return e;
            e.row=over.row;
            e.direction=over.direction;
            e.activate=!e.direction;
            e.back=e.row==page.back;
            return e;
        }
        if (page.editor>=0 && !(wheel && page.missions)) return e;
        if ((wheel || (pressed&(Next|Prior))) && page.paged)
        {
            e.commit=page.editor>=0;
            e.turn=wheel ? wheel : pressed&Next ? 1 : -1;
            return e;
        }
        if (page.editor>=0) return e;
        if ((moved || wheel) && over.row>=0) e.row=over.row;
        const int dx=int(bool(pressed&Right))-int(bool(pressed&Left));
        const int dy=int(bool(pressed&Down))-int(bool(pressed&Up));
        if (wheel) e.row=(e.row+wheel+page.back+1)%(page.back+1);
        else if (dy || (dx && page.grid)) e.row=page.move(e.row,dx,dy);
        else if (dx && page.paged) e.turn=dx;
        else if (dx) e.direction=dx;
        else if (pressed&Accept) { e.activate=true; e.back=e.row==page.back; }
        else if (pressed&Start) e.start=true;
        else if (pressed&Paste) e.paste=true;
        return e;
    }
};

// Track the Windows pointer in a window and use GTA deltas when the
// pointer is captured. GTA already skips camera inversion in its menus.
struct CursorMotion
{
    bool sampled{},absolute{};
    int lastX{},lastY{};
    void update(int& x,int& y,int width,int height,int dx,int dy,
                int px,int py,int clientWidth,int clientHeight)
    {
        const bool inside=px>=0 && py>=0 && px<clientWidth && py<clientHeight;
        if (!sampled)
        {
            // The first sample after opening or Alt+Tab can include motion
            // from the desktop. Establish the baseline without applying it.
            if (x<0 || x>=width || y<0 || y>=height) { x=width/2; y=height/2; }
            sampled=true;
        }
        else
        {
            if (!inside || (px==clientWidth/2 && py==clientHeight/2)) absolute=false;
            else if (px!=lastX || py!=lastY) absolute=true;
            if (absolute)
            {
                x=px*width/clientWidth;
                y=py*height/clientHeight;
            }
            else
            {
                x=std::clamp(x+dx,0,width-1);
                y=std::clamp(y+dy,0,height-1);
            }
        }
        lastX=px;
        lastY=py;
    }
};

// GhostRun acts on button-down. GTA can also activate its selected row
// on release, so give the entire gesture to the page that received it.
struct MenuExit
{
    unsigned held{};
    void begin(unsigned keys)
    {
        using N=Navigation;
        held=keys&(N::Click|N::Secondary|N::Accept|N::Cancel);
    }
    bool consume(unsigned keys)
    {
        if (!held) return false;
        held&=keys;
        return true; // Include the release frame, then admit the next press.
    }
};
}
