#undef NDEBUG
#include "Live.h"
#include "Library.h"
#include "Menu.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>

// LiveTests.exe                          checks that need no relay
// LiveTests.exe routes <folder>         lists the practice saves found there
// LiveTests.exe pack <folder>           makes a pack of each route folder in it
// LiveTests.exe <port> [udp|tcp|fallback] eight simulated runners against relay.py
// LiveTests.exe bot <code> <run.ghl> <name> <seconds>
//                                        joins a room, replays a recorded run on repeat and is always ready
using namespace ghost;
using namespace ghost::hl;
using State=topics::Client::State;

// A save as the game writes it, with one level in it.
static Bytes makeSave(const std::string& inside,size_t size)
{
    Bytes b;
    const auto put=[&](const void* data,size_t n) { b.insert(b.end(),static_cast<const BYTE*>(data),static_cast<const BYTE*>(data)+n); };
    const auto number=[&](int v,size_t n) { put(&v,n); };
    const char names[]="GameHeader\0mapCount\0mapName\0comment";
    const char map[32]="c1a4", comment[80]="#C1A4TITLE   00:02";
    put("JSAV",4);
    number(0x71,4); number(8+4*3+4+32+80+500,4); number(4,4); number(sizeof(names),4);
    put(names,sizeof(names));
    number(4,2); number(0,2); number(3,4);
    number(4,2); number(1,2); number(1,4);
    number(32,2); number(2,2); put(map,32);
    number(80,2); number(3,2); put(comment,80);
    b.insert(b.end(),500,BYTE(7));                              // global entities
    char file[260]{};
    strcpy_s(file,inside.c_str());
    put(file,260);
    number(int(size),4);
    DWORD noise=12345;
    for (size_t i=0;i<size;++i) { noise=noise*1664525+1013904223; b.push_back(BYTE(noise>>24)); }
    return b;
}

static topics::Code newCode(const std::string& relay)
{
    topics::Code code;
    assert(topics::parseRelay(relay,code) && lan::invite::random(code.secret.data(),32));
    return code;
}

static void testCode()
{
    for (const char* relay:{"relay.example.com:29571","203.0.113.5:29571","[2001:db8::1]:4000"})
    {
        const auto code=newCode(relay);
        const auto text=topics::pack(code);
        topics::Code copy;
        assert(topics::unpack("join me: "+text+"\r\n",copy) && copy.address==code.address && copy.port==code.port &&
            copy.secret==code.secret);
        std::string bad=text;
        bad[20]=bad[20]=='A' ? 'B' : 'A';
        assert(!topics::unpack(bad,copy) && !topics::unpack(text.substr(0,text.size()-3),copy) &&
            !topics::unpack(text+" "+text,copy) && !topics::unpack("GRT1-",copy) && !topics::unpack("",copy));
        const topics::Keys a(code.secret), b(newCode(relay).secret);
        assert(a.topic("x")!=a.topic("y") && a.topic("x")!=b.topic("x") && a.room!=b.room && a.token!=b.token);
    }
}

static void testTrack()
{
    Track track;
    Pose p;
    uint32_t epoch{};
    assert(!track.at(0,p,epoch));
    for (int i=0;i<=10;++i) track.add(5000+i*50+(i%3)*15,i*50,1,{{float(i*50),0,0},0,3});    // uneven arrival
    assert(track.at(5325,p,epoch) && std::abs(p.place.x-225)<3 && epoch==1);
    track.add(5600,540,2,{{9000,0,0},0,3});                     // loaded a save
    assert(track.at(5630,p,epoch) && p.place.x==500 && epoch==1);           // no glide across it
    assert(track.at(5700,p,epoch) && p.place.x==9000 && epoch==2);
    track.add(5700,530,2,{{1,0,0},0,3});                        // late
    track.add(5700,700,1,{{1,0,0},0,3});                        // from before the load
    assert(track.at(9000,p,epoch) && p.place.x==9000);
    track.add(9600,4540,2,{{9500,0,0},0,3});                    // silent for 4 seconds
    assert(track.at(8000,p,epoch) && p.place.x==9000);
}

