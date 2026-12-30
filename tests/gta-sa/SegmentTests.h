#pragma once
#include "Pack.h"
#include "Menu.h"
#include "RaceList.h"
#include "RaceLaunch.h"
#include <cassert>
#include <string>
#include <iostream>
#include <filesystem>
#include <fstream>

inline void testOrderMenu()
{
    using namespace ghost;
    using M=SegmentMenu;
    M host;
    MainMenu ui;
    MenuContext context{};
    DWORD now=1000;
    // Physical keys through the full F6 fallback menu.
    auto key=[&](unsigned k) {
        now+=1000;
        host.update(ui.update(k&~unsigned(KeyShift),k,now,context,host),0,false,{});
        assert(host.draft.valid());
    };
    key(KeyMenu);
    assert(ui.page==MainMenu::Main && ui.focused()==MainMenu::Join);
    for (int i=0;i<3;++i) key(KeyDown);
    assert(ui.focused()==MainMenu::SetupItem);
    key(KeyEnter);
    assert(ui.page==MainMenu::Setup && host.visible && host.field==1);
    key(KeyDown);
    key(KeyDown);
    assert(host.field==M::orderField);
    key(KeyEnter);
    assert(host.editingOrder && !host.draft.order.count);
    key(KeyDown);
    key(KeyDelete);
    assert((host.draft.order==StoryOrder{3,{2,4,5}}));
    key(KeyEnter);
    assert(ui.grabbed);
    key(KeyDown);
    key(KeyEnter);
    assert(!ui.grabbed);
    assert((host.draft.order==StoryOrder{3,{2,5,4}}) && strstr(host.orderWarning(),"prerequisites"));
    key(KeyInsert);
    assert((host.draft.order==StoryOrder{4,{2,5,4,6}}));
    key(KeyLeft);
    assert((host.draft.order==StoryOrder{4,{2,5,4,3}}));
    key(KeyBack);
    assert(!host.editingOrder && host.visible && host.field==M::orderField);
    key(KeyDelete);
    assert(!host.draft.order.count);
    host.draft={41,41,0,Story};
    key(KeyEnter);
    assert(host.editingOrder);
    key(KeyInsert);
    // Insert adds Mountain Cloud Boys after Jizzy.
    assert((host.draft.order==StoryOrder{2,{48,49}}) && host.step==1);
    key(KeyLeft);
    assert(host.draft.order.ids[1]==47 && strstr(host.orderWarning(),"already"));
    const auto savedSplits=StoryOrder::range(2,86).count;
    for (unsigned i=2;i<savedSplits;++i) key(KeyInsert);
    const auto full=host.draft;
    assert(full.order.count==savedSplits);
    key(KeyInsert);
    key(KeyRight|KeyShift);
    assert(host.draft==full);
    key(KeyUp|KeyShift);
    assert(host.step==int(savedSplits)-11);
    host.update(M::Remove,0,true,{});
    assert(host.draft==full);
    key(KeyBack);
    key(KeyUp);
    key(KeyUp);
    assert(host.field==0);
    key(KeyRight);
    assert(host.draft.dlcMissions() && !host.draft.order.count);
    key(KeyRight);
    assert(host.draft.activity==Taxi && !host.draft.order.count);
    key(KeyDown);
    key(KeyDown);
    assert(host.field!=M::orderField);
    key(KeyBack);
    assert(ui.page==MainMenu::Main && !host.visible && !host.editingOrder);
    key(KeyMenu);
    assert(!ui.open());

    M guest;
    guest.update(M::Menu,1,false,full);
    guest.update(M::Order,1,false,full);
    guest.update(M::Down|M::Fast,1,false,full);
    guest.update(M::Remove|M::Ctrl,1,false,full);
    guest.update(M::Right,1,false,full);
    assert(guest.step==10 && guest.editingOrder && guest.draft==full);
    auto changed=full;
    std::swap(changed.order.ids[0],changed.order.ids[1]);
    guest.confirmed=true;
    guest.update(0,1,false,changed);
    assert(!guest.confirmed && !guest.editingOrder && guest.selected==changed);
    puts("Story order editor and guest review passed");
}

