#pragma once
#include "Segments.h"
#include <cstdio>
#include <functional>
#include <tuple>

// The GhostRun menu: pages of rows, moved through with the keyboard or mouse
// wheel. It knows nothing about the engine or the network. It is given what to
// show, and answers with requests.
namespace ghost::hl
{
struct LobbyRow { std::string name, segment; int players{}; bool locked{}; };

struct MenuRow { std::string label, value; bool dim{}; };

struct MenuView
{
    bool inRoom{}, ready{}, mayChoose{}, haveSegment{true}, starting{};
    std::string status, segment;            // of the room
    std::vector<std::string> runners;
    std::vector<MenuRow> results;           // of the last race
    std::vector<LobbyRow> lobbies;
    std::string lobbyNote;                  // "Searching", or why the list is empty
    std::shared_ptr<const Routes::List> routes;
    std::function<std::string(const Segment&)> best;    // "0:31.2" or ""
    std::string name, relay, ghost, hud;
    bool haveLastRoom{};
};

struct Ask
{
    enum Kind { Create, Browse, Join, JoinCode, Rejoin, Leave, CopyCode, Ready, Go, Choose, Practice,
        SetName, SetRelay, NextGhost, ToggleHud } kind;
    std::string text, password;             // a name or address; the password of a lobby
    Segment segment{};
    int index{};                            // row in the lobby list
    bool listed{};                          // show a new lobby to everyone
};

struct MenuScreen
{
    std::string title, hint, notice;
    std::vector<MenuRow> rows;              // only those that fit
    int selected{}, above{}, below{};       // rows hidden in each direction
    std::vector<std::string> side;
};

class Menu
{
public:
    // Engine key numbers. The WON engine keeps Escape for its own menu.
    enum Key { Tab=9, Enter=13, Escape=27, Space=32, Backspace=127, Up=128, Down, Left, Right, Ctrl=133, Shift=134,
        PageDown=149, PageUp=150, Home=151, End=152, Mouse1=241, Mouse2=242, WheelDown=239, WheelUp=240, F1=135, F8=142, F12=146 };
    static constexpr int visible=12;

    bool isOpen() const { return page!=Page::Closed; }
    void open(const MenuView& v) { close(); go(v.inRoom ? Page::Lobby : Page::Main); notice.clear(); }
    void close() { page=Page::Closed; stack.clear(); editing=false; }
    void say(const std::string& what) { notice=what; }
    // The room was entered or left while the menu is open.
    void roomChanged(const MenuView& v)
    {
        if (!isOpen()) return;
        const std::string kept=notice;
        open(v);
        notice=kept;
    }

    std::vector<Ask> take() { std::vector<Ask> out; out.swap(asks); return out; }

    // Returns true when the menu used the key, so that the game must not.
    bool key(int k,bool down,const MenuView& v,const std::function<std::string()>& clipboard)
    {
        if (k==Shift) shift=down;
        if (k==Ctrl) ctrl=down;
        if (!isOpen() || !down) return false;       // releases must reach the game
        if (k=='`' || k=='~' || (k>=F1 && k<=F12 && k!=F8)) return false;    // the console and the player's own keys
        if (k==F8) { close(); return true; }
        if (editing) { edit(k,clipboard); return true; }
        const auto rows=all(v);
        const int count=int(rows.size());
        int& at=row;
        at=count ? (std::max)(0,(std::min)(at,count-1)) : 0;
        const auto move=[&](int by) { if (count) at=(std::max)(0,(std::min)(at+by,count-1)); notice.clear(); };
        switch (k)
        {
            case Up: case 'w': at=at ? at-1 : (std::max)(0,count-1); notice.clear(); break;
            case Down: case 's': at=at+1<count ? at+1 : 0; notice.clear(); break;
            case WheelUp: move(-1); break;
            case WheelDown: move(1); break;
            case PageUp: move(-visible); break;
            case PageDown: move(visible); break;
            case Home: at=0; break;
            case End: move(count); break;
            case Left: case 'a': change(-1,v); break;
            case Right: case 'd': change(1,v); break;
            case Enter: case Space: case Mouse1: if (count) choose(v); break;
            case Escape: case Backspace: case Mouse2: back(); break;
            default: break;
        }
        return true;
    }