static void testRace()
{
    using Others=std::vector<RaceStart::Other>;
    RaceStart a,b;                                              // IDs 1 and 2
    GoWire w{};
    assert(!a.tick(0,1,{{2,true}}) && !a.startsAt());
    a.setReady(true,0);
    assert(!a.tick(0,1,Others{}) && !a.startsAt());                     // alone
    assert(!a.tick(0,1,{{2,true},{3,false}}) && !a.startsAt());
    b.setReady(true,0);
    assert(!b.tick(0,2,{{1,true}}) && !b.startsAt());                   // the lowest ID announces
    assert(!a.tick(100,1,{{2,true}}) && a.startsAt()==5100 && a.announce(100,1,w));
    b.hear(w,150,2);
    assert(b.startsAt()==5100 && !b.announce(200,2,w));
    assert(!b.tick(5099,2,Others{}) && b.tick(5100,2,Others{}) && !b.ready() && !b.tick(5101,2,Others{}));

    // Backing out stops everyone. A delayed announcement does not revive it.
    b.setReady(true,0);
    GoWire cancel{};
    a.announce(200,1,w);
    b.hear(w,200,2);
    b.setReady(false,300);
    assert(!b.startsAt() && b.announce(300,2,cancel) && cancel.cancelled && a.hear(cancel,310,1) && !a.startsAt() && a.ready());
    b.setReady(true,400);
    b.hear(w,400,2);
    assert(!b.startsAt() && !b.news().empty());

    a.force();                                                  // does not wait for the third
    a.tick(1000,1,{{2,true},{3,false}});
    a.announce(1000,1,w);
    b.hear(w,1000,2);
    assert(a.startsAt()==6000 && b.startsAt()==6000);
    RaceStart c;
    c.hear(w,1000,3);
    c.setReady(true,1000);
    c.hear(w,1000,3);
    assert(!c.startsAt());                                      // not one of the racers
    b.setReady(false,5500);
    assert(b.startsAt() && b.ready());                          // too late
    GoWire other=w;                                             // two announcements: the lower ID wins
    other.client=2;
    other.start=6400;
    a.hear(other,1100,1);
    assert(a.startsAt()==6000);
    other.start=99999;
    b.hear(other,1100,2);
    assert(b.startsAt()==6000);
}

// A player whose game draws 100 frames a second on its own thread.
struct Sim
{
    RunnerName name{};
    Room room;
    Local local;
    float speed{};
    bool frozen{};
    int64_t last{};
    Sim(const topics::Code& code,const char* called,topics::Transport transport,const char* map)
        : name(named(called)), room(code,name,transport)
    {
        local.map=map;
        local.epoch=1;
        local.run=1;
        local.doing=Doing::Running;
    }
    static RunnerName named(const char* text) { RunnerName n; assert(cleanName(text,strlen(text),n)); return n; }
    void go(const char* map,float x) { local.map=map; local.pose.place.x=x; ++local.epoch; local.arrived=local.time; }
    void frame()
    {
        const int64_t now=Room::clock(), passed=last ? now-last : 0;
        last=now;
        if (frozen) return;
        local.pose.place.x+=speed*float(passed)/1000;
        local.time+=DWORD(passed);
        room.update(local);
    }
    const Runner* find(const char* who,std::vector<Runner>& all) const
    {
        all=room.runners();
        for (const auto& r:all) if (r.name==who) return &r;
        return nullptr;
    }
};
struct World
{
    std::vector<std::unique_ptr<Sim>> sims;
    void run(double seconds)
    {
        const auto end=Room::clock()+int64_t(seconds*1000);
        while (Room::clock()<end) { for (auto& s:sims) if (s) s->frame(); Sleep(10); }
    }
    bool until(double seconds,const std::function<bool()>& done)
    {
        const auto end=Room::clock()+int64_t(seconds*1000);
        while (!done()) { if (Room::clock()>=end) return false; run(.02); }
        return true;
    }
};