// Race tournaments: catalogue, race list
// encoding, per-leg routes, the list editor and setup identity.
inline void testTournaments()
{
    using namespace ghost;
    namespace t=tournament;
    t::Preview art{};
    for (int id=0;id<t::courseCount;++id)
    {
        assert(t::course(id) && t::course(id)->id==id && t::preview(id,art));
        assert(art.dictionary[6]=='1'+id/6 && art.texture[4]=='0'+id/10 && art.texture[5]=='0'+id%10);
        // Air races are the airport venue. The legacy goal names the same race.
        assert(t::air(id)==(t::course(id)->venue==t::Airport));
        if (const int legacy=t::course(id)->legacy; legacy>=0)
        {
            const auto& event=raceEvents[legacy];
            assert(!strncmp(event.title,t::course(id)->name,strlen(t::course(id)->name)));
            assert(event.flag==2300+id && tournamentStep(id)->flag==event.flag);
        }
        assert(!strcmp(tournamentStep(id)->title,t::course(id)->name));
    }
    assert(t::course(0)->legacy<0 && t::course(7)->legacy<0 && t::course(8)->legacy<0);
    assert(!t::course(-1) && !t::course(25) && !t::preview(25,art) && !tournamentStep(26));
    // Venue boundaries differ from dictionary boundaries.
    assert(t::preview(5,art) && !strcmp(art.dictionary,"LD_RCE1") && !strcmp(art.texture,"race05"));
    assert(t::preview(6,art) && !strcmp(art.dictionary,"LD_RCE2"));
    assert(t::preview(23,art) && !strcmp(art.dictionary,"LD_RCE4"));
    assert(t::preview(24,art) && !strcmp(art.dictionary,"LD_RCE5") && !strcmp(art.texture,"race24"));
    assert(t::cycle(24,1,false)==0 && t::cycle(0,-1,false)==24);
    assert(t::cycle(3,1,true)==9 && t::cycle(3,-1,true)==0 && t::cycle(0,-1,true)==19 && t::cycle(19,1,true)==0);
    char text[48]{};
    t::label(16,text);
    assert(!strcmp(text,"LV   Dam Rider"));

    // IDs travel as n + 1 so zero stays padding.
    const auto plan=Segment::tournamentFrom(Segment{2,1},Segment::playlist({0,24}));
    assert(plan.valid() && plan.legs()==2 && plan.leg(0)==0 && plan.leg(1)==24 && plan.leg(2)==-1);
    assert(plan.order.ids[0]==1 && plan.order.ids[1]==25 && !plan.order.ids[2]);
    assert(!plan.newGame() && !startsNewGame(Tournament) && !plan.story().count && plan.ordered());
    auto custom=plan;
    custom.source=3;
    custom.hash[0]=1;
    assert(custom.valid());
    StoryOrder full;
    for (auto& id:full.ids) if (full.count<t::maxLegs) id=2, ++full.count;
    assert(Segment::tournamentFrom(Segment{2,1},full).valid());
    auto bad=Segment::tournamentFrom(Segment{2,1},full);
    bad.order.ids[25]=2; bad.order.count=26;
    assert(!bad.valid());
    for (auto mutate:{+[](Segment& s){ s.order.ids[1]=0; },+[](Segment& s){ s.order.ids[1]=26; },
                      +[](Segment& s){ s.order.ids[2]=1; },+[](Segment& s){ s.order={}; },
                      +[](Segment& s){ s.last=2; },+[](Segment& s){ s.satchel=1; },
                      +[](Segment& s){ s.first=1; },+[](Segment& s){ s.activity=Story; },
                      +[](Segment& s){ s.activity=RaceWin; }})
    {
        auto broken=plan;
        mutate(broken);
        assert(!broken.valid());
    }

    // One step per leg, no manual finish, and no finish from the first-win
    // global or a pass key until phase 1 verifies a per-attempt event.
    const Route first(plan,0), last(plan,1), beyond(plan,2), whole(plan);
    assert(first.count==1 && first.event==tournamentStep(0) && first.steps[0]==first.event);
    assert(last.event->flag==2324 && !beyond.count && whole.event==first.event);
    assert(first.autoFinish && !first.allowsManual() && !first.showSplits());
    MissionTracker tracker;
    tracker.begin(1,plan,first);
    tracker.ingest(first,{"",true,{},0},10);
    tracker.ingest(first,{"RACE00",false,{},1},20);
    assert(!tracker.current().completed && tracker.current().failures==1);

    // Setup identity covers the list and its order.
    const auto swapped=Segment::tournamentFrom(Segment{2,1},Segment::playlist({24,0}));
    assert(lan::setupId(plan)!=lan::setupId(swapped) && lan::setupId(plan)==lan::setupId(plan));
    assert(lan::setupId(plan)!=lan::setupId(Segment::tournamentFrom(Segment{2,1},Segment::playlist({0,24,24}))));

    // The host only sees the mode with the development switch.
    using M=SegmentMenu;
    tournamentsEnabled=false;
    M host;
    host.update(M::Menu,0,false,{});
    host.field=0;
    host.update(M::Left,0,false,{});
    assert(host.draft.activity==Challenges && host.draft.valid() && !host.draft.newGame());
    assert(host.draft.last==challenge::BMX && !host.hidden(2) && host.hidden(1));
    const auto bmx=host.draft;
    for (BYTE invalid:{BYTE(0),BYTE(challenge::ChiliadCustom+1)})
    {
        auto invalidChallenge=bmx;
        invalidChallenge.last=invalid;
        assert(!invalidChallenge.valid() && !Route(invalidChallenge).count && !challenge::event(invalid));
    }
    host.field=2;
    host.update(M::Right,0,false,{});
    assert(host.draft.last==challenge::NRG && lan::setupId(bmx)!=lan::setupId(host.draft));
    host.update(M::Right|M::Fast,0,false,{});
    const auto hill=host.draft;
    assert(hill.customChiliad() && hill.valid() && hill.order.count==3 && !hill.legs());
    assert(!host.skipped(2) && !host.skipped(M::orderField));
    for (auto list:{StoryOrder{},Segment::playlist({0,0}),Segment::playlist({0,3}),
                   Segment::playlist({0,1,2,0})})
    {
        auto invalid=hill;
        invalid.order=list;
        assert(!invalid.valid() && !Route(invalid).count);
    }
    host.field=M::orderField;
    host.update(M::Order,0,false,{});
    host.update(M::Left,0,false,{});
    assert(host.draft.order==Segment::playlist({2,1,0}) && lan::setupId(hill)!=lan::setupId(host.draft));
    host.update(M::Down|M::Ctrl,0,false,{});
    assert(host.draft.order==Segment::playlist({1,2,0}));
    host.update(M::Remove|M::Ctrl,0,false,{});
    assert(host.draft.valid() && host.draft.order==Segment::playlist({2}));
    host.update(M::Insert,0,false,{});
    assert(host.draft.valid() && host.draft.order==Segment::playlist({2,0}));
    host.update(M::Order,0,false,{});
    host.field=2;
    host.update(M::Left,0,false,{});
    assert(host.draft.last==challenge::ChiliadSeries && !host.draft.order.count && host.draft.valid());
    host.field=0;
    host.update(M::Left,0,false,{});
    assert(host.draft.activity==AllHotdogs && host.draft.newGame() && host.draft.last==20);
    tournamentsEnabled=true;
    host={};
    host.update(M::Menu,0,false,{});
    host.field=0;
    host.update(M::Left,0,false,{});
    assert(host.draft.activity==Tournament && host.draft.valid() && host.draft.legs()==1 && host.draft.leg(0)==1);
    assert(host.hidden(1) && host.hidden(2) && !host.hidden(M::orderField) && host.hasOrder());
    // Outside the editor, Delete never clears a race list.
    host.field=M::orderField;
    host.update(M::Remove,0,false,{});
    assert(host.draft.legs()==1);
    auto key=[&](unsigned k) { host.update(k,0,false,{}); assert(host.draft.valid()); };
    key(M::Order);
    assert(host.editingOrder);
    key(M::Right);
    assert(host.draft.leg(0)==2);
    key(M::Insert);
    key(M::Right|M::Fast);
    assert(host.draft.legs()==2 && host.step==1 && host.draft.leg(1)==9);
    key(M::Up|M::Ctrl);
    assert(host.draft.leg(0)==9 && host.draft.leg(1)==2 && !host.step);
    key(M::Left|M::Fast);
    assert(host.draft.leg(0)==0);
    key(M::Left|M::Fast);
    assert(host.draft.leg(0)==19);
    for (int i=0;i<30;++i) key(M::Insert);
    assert(host.draft.legs()==t::maxLegs && host.step==23);
    key(M::Remove);
    assert(host.draft.legs()==24 && host.step==23);
    key(M::Remove|M::Ctrl);
    assert(host.draft.legs()==1 && host.draft.leg(0)==2 && !host.step);
    key(M::Remove);
    assert(host.draft.legs()==1);
    key(M::Order);
    assert(!host.editingOrder && host.field==M::orderField);
    const auto shared=host.draft;
    // Leaving the mode clears the list, even once it is disabled again.
    tournamentsEnabled=false;
    host.field=0;
    key(M::Right);
    assert(host.draft.activity==Story && !host.draft.order.count && host.draft.last==host.draft.first);

    // A guest reviews the host's list but cannot change it.
    M guest;
    guest.update(M::Menu,1,false,shared);
    assert(guest.draft==shared && guest.field==M::orderField && !guest.hidden(guest.field));
    guest.update(M::Order,1,false,shared);
    guest.update(M::Right,1,false,shared);
    guest.update(M::Insert,1,false,shared);
    guest.update(M::Remove|M::Ctrl,1,false,shared);
    assert(guest.editingOrder && guest.draft==shared);
    puts("Race tournament catalogue, lists and editor passed");
}