    MenuScreen screen(const MenuView& v) const
    {
        MenuScreen s;
        const auto rows=all(v);
        const int count=int(rows.size()), at=(std::max)(0,(std::min)(row,count-1));
        const int first=(std::max)(0,(std::min)(at-visible/2,count-visible));
        for (int i=first;i<count && i<first+visible;++i) s.rows.push_back(rows[size_t(i)]);
        s.selected=at-first;
        s.above=first;
        s.below=(std::max)(0,count-first-visible);
        s.title=title(v);
        s.hint=hint(v);
        s.notice=notice;
        if (page==Page::Lobby) s.side=v.runners;
        return s;
    }

private:
    enum class Page { Closed, Main, Lobby, Results, Create, Browse, Password, Setup, Options, Settings };
    enum class Purpose { Practice, Create, Room };
    Page page=Page::Closed;
    std::vector<std::pair<Page,int>> stack;
    int row{};
    Purpose purpose=Purpose::Practice;
    Segment draft{};                        // for a new lobby
    std::string lobbyName, password;
    bool isPublic=true;
    int wantedLobby{};
    LobbyRow wanted;
    // The run being set up. What is not possible any more falls back to the nearest choice.
    Kind kind=Kind::Full;
    std::string route, startSave, finish="?";   // not chosen yet: the nearest one
    int startChapter{};
    enum class Field { Kind, Route, Start, Finish, Done };
    Field choosing=Field::Start;            // on the Options page
    bool editing{}, shift{}, ctrl{};
    std::string text, notice;
    std::vector<Ask> asks;

    void go(Page next) { if (isOpen()) stack.push_back({page,row}); page=next; row=0; editing=false; notice.clear(); }
    void back()
    {
        notice.clear();
        if (stack.empty()) { close(); return; }
        std::tie(page,row)=stack.back();
        stack.pop_back();
    }
    void ask(Ask::Kind what) { Ask a; a.kind=what; asks.push_back(std::move(a)); }

    const Route* current(const MenuView& v) const
    {
        for (const auto& r:*v.routes) if (r.name==route) return &r;
        return v.routes->empty() ? nullptr : &v.routes->front();
    }
    std::vector<Field> fields(const MenuView& v) const
    {
        std::vector<Field> f{Field::Kind};
        if (kind!=Kind::Full)
        {
            if (!v.routes->empty()) f.push_back(Field::Route);
            f.push_back(Field::Start);
            if (kind!=Kind::Chapter) f.push_back(Field::Finish);
        }
        f.push_back(Field::Done);
        return f;
    }
    size_t startAt(const std::vector<Segment>& list) const
    {
        for (size_t i=0;i<list.size();++i) if (list[i].save==startSave) return i;
        for (size_t i=0;i<list.size();++i) if (chapterOf(list[i].map)==startChapter) return i;
        return 0;
    }
    size_t finishAt(const std::vector<std::string>& list) const
    {
        const auto at=std::find(list.begin(),list.end(),finish);
        return at==list.end() ? 0 : size_t(at-list.begin());
    }
    Segment selected(const MenuView& v) const
    {
        if (kind==Kind::Full) return {};
        const Route* r=current(v);
        const auto from=starts(kind,r);
        Segment s=from[startAt(from)];
        const auto to=finishes(kind,r,s);
        s.finish=to[finishAt(to)];
        return s;
    }
    static std::string finishName(const std::string& f)
    {
        if (f.empty()) return "End of the game";
        if (const int number=finishChapter(f)) return chapterName(number);
        return f+"   "+chapter(f);
    }
    std::string startName(const MenuView& v,const Segment& s) const
    {
        if (kind!=Kind::Maps) return chapter(s.map);
        std::string shown=s.map+"   "+chapter(s.map)+"   ";
        if (s.newGame()) return shown+"new game";
        const Route* r=current(v);
        for (const auto& save:r->saves) if (save.name==s.save) return shown+s.save+" "+save.time;
        return shown;
    }
    // The choices of one field, with best times.
    std::vector<MenuRow> options(const MenuView& v,Field f,int& at) const
    {
        std::vector<MenuRow> rows;
        const auto best=[&](const Segment& s) { const std::string time=v.best ? v.best(s) : ""; return time.empty() ? "" : "best "+time; };
        const Route* r=current(v);
        at=0;
        if (f==Field::Route)
            for (const auto& x:*v.routes) { if (&x==r) at=int(rows.size()); rows.push_back({x.name,std::to_string(x.saves.size())+" saves"}); }
        else if (f==Field::Start)
        {
            const auto list=starts(kind,r);
            at=int(startAt(list));
            for (Segment s:list)
            {
                if (kind==Kind::Chapter) s.finish=finishes(kind,r,s).front();
                rows.push_back({startName(v,s),kind==Kind::Chapter ? best(s) : ""});
            }
        }
        else if (f==Field::Finish)
        {
            Segment s=selected(v);
            const auto list=finishes(kind,r,s);
            at=int(finishAt(list));
            for (const auto& to:list) { s.finish=to; rows.push_back({finishName(to),best(s)}); }
        }
        return rows;
    }
    void set(const MenuView& v,Field f,int at)
    {
        const Route* r=current(v);
        if (f==Field::Route) route=(*v.routes)[size_t(at)].name;
        else if (f==Field::Start)
        {
            const Segment s=starts(kind,r)[size_t(at)];
            startSave=s.save;
            startChapter=chapterOf(s.map);
        }
        else if (f==Field::Finish) finish=finishes(kind,r,selected(v))[size_t(at)];
    }
    void step(const MenuView& v,Field f,int by)
    {
        if (f==Field::Kind) { kind=Kind((int(kind)+4+by)%4); return; }
        int at;
        const int count=int(options(v,f,at).size());
        if (count) set(v,f,(at+count+by)%count);
    }
    static std::string shown(const std::string& s,const char* none) { return s.empty() ? none : s; }
    std::string field(const std::string& value,bool active,const char* none) const { return active && editing ? (secret() ? std::string(text.size(),'*') : text)+"_" : shown(value,none); }
    bool secret() const { return page==Page::Password || (page==Page::Create && row==2); }