static void testRoom(const std::string& relay,topics::Transport transport,bool overTcp,bool restart)
{
    const auto code=newCode(relay);
    World w;
    const char* names[]={"Ann","Bob","Cat","Dan","Eve","Fay","Gus","Hal"};
    for (int i=0;i<8;++i)
    {
        w.sims.push_back(std::make_unique<Sim>(code,names[i],transport,i<6 ? "c1a0" : "c2a5"));
        w.sims[i]->local.pose.place={float(i*100),float(i),0};
    }
    auto sees=[&](int a,int b) {
        std::vector<Runner> all;
        const Runner* r=w.sims[a]->find(names[b],all);
        return r && r->visible;
    };
    auto runner=[&](int a,int b) {
        std::vector<Runner> all;
        const Runner* r=w.sims[a]->find(names[b],all);
        return r ? *r : Runner{};
    };
    // Everyone lists everyone, but ghosts appear only on their own map.
    assert(w.until(12,[&] {
        for (int a=0;a<8;++a) for (int b=0;b<8;++b)
            if (a!=b && (runner(a,b).name.empty() || sees(a,b)!=((a<6)==(b<6)))) return false;
        return true;
    }));
    for (auto& s:w.sims) assert(s->room.state()==State::Online && s->room.tcp()==overTcp);
    assert(runner(0,7).map=="c2a5" && runner(0,7).doing==Doing::Running && runner(0,7).ownRun);
    w.sims[7]->local.racing=true;
    w.sims[7]->local.foul=Foul::Cheats;
    assert(w.until(2,[&] { return runner(0,7).foul==Foul::Cheats && !runner(0,7).ownRun; }));

    // The ghost follows a runner closely, about 100 ms behind.
    w.sims[1]->speed=300;
    w.run(1);
    float worst=0;
    for (int i=0;i<40;++i)
    {
        w.run(.025);
        worst=(std::max)(worst,std::abs(w.sims[1]->local.pose.place.x-runner(0,1).pose.place.x));
    }
    assert(sees(0,1) && worst>5 && worst<90);
    assert(std::abs(int(runner(0,1).time)-int(w.sims[1]->local.time))<150);
    w.sims[1]->speed=0;

    // A quickload jumps, and never shows a position in between.
    w.sims[1]->go("c1a0",9000);
    bool jumped=false;
    for (int i=0;i<60 && !jumped;++i)
    {
        w.run(.01);
        const auto r=runner(0,1);
        assert(!r.visible || r.pose.place.x<2000 || r.pose.place.x==9000);
        jumped=r.visible && r.pose.place.x==9000;
    }
    assert(jumped);

    // Level change: gone from here, present there, with an arrival time.
    w.sims[1]->go("c2a5",-50);
    const auto changed=Room::clock();
    assert(w.until(2,[&] { return !sees(0,1) && sees(7,1); }));
    const auto took=Room::clock()-changed;
    assert(runner(7,1).pose.place.x==-50 && runner(0,1).arrivals.size()==2 &&
        runner(0,1).arrivals.at("c2a5")==w.sims[1]->local.arrived);

    // A frozen game is shown as loading, stays in place, and disturbs nobody.
    w.sims[0]->frozen=true;
    w.sims[2]->speed=100;
    w.run(6);
    assert(runner(3,0).doing==Doing::Loading && sees(3,0) && !runner(3,0).lost && sees(3,2) &&
        std::abs(runner(3,2).pose.place.x-w.sims[2]->local.pose.place.x)<30);
    // Someone arriving on that map sees the frozen runner at once.
    w.sims[7]->go("c1a0",0);
    assert(w.until(.6,[&] { return sees(7,0); }));
    w.sims[0]->frozen=false;
    assert(w.until(1,[&] { return runner(3,0).doing==Doing::Running; }));

    // A new run forgets the old arrivals.
    ++w.sims[2]->local.run;
    w.sims[2]->go("c1a0",0);
    w.sims[2]->local.time=w.sims[2]->local.arrived=0;
    assert(w.until(1,[&] { const auto r=runner(3,2); return r.arrivals.size()==1 && !r.arrivals.at("c1a0"); }));

    // Ready: everyone starts at the same moment, even with one game frozen.
    std::vector<int64_t> started(8);
    auto watch=[&](double seconds) {
        const auto end=Room::clock()+int64_t(seconds*1000);
        while (Room::clock()<end)
        {
            w.run(.001);
            for (int i=0;i<8;++i) if (w.sims[i]->room.takeStart()) started[i]=Room::clock();
        }
    };
    for (int i=0;i<7;++i) assert(w.sims[i]->room.ready(true));
    watch(.5);
    assert(runner(7,0).ready && w.sims[0]->room.countdown()<0);
    assert(w.sims[7]->room.ready(true));
    watch(.5);
    for (auto& s:w.sims) assert(s->room.countdown()>3500);
    w.sims[3]->room.ready(false);
    watch(.5);
    for (auto& s:w.sims) assert(s->room.countdown()<0);
    w.sims[5]->room.startNow();                                 // without Dan
    watch(.5);
    w.sims[6]->frozen=true;
    for (int i=0;i<8;++i) assert((w.sims[i]->room.countdown()>=0)==(i!=3));
    watch(5);
    w.sims[6]->frozen=false;
    int64_t early=INT64_MAX, late=0;
    for (int i=0;i<8;++i)
    {
        assert((started[i]!=0)==(i!=3) && !w.sims[i]->room.ready());
        if (i!=3) { early=(std::min)(early,started[i]); late=(std::max)(late,started[i]); }
    }
    assert(late-early<80);

    // The ninth is told the room is full, and gets the place of one who leaves.
    w.sims.push_back(std::make_unique<Sim>(code,"Ivy",transport,"c1a0"));
    assert(w.until(8,[&] { return w.sims[8]->room.state()==State::Full; }));
    w.sims[6].reset();
    assert(w.until(8,[&] { std::vector<Runner> all; return w.sims[0]->find("Ivy",all) && !w.sims[0]->find("Gus",all); }));

    // A public lobby with a password, found through the relay.
    auto lobbyCode=newCode(relay);
    Segment blast{"Beg No GEM","e20","c1a4","c2a1",1234};
    std::vector<topics::Listing> lobbies;
    // The relay limits how often one address may ask, so ask like a person would.
    int answers=0;
    const auto ask=[&] {
        w.run(.2);
        const bool answered=topics::browse(lobbyCode,transport,listedGame,lobbies);
        answers+=answered;
        return answered;
    };
    {
        Room host(lobbyCode,Sim::named("Jon"),transport,&blast,{"Friday race","secret"});
        const auto browse=[&] { return ask() && lobbies.size()==1; };
        assert(w.until(12,browse));
        auto lobby=lobbies[0];
        assert(!strcmp(lobby.header.name,"Friday race") && lobby.header.locked && lobby.players==1 &&
            !strcmp(lobby.segment,"c1a4 e20 to c2a1"));
        topics::Code joined=lobbyCode;
        joined.secret={};
        auto tampered=lobby;
        tampered.header.name[0]='X';
        assert(!topics::protect(lobby,joined.secret,"wrong",false) && !topics::protect(lobby,joined.secret,"",false) &&
            !topics::protect(tampered,joined.secret,"secret",false));
        joined.secret={};
        assert(topics::protect(lobby,joined.secret,"secret",false) && joined.secret==lobbyCode.secret);
        // The guest learns the segment and cannot change it while its owner is there.
        Room guest(joined,Sim::named("Kim"),transport);
        Local here;
        here.map="c1a0";
        const auto both=[&] { host.update(here); guest.update(here); return guest.segment().save=="e20" && !guest.mayChoose(); };
        assert(w.until(12,both) && guest.segment().id()==blast.id() && !guest.choose({}) && host.mayChoose());
        // The guest downloads the save. It is larger than any real one when packed.
        const Bytes save=makeSave("c1a4.HL1",700000);
        Digest sum{};
        digest(save.data(),save.size(),sum);
        blast.hash=shortHash(sum);
        assert(host.choose(blast));
        host.offer(blast.hash,save);
        assert(w.until(3,[&] { both(); return guest.segment().id()==blast.id(); }));
        Bytes arrived;
        uint64_t hash{};
        guest.fetchSave();
        const auto before=Room::clock();
        assert(w.until(20,[&] { both(); return guest.takeSave(hash,arrived); }) && hash==blast.hash && arrived==save && guest.progress()<0);
        printf("save of %zu KB arrived after %lld ms\n",save.size()/1000,Room::clock()-before);
        // One that would write outside the SAVE folder is refused.
        const Bytes evil=makeSave("..\\..\\x.HL1",5000);
        digest(evil.data(),evil.size(),sum);
        blast.hash=shortHash(sum);
        assert(host.choose(blast));
        host.offer(blast.hash,evil);
        assert(w.until(3,[&] { both(); return guest.segment().id()==blast.id(); }));
        guest.news();
        guest.fetchSave();
        std::string news;
        assert(w.until(8,[&] { both(); news=guest.news(); return !news.empty(); }) && news.find("refused")!=std::string::npos &&
            !guest.takeSave(hash,arrived));
        guest.ready(true);
        assert(guest.ready());
        Segment xen{"Beg No GEM","e79","c4a1","c4a2",99};
        assert(host.choose(xen) && w.until(2,[&] { both(); return guest.segment().save=="e79"; }) && !guest.ready());
        assert(w.until(3,[&] { both(); return browse() && !strcmp(lobbies[0].segment,"c4a1 e79 to c4a2"); }));
    }
    answers=0;
    const bool gone=w.until(3,[&] { return ask() && lobbies.empty(); });
    if (!gone) printf("the lobby is still listed: %d answers, %zu lobbies\n",answers,lobbies.size());
    assert(gone);

    // Another code is another room.
    Sim other(newCode(relay),"Zed",transport,"c1a0");
    for (int i=0;i<100;++i) { other.frame(); w.run(.01); }
    assert(other.room.runners().empty() && runner(0,7).name=="Hal");

    if (restart)
    {
        std::cout << "RESTART" << std::endl;                    // the script restarts the relay now
        std::string line;
        std::getline(std::cin,line);
        w.sims[7]->go("c1a0",777);
        assert(w.until(20,[&] { return sees(0,7) && runner(0,7).pose.place.x==777 && sees(7,0); }));
    }
    printf("Eight runners over %s passed: ghost within %.0f units at 300 units/s, level change shown after %lld ms, all starts seen within %lld ms (checked every 15)\n",
        !overTcp ? "UDP" : transport==lan::RelayConfig::tcpOnly ? "TCP" : "TCP after UDP failed",worst,took,late-early);
}