// Race tournaments phase 4: advance exactly once after everyone finishes.
inline void testCourseLauncher()
{
    using namespace ghost;
    using L=tournament::CourseLauncher;
    L launcher;
    // Whirly Bird Waypoint (23) at the LV Airport marker.
    L::Input in{23,1000,true,true,0,1,0,false,-1,3,22};
    auto act=launcher.step(in);
    assert(act.place && act.where.x==tournament::markers[3].x && act.where.z>tournament::markers[3].z);
    assert(launcher.current()==L::Placed && launcher.stageChanged());
    // TRACE starts CPRACE with the menu: select, settle, then press.
    in.now=1500; in.cprace=true; in.state=1;
    act=launcher.step(in);
    assert(launcher.current()==L::Menu && act.select==23 && act.neutral && !act.press);
    in.now=1900; in.selected=23;
    assert(launcher.step(in).press);
    in.now=2100;
    assert(!launcher.step(in).press);
    // Accepted with our course: done, the grid arms on the countdown.
    in.state=2;
    act=launcher.step(in);
    assert(launcher.current()==L::Accepted && act.select<0 && !act.failed && !launcher.started(in));
    in.cprace=false;
    assert(!launcher.step(in).failed && launcher.current()==L::Waiting);
    in.cprace=true;
    in.state=8;
    assert(!launcher.step(in).failed && launcher.started(in));
    // Armed: Live stops asking.
    in.course=-1;
    launcher.step(in);
    assert(!launcher.active());

    // No placement in a vehicle, while TRACE is busy, or without markers.
    L other;
    L::Input car{4,0,true,false,0,1,0,false,-1,0,4};
    assert(!other.step(car).place && other.current()==L::Waiting && other.status());
    car.onFoot=true; car.busy=1;
    assert(!other.step(car).place);
    car.busy=0; car.gate=0;
    assert(other.step(car).failed && other.current()==L::Failed);
    assert(!other.step(car).failed);

    // A marker that never opens is retried, then fails.
    L stuck;
    L::Input still{19,0,true,true,0,1,0,false,-1,3,19};
    unsigned places{};
    const char* failed{};
    for (DWORD t=0;t<30000 && !failed;t+=100)
    {
        still.now=t;
        auto a=stuck.step(still);
        places+=a.place;
        failed=a.failed;
    }
    assert(places==L::maxPlacements && failed);
    stuck.resetForRetry();
    still.gate=0; // First visible frame before fade, marker globals not ready.
    assert(!stuck.step(still).failed);
    still.world=false;
    assert(!stuck.step(still).place);
    still.world=true;
    assert(!stuck.step(still).failed);
    still.gate=1;
    assert(stuck.step(still).place);

    // A runner who walked in is taken over; a wrong race fails.
    L walked;
    L::Input menu{20,0,true,true,0,1,1,true,1,3,24};
    act=walked.step(menu);
    assert(walked.current()==L::Menu);
    menu.state=2;
    assert(walked.step(menu).failed);
    // The menu never accepting fails after the presses run out.
    L deaf;
    L::Input open{20,0,true,true,0,1,1,true,1,3,20};
    deaf.step(open);
    failed=nullptr;
    for (open.now=0;open.now<10000 && !failed;open.now+=16)
        if ((failed=deaf.step(open).failed)) break;
    assert(failed);
    // Another venue's menu is not ours.
    L venue;
    L::Input sf{20,0,true,true,0,1,0,false,-1,3,20};
    venue.step(sf);
    sf.cprace=true; sf.state=1; sf.group=1;
    assert(venue.step(sf).failed);
}