    std::vector<MenuRow> all(const MenuView& v) const
    {
        std::vector<MenuRow> r;
        switch (page)
        {
            case Page::Main:
                r={{"Create a lobby"},{"Browse lobbies"},{"Join with a room code","from the clipboard"},
                    {"Return to the last lobby","",!v.haveLastRoom},{"Practice"},{"Settings"}};
                break;
            case Page::Lobby:
                if (!v.haveSegment) r={{"Get ready","save not found",true}};
                else r={{v.ready ? "Ready" : "Get ready",v.starting ? "starting" : v.ready ? "waiting for the others" : ""}};
                r.insert(r.end(),{{"Run",v.segment,!v.mayChoose},{"Start without the others","",!v.ready},{"Results","",v.results.empty()},
                    {"Copy the room code"},{"Settings"},{"Leave the lobby"}});
                break;
            case Page::Results: r=v.results; break;
            case Page::Create:
                r={{"Name",field(lobbyName,row==0,(v.name+"'s lobby").c_str())},{"Shown in the list",isPublic ? "yes" : "no, code only"},
                    {"Password",isPublic ? field(password.empty() ? "" : std::string(password.size(),'*'),row==2,"none") : "not needed",!isPublic},
                    {"Run",draft.title()},{"Create"}};
                break;
            case Page::Browse:
                for (const auto& l:v.lobbies)
                    r.push_back({l.name+(l.locked ? "  (password)" : ""),
                        shown(l.segment,"Full run")+"   "+std::to_string(l.players)+"/8",l.players>=8});
                r.push_back({"Refresh",v.lobbyNote});
                break;
            case Page::Password: r={{"Password",field(password.empty() ? "" : std::string(password.size(),'*'),true,"type it")},{"Join"}}; break;
            case Page::Setup:
            {
                static constexpr const char* kinds[]={"Full run","Chapter run","Chapter to chapter","Map to map"};
                const Segment s=selected(v);
                for (const Field f:fields(v)) switch (f)
                {
                    case Field::Kind: r.push_back({"Run","< "+std::string(kinds[int(kind)])+" >"}); break;
                    case Field::Route: r.push_back({"Route","< "+current(v)->name+" >"}); break;
                    case Field::Start: r.push_back({kind==Kind::Chapter ? "Chapter" : "Start","< "+startName(v,s)+" >"}); break;
                    case Field::Finish: r.push_back({"Finish","< "+finishName(s.finish)+" >"}); break;
                    case Field::Done:
                    {
                        const std::string time=v.best ? v.best(s) : "";
                        r.push_back({purpose==Purpose::Practice ? "Start" : "Use this run",time.empty() ? "" : "best "+time});
                    }
                }
                break;
            }
            case Page::Options: { int at; r=options(v,choosing,at); break; }
            case Page::Settings:
                r={{"Name",field(v.name,row==0,"-")},{"Relay",field(v.relay,row==1,"not set")},{"Own ghost",v.ghost},{"Text on screen",v.hud}};
                break;
            default: break;
        }
        return r;
    }
    std::string title(const MenuView& v) const
    {
        switch (page)
        {
            case Page::Lobby: return "Lobby   "+v.status;
            case Page::Results: return "Results";
            case Page::Create: return "Create a lobby";
            case Page::Browse: return "Lobbies";
            case Page::Password: return wanted.name;
            case Page::Setup: return purpose==Purpose::Practice ? "Practice" : "Choose the run";
            case Page::Options: return choosing==Field::Route ? "Route" : choosing==Field::Finish ? "Finish" : kind==Kind::Chapter ? "Chapter" : "Start";
            case Page::Settings: return "Settings";
            default: return "GhostRun";
        }
    }
    std::string hint(const MenuView& v) const
    {
        if (editing) return "Type, then press Enter. Ctrl+V pastes. The right mouse button cancels.";
        switch (page)
        {
            case Page::Main: return v.relay.empty() && row<2 ? "Set the relay address in Settings first." : "Up and Down move, Enter selects, F8 closes.";
            case Page::Lobby:
                if (!v.haveSegment) return "Put the save pack of this run in GhostRunSegments beside hl.exe.";
                if (row==1) return v.mayChoose ? "Changing it makes everyone get ready again." : "The one who created the lobby chooses.";
                if (row==2) return v.starting ? "Starts the countdown without those still loading." : "Starts with everyone who is ready.";
                return "When everyone is ready, all games load the start. Then the countdown begins.";
            case Page::Create: return row==3 ? "Everyone needs the same save pack." : row==1 ? "A lobby without a password is open to everyone on the relay." : "Enter changes a row.";
            case Page::Setup:
            {
                const auto list=fields(v);
                const Field f=list[size_t((std::max)(0,(std::min)(row,int(list.size())-1)))];
                const Segment s=selected(v);
                if (f==Field::Kind && kind!=Kind::Full && v.routes->empty()) return "To start later in the game, put packs in GhostRunSegments beside hl.exe.";
                if (f==Field::Route) return "Starting saves, from the packs and folders in GhostRunSegments.";
                if (f==Field::Start && kind!=Kind::Chapter) return "Left and Right change it. Enter shows the whole list.";
                if (s.fullGame()) return "From a new game until Nihilanth dies.";
                if (s.finish.empty()) return "Ends when Nihilanth dies.";
                const int to=finishChapter(s.finish);
                return "Ends on reaching "+(to ? std::string(chapterName(to)) : s.finish)+".";
            }
            case Page::Options: return "Enter selects, Backspace goes back. Page Up and Down move faster.";
            case Page::Settings: return row==0 ? "Used from the next lobby you enter." : row==1 ? "For example relay.example.com:29571" : "Left and Right change a value.";
            default: return "Enter selects, Backspace goes back.";
        }
    }
    void startEdit(const std::string& value) { editing=true; text=value; }
    void edit(int k,const std::function<std::string()>& clipboard)
    {
        const size_t limit=secret() ? 32 : page==Page::Create ? 24 : row==0 ? 12 : 63;
        if (k==Escape || k==Mouse2) { editing=false; return; }
        if (k==Backspace) { if (!text.empty()) text.pop_back(); return; }
        if (k==Enter || k==Mouse1)
        {
            editing=false;
            while (!text.empty() && text.back()==' ') text.pop_back();
            if (page==Page::Create) (row==0 ? lobbyName : password)=text;
            else if (page==Page::Password) { password=text; if (!text.empty()) join(); }
            else { ask(row==0 ? Ask::SetName : Ask::SetRelay); asks.back().text=text; }
            return;
        }
        if (ctrl && k=='v')
        {
            for (char c:clipboard ? clipboard() : std::string{}) if (c>=' ' && c<='}' && c!='%' && text.size()<limit) text+=c;
            return;
        }
        if (k<Space || k>'}' || ctrl) return;
        char c=char(k);
        static constexpr char plain[]="1234567890-=[]\\;',./", shifted[]="!@#$%^&*()_+{}|:\"<>?";
        if (shift)
        {
            if (const char* p=strchr(plain,c)) c=shifted[p-plain];
            else c=char(toupper(c));
        }
        if (c!='%' && text.size()<limit && !(text.empty() && c==' ')) text+=c;
    }
    void join()
    {
        Ask a;
        a.kind=Ask::Join;
        a.index=wantedLobby;
        a.text=wanted.name;
        a.password=password;
        asks.push_back(std::move(a));
        password.clear();
        notice="Joining";
    }
    void pick(Purpose why) { purpose=why; go(Page::Setup); }
    void picked(const Segment& s)
    {
        if (purpose==Purpose::Practice) { ask(Ask::Practice); asks.back().segment=s; close(); return; }
        if (purpose==Purpose::Create) draft=s;
        else { ask(Ask::Choose); asks.back().segment=s; }
        while (!stack.empty() && page!=Page::Create && page!=Page::Lobby) back();
    }
    void change(int by,const MenuView& v)
    {
        if (page==Page::Setup)
        {
            const Field f=fields(v)[size_t(row)];
            if (f!=Field::Done) step(v,f,by);
        }
        else if (page==Page::Create && row==1) isPublic=!isPublic;
        else if (page==Page::Settings && row==2) ask(Ask::NextGhost);
        else if (page==Page::Settings && row==3) ask(Ask::ToggleHud);
    }
    void choose(const MenuView& v)
    {
        switch (page)
        {
            case Page::Main:
                if (row<2 && v.relay.empty()) { go(Page::Settings); row=1; startEdit(""); return; }
                if (row==0) { password.clear(); go(Page::Create); }
                else if (row==1) { ask(Ask::Browse); go(Page::Browse); }
                else if (row==2) ask(Ask::JoinCode);
                else if (row==3) { if (v.haveLastRoom) ask(Ask::Rejoin); }
                else if (row==4) pick(Purpose::Practice);
                else go(Page::Settings);
                break;
            case Page::Lobby:
                if (row==0) { if (v.haveSegment) ask(Ask::Ready); else notice="You do not have the save of this run."; }
                else if (row==1) { if (v.mayChoose) pick(Purpose::Room); }
                else if (row==2) { if (v.ready) ask(Ask::Go); else notice="Get ready first."; }
                else if (row==3) { if (v.results.empty()) notice="No race has started yet."; else go(Page::Results); }
                else if (row==4) ask(Ask::CopyCode);
                else if (row==5) go(Page::Settings);
                else ask(Ask::Leave);
                break;
            case Page::Create:
                if (row==0) startEdit(lobbyName);
                else if (row==1) isPublic=!isPublic;
                else if (row==2) { if (isPublic) startEdit(""); }
                else if (row==3) pick(Purpose::Create);
                else
                {
                    Ask a;
                    a.kind=Ask::Create;
                    a.text=lobbyName.empty() ? v.name+"'s lobby" : lobbyName;
                    a.listed=isPublic;
                    if (isPublic) a.password=password;
                    a.segment=draft;
                    asks.push_back(std::move(a));
                }
                break;
            case Page::Browse:
                if (size_t(row)>=v.lobbies.size()) { ask(Ask::Browse); break; }
                wantedLobby=row;
                wanted=v.lobbies[size_t(row)];
                password.clear();
                if (wanted.players>=8) notice="This lobby is full.";
                else if (wanted.locked) { go(Page::Password); startEdit(""); }
                else join();
                break;
            case Page::Password: if (row==0) startEdit(""); else if (password.empty()) { row=0; startEdit(""); } else join(); break;
            case Page::Setup:
            {
                const Field f=fields(v)[size_t(row)];
                if (f==Field::Done) picked(selected(v));
                else if (f==Field::Kind) step(v,f,1);
                else
                {
                    int at;
                    options(v,f,at);
                    choosing=f;
                    go(Page::Options);
                    row=at;
                }
                break;
            }
            case Page::Options: { const int at=row; back(); set(v,choosing,at); break; }
            case Page::Settings:
                if (row==0) startEdit(v.name);
                else if (row==1) startEdit(v.relay);
                else change(1,v);
                break;
            default: break;
        }
    }
};
}