static void testSegments()
{
    Route r{"Test",{}};
    int n=0;
    for (const char* map:{"c1a2b","c1a4","c1a4","c1a4b","c1a4","c2a1","c2a1b"}) { SavePoint s; s.number=++n; s.name="e"+std::to_string(n); s.map=map; r.saves.push_back(s); }
    SavePoint extra;
    extra.name="x";
    extra.map="c1a4b";
    r.saves.push_back(extra);
    using List=std::vector<std::string>;
    // Chapters: a new game, then the first save of each chapter. Skipped ones are not offered.
    auto from=starts(Kind::Chapters,&r);
    assert(from.size()==4 && from[0].newGame() && from[1].map=="c1a2b" && from[2].map=="c1a4" && from[3].map=="c2a1");
    assert((finishes(Kind::Chapters,&r,from[0])==List{"chapter 4","chapter 6","chapter 7","chapter 18",""}));
    assert((finishes(Kind::Chapter,&r,from[2])==List{"chapter 7"} && finishes(Kind::Chapter,&r,from[3])==List{"chapter 18"}));
    from=starts(Kind::Maps,&r);
    assert(from.size()==9 && (finishes(Kind::Maps,&r,from[2])==List{"c1a4b","c2a1","c2a1b","c4a3",""}));
    assert((finishes(Kind::Maps,&r,from[4])==List{"c1a4","c2a1","c2a1b","c4a3",""}));
    assert((finishes(Kind::Maps,&r,from[8])==finishes(Kind::Maps,&r,from[4])));       // the extra save
    // Without any saves there is still a new game.
    assert(starts(Kind::Maps,nullptr).size()==1 && finishes(Kind::Chapters,nullptr,from[0]).front()=="chapter 3");
    // Any map of the chapter or of a later one counts, an earlier one does not.
    assert(reached("chapter 4","c1a2") && reached("chapter 4","c1a2b") && reached("chapter 7","c2a2") && !reached("chapter 4","c1a1f"));
    assert(reached("chapter 16","c4a2a") && !reached("chapter 16","c4a1") && reached("chapter 17","c4a1a") && !reached("chapter 2","crossfire"));
    assert(reached("c1a4b","c1a4b") && !reached("c1a4b","c1a4") && !reached("","c1a4"));
    Segment a{"R","e1","c1a4","c2a1",5}, b=a;
    b.finish="chapter 8";
    assert(a.id()!=b.id() && a.id()!=Segment{}.id() && Segment{}.title()=="Full run" && a.key()=="R e1 to c2a1" && a.title()=="c1a4 e1 to c2a1");
    assert(b.title()=="Blast Pit to On a Rail");
    b.map="c1a1"; b.finish="chapter 11";
    assert(b.shortTitle(31)=="Chapter 3 to chapter 11");
    Segment c;
    c.finish="chapter 4";
    assert(!c.fullGame() && c.newGame() && c.title()=="Anomalous Materials to Office Complex" && c.key()=="New game to chapter 4" && c.id()!=Segment{}.id());
    assert(!plainName("..\\x",20) && !plainName("a/b",20) && !plainName("..",20) && plainName("Int-Adv (x)",20));
}