inline void testRaceListReferee()
{
    using namespace ghost;
    using D=RaceListReferee::Decision;
    using P=RaceProgress<maxProgress>;
    const P done{1200,1,0,0}, slower{1500,1,0,0}, open{0,0,1,0}, manual{900,1,0,0,1};
    RaceListReferee r;
    r.begin(0b0111,3);
    assert(r.active() && r.leg()==1 && r.waiting()==3 && r.decide()==D::None);
    // Nothing counts before the leg's race epoch is known.
    assert(!r.accept(0,10,1,done,1));
    r.race(1,10);
    assert(!r.accept(0,9,1,done,1) && !r.accept(0,10,2,done,1) && !r.accept(3,10,1,done,1));
    assert(!r.accept(0,10,1,open,1) && !r.accept(0,10,1,manual,1) && !r.accept(0,10,1,done,0));
    assert(r.accept(0,10,1,done,1) && !r.accept(0,10,1,slower,1));
    assert(r.time(1,0)==1201 && r.decide()==D::None && r.waiting()==2);
    assert(r.accept(1,10,1,slower,1) && r.decide()==D::None);
    assert(r.accept(2,10,1,done,1));
    assert(r.decide()==D::Advance && r.decide()==D::None && r.sealed());
    assert(!r.accept(2,10,1,slower,1));
    assert(r.next() && r.leg()==2 && !r.next());
    // Replayed finishes from leg 1 never count for leg 2.
    r.race(2,11);
    assert(!r.accept(0,10,1,done,1) && !r.accept(0,10,2,done,1));
    assert(r.accept(0,11,2,done,1));
    // A local retry keeps the epoch and the others' finishes.
    r.race(2,11);
    assert(r.finished()==1);
    // A host Reset starts the leg over for everyone.
    r.race(2,12);
    assert(!r.finished() && !r.time(2,0) && r.time(1,0)==1201);
    for (int i=0;i<3;++i) assert(r.accept(i,12,2,i==1 ? slower : done,1));
    assert(r.decide()==D::Advance && r.next() && r.leg()==3);
    r.race(3,13);
    for (int i=0;i<2;++i) assert(r.accept(i,13,3,done,1));
    assert(r.decide()==D::None && r.waiting()==1);
    assert(r.accept(2,13,3,done,1));
    // The final leg completes and never wraps to the first.
    assert(r.decide()==D::Complete && !r.next() && r.leg()==3 && r.decide()==D::None);
    unsigned count{};
    assert(r.total(1,count)==1500+1500+1200 && count==3);

    P dnf{};
    dnf.dnf=1;
    r.begin(0b11,2);
    r.race(1,14);
    assert(r.accept(1,14,1,dnf,1) && !r.accept(1,14,1,done,1));
    assert(!r.time(1,1) && !r.finished() && r.waiting()==1 && r.decide()==D::None);
    assert(r.accept(0,14,1,done,1) && r.decide()==D::Advance && r.next());
    r.race(2,15);
    assert(r.waiting()==2 && r.accept(1,15,2,done,1) && !r.accept(1,15,2,dnf,1));
    assert(r.total(1,count)==1200 && count==1);

    // Stop keeps partial times and refuses later reports.
    r.begin(0b11,2);
    r.race(1,20);
    assert(r.accept(0,20,1,done,1));
    r.stop();
    assert(!r.accept(1,20,1,done,1) && r.decide()==D::None && r.total(0,count)==1200 && count==1);
    // A guest follows the host's leg even after missing a final report.
    RaceListReferee guest;
    guest.begin(0b11,2);
    guest.race(1,30);
    guest.follow(2);
    assert(guest.leg()==2 && !guest.finished() && !guest.epoch());
    guest.follow(3);
    assert(guest.leg()==2);
    puts("Race list advances once, seals legs and keeps times passed");
}

inline void testPracticeStarts()
{
    using namespace ghost;
    using M=SegmentMenu;
    M m;
    m.update(M::Menu,0,false,{});
    packs::refresh(nullptr,m);
    auto check=[&](Practice wanted) {
        assert(m.draft.valid() && m.packed() && m.packed()->practice==wanted);
        auto plan=m.draft;
        share::Publication files;
        assert(packs::prepare(m.packed(),plan,files)==saves::Result::Loaded);
        assert(files.data.size()==saves::size);
        if (plan.activity==RaceWin)
        {
            assert(plan.legs()==unsigned(raceGoalCourse(plan.last)>=0) && plan.leg(1)==-1);
            if (raceGoalCourse(plan.last)>=0)
            {
                const auto* course=tournament::course(plan.leg(0));
                assert(course && course->legacy==plan.last-2);
                assert(Route(plan).event==raceEvent(plan.last));
                plan.source=5;
                assert(!plan.legs());
                plan.source=packSource;
                plan.hash[0]^=1;
                assert(!plan.legs());
            }
        }
        auto global=[&](int n) {
            int value{};
            memcpy(&value,files.data.data()+326+4*n,sizeof(value));
            return value;
        };
        if (wanted==Practice::Race)
        {
            assert(global(1398)==1 && !global(409));
            const auto start=tournament::practiceStart(plan);
            int marker=0;
            if (plan.activity==Trucking)
            {
                marker=2373;
                assert(start.truckLevel==1 && !global(8159) && m.truckLevels());
                auto level=m;
                level.field=1;
                level.update(M::Left,0,false,{});
                assert(level.draft.settings.truckOffset==7 && level.draft.valid());
                level.field=2;
                level.update(M::Right,0,false,{});
                assert(level.draft.last==1);
                level.draft.last=2;
                assert(!level.draft.valid());
                level.draft.last=1;
                level.field=0;
                level.update(M::Right,0,false,{});
                assert(level.draft.activity==Courier && !level.draft.settings.truckOffset);
            }
            if (plan.activity==RaceWin && plan.last>=24)
            {
                marker=plan.last==24 ? 1748 : plan.last==27 ? 1745 : 1742;
                assert(start.weekday==(plan.last==25 ? 2 : plan.last==26 ? 3 : 0));
                assert(start.skill==(plan.last==24 ? 160 : plan.last==25 ? 229 : 0));
            }
            if (marker)
            {
                tournament::Marker pos{};
                memcpy(&pos,files.data.data()+326+4*marker,sizeof(pos));
                assert(start.available() && std::abs(pos.x-start.where.x)<3 &&
                    std::abs(pos.y-start.where.y)<3 && std::abs(pos.z-start.where.z)<1.1f);
                plan.source=1;
                assert(!tournament::practiceStart(plan).available());
            }
        }
        if (courier(plan.activity))
        {
            assert(practiceSave(plan.hash)==wanted && strstr(m.packLabel(),goals[plan.activity].name));
            assert(!global(1992) && !global(1993) && !global(1994));
            assert(!tournament::practiceStart(plan).available());
            assert(!tournament::practiceStart(plan,true).available());
        }
        if (wanted==Practice::Chiliad) assert(global(1799)==1 && !global(1398));
    };
    tournamentsEnabled=true;
    m.field=0;
    m.update(M::Left,0,false,{});
    assert(m.tournament());
    check(Practice::Race);
    m.update(M::Left,0,false,{});
    check(Practice::BMX);
    m.setGoal(challenge::NRG);
    check(Practice::NRG);
    for (auto goal:{challenge::Chiliad,challenge::ChiliadSeries,challenge::ChiliadCustom})
    {
        m.setGoal(goal);
        check(Practice::Chiliad);
    }
    m.update(M::Right,0,false,{});
    m.update(M::Right,0,false,{});
    assert(!m.draft.activity && !m.draft.source && m.choice==-1);
    tournamentsEnabled=false;
    for (int i=0;i<=RaceWin;++i)
    {
        m.update(M::Right,0,false,{});
        if (courier(m.draft.activity) || m.draft.activity==Trucking)
        {
            assert(!m.draft.newGame() && (!courier(m.draft.activity) || m.draft.last==4));
            const auto city=m.draft.activity;
            check(city==Courier ? Practice::CourierLS : city==CourierSF ? Practice::CourierSF :
                city==CourierLV ? Practice::CourierLV : Practice::Race);
        }
    }
    assert(m.draft.activity==RaceWin);
    check(Practice::Race);
    for (int goal=2;goal<=23;++goal)
    {
        m.setGoal(goal);
        check(Practice::Race);
    }
    for (int goal=24;goal<=27;++goal)
    {
        m.setGoal(goal);
        check(Practice::Race);
        assert(raceGoalCourse(m.draft.last)==-1);
    }
    m.setGoal(2);
    m.setGoal(29);
    assert(m.draft.schoolStart() && !m.draft.source);
    m.draft.source=5;
    m.setGoal(2);
    assert(m.draft.source==5);
    m.packs=std::make_shared<PackList>(1);
    m.draft.source=packSource;
    m.choice=0;
    m.setGoal(23);
    assert(m.choice==0 && m.packed());
    m.draft.source=0;
    m.setGoal(2);
    assert(m.draft.source==packSource && !m.packed() && strstr(m.packLabel(),"RaceStarts"));
    puts("Tournament, street, air, challenge and three courier save selections passed");
}