static void testMenu()
{
    MenuView v;
    Route r{"Beg No GEM",{}};
    for (int i=1;i<=30;++i) { SavePoint s; s.number=i; s.name="e"+std::to_string(i); s.map=i<20 ? "c1a4" : "c2a1"; r.saves.push_back(s); }
    v.routes=std::make_shared<Routes::List>(Routes::List{r});
    v.name="Ann";
    Menu m;
    const auto press=[&](std::initializer_list<int> keys) {
        for (int k:keys) { assert(m.key(k,true,v,[] { return std::string("relay.example.com:29571\r\n"); })); m.key(k,false,v,nullptr); } };
    assert(!m.key('x',true,v,nullptr));
    m.open(v);
    assert(m.isOpen() && !m.key('w',false,v,nullptr) && !m.key('`',true,v,nullptr));     // releases and the console pass
    // Without a relay, creating a lobby leads to its address. Pasting works.
    press({Menu::Enter});
    m.key(Menu::Ctrl,true,v,nullptr);
    m.key('v',true,v,[] { return std::string("relay.example.com:29571\r\n"); });
    m.key(Menu::Ctrl,false,v,nullptr);
    press({Menu::Enter});
    auto asks=m.take();
    assert(asks.size()==1 && asks[0].kind==Ask::SetRelay && asks[0].text=="relay.example.com:29571");
    v.relay=asks[0].text;
    press({Menu::Escape,Menu::Enter,Menu::Enter});              // create, edit the name
    m.key(Menu::Shift,true,v,nullptr);
    m.key('r',true,v,nullptr);
    m.key(Menu::Shift,false,v,nullptr);
    press({'u','n',Menu::Enter,Menu::Down,Menu::Down,Menu::Enter,'p','w'});
    assert(m.screen(v).rows[2].value=="**_");
    press({Menu::Enter,Menu::Down,Menu::Enter});                             // the run
    assert(m.screen(v).rows.size()==2);                                      // a full run needs nothing else
    press({Menu::Right});
    assert(m.screen(v).rows.size()==4 && m.screen(v).rows[2].value=="< Anomalous Materials >");
    press({Menu::Down,Menu::Down,Menu::Right});
    assert(m.screen(v).rows[2].value=="< Blast Pit >" && m.screen(v).hint=="Ends on reaching Power Up.");
    press({Menu::Home,Menu::Right,Menu::Down,Menu::Down,Menu::Down});        // chapter to chapter keeps the start
    assert(m.screen(v).rows[2].value=="< Blast Pit >" && m.screen(v).rows[3].value=="< Power Up >");
    press({Menu::Right});
    assert(m.screen(v).rows[3].value=="< Nihilanth >");
    press({Menu::Home,Menu::Right,Menu::Down,Menu::Down,Menu::Enter});       // map to map, list of starts
    assert(m.screen(v).rows.size()==12 && m.screen(v).title=="Start" && m.screen(v).below==19);
    press({Menu::Down,Menu::Enter});
    assert(m.screen(v).rows[2].value.find("e2 ")!=std::string::npos && m.screen(v).rows[3].value=="< c2a1   Power Up >");
    press({Menu::End,Menu::Enter,Menu::Down,Menu::Enter});
    asks=m.take();
    assert(asks.size()==1 && asks[0].kind==Ask::Create && asks[0].text=="Run" && asks[0].password=="pw" && asks[0].listed &&
        asks[0].segment.save=="e2" && asks[0].segment.finish=="c2a1" && asks[0].segment.route=="Beg No GEM");
    // In a room.
    v.inRoom=true;
    m.roomChanged(v);
    press({Menu::Enter,Menu::Down,Menu::Enter});                // ready; only the owner opens the picker
    asks=m.take();
    assert(asks.size()==1 && asks[0].kind==Ask::Ready && m.screen(v).title=="Lobby   ");
    v.haveSegment=false;
    press({Menu::Home,Menu::Enter});
    asks=m.take();
    assert(asks.size()==1 && asks[0].kind==Ask::Download && m.screen(v).rows[0].label=="Download the save");
    press({Menu::Escape});
    assert(!m.isOpen());
    // Joining asks for the password of a locked lobby.
    v.inRoom=false;
    v.lobbies={{"Open","Full game",3,false},{"Locked","Xen",1,true},{"Full","",8,false}};
    m.open(v);
    press({Menu::Down,Menu::Enter,Menu::Enter,Menu::Down,Menu::Enter,'a',Menu::Enter});
    asks=m.take();
    assert(asks.size()==3 && asks[1].kind==Ask::Join && asks[1].index==0 && asks[2].index==1 && asks[2].password=="a");
    press({Menu::Escape,Menu::Down,Menu::Enter});
    assert(m.take().empty() && m.screen(v).notice=="This lobby is full.");
    assert(!m.key(Menu::F1,true,v,nullptr));
    press({Menu::F8});
    assert(!m.isOpen());
}