inline void testSegments()
{
    testPracticeStarts();
    testRaceListReferee();
    testCourseLauncher();
    testOrderMenu();
    testTournaments();
    using namespace ghost;
    using namespace ghost::saves;
    SegmentMenu menu;
    Transfer transfer;
    menu.update(SegmentMenu::Menu,-1,false,{});
    assert(menu.visible && menu.draft.first==2 && menu.draft.last==5);
    menu.update(SegmentMenu::Right|SegmentMenu::Fast,0,false,{});
    assert(menu.draft.first==12 && menu.draft.last==12);
    menu.update(SegmentMenu::Down|SegmentMenu::Left,0,false,{});
    assert(menu.draft.first==11 && menu.draft.last==11);
    menu.setCheckpoint(1,99);
    assert(menu.draft.first==86 && menu.draft.last==86);
    menu.updateOrder(0,0,1);
    assert(menu.draft.order.ids[0]==canonical(2));
    menu.field=0;
    menu.update(SegmentMenu::Right,0,false,{});
    assert(menu.draft.dlcMissions() && menu.draft.first==87 && !menu.draft.order.count);
    menu.updateOrder(0,0,-1);
    assert(menu.draft.order.ids[0]==canonical(99));
    menu.updateOrder(SegmentMenu::Ctrl|SegmentMenu::Remove,0,0);
    menu.setCheckpoint(2,100);
    assert(menu.draft.last==99 && menu.draft.story().count==13);
    menu.updateOrder(SegmentMenu::Insert,0,0);
    menu.updateOrder(0,0,1);
    assert(!menu.draft.order.count && menu.draft.valid());
    Segment remote{42,64};
    menu.update(SegmentMenu::Menu,1,false,remote);
    menu.update(SegmentMenu::Left,1,false,remote);
    assert(menu.draft==remote && menu.guest);
    menu.confirmed=true;
    remote.settings.items=presets[3].items;
    menu.update(SegmentMenu::Right,1,false,remote);
    assert(!menu.confirmed && menu.selected==remote && menu.draft==remote);
    menu.confirmed=true;
    ++remote.settings.items[2].ammo;
    menu.update(SegmentMenu::Left|SegmentMenu::Ctrl,1,false,remote);
    assert(!menu.confirmed && menu.draft==remote);
    assert(!menu.apply(0,transfer));
    menu.update(0,1,true,remote);
    assert(!menu.apply(SegmentMenu::Apply,transfer));
    const Segment invalid{109,2,0,0};
    assert(!invalid.valid());
    SegmentMenu host;
    host.update(SegmentMenu::Menu,0,false,{});
    host.update(SegmentMenu::Up,0,false,{});
    host.update(SegmentMenu::Up|SegmentMenu::Right,0,false,{});
    assert(host.field==SegmentMenu::sourceField && host.draft.source==1);
    assert(!host.apply(SegmentMenu::Apply,transfer) && !transfer.block);
    host.update(SegmentMenu::Down|SegmentMenu::Right,0,false,{});
    assert(host.draft.dlcMissions() && host.draft.source==1);
    host.update(SegmentMenu::Right,0,false,{});
    assert(host.draft==Segment::fresh(Taxi) && !host.draft.source && host.draft.valid());
    host.update(SegmentMenu::Down|SegmentMenu::Left|SegmentMenu::Fast,0,false,{});
    assert(host.field==2 && host.draft.last==40 && host.draft.valid());
    host.update(SegmentMenu::Up|SegmentMenu::Right,0,false,{});
    assert(host.field==0 && host.draft==Segment::fresh(Vigilante));
    host.update(SegmentMenu::Right,0,false,{});
    host.update(SegmentMenu::Right,0,false,{});
    assert(host.draft.activity==Trucking && host.draft.source==1);
    host.draft.source=8;
    assert(!host.draft.valid());

    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path() / ("GhostRun-Test-"+std::to_string(GetCurrentProcessId()));
    assert(fs::create_directory(root));
    auto slot=root / "GTASAsf8.b";
    auto file=root / "V1.grpack";
    auto replay=root / "replay.rep";
    auto stage=[&](const wchar_t* path,const wchar_t* target,const Segment& plan) {
        share::Publication files;
        const auto result=packs::prepareBuiltin(path,plan,files);
        if (result!=Result::Loaded) return result;
        assert(bool(files.offer.native)==bool(v1Replay(plan.first)));
        return files.install(target,plan,replay.c_str());
    };
    auto source=root / "GTASAsf7.b";
    auto stamp=root / "GTASAsf8.b.grstamp";
    auto custom=std::make_unique<Block>();
    auto buffer=std::make_unique<Block>();
    SaveHash id{},read{};
    auto prepare=[&](BYTE marker) {
        memcpy(custom->data(),"BLOCK",5);
        (*custom)[42]=marker;
        DWORD total='B'+'L'+'O'+'C'+'K'+marker;
        memcpy(custom->data()+size-4,&total,4);
        assert(validSave(*custom) && digest(*custom,id));
    };
    prepare(42);
    { std::ofstream out(source,std::ios::binary); out.write(reinterpret_cast<char*>(custom->data()),size); }
    assert(readSource(source.c_str(),*buffer,read) && id==read && *buffer==*custom);
    (*buffer)[7]^=1;
    assert(!validSave(*buffer) && commit(slot.c_str(),*buffer,&id)==Result::Corrupt);
    assert(!fs::exists(slot));
    Segment timed{2,3,0,Trucking};
    timed.source=7;
    assert(stageCustom(slot.c_str(),timed,true,transfer)==Result::Unavailable);
    assert(stageCustom(slot.c_str(),timed,false,transfer)==Result::Loaded);
    assert(timed.hash==id && transfer.verified && *transfer.block==*custom);
    assert(fs::exists(stamp));
    prepare(43);
    assert(commit(slot.c_str(),*custom,&id)==Result::Loaded);
    bool backedUp=false;
    for (const auto& entry:fs::directory_iterator(root))
        if (entry.path().extension()==".grbak")
            backedUp=readSource(entry.path().c_str(),*buffer,read) && read==timed.hash;
    assert(backedUp);
    assert(readSource(slot.c_str(),*buffer,read) && id==read);
    assert(readSource(source.c_str(),*buffer,read) && id!=read && (*buffer)[42]==42);
    fs::copy_file(source,slot,fs::copy_options::overwrite_existing);
    assert(commit(slot.c_str(),*custom,&id)==Result::Protected);
    assert(readSource(slot.c_str(),*buffer,read) && (*buffer)[42]==42);
    fs::resize_file(source,123);
    assert(!readSource(source.c_str(),*buffer,read));
    assert(stageCustom(slot.c_str(),timed,false,transfer)==Result::Corrupt);
    fs::remove(slot);
    assert(stageCustom(slot.c_str(),timed,true,transfer)==Result::Loaded);
    assert(readSource(slot.c_str(),*buffer,read) && read==timed.hash);
    fs::remove(source);
    fs::remove(stamp);
    fs::remove(slot);
    assert(stage(file.c_str(),slot.c_str(),remote)==Result::Missing);
    // Check both catalogues against mission counters in the real saves.
    for (int first:{2,87})
    {
        const auto* path=packs::builtinName(first);
        if (!fs::exists(path)) continue;
        packs::Reader reader;
        assert(reader.open(path) && reader.header.count==DWORD(packCount(first)));
        for (int i=0;i<packMissionCount(first);++i)
        {
            share::Publication entry;
            assert(reader.load(i,entry,read));
            if (const auto* strand=strandOf(canonical(first+i)))
            {
                int value{};
                memcpy(&value,entry.data.data()+326+4*strand->global,sizeof(value));
                assert(value==strand->value-1);
            }
        }
    }
    if (fs::exists(packs::v1Name))
    {
        fs::copy_file(packs::v1Name,file);
        assert(stage(file.c_str(),slot.c_str(),{87,87})==Result::Corrupt);
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Loaded);
        assert(fs::file_size(replay)==100008);
        assert(fs::file_size(slot)==size);
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Loaded);
        Segment other{2,5,0,0};
        const auto swapped=stage(file.c_str(),slot.c_str(),other);
        if (swapped!=Result::Loaded) std::cerr<<"Slot swap error "<<int(swapped)<<" / "<<GetLastError()<<std::endl;
        assert(swapped==Result::Loaded);
        share::Bytes native;
        assert(share::readNative(replay.c_str(),native) && native.size()==100008);
        LoadCheck check;
        auto data=std::make_unique<Block>();
        auto verify=[&](Segment plan,const char* path,bool success,bool shortRead) {
            std::ifstream input(slot,std::ios::binary);
            check.begin(path);
            for (DWORD offset=0;offset<3*51200;offset+=51200)
            {
                assert(input.read(reinterpret_cast<char*>(data->data()),51200));
                check.observe(&input,data->data(),51200,offset,size);
            }
            check.beforeClose(&input,[&](void* stream,BYTE* dest,DWORD remaining) {
                assert(stream==&input && remaining==size-3*51200);
                input.read(reinterpret_cast<char*>(dest),remaining-int(shortRead));
                return DWORD(input.gcount());
            });
            return check.finish(success,plan);
        };
        assert(verify(other,"redirected/GTASAsf8.b",true,false));
        assert(!verify(other,"GTASAsf1.b",true,false));
        assert(!verify(other,"GTASAsf8.b",false,false));
        assert(!verify(other,"GTASAsf8.b",true,true));
        assert(!verify(remote,"GTASAsf8.b",true,false));
        // Start on Ryder and cycle all four schools via the actual goal row.
        SegmentMenu picker;
        picker.visible=true;
        picker.field=2;
        picker.draft={2,27,0,RaceWin};
        const float entrances[][3]={{-2027.00f,-116.28f,1035.17f},{1173.88f,1351.04f,10.92f},
            {-2187.38f,2416.55f,5.17f},{414.39f,2533.61f,19.15f}};
        for (const auto& entrance:entrances)
        {
            picker.update(SegmentMenu::Right,0,false,{});
            const auto plan=picker.draft;
            assert(plan.schoolStart() && plan.valid());
            char label[48]{};
            picker.builtinLabel(label);
            assert(strstr(label,plan.schoolStart()->save.name));
            assert(stage(file.c_str(),slot.c_str(),plan)==Result::Loaded);
            assert(matchesSlot(slot.c_str(),plan) && !matchesSlot(slot.c_str(),other));
            assert(verify(plan,"GTASAsf8.b",true,false));
            assert(readSource(slot.c_str(),*buffer,read));
            int passed{};
            memcpy(&passed,buffer->data()+326+4*raceEvent(plan.last)->flag,sizeof(passed));
            assert(passed==0);
            float pos[3]{};
            // The corrected schools use two different script block lengths.
            constexpr char tag[]="BLOCK";
            const auto players=std::search(buffer->begin()+322,buffer->end(),tag,tag+5);
            assert(players!=buffer->end() && buffer->end()-players>=37);
            memcpy(pos,&players[25],sizeof(pos));
            for (int j=0;j<3;++j) assert(std::abs(pos[j]-entrance[j])<4.f);
            if (plan.schoolStart()->flag==2201 || plan.schoolStart()->flag==1969)
            {
                const bool bike=plan.schoolStart()->flag==2201;
                float marker[3]{},camera[3]{};
                memcpy(marker,buffer->data()+326+4*(bike ? 2370 : 2367),sizeof(marker));
                memcpy(camera,buffer->data()+5+0x70,sizeof(camera));
                // Bike approaches from the west and Boat from the southeast.
                // Both starts are outside the one-unit activation box.
                const float dx=marker[0]-pos[0],dy=marker[1]-pos[1];
                assert(bike ? (dx>1 && dx<2.6f && std::abs(dy)<.25f) :
                    (dx<-.8f && dx>-2 && dy>1.f && dy<1.5f));
                assert(std::abs(pos[2]-marker[2]-1.f)<.1f);
                assert((pos[0]-camera[0])*dx+(pos[1]-camera[1])*dy>0);
            }
            Segment personal=plan;
            personal.source=7;
            assert(!personal.schoolStart() && personal.valid());
        }
        assert(stage(file.c_str(),slot.c_str(),other)==Result::Loaded);
        auto own=other;
        own.source=7;
        own.hash=id;
        assert(commit(slot.c_str(),*custom,&id)==Result::Loaded);
        assert(verify(own,"GTASAsf8.b",true,false));
        own.hash[0]^=1;
        assert(!verify(own,"GTASAsf8.b",true,false));
        assert(stage(file.c_str(),slot.c_str(),other)==Result::Loaded);
        assert(verify(other,"GTASAsf8.b",true,false));
        fs::remove(stamp);
        check.begin("folder\\gtasasf8.B");
        assert(check.active());
        check.observe(&check,data->data(),51200,0,size);
        check.observe(&check,data->data(),51200,0,size);
        assert(!check.active());
        check.begin("GTASAsf8.b");
        check.observe(&check,data->data(),size,0,size+1);
        assert(!check.active());
        check.begin("GTASAsf8.b");
        check.observe(&check,data->data(),size+1,0,size);
        assert(!check.active());
        { std::fstream f(slot,std::ios::binary|std::ios::in|std::ios::out); f.put('X'); }
        assert(!verify(other,"GTASAsf8.b",true,false));
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Protected);
        assert(std::ifstream(slot).get()=='X');
        // Corrupt the first replay without touching the index or later entries.
        { std::fstream f(file,std::ios::binary|std::ios::in|std::ios::out);
          f.seekp(sizeof(packs::Header)+packCount(2)*sizeof(packs::Record)+size);
          f.put('X'); }
        assert(stage(file.c_str(),slot.c_str(),other)==Result::Corrupt);
        // The selected save is intact but the pack differs.
        assert(stage(file.c_str(),slot.c_str(),remote)==Result::Corrupt);
        assert(std::ifstream(slot).get()=='X');
        fs::remove(file);
        fs::remove(replay);
        fs::remove(slot);
        puts("Save pack and slot protection passed");
    }
    for (const auto& entry:fs::directory_iterator(root))
        if (entry.path().extension()==".grbak") fs::remove(entry.path());
    fs::remove(root);
}