static void testLocalhost()
{
    topics::Code code;
    SOCKADDR_INET address{};
    assert(topics::parseRelay("localhost:29571",code) && topics::resolve(code,address));
    assert(address.si_family==AF_INET && address.Ipv4.sin_addr.s_addr==htonl(INADDR_LOOPBACK) && address.Ipv4.sin_port==htons(29571));
}

static void testPacks()
{
    const Bytes good=makeSave("c1a4.HL1",5000);
    SaveHead head;
    assert(readHead(good,head) && head.map=="c1a4" && head.time=="00:02" && head.count==1 && safeSave(good));
    for (const char* name:{"..\\..\\x.HL1","x.dll","a/b.HL1","c:x.HL1",".HL1","c1a4.HL4","c1a4.HL1 ","c1a4.HL1.exe"})
        assert(!safeSave(makeSave(name,10)));
    for (size_t cut:{size_t(1),size_t(4000),size_t(5100),size_t(5300),size_t(5700),good.size()-3}) { Bytes b=good; b.resize(good.size()-cut); assert(!safeSave(b)); }
    Bytes more=good;
    more.push_back(0);
    assert(!safeSave(more));
    // Damage must never crash the reader.
    for (size_t i=0;i<400;++i) for (BYTE v:{BYTE(0),BYTE(0x7f),BYTE(0xff)}) { Bytes b=good; b[i]=v; safeSave(b); }

    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH,temp);
    const std::wstring base=std::wstring(temp)+L"ghostrun-packs-"+std::to_wstring(GetCurrentProcessId());
    const std::wstring list=base+L"\\GhostRunSegments", folder=list+L"\\My route", pack=list+L"\\My route.grpack";
    for (const auto& d:{base,list,folder}) CreateDirectoryW(d.c_str(),nullptr);
    const Bytes second=makeSave("c1a4b.HL1",90000);
    assert(writeFile(folder+L"\\e2.sav",second) && writeFile(folder+L"\\e1.sav",good) && writeFile(folder+L"\\extra.sav",good));
    assert(Routes::makePacks(list).front()=="My route.grpack made, 3 saves");
    auto found=Routes::scan(list);
    assert(found.size()==1 && !found[0].pack);                  // the folder wins
    for (const wchar_t* f:{L"\\e1.sav",L"\\e2.sav",L"\\extra.sav"}) DeleteFileW((folder+f).c_str());
    RemoveDirectoryW(folder.c_str());
    found=Routes::scan(list);
    assert(found.size()==1 && found[0].pack && found[0].name=="My route" && found[0].saves.size()==3);
    const auto& s=found[0].saves;
    Bytes back;
    Digest sum{};
    assert(s[1].name=="e2" && s[1].number==2 && s[2].name=="extra" && s[1].map=="c1a4" && loadSave(s[1],back) && back==second);
    assert(digest(second.data(),second.size(),sum) && hashSave(s[1])==shortHash(sum));
    // A damaged list is refused, and so is a damaged save.
    Bytes file;
    assert(readFile(pack,0,0,file));
    for (size_t at:{size_t(20),size_t(100)}) { Bytes b=file; b[at]^=1; assert(writeFile(pack,b) && Routes::scan(list).empty()); }
    Bytes b=file;
    b[size_t(s[1].offset)+s[1].packed/2]^=1;
    assert(writeFile(pack,b) && Routes::scan(list).size()==1 && !loadSave(s[1],back) && loadSave(s[0],back));
    DeleteFileW(pack.c_str());
    RemoveDirectoryW(list.c_str());
    RemoveDirectoryW(base.c_str());
}

static int routes(const wchar_t* folder)
{
    for (const auto& r:Routes::scan(folder))
    {
        size_t usable=0;
        for (const auto& s:r.saves) { Bytes data; usable+=loadSave(s,data) && safeSave(data); }
        printf("== %s, %zu saves, %zu usable%s\n",r.name.c_str(),r.saves.size(),usable,r.pack ? ", pack" : "");
        for (size_t i=0;i<r.saves.size();++i)
            printf("%-9s %-24s %-6s %s\n",r.saves[i].name.c_str(),chapter(r.saves[i].map),r.saves[i].map.c_str(),r.saves[i].time.c_str());
        for (const Segment& start:starts(Kind::Chapters,&r))
        {
            Segment s=start;
            s.finish=finishes(Kind::Chapter,&r,s).front();
            printf("   %-5s %s\n",s.newGame() ? "new" : s.save.c_str(),s.title().c_str());
        }
    }
    return 0;
}

static int bot(int count,char** values)
{
    topics::Code code;
    RunnerName name{};
    if (count<6 || !topics::unpack(values[2],code) || !cleanName(values[4],strlen(values[4]),name))
    { printf("bot <code> <run.ghl> <name> <seconds>\n"); return 1; }
    std::ifstream file(values[3],std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(file)),{});
    Run run;
    if (!run.decode(reinterpret_cast<const BYTE*>(data.data()),data.size())) { printf("cannot read the run\n"); return 1; }
    Room room(code,name,lan::RelayConfig::automatic);
    const auto end=Room::clock()+int64_t(atoi(values[5]))*1000;
    Local local;
    auto began=Room::clock();
    local.run=local.epoch=1;
    for (;Room::clock()<end;Sleep(10))
    {
        room.ready(true);                       // always up for a race
        if (room.takeStart()) { began=Room::clock(); ++local.run; ++local.epoch; printf("GO\n"); }
        DWORD now=DWORD(Room::clock()-began);
        std::string map;
        Pose pose;
        if (!run.at(now,map,pose)) { began=Room::clock(); ++local.run; ++local.epoch; now=0; run.at(0,map,pose); }
        if (map!=local.map) ++local.epoch;
        local.map=map;
        local.pose=pose;
        local.time=now;
        local.doing=Doing::Running;
        run.arrival(map,local.arrived);
        room.update(local);
        static int64_t told;
        if (Room::clock()-told<2000) continue;
        told=Room::clock();
        printf("%s at %s, state %d, sees:",name.data(),map.c_str(),int(room.state()));
        for (const auto& r:room.runners())
            printf(" [%s %s doing %d run %lu%s at %.0f %.0f %.0f]",r.name.c_str(),r.map.c_str(),int(r.doing),r.time,
                r.visible ? "" : " hidden",r.pose.place.x,r.pose.place.y,r.pose.place.z);
        printf("\n");
        fflush(stdout);
    }
    return 0;
}

int main(int count,char** values)
{
    if (count>1 && !strcmp(values[1],"bot")) return bot(count,values);
    if (count>2 && !strcmp(values[1],"routes")) return routes(std::wstring(values[2],values[2]+strlen(values[2])).c_str());
    if (count>2 && !strcmp(values[1],"pack"))
    {
        for (const auto& line:Routes::makePacks(std::wstring(values[2],values[2]+strlen(values[2])))) puts(line.c_str());
        return 0;
    }
    testLocalhost();
    testPacks();
    testSegments();
    testMenu();
    testCode();
    testTrack();
    testRace();
    if (count<2) { printf("Live runner tests passed\n"); return 0; }
    const std::string mode=count>2 ? values[2] : "udp";
    testRoom(std::string("127.0.0.1:")+values[1],
        mode=="tcp" ? lan::RelayConfig::tcpOnly : lan::RelayConfig::automatic,mode!="udp",mode=="udp");
}
