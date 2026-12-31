#include "Hud.h"
#include "PauseMenu.h"
#include "Version.h"
#include "FrontDraw.h"
#include <cassert>

struct MenuChecks
{
    int strings{};
    void rect(ghost::front::Rect b,DWORD)
    {
        assert(b.x>=0 && b.y>=0 && b.x+b.w<=640 && b.y+b.h<=448 && b.w>0 && b.h>0);
    }
    void text(float x,float y,float width,float height,ghost::front::Face,DWORD,const char* s,bool right=false)
    {
        assert(width>0 && (right ? x-width>=0 : x+width<=640));
        assert(y>=height/2 && y+height/2<=448 && s && strlen(s)<128);
        ++strings;
    }
};
static void testPlayerSettings()
{
    using namespace ghost;
    wchar_t file[MAX_PATH]{};
    assert(GetTempFileNameW(L".",L"grp",0,file));
    wchar_t path[MAX_PATH]{};
    assert(GetFullPathNameW(file,MAX_PATH,path,nullptr) && DeleteFileW(path));
    TitleMenu t;
    t.open();
    assert(!strcmp(t.label(3),"Player settings"));
    t.activate(3);
    assert(t.page==TitleMenu::Profile && t.rows()==3);
    auto& form=t.profile;
    form.load(path);
    auto type=[&](const std::string& value) {
        for (char c:value) form.type(c);
    };
    t.activate(0);
    assert(front::Page(t).editor==0 && form.editing());
    type("Bad(1)");
    form.finishEdit(true);
    assert(form.editing() && strstr(t.prompt(),"parentheses"));
    form.finishEdit(false);
    assert(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES);
    t.activate(0);
    type("  Fast Runner  ");
    form.finishEdit(true);
    assert(!form.editing() && strstr(t.label(0),"Fast Runner"));
    RunnerName name{};
    form.applyNickname(name);
    assert(!strcmp(name.data(),"Fast Runner"));
    assert(WritePrivateProfileStringW(L"Player",L"RelayTransport",L"tcp",path));
    assert(WritePrivateProfileStringW(L"Host",L"Port",L"30001",path));
    GhostOpacity opacity;
    opacity.load(path);
    assert(opacity.percent==100);
    opacity.change(1);
    assert(opacity.save(path));
    GhostOpacity loaded;
    loaded.load(path);
    assert(!loaded.percent);
    assert(WritePrivateProfileStringW(L"Display",L"GhostOpacity",L"101",path));
    loaded.load(path);
    assert(loaded.percent==100);
    GhostLook color,savedColor;
    color.values[GhostLook::Hue]=200;
    color.values[GhostLook::Brightness]=40;
    assert(color.save(path));
    savedColor.load(path);
    assert(savedColor.argb()==color.argb() && color.argb());
    assert(WritePrivateProfileStringW(L"Display",L"GhostHue",L"361",path));
    savedColor.load(path);
    assert(savedColor.automatic());
    HudStyle style;
    style.load(path);
    style.change(HudStyle::Size,1);
    style.change(HudStyle::Opacity,-1);
    style.change(HudStyle::Background,1);
    style.change(HudStyle::Corner,-1);
    for (int i=0;i<HudStyle::Count;++i) assert(style.save(i,path));
    HudStyle restored;
    restored.load(path);
    assert(restored.values[HudStyle::Size]==110 && restored.values[HudStyle::Corner]==3);
    assert(!(restored.color(HudStyle::panelFill)>>24) && restored.color(0xFFFFFFFF)==0xE5FFFFFF);
    assert(std::abs(restored.scale(640,480,400,200)-.88f)<.001f);
    assert(restored.scale(640,480,600,550)<.88f);
    restored.change(HudStyle::Size,-1);
    assert(std::abs(restored.scale(1600,1200,266,85)-(1200.f/900)*.8f)<.001f);
    for (int step=0;step<5;++step) restored.change(HudStyle::Size,-1);
    assert(restored.values[HudStyle::Size]==50 && restored.scale(640,480,400,200)==.4f);
    assert(restored.save(HudStyle::Size,path));
    style.load(path);
    assert(style.values[HudStyle::Size]==50);
    style.change(HudStyle::Size,-1);
    assert(style.values[HudStyle::Size]==200);
    style.change(HudStyle::Size,1);
    assert(style.values[HudStyle::Size]==50);
    assert(WritePrivateProfileStringW(L"Display",L"HudSize",L"900",path));
    restored.load(path);
    assert(restored.values[HudStyle::Size]==100);
    t.row=1;
    t.activate(1);
    type("relay.example.org:65536");
    form.finishEdit(true);
    assert(form.editing() && strstr(t.prompt(),"65535"));
    assert(lan::invite::loadSettings(path).relay.empty());
    form.finishEdit(false);
    t.activate(1);
    type("relay.example.org:29571");
    form.finishEdit(true);
    assert(!form.editing() && strstr(t.label(1),"relay.example.org:29571"));
    // The same page sets the ghost, from the title screen or a lobby.
    {
        GhostLook look;
        t.look=&look;
        assert(t.rows()==8 && !look.showNsfw() && strstr(t.label(6),"Hidden"));
        front::Page page(t);
        assert(page.rows[0].mark==front::Mark::Edit && !page.rows[1].arrows && page.rows[2].arrows && page.rows[5].arrows);
        assert(!strcmp(page.rows[2].label,"My ghost") && !strcmp(page.rows[2].value,"CJ"));
        t.adjust(2,1,false);
        assert(look.character()==1 && strstr(t.label(2),"Big Smoke"));
        t.activate(2);
        assert(look.character()==2 && !form.editing());
        t.adjust(3,-1,false);
        assert(look.argb() && strstr(t.label(3),"36/36"));
        t.adjust(6,1,false);
        assert(look.showNsfw() && strstr(t.label(6),"Shown"));
        t.adjust(0,1,false);
        assert(!form.editing());
        t.row=2;
        assert(strstr(t.prompt(),"instead of CJ"));
        assert(look.save(path));
        GhostLook again;
        again.load(path);
        assert(again==look);
        PauseMenu paused;
        paused.form.look=&look;
        paused.show(PauseMenu::Profile);
        MenuContext context;
        SegmentMenu setup;
        FinishFeed none;
        paused.build(context,setup,none,nullptr,nullptr,0);
        assert(paused.rows()==8 && strstr(paused.label(2),"Sweet"));
        paused.input(2,-1,false,false,setup,0);
        assert(look.character()==1);
        t.look=nullptr;
    }
    t.back();
    assert(t.page==TitleMenu::Home && t.row==3);

    PauseMenu p;
    MenuContext c;
    SegmentMenu segment;
    FinishFeed feed;
    auto build=[&]{ p.build(c,segment,feed,nullptr,nullptr,0); };
    p.show(PauseMenu::Home);
    build();
    const int link=p.count-1;
    assert(p.items[link]==PauseMenu::ShowProfile);
    assert(!p.input(link,0,false,false,segment,0) && p.page==PauseMenu::Profile);
    auto& pause=p.form.profile;
    pause.load(path);
    build();
    assert(strstr(p.label(0),"Fast Runner") && strstr(p.label(1),"relay.example.org:29571"));
    p.row=1;
    p.input(1,0,false,false,segment,0);
    build();
    assert(front::Page(p.form,&p).editor==1);
    for (char ch:std::string("[::1]:29571")) pause.type(ch);
    pause.finishEdit(true);
    assert(lan::invite::loadSettings(path).relay==L"[::1]:29571");
    pause.begin(1);
    pause.type('\b');
    pause.finishEdit(true);
    const auto saved=lan::invite::loadSettings(path);
    assert(saved.name==name && saved.relay.empty() && saved.port==30001 &&
        saved.transport==lan::RelayConfig::tcpOnly);
    assert(!p.back() && p.page==PauseMenu::Home && p.row==link);
    assert(DeleteFileW(path));
    puts("Player settings persistence, validation, LAN reset and both menu entry points passed");
}

static void testMenuCursor()
{
    ghost::front::CursorMotion motion;
    int x=500,y=400;
    auto move=[&](int dx,int dy,int px=400,int py=300) {
        motion.update(x,y,1600,1200,dx,dy,px,py,800,600);
    };
    move(0,-100);
    assert(x==500 && y==400);
    move(7,12); // Captured cursor and positive Windows Y delta.
    assert(x==507 && y==412);
    move(0,-4);
    assert(y==408);
    move(0,10,500,450);
    assert(x==1000 && y==900);
    move(0,10,500,450); // A delayed relative sample must not double-count.
    assert(y==900);
    motion={}; // Focus loss and return with a stale sample.
    move(0,-700);
    assert(y==900);
    move(0,40);
    assert(y==940);
    move(0,500);
    assert(y==1199);
    puts("Windowed, captured and refocused cursor checks passed");
}

static void testReturnToGta()
{
    using namespace ghost;
    using namespace ghost::front;
    using N=Navigation;
    for (bool paused:{false,true})
        for (auto key:{N::Click,N::Accept,N::Secondary,N::Cancel})
        {
            TitleMenu title;
            PauseMenu pause;
            if (paused)
            {
                pause.show(PauseMenu::Home);
                pause.build(MenuContext{},SegmentMenu{},FinishFeed{},nullptr,nullptr,0);
                pause.row=pause.rows()-1;
            }
            else
            {
                title.open();
                title.row=title.rows()-1;
            }
            Page page(paused ? pause.form : title,paused ? &pause : nullptr);
            const auto back=page.rows[page.back].box;
            N nav;
            MenuExit gate;
            assert(!gate.consume(key));
            nav.input(page,0,10,0,0,false,0);
            auto event=nav.input(page,key,20,back.x+8,back.y+8,true,0);
            assert(event.back);
            if (paused) { pause.back(); assert(!pause.open()); }
            else { title.activate(page.back); assert(title.page==TitleMenu::Closed); }
            gate.begin(nav.previous);
            assert(gate.consume(key));  // Held while GTA highlights GhostRun.
            assert(gate.consume(key));
            assert(gate.consume(0));    // Release belongs to GhostRun too.
            assert(!gate.consume(key)); // A fresh press works immediately.
            gate.begin(nav.previous);
            assert(gate.consume(0));    // Quick tap, no intermediate held frame.
            assert(!gate.consume(key));
        }
    puts("Title and pause menu handoff passed for clicks, right-click, Enter and Escape");
}

static void testFrontMenu()
{
    using namespace ghost;
    using namespace ghost::front;
    using N=Navigation;
    const auto check=[](const Page& page)
    {
        assert(page.back>=0 && page.back<=8 && page.selected>=0 && page.selected<=page.back);
        MenuChecks canvas;
        draw(canvas,page,modVersion);
        assert(canvas.strings>=page.back+4);
        for (int i=0;i<=page.back;++i)
        {
            const auto& row=page.rows[i];
            const auto b=row.box;
            assert(page.hit(b.x+1,b.y+1).row==i && page.hit(b.x+b.w-1,b.y+b.h-1).row==i);
            if (row.arrows)
            {
                assert(page.hit(b.x+b.w-288,b.y+5).direction==-1);
                assert(page.hit(b.x+b.w-16,b.y+5).direction==1);
                assert(!page.hit(b.x+b.w-120,b.y+5).direction);
            }
            for (int j=0;j<i;++j)
            {
                const auto a=page.rows[j].box;
                assert(a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y);
            }
        }
        assert(page.hit(0,0).row==-1);
    };
    TitleMenu t;
    t.open();
    Page home(t);
    check(home);
    for (auto v:{Viewport(640,480),Viewport(1920,1080),Viewport(3440,1440)})
        assert(home.hit((v.x(60)-v.offset)/v.sx,v.y(195)/v.sy).row==1);
    N n;
    assert(!n.input(home,N::Click,100,60,195,true,0).activate);
    assert(n.input(home,0,110,60,195,true,0).row==1);
    assert(n.input(home,0,115,60,195,false,0).row==0);
    assert(!n.input(home,N::Click,120,0,0,true,0).activate);
    n.input(home,0,130,0,0,false,0);
    assert(n.input(home,N::Click,140,60,140,true,0).activate);
    t.activate(0);
    assert(!n.input(Page(t),N::Click,150,60,140,false,0).activate);
    t.row=t.browser.row=1;
    t.activate(1);
    for (char c:std::string("Secret")) t.browser.type(c);
    Page create(t);
    check(create);
    assert(create.editor==1 && !strstr(create.rows[1].value,"Secret") && strchr(create.rows[1].value,'*'));
    assert(n.input(create,0,160,50,245,true,0).row==1);
    auto e=n.input(create,N::Click,170,50,245,true,0);
    assert(e.commit && e.activate && e.row==2);
    t.show(TitleMenu::Room);
    t.host=t.soloSlot=t.canStart=true;
    strcpy_s(t.lobbyName,"ALL MISSIONS RUN");
    t.players=8;
    for (int i=0;i<8;++i)
    {
        auto& p=t.people[i];
        p.seat=i; p.ping=i*20; p.local=!i; p.ready=i%2==1;
        sprintf_s(p.name,"Runner %d",i);
    }
    Page room(t);
    check(room);
    assert(room.grid && room.move(0,1,0)==1 && room.move(1,0,1)==3);
    assert(room.hit(350,276).row==1 && room.hit(321,276).row==-1);
    assert(room.rows[0].mark==Mark::Play && t.activate(0)==TitleMenu::Start);
    t.host=false;
    t.canReady=true;
    check(Page(t));
    assert(Page(t).rows[0].mark==Mark::Box && t.activate(0)==TitleMenu::ToggleReady);
    t.host=true;
    t.show(TitleMenu::Setup);
    t.describeSetup();
    check(Page(t));
    t.activate(2);
    t.activate(0);
    Page picker(t);
    check(picker);
    assert(picker.editor==0 && picker.paged);
    e=n.input(picker,0,180,99,157,true,1);
    assert(e.commit && e.turn==1);
    e=n.input(picker,N::Click,190,99,157,true,0);
    assert(e.commit && e.activate && e.row==1);
    t.picker.finishEdit(true);
    t.activate(e.row);
    assert(t.page==TitleMenu::Setup);
    t.editor={}; // The picker above may have selected a New Game without a loadout.
    t.show(TitleMenu::ConditionsPage);
    t.describeSetup();
    check(Page(t));
    assert(Page(t).rows[7].mark==Mark::Next);
    t.activate(7);
    t.describeSetup();
    assert(t.page==TitleMenu::MoreWeapons && t.rows()==9);
    check(Page(t));
    for (int i=0;i<8;++i)
    {
        t.adjust(i,1,false);
        assert(t.editor.draft.settings.items[i+4].type);
    }
    t.describeSetup();
    assert(strstr(t.label(1),"Rocket launcher") && strstr(t.label(6),"Brass knuckles") && strstr(t.label(7),"Gift"));
    t.back();
    assert(t.page==TitleMenu::ConditionsPage && t.row==7);
    PauseMenu p;
    MenuContext c;
    SegmentMenu s;
    FinishFeed feed;
    c.host=c.autoLoad=c.canStart=c.results=true;
    c.link=MenuContext::Online;
    p.show(PauseMenu::Home);
    p.build(c,s,feed,nullptr,nullptr,500);
    Page paused(p.form,&p);
    check(paused);
    assert(paused.grid && paused.rows[0].mark==Mark::Play);
    e=n.input(paused,N::Secondary,510,0,0,false,0);
    assert(e.back && !e.activate);
    puts("Native frontend layout, click, hover, paging, editing, privacy and keyboard checks passed");
}

static void testPauseMenu()
{
    using namespace ghost;
    NativeScreen root{"FET_PAU",0,0,{}};
    int n=0;
    for (auto key:{"FEP_RES","FEH_SGA","FEH_MAP","FEP_STA","FEH_BRI","FEP_OPT","FEP_QUI"})
        strcpy_s(root.items[n++].key,key);
    root.items[6]={5,"FEP_QUI",11,35,0,0,0,3,0};
    const auto original=root;
    assert(insertPauseEntry(root));
    assert(!strcmp(root.items[5].key,"FEP_OPT") && !strcmp(root.items[6].key,"GR_PAUS"));
    assert(root.items[6].target==41 && !root.items[6].x && !root.items[6].y);
    assert(!memcmp(&root.items[7],&original.items[6],sizeof(NativeMenuEntry)));
    assert(!insertPauseEntry(root));
    root=original;
    root.items[7].action=5;
    assert(!insertPauseEntry(root) && root.items[6].target==35);
    root=original;
    root.items[6].y=350;
    assert(!insertPauseEntry(root));
    root=original;
    root.items[4].key[0]='X';
    assert(!insertPauseEntry(root));
    PauseMenu p;
    MenuContext c;
    SegmentMenu s;
    FinishFeed feed;
    p.show(PauseMenu::Home);
    auto build=[&] {
        p.build(c,s,feed,"Player~   HOST",nullptr,2000);
        assert(p.rows()<=9 && !strchr(p.hint,'~'));
        NativeScreen start{"FEH_LOA",42,1,{}};
        const auto saved=start;
        {
            ScopedTitleScreen layout(&start,p.rows(),pauseScreen,pauseSlot,380,p.groupBreak());
            assert(start.parent==41 && start.selection==6 && start.items[p.rows()].action==2);
            for (int i=1;i<p.rows();++i)
                assert(start.items[i].action==5 && start.items[i].y+26<start.items[i+1].y);
        }
        assert(!memcmp(&start,&saved,sizeof(saved)));
    };
    auto choose=[&](int i,int dir=0) { return p.input(i,dir,false,false,s,2000); };
    build();
    assert(!choose(3) && p.page==PauseMenu::Room);
    build();
    assert(choose(1)==CmdJoin && p.page==PauseMenu::Home);
    build();
    assert(!choose(3));
    build();
    assert(choose(0)==CmdCreate);
    build();
    assert(!choose(3));
    build();
    assert(choose(2)==CmdConnect);
    build();
    assert(!strcmp(p.label(0),"Create lobby") && !strcmp(p.label(1),"Browse lobbies"));
    assert(!choose(0) && p.page==PauseMenu::Directory);
    build();
    assert(!choose(0) && p.form.browser.editing());
    for (char key:std::string("ALL MISSIONS RUN")) p.form.browser.type(key);
    p.form.browser.finishEdit(true);
    build();
    assert(strstr(p.label(0),"ALL MISSIONS RUN"));
    assert(!p.back() && p.page==PauseMenu::Home);
    build();
    assert(!choose(1) && p.page==PauseMenu::Directory && p.form.browser.busy());
    assert(!p.back() && p.page==PauseMenu::Home);
    build();
    s.update(choose(2),-1,false,{});
    assert(s.visible && p.page==PauseMenu::Setup);
    build();
    assert(strstr(p.label(0),"V1 +REP"));
    auto packs=std::make_shared<PackList>(2);
    strcpy_s((*packs)[0].label,"Pair +REP +GRR");
    strcpy_s((*packs)[1].label,"Solo");
    s.packs=packs;
    build();
    assert(!choose(0,-1) && s.packed()==&(*packs)[0]);
    build();
    assert(strstr(p.label(0),"+REP") && !choose(0,-1) && s.packed()==&(*packs)[1]);
    build();
    assert(strstr(p.label(0),"Solo") && strstr(p.label(5),"Apply pack"));
    assert(!choose(0,1) && !choose(0,1) && !s.draft.source && !s.packed());
    build();
    assert(!choose(2,1) && s.draft.first==3);
    build();
    assert(strstr(p.label(0),"V1 +REP"));
    assert(!choose(2) && p.form.page==TitleMenu::Picker);
    build();
    assert(strstr(p.label(0),"Search") && !choose(0));
    for (char key:std::string("ryder")) p.form.picker.type(key);
    p.form.picker.finishEdit(true);
    build();
    assert(strstr(p.label(1),"Ryder") && !choose(1) && s.draft.first==2 && p.row==2);
    build();
    assert(!choose(3) && p.form.page==TitleMenu::Picker);
    build();
    assert(!choose(0));
    for (char key:std::string("004")) p.form.picker.type(key);
    p.form.picker.finishEdit(true);
    build();
    assert(!choose(1) && s.draft.last==4 && p.row==3);
    build();
    assert(!choose(4) && p.form.page==TitleMenu::Advanced);
    build();
    assert(!choose(0));
    build();
    assert(!choose(5) && s.draft.order.count==2);
    assert(!p.back() && p.row==0);
    build();
    assert(!choose(1));
    build();
    assert(!choose(0,1) && s.draft.settings.health);
    assert(!p.back() && !p.back() && p.row==4);
    build();
    assert(!choose(5,1) && choose(5)==SegmentMenu::Apply);
    assert(!choose(1,1) && s.draft.dlcMissions() && !s.draft.order.count);
    build();
    assert(strstr(p.label(1),"DLC Missions") && strstr(p.label(0),"DLC +REP"));
    assert(strstr(p.label(2),"Air Raid") && !choose(3));
    assert(p.form.picker.count==13 && p.form.picker.matches[12]==99);
    assert(!p.back());
    build();
    assert(!choose(1,1) && s.draft.activity==Taxi);
    build();
    assert(p.rows()==5 && strstr(p.label(0),"New Game") && strstr(p.label(2),"Goal"));
    assert(!choose(2,1) && s.draft.last==1 && !s.draft.settings.custom());
    assert(!choose(2,-1) && s.draft.last==50);
    assert(!choose(2,-1) && s.draft.last==49);
    build();
    assert(strstr(p.label(2),"49 fares") && front::Page(p.form,&p).rows[2].arrows);
    assert(choose(3)==SegmentMenu::Apply);
    (*packs)[1].practice=Practice::Race;
    for (int i=0;i<3;++i) { assert(!choose(1,1)); build(); }
    assert(s.draft.activity==Trucking && s.truckLevels() && p.rows()==7);
    assert(strstr(p.label(2),"First level   1") && strstr(p.label(3),"1 delivery"));
    assert(!choose(2,1) && !choose(3,-1));
    build();
    assert(strstr(p.label(2),"First level   2") && strstr(p.label(3),"7 deliveries"));
    assert(!choose(2,1) && s.draft.settings.truckOffset==2 && s.draft.last==6);
    assert(!choose(3,1) && s.draft.last==1);
    assert(choose(5)==(SegmentMenu::Apply | (s.online ? SegmentMenu::Ctrl : 0)));
    (*packs)[1].practice=Practice::None;
    s.draft={2,1,0,RaceWin};
    build();
    assert(!choose(2) && p.form.page==TitleMenu::Picker);
    build();
    assert(!strcmp(p.heading(),"Races and schools") && !choose(0));
    for (char key:std::string("ScHoOl")) p.form.picker.type(key);
    p.form.picker.finishEdit(true);
    build();
    assert(p.form.picker.count==4 && strstr(p.label(1),"Driving school"));
    assert(!choose(1) && p.row==2 && s.draft.schoolStart() && s.draft.first==59);
    build();
    assert(strstr(p.label(0),"Driving School") && strstr(p.label(2),"Driving school"));
    assert(!choose(2,1) && s.draft.schoolStart()->flag==2201);
    s.update(p.back(),-1,false,{});
    assert(!s.visible && p.page==PauseMenu::Home);
    c.link=MenuContext::Online;
    c.host=c.hostOnly=c.canChangeRole=c.canPrepare=c.results=c.take=true;
    build();
    assert(p.rows()==8 && p.items[0]==MainMenu::Start && choose(0)==0);
    c.canStart=true;
    build();
    assert(choose(0)==CmdStart && !choose(5) && p.page==PauseMenu::Options);
    build();
    assert(choose(0)==CmdExport && choose(1)==CmdHud && choose(2)==CmdDetails);
    assert(strstr(p.label(3),"100%") && front::Page(p.form,&p).rows[3].arrows);
    assert(!choose(3,1) && p.opacity.percent==0 && p.opacity.scale(0xD552F5DE)==0x0052F5DE);
    for (int i=0;i<5;++i) assert(!choose(3,-1));
    assert(p.opacity.percent==60 && p.opacity.scale(0xD552F5DE)==0x7F52F5DE);
    build();
    assert(strstr(p.label(3),"60%"));
    assert(p.rows()==9);
    for (int i=4;i<=7;++i)
        assert(front::Page(p.form,&p).rows[i].arrows && !choose(i,1));
    build();
    assert(strstr(p.label(4),"110%") && strstr(p.label(5),"20%") && strstr(p.label(6),"0%"));
    assert(strstr(p.label(7),"Top right"));
    assert(!p.back());
    c.racing=true;
    build();
    assert(choose(0)==CmdStop && p.page==PauseMenu::Home);
    c.racing=false;
    build();
    assert(!choose(3) && p.page==PauseMenu::Results);
    feed.results=true;
    feed.lineCount=8;
    strcpy_s(feed.lines[0].name,"~r~Name");
    build();
    assert(p.rows()==9 && !strchr(p.label(0),'~'));
    assert(!p.back());
    build();
    assert(!choose(4));
    build();
    assert(choose(0)==CmdRole && !p.back());
    build();
    assert(!choose(2) && p.page==PauseMenu::Players);
    p.form.players=1;
    strcpy_s(p.form.roster[0],"P1 (host only)");
    build();
    assert(strstr(p.label(0),"host only") && !p.back() && p.page==PauseMenu::Home);
    c={};
    c.link=MenuContext::Online;
    c.canReady=true;
    build();
    assert(choose(0)==CmdReady && strstr(p.label(1),"View segment"));
    const Segment remote{42,48};
    s.update(choose(1),1,false,remote);
    build();
    assert(!choose(2,1) && !choose(2) && s.draft==remote && p.form.page==TitleMenu::Setup);
    assert(!choose(4));
    build();
    assert(!choose(0));
    build();
    assert(!choose(5) && s.draft==remote);
    MainMenu quick;
    quick.quick=true;
    quick.build(c);
    assert(quick.focused()==MainMenu::Ready);
    for (int i=0;i<quick.count;++i)
        assert(quick.items[i]!=MainMenu::SetupItem && MainMenu::section(quick.items[i])!=MainMenu::RoomSection);
    c.host=c.hostOnly=c.canChangeRole=true;
    quick.build(c);
    assert(quick.focused()==MainMenu::Start);
    puts("Pause menu, guarded native slot, editor, results and quick actions passed");
}

// Run from build. Exercises the same rasterizer as the Direct3D HUD.
int main()
{
    using namespace ghost;
    testPauseMenu();
    testFrontMenu();
    testPlayerSettings();
    testMenuCursor();
    testReturnToGta();
    {
        TitleMenu t;
        NativeMenuEntry slots[4]{};
        assert(!freeTitleSlot(slots));
        strcpy_s(slots[0].key,"FEP_STG");
        strcpy_s(slots[1].key,"FEP_OPT");
        strcpy_s(slots[2].key,"FEP_QUI");
        assert(freeTitleSlot(slots));
        slots[3]=ghostEntry;
        assert(!freeTitleSlot(slots));
        assert(!titleMouseColumn(320,640) && titleMouseColumn(548,640));
        assert(!titleMouseColumn(960,1920) && titleMouseColumn(1644,1920));
        t.open();
        assert(t.page==TitleMenu::Home && t.activate(2)==TitleMenu::None && t.page==TitleMenu::Private && t.activate(0)==TitleMenu::Create);
        t.back();
        assert(t.activate(0)==TitleMenu::None && t.page==TitleMenu::Directory);
        t.activate(1);
        for (char key:std::string("abcDEF")) t.browser.type(key);
        assert(strstr(t.label(1),"***") && !strstr(t.label(1),"abc"));
        t.browser.finishEdit(true);
        assert(strstr(t.label(1),"***") && !strstr(t.label(1),"abc"));
        t.back();
        t.activate(1);
        assert(t.browser.page==LobbyBrowser::List);
        t.back();
        NativeScreen start{"FEH_LOA",42,1,{}};
        start.items[0]={10,"FES_NGA",11,6,0,80,150,1,0};
        start.items[1]={5,"FES_LOA",11,9,0,0,0,1,0};
        NativeScreen load{"FET_LG",1,1,{}};
        load.items[8]={13,"FEM_SL8",8,0,0,80,290,1,0};
        assert(canOpenPracticeSlot(start,load));
        NativeScreen confirm{"FET_LG",9,1,{}},loading{"FET_LG",11,0,{}};
        confirm.items[0]={1,"FESZ_QL"};
        confirm.items[2]={3,"FEM_YES",11,13};
        assert(canAutoLoad(start,load,confirm,loading));
        confirm.items[2].target=14; // Delete is never a valid load destination.
        assert(!canAutoLoad(start,load,confirm,loading));
        strcpy_s(load.heading,"FES_DEL");
        assert(!canOpenPracticeSlot(start,load));
        const auto original=start;
        {
            ScopedTitleScreen layout(&start,t);
            assert(start.parent==34 && start.items[0].action==1);
            assert(start.items[1].action==5 && start.items[2].action==5);
            assert(start.items[5].action==2 && !start.items[6].action);
            start.items[1].y=30;
        }
        assert(!memcmp(&start,&original,sizeof(start)));
        t.activate(2);
        t.activate(1);
        assert(t.page==TitleMenu::Join && t.activate(0)==TitleMenu::Paste);
        t.code="secret";
        assert(strstr(t.label(0),"****") && !strstr(t.prompt(),"secret"));
        assert(t.activate(1)==TitleMenu::Connect);
        t.back();
        assert(t.page==TitleMenu::Private && t.code.empty() && t.row==1);
        t.back();
        t.back();
        assert(t.page==TitleMenu::Closed);
        t.connected=true;
        t.open();
        assert(t.page==TitleMenu::Room && t.rows()==6);
        assert(t.activate(0)==TitleMenu::None && t.activate(4)==TitleMenu::Leave);
        t.canReady=true;
        assert(t.activate(0)==TitleMenu::ToggleReady);
        t.host=true;
        assert(t.activate(4)==TitleMenu::Copy && t.activate(0)==TitleMenu::ToggleReady && t.activate(6)==TitleMenu::Leave);
        t.players=1;
        assert(t.solo() && strstr(t.label(0),"Start solo") && t.activate(0)==TitleMenu::Solo);
        t.players=2;
        assert(!t.solo() && t.activate(0)==TitleMenu::ToggleReady);
        assert(t.activate(3)==TitleMenu::ToggleRole);
        t.hostOnly=true;
        assert(strstr(t.label(3),"Host only") && t.activate(0)==TitleMenu::None);
        t.canStart=true;
        assert(t.activate(0)==TitleMenu::Start);
        t.racing=true;
        assert(t.activate(0)==TitleMenu::Stop && strstr(t.label(0),"Stop"));
        t.soloSlot=true;
        assert(t.rows()==6 && t.activate(0)==TitleMenu::Reset && t.activate(1)==TitleMenu::Stop);
        for (int i=0;i<t.rows();++i) assert(!strstr(t.label(i),"Role") && !strstr(t.label(i),"setup"));
        assert(t.activate(4)==TitleMenu::Leave);
        t.running=true;
        assert(strstr(t.label(0),"Reset"));
        t.hostOnly=t.racing=t.running=t.canStart=false;
        assert(t.activate(1)==TitleMenu::Edit);
        t.show(TitleMenu::Setup);
        t.activate(2);
        assert(t.page==TitleMenu::Picker && t.rows()==9);
        t.activate(0);
        for (char key:std::string("fLoWeRs")) t.picker.type(key);
        t.picker.finishEdit(true);
        assert(t.picker.count==1 && t.picker.matches[0]==37);
        t.activate(1);
        assert(t.page==TitleMenu::Setup && t.editor.draft.first==37 && t.editor.draft.last==37 && t.row==2);
        t.activate(3);
        t.adjust(1,1,false);
        assert(t.picker.first==42);
        t.activate(0);
        for (char key:std::string("no-such-mission")) t.picker.type(key);
        assert(t.picker.count==0 && t.rows()==2);
        t.picker.finishEdit(false);
        t.back();
        assert(t.editor.draft.first==37 && t.editor.draft.last==37);
        t.activate(3);
        t.activate(0);
        for (char key:std::string("drive thru")) t.picker.type(key);
        t.picker.finishEdit(true);
        t.activate(1);
        assert(t.editor.draft.first==5 && t.editor.draft.last==5);
        t.activate(2);
        assert(t.picker.count==86 && t.picker.matches[85]==86);
        t.activate(0);
        for (char key:std::string("big smoke")) t.picker.type(key);
        t.picker.finishEdit(true);
        assert(t.picker.count==1 && t.picker.matches[0]==1);
        t.editor.draft.source=7;
        t.editor.draft.hash[0]=42;
        t.reference=1;
        t.activate(1);
        t.describeSetup();
        assert((t.editor.draft==Segment{1,1}) && !t.reference && t.editor.draft.newGame());
        assert(strstr(t.label(0),"New Game") && strstr(t.label(2),"001   Big Smoke"));
        assert(t.rows()==6 && strstr(t.label(3),"Finish") && t.activate(4)==TitleMenu::Publish);
        t.adjust(3,1,false);
        assert(t.editor.draft.newGame() && t.editor.draft.last==2);
        t.adjust(2,1,false);
        assert((t.editor.draft==Segment{2,2}) && !t.editor.draft.newGame());
        t.activate(2);
        t.activate(0);
        for (char key:std::string("air raid")) t.picker.type(key);
        assert(t.picker.count==0);
        t.picker.finishEdit(false);
        t.back();
        t.adjust(1,1,false);
        t.describeSetup();
        assert(strstr(t.label(1),"DLC Missions") && strstr(t.label(2),"Air Raid"));
        t.activate(2);
        assert(t.picker.count==13 && t.picker.matches[0]==87 && t.picker.matches[12]==99);
        t.activate(0);
        for (char key:std::string("air raid")) t.picker.type(key);
        t.picker.finishEdit(true);
        assert(t.picker.count==1 && t.picker.matches[0]==87);
        t.activate(1);
        t.describeSetup();
        assert(t.editor.draft.first==87 && t.editor.draft.last==87 && strstr(t.label(0),"DLC +REP"));
        t.adjust(3,1,false);
        assert(t.editor.draft.last==88);
        t.adjust(2,-1,false);
        t.describeSetup();
        assert(t.editor.draft.first==87 && t.editor.draft.last==88);
        t.activate(4);
        t.describeSetup();
        assert(strstr(t.label(0),"DLC splits"));
        t.activate(0);
        t.describeSetup();
        assert(!strcmp(t.heading(),"DLC splits") && strstr(t.label(6),"DLC order"));
        t.back();
        t.back();
        t.adjust(1,-1,false);
        t.describeSetup();
        assert(strstr(t.label(1),"Story") && strstr(t.label(0),"V1 +REP"));
        assert(t.editor.draft.first==2 && t.editor.draft.last==2);
        t.editor.draft.order=t.editor.draft.story();
        t.activate(3);
        assert(t.page==TitleMenu::Setup);
        for (BYTE goal=Taxi;goal<std::size(goals);++goal)
        {
            if (goal==Tournament) continue; // a race list, tested below
            if (startsNewGame(goal))
            {
                t.editor.draft=Segment::fresh(goal);
                t.describeSetup();
                assert(t.rows()==5 && strstr(t.label(0),"New Game") && strstr(t.label(2),"Goal"));
                if (goal==UniqueStunts) assert(strstr(t.label(2),"69 completed, 70 found"));
                if (goal==AllHotdogs) assert(strstr(t.label(1),"All hotdogs") && strstr(t.label(2),"20 hotdogs"));
                const front::Page setup(t);
                assert(setup.rows[0].disabled && setup.rows[1].arrows && setup.rows[2].arrows);
                t.adjust(0,1,true);
                assert(t.editor.draft==Segment::fresh(goal));
                t.adjust(2,-1,false);
                t.describeSetup();
                if (goal==UniqueStunts) assert(strstr(t.label(2),"69 jumps") && !strstr(t.label(1),"69/70"));
                assert(t.editor.draft.last==goals[goal].maximum-1 && t.editor.draft.valid());
                for (int j=0;j<26 && t.editor.draft.last>1;++j) t.adjust(2,-1,true);
                t.adjust(2,-1,false);
                assert(t.editor.draft.fullGoal());
                t.adjust(2,1,false);
                t.describeSetup();
                assert(t.editor.draft.last==1 && t.editor.draft.valid() && strstr(t.label(2),"1 "));
                if (goal==AllTags) assert(!strcmp(t.label(2),"Goal   1 tag"));
                if (goal==Taxi) assert(!strcmp(t.label(2),"Goal   1 fare"));
                assert(t.activate(3)==TitleMenu::Publish);
                t.host=false;
                t.adjust(2,1,true);
                assert(t.editor.draft.last==1 && front::Page(t).rows[2].disabled);
                assert(t.rows()==4 && !strcmp(t.label(3),"Back"));
                t.host=true;
                continue;
            }
            t.editor.draft=Segment{2,1,0,goal};
            t.describeSetup();
            assert(t.rows()==6 && strstr(t.label(2),"Goal") && strstr(t.label(3),"More settings"));
            if (goal==Challenges)
            {
                t.row=2;
                assert(strstr(t.label(1),"Challenges") && strstr(t.label(2),"BMX Challenge"));
                assert(strstr(t.setupHint(),"Glen Park"));
            }
            for (int i=0;i<t.rows();++i)
                assert(!strstr(t.label(i),"Start") && !strstr(t.label(i),"splits"));
            t.adjust(0,1,true);
            assert(t.editor.draft.first==3 && !t.editor.draft.source);
            t.adjust(2,1,false);
            assert(t.editor.draft.last==2 && t.editor.draft.first==3);
            if (goal==Challenges)
            {
                t.describeSetup();
                assert(strstr(t.label(2),"NRG-500 Challenge") && strstr(t.setupHint(),"Easter Basin"));
            }
            t.activate(3);
            assert(t.page==TitleMenu::Advanced);
            t.activate(0);
            assert(t.page==TitleMenu::ConditionsPage);
            t.back();
            t.back();
            assert(t.page==TitleMenu::Setup && t.row==3 && t.activate(4)==TitleMenu::Publish);
            t.host=false;
            assert(t.rows()==5 && !strcmp(t.label(4),"Back"));
            t.host=true;
        }
        {
            t.editor.draft={2,1,0,RaceWin};
            t.row=2;
            t.describeSetup();
            assert(strstr(t.setupHint(),"search") && front::Page(t).rows[2].arrows);
            t.host=false;
            t.activate(2);
            assert(t.page==TitleMenu::Setup && front::Page(t).rows[2].disabled);
            t.host=true;
            t.activate(2);
            assert(t.page==TitleMenu::Picker && t.picker.count==31 && strstr(t.label(1),"Any race win"));
            t.adjust(1,-1,false);
            assert(t.picker.first==30 && strstr(t.label(1),"Flight school"));
            t.activate(1);
            assert(t.page==TitleMenu::Setup && t.row==2 && t.editor.draft.first==58);
            assert(t.editor.draft.schoolStart()->flag==87);
            t.activate(2);
            assert(t.picker.first==30);
            t.back();
            assert(t.row==2 && t.editor.draft.last==31);
            auto searchGoal=[&](const char* query) {
                t.activate(2);
                t.activate(0);
                assert(t.picker.editing());
                for (;*query;++query) t.picker.type(*query);
                t.picker.finishEdit(true);
            };
            searchGoal("ryder");
            assert(!t.picker.count && t.rows()==2);
            t.back();
            searchGoal("go go karting");
            assert(t.picker.count==1 && strstr(t.label(1),"Go-Go Karting"));
            t.activate(1);
            assert(t.editor.draft.last==10 && !t.editor.draft.schoolStart());
            searchGoal("air");
            assert(t.picker.count==6);
            t.back();
            searchGoal("stadium");
            assert(t.picker.count==4);
            t.back();
            searchGoal("001");
            assert(t.picker.count==1 && strstr(t.label(1),"Any race win"));
            t.activate(1);
            assert(t.editor.draft.last==1);
            t.editor.draft.source=7;
            t.editor.draft.hash[0]=42;
            searchGoal("boat");
            t.activate(1);
            assert(t.editor.draft.school()->flag==1969 && !t.editor.draft.schoolStart());
            assert(t.editor.draft.source==7 && t.editor.draft.hash[0]==42);
        }
        {
            t.editor.draft=Segment{42,challenge::ChiliadSeries,0,Challenges};
            t.adjust(2,1,false);
            t.describeSetup();
            assert(t.rows()==7 && strstr(t.label(2),"Chiliad (custom)") &&
                strstr(t.label(3),"Bonnet / Birdseye / Cobra"));
            assert(front::Page(t).rows[3].mark==front::Mark::Next);
            t.activate(3);
            t.describeSetup();
            assert(t.page==TitleMenu::OrderPage && strstr(t.label(1),"Scotch Bonnet Yellow Route"));
            t.adjust(0,1,false);
            t.describeSetup();
            assert(strstr(t.label(1),"Birdseye Winder"));
            t.activate(2);
            t.activate(6);
            t.activate(7);
            t.describeSetup();
            assert(t.page==TitleMenu::Setup && t.row==3 && strstr(t.label(3),"Birdseye Winder"));
            assert(t.activate(5)==TitleMenu::Publish);
            t.activate(4);
            assert(t.page==TitleMenu::Advanced);
            t.back();
            assert(t.row==4);
            t.host=false;
            t.activate(3);
            t.adjust(1,1,false);
            t.activate(4);
            assert(t.page==TitleMenu::OrderPage && t.editor.draft.order==Segment::playlist({1}));
            t.back();
            t.host=true;
        }
        {
            // The Races row opens the race list editor for hosts and guests.
            t.editor.draft=Segment::tournamentFrom(Segment{2,1},Segment::playlist({1,16,24}));
            t.describeSetup();
            assert(t.rows()==6 && strstr(t.label(2),"Races   3   Little Loop"));
            assert(front::Page(t).rows[2].mark==front::Mark::Next);
            t.activate(2);
            assert(t.page==TitleMenu::OrderPage && !strcmp(t.heading(),"Race list"));
            t.describeSetup();
            assert(!strcmp(t.label(0),"Race   1 of 3") && strstr(t.label(1),"LS   Little Loop"));
            assert(strstr(t.setupHint(),"LD_RCE1 race01"));
            t.adjust(1,1,false);
            assert(t.editor.draft.leg(0)==2);
            t.adjust(1,1,true);
            assert(t.editor.draft.leg(0)==9 && t.editor.draft.valid());
            t.activate(4);
            assert(t.editor.draft.legs()==4 && t.editor.draft.leg(1)==9 && t.editor.step==1);
            t.activate(3);
            assert(t.editor.draft.leg(2)==9 && t.editor.draft.leg(1)==16 && t.editor.step==2);
            t.activate(6);
            assert(t.editor.draft.legs()==1 && t.editor.draft.leg(0)==9 && t.editor.draft.valid());
            t.activate(5);
            assert(t.editor.draft.legs()==1);
            t.back();
            assert(t.page==TitleMenu::Setup && t.row==2);
            t.host=false;
            t.activate(2);
            assert(t.page==TitleMenu::OrderPage && strstr(t.setupHint(),"San Fierro"));
            const auto seen=t.editor.draft;
            t.adjust(1,1,false);
            t.activate(4);
            assert(t.editor.draft==seen);
            t.back();
            t.host=true;
        }
        t.editor={};
        t.adjust(0,1,false);
        t.adjust(2,1,true);
        assert(t.dirty && t.editor.draft.source==1 && t.editor.draft.first==12);
        t.activate(4);
        t.activate(1);
        t.adjust(2,1,false);
        assert(t.editor.draft.settings.items==presets[1].items);
        t.back();
        t.back();
        t.describeSetup();
        assert(strstr(t.label(0),"Slot 1") && t.activate(5)==TitleMenu::Publish);
        t.back();
        t.players=8;
        strcpy_s(t.roster[7],"P8 Runner");
        t.activate(2);
        assert(t.page==TitleMenu::Players && !strcmp(t.label(7),"P8 Runner"));
        {
            ScopedTitleScreen layout(&start,t);
            assert(start.items[9].action==2 && !start.items[10].action);
            for (int i=1;i<=8;++i) assert(start.items[i].y+26<start.items[i+1].y);
        }
        t.back();
        assert(t.page==TitleMenu::Room && t.row==2);
        t.back();
        assert(t.connected && t.page==TitleMenu::Closed);
        puts("Native lobby navigation and Start Game restoration passed");
        for (auto page:{TitleMenu::Home,TitleMenu::Join})
        {
            TitleMenu pending;
            pending.show(page);
            if (page==TitleMenu::Join) { pending.code="secret"; pending.row=1; }
            const std::string first=pending.label(0),prompt=pending.prompt();
            pending.beginConnection(1000);
            pending.busy=true;
            assert(pending.code.empty() && pending.deferLobby(1000) && pending.deferLobby(1299));
            assert(pending.page==page && first==pending.label(0) && prompt==pending.prompt());
            assert(pending.activate(pending.row)==TitleMenu::None);
            assert(pending.activate(pending.rows()-1)==TitleMenu::Leave);
            pending.busy=false;
            pending.connected=true;
            assert(!pending.deferLobby(1299) && pending.page==TitleMenu::Room && !pending.waiting);
        }
        TitleMenu slow;
        slow.show(TitleMenu::Home);
        slow.beginConnection(0xFFFFFFF0u);
        slow.busy=true;
        assert(slow.deferLobby(283) && !slow.deferLobby(284));
        assert(slow.page==TitleMenu::Room && slow.activate(0)==TitleMenu::Leave);
        puts("Fast and slow lobby transitions passed");
    }
    static constexpr int w=640,h=7200;
    static DWORD pixels[h][w];
    for (auto& row:pixels)
        for (auto& p:row) p=0x9E835E;
    int offset=0,spans=0,ink=0,right=0,bottom=0;
    auto rect=[&](int x,int y,int width,int height,DWORD color) {
        if (!spans || (x==16 && color==HudStyle::panelFill && y>=bottom+2 && y<=bottom+3))
        {
            right=x+width;
            bottom=y+height;
        }
        if (x<16 || x+width>right || right>=w || y<15 || y+height>bottom || bottom+offset>=h)
            fprintf(stderr,"Escaped panel x=%d y=%d right=%d bottom=%d offset=%d\n",x,y,right,bottom,offset);
        assert(x>=16 && x+width<=right && right<w && y>=15 && y+height<=bottom && bottom+offset<h);
        assert(++spans<42000); // High resolution HUDs can span two D3D batches.
        for (int j=y;j<y+height;++j)
            for (int i=x;i<x+width;++i)
            {
                auto& p=pixels[offset+j][i];
                DWORD c=0, a=color>>24;
                for (int k=0;k<24;k+=8)
                    c|=((((color>>k)&255)*a+((p>>k)&255)*(255-a))/255)<<k;
                p=c;
            }
        if (height==1) ++ink;
    };
    static Hud hud;
    {
        DisplayEditor editor;
        HudStyle style;
        GhostOpacity opacity;
        GhostLook color;
        assert(!editor.update(KeyRight,style,opacity,color) && style.values[0]==100);
        editor.open=true;
        assert(editor.update(KeyRight,style,opacity,color) && style.values[HudStyle::Size]==110);
        for (int row=0;row<DisplayEditor::Count;++row)
        {
            editor.row=row;
            color.values[GhostLook::Character]=row%characterCount;
            assert(editor.previewsGhost()==(row>=DisplayEditor::Ghosts && row<DisplayEditor::Emotes));
            for (bool automatic:{true,false})
            {
                color.values[GhostLook::Hue]=automatic ? 360 : 200;
                int drawn=0;
                hud.drawEditor(editor,style,opacity,color,[&](int x,int y,int w,int h,DWORD) {
                    assert(x>=0 && y>=0 && x+w<=Hud::editorWidth && y+h<=Hud::editorHeight);
                    ++drawn;
                });
                assert(drawn>300);
            }
        }
        // The colour is Auto until a hue is chosen, and wraps back to Auto.
        color={};
        editor.row=DisplayEditor::Saturation;
        editor.update(KeyRight,style,opacity,color);
        assert(!color.argb() && color.values[GhostLook::Saturation]==70);
        editor.row=DisplayEditor::Hue;
        editor.update(KeyRight,style,opacity,color);
        assert(color.values[GhostLook::Hue]==0 && color.argb()==0xFFFF4D4D);
        editor.update(KeyLeft,style,opacity,color);
        assert(color.automatic());
        assert(GhostLook::shade(120,100,100)==0xFF00FF00 && GhostLook::shade(240,100,100)==0xFF0000FF &&
            GhostLook::shade(0,0,100)==0xFFFFFFFF && GhostLook::shade(60,100,40)==0xFF666600);
        assert(editor.update(KeyUp,style,opacity,color) && editor.row==DisplayEditor::Character);
        editor.update(KeyRight,style,opacity,color);
        assert(color.character()==1 && !strcmp(characters[1].label,"Big Smoke"));
        editor.update(KeyLeft,style,opacity,color);
        editor.update(KeyLeft,style,opacity,color);
        assert(color.character()==characterCount-1);
        assert(editor.update(KeyUp,style,opacity,color) && editor.row==DisplayEditor::Ghosts);
        editor.update(KeyLeft,style,opacity,color);
        assert(opacity.percent==90);
        editor.row=DisplayEditor::Done;
        assert(!editor.update(KeyEnter,style,opacity,color) && !editor.open);
        editor.open=true;
        assert(!editor.update(KeyBack,style,opacity,color) && !editor.open);

        MainMenu menu;
        MenuContext context;
        SegmentMenu segment;
        for (bool quick:{false,true})
        {
            menu.quick=quick;
            menu.page=MainMenu::Main;
            menu.build(context);
            menu.focus=menu.count-1;
            assert(menu.focused()==MainMenu::Adjust);
            assert(menu.update(KeyEnter,KeyEnter,0,context,segment)==CmdAdjust && !menu.open());
        }
    }
    {
        // A gap in the middle and a short last page: 0 _ 2 3 4 5 | 6 7 _ _ _ _
        constexpr Gesture sparse[]={{1,"A"},{},{3,"C"},{4,"D"},{5,"E"},{6,"F"},{7,"G"},{8,"H"}};
        GestureWheel gaps;
        gaps.items=sparse;
        gaps.size=int(std::size(sparse));
        gaps.update(true,true,1,0,0);
        assert(gaps.choice==0);
        gaps.update(true,true,1,0,0);
        assert(gaps.choice==2);
        gaps.update(true,true,-1,0,0);
        assert(gaps.choice==0);
        // Changing to a page where the selected place is empty clears it.
        gaps.update(true,true,-1,0,0);
        assert(gaps.choice==5);
        gaps.update(true,true,0,0,0,1);
        assert(gaps.page==1 && gaps.choice<0);
        gaps.update(true,true,-1,0,0);
        assert(gaps.choice==1);
        gaps.update(true,true,1,0,0);
        assert(gaps.choice==0);
        // Pointing at an empty place selects nothing and draws no label.
        gaps.update(true,true,0,0,100);
        assert(gaps.choice<0);
        int bright=0;
        hud.drawWheel(gaps,[](int,int,int,int,DWORD) {},
            [&](float,float,float,float,float,float,float,float,DWORD color) { bright+=color==0xFF76F1D9; });
        assert(!bright && gaps.update(true,false,0,0,0)<0 && !gaps.open);
        gaps.update(true,true,1,0,0);
        assert(gaps.update(true,false,0,0,0)==6);
        // Hidden gestures leave their place empty until the player allows them.
        constexpr Gesture marked[]={{1,"A"},{2,"B",nullptr,nullptr,Loop|Nsfw},{3,"C"}};
        GestureWheel filtered;
        filtered.items=marked;
        filtered.size=int(std::size(marked));
        for (bool hide:{true,false})
        {
            filtered.hideNsfw=hide;
            assert(!filtered.label(1)==hide);
            filtered.update(true,true,1,0,0);
            filtered.update(true,true,1,0,0);
            assert(filtered.update(true,false,0,0,0)==(hide ? 2 : 1));
        }
        // A page with nothing on it cannot select or hang.
        gaps.size=6;
        gaps.update(true,true,1,0,0);
        assert(gaps.page==1 && gaps.choice<0 && gaps.update(true,false,0,0,0)<0);
    }
    GestureWheel wheel;
    assert(wheel.update(true,true,0,0,0)<0 && wheel.open && wheel.choice<0);
    for (int slot=0;slot<GestureWheel::total;++slot)
    {
        const int i=slot%GestureWheel::count;
        const auto& item=gestures[slot];
        if (slot && !i) wheel.update(true,true,0,0,0,1);
        if (!item.label) continue;
        assert(item.block ? item.clip && item.id<0 && strlen(item.block)<16 : item.id>=0 && !item.clip);
        for (int j=0;j<slot;++j)
        {
            const auto& other=gestures[j];
            assert(!item.block ? other.block || item.id!=other.id :
                !other.block || _stricmp(item.block,other.block) || _stricmp(item.clip,other.clip));
        }
        const float a=i*GestureWheel::step;
        wheel.update(true,true,0,100*std::sin(a),-100*std::cos(a));
        assert(wheel.choice==i && wheel.index(i)==slot);
        unsigned spansDrawn{},highlight{};
        hud.drawWheel(wheel,[&](int x,int y,int width,int height,DWORD) {
            assert(x>=-180 && x+width<=180 && y>=-180 && y+height<=210);
            ++spansDrawn;
        },[&](float,float,float,float,float,float,float,float,DWORD color) {
            if (color==0xFF76F1D9) ++highlight;
        });
        assert(spansDrawn>100 && highlight==16);
        assert(wheel.update(true,false,0,0,0)==slot && !wheel.open);
        assert(wheel.update(true,false,0,0,0)<0);
    }
    assert(wheel.page==GestureWheel::pages-1);
    wheel.update(true,true,0,0,0,1);
    assert(!wheel.page && wheel.choice<0);
    wheel.update(true,true,0,0,0,-1);
    assert(wheel.page==GestureWheel::pages-1 && wheel.update(true,false,0,0,0)<0);
    wheel.update(true,true,-1,0,0);
    assert(wheel.label(wheel.choice) && wheel.index(wheel.choice)==GestureWheel::total-1);
    wheel.update(true,true,1,0,0,1);
    assert(wheel.choice==0 && !wheel.page);
    assert(wheel.update(false,true,0,0,0)<0 && !wheel.open);
    assert(wheel.update(true,true,1,0,0)<0 && !wheel.open);
    assert(wheel.update(true,false,0,0,0)<0);
    for (int digit=-1;digit<=3;++digit)
    {
        int left=1920,rightEdge=0,top=1080,low=0,drawn=0;
        bool inked=false;
        hud.drawCountdown(1920,1080,digit,[&](int x,int y,int w,int h,DWORD color) {
            left=(std::min)(left,x);
            rightEdge=(std::max)(rightEdge,x+w);
            top=(std::min)(top,y);
            low=(std::max)(low,y+h);
            inked|=(color&0xffffff)==(digit ? 0xFFB23Fu : 0x76E04Au);
            ++drawn;
        });
        if (digit<0) assert(!drawn);
        else assert(inked && drawn>100 && drawn<12000 && abs(left+rightEdge-1920)<45 &&
            abs(top+low-1080)<50 && low-top>80);
    }
    for (const auto size:{SIZE{640,448},SIZE{1920,1080}})
        for (int step=-1;step<=3;++step)
        {
            bool heading=false,number=false;
            hud.drawNewGame(size.cx,size.cy,Segment::fresh(Taxi),step,[&](int x,int y,int w,int h,DWORD color) {
                assert(x>=0 && y>=0 && x+w<=size.cx && y+h<=size.cy);
                heading|=color==0xFFFFBB91;
                number|=color==0xFFFFB23F || color==0xFF76E04A;
            });
            assert(heading==(step!=0) && number==(step>=0));
        }
    const BuildLabel fallback(nullptr,26),build(GetModuleHandleW(nullptr),26);
    assert(strstr(fallback.text,modVersion) && strstr(fallback.text,"  p26"));
    const size_t prefix=strlen(fallback.text);
    assert(!strncmp(fallback.text,build.text,prefix) && build.text[prefix]=='-');
    assert(strlen(build.text)==prefix+9 && strspn(build.text+prefix+1,"0123456789ABCDEF")==8);
    puts(build.text);
    for (const auto size : {SIZE{640,448},SIZE{800,600},SIZE{1280,720},SIZE{1920,1080},
                            SIZE{2560,1440},SIZE{3840,2160}})
    {
        int lines=0;
        hud.drawVersion(size.cx,size.cy,build.text,[&](int x,int y,int w,int h,DWORD) {
            assert(x>=size.cx*10/640 && x+w<=size.cx);
            assert(y>=size.cy*9/10 && y+h<=size.cy-size.cy*18/448);
            ++lines;
        });
        assert(lines>100 && lines<131064/6);
    }
    static Replay replay;
    Sample s{};
    s.health=100;
    auto panel=[&](const char* race,const char* network="P1   DEMO   2 ONLINE   F6 002-005") {
        spans=ink=0;
        hud.drawPanel(replay,47297,s,"MESH",network,race,rect);
        assert(ink>100);
        offset+=bottom;
    };
    panel("RACE  00:47.297");
    panel("8/8 READY  F10 START","P1   HOST   8 ONLINE");
    panel("START IN 3  F9 CANCEL");
    panel(nullptr,nullptr);
    hud.details=true;
    replay.record(0,s);
    panel("RACE  00:47.297");
    offset+=5;
    spans=ink=0;
    SegmentMenu menu;
    menu.update(SegmentMenu::Menu,-1,false,{});
    // The retired clock, weather and weather sync rows are skipped. The
    // order row sits between the finish and the start settings.
    menu.field=2;
    menu.update(SegmentMenu::Down,-1,false,{});
    assert(menu.field==SegmentMenu::orderField);
    menu.update(SegmentMenu::Down,-1,false,{});
    assert(menu.field==6);
    menu.update(SegmentMenu::Up,-1,false,{});
    assert(menu.field==SegmentMenu::orderField);
    menu.update(SegmentMenu::Up,-1,false,{});
    assert(menu.field==2);
    menu.field=6;
    menu.update(SegmentMenu::Left,-1,false,{});
    assert(menu.draft.settings.health==100 && menu.draft.settings.valid());
    menu.draft.settings={};
    menu.field=1;
    hud.drawMenu(menu,rect);
    assert(ink>100);
    offset+=bottom;
    spans=ink=0;
    menu.draft={57,93,0,0};
    menu.draft.settings={100,51,0};
    menu.draft.settings.items=presets[5].items;
    menu.draft.settings.items[2].ammo=125;
    menu.field=11;
    menu.online=true;
    menu.result=saves::Result::Protected;
    hud.drawMenu(menu,rect);
    assert(ink>100);
    menu.draft={14,2+12,0,RaceWin};      // San Fierro Hills
    menu.field=2;
    offset+=bottom;
    spans=ink=0;
    hud.drawMenu(menu,rect);
    assert(ink>100);
    menu.draft={2,8,0,Trucking};
    menu.draft.source=2;
    menu.result=saves::Result::None;
    menu.field=SegmentMenu::sourceField;
    offset+=bottom;
    spans=ink=0;
    hud.drawMenu(menu,rect);
    menu.guest=true;
    menu.draft={42,1,0,RaceWin};
    menu.draft.source=4;
    menu.draft.hash={24,36,47,85};
    menu.downloaded=42;
    offset+=bottom;
    spans=ink=0;
    hud.drawMenu(menu,rect);
    menu.guest=false;
    menu.draft={2,86,0,Story};
    menu.draft.order=menu.draft.story();
    menu.field=0;
    offset+=bottom;
    spans=ink=0;
    hud.drawMenu(menu,rect);
    menu.editingOrder=true;
    menu.step=26;
    offset+=bottom;
    spans=ink=0;
    hud.drawMenu(menu,rect,true);
    menu.editingOrder=false;
    menu.field=SegmentMenu::orderField;
    offset+=bottom;
    spans=ink=0;
    hud.drawMenu(menu,rect);
    assert(ink>100);
    // The full fallback page, offline and as a racing host.
    MainMenu main;
    MenuContext context{};
    context.roomFile=true;
    main.page=MainMenu::Main;
    main.build(context);
    offset+=bottom;
    spans=ink=0;
    hud.drawMain(main,context,1000,"",nullptr,rect);
    assert(ink>100 && main.count==8);
    context.link=MenuContext::Online;
    context.host=context.roomCode=context.racing=context.ready=context.finishable=true;
    context.results=context.take=context.prepared=true;
    strcpy_s(context.segment,"002 - 005");
    main.build(context);
    main.focus=main.count-1;
    main.update(KeyUp,KeyUp,2000,context,menu);
    assert(main.focused()==MainMenu::Details);
    while (main.focused()!=MainMenu::Reset) main.update(KeyUp,KeyUp,3000,context,menu);
    offset+=bottom;
    spans=ink=0;
    hud.drawMain(main,context,3000,"P1   HOST   3 ONLINE","RACE  01:02.003",rect);
    assert(ink>100);
    // One Enter (or click) acts at once.
    assert(main.update(KeyEnter,KeyEnter,3500,context,menu)==CmdReset && !main.open());
    main.page=MainMenu::Main;
    main.build(context);
    main.focus=int(std::find(main.items,main.items+main.count,MainMenu::Stop)-main.items);
    assert(main.focus<main.count && main.update(KeyEnter,0,3510,context,menu)==CmdStop && main.open());
    // Mouse: rows record where they were drawn; hovering selects, a click chooses.
    {
        Hotspots spots;
        hud.spots=&spots;
        MenuContext offline{};
        MainMenu mouse;
        mouse.page=MainMenu::Main;
        mouse.build(offline);
        offset+=bottom;
        spans=ink=0;
        hud.drawMain(mouse,offline,1000,"",nullptr,rect);
        assert(spots.count==mouse.count+1);
        auto centre=[&](Hotspots::Kind kind,int index) {
            for (int i=0;i<spots.count;++i)
                if (spots.spots[i].kind==kind && spots.spots[i].index==index)
                    return Pointer{spots.spots[i].x+spots.spots[i].w/2,spots.spots[i].y+spots.spots[i].h/2,true,false,0};
            assert(false);
            return Pointer{};
        };
        auto hover=centre(Hotspots::Row,2);
        assert(!mouse.update(0,0,1100,offline,menu,hover,&spots) && mouse.focus==2);
        auto click=centre(Hotspots::Row,1);
        click.click=true;
        MenuContext connected{};
        connected.link=MenuContext::Online;
        connected.host=connected.roomCode=true;
        // The row for Create became Leave just before a mouse click.
        assert(!mouse.update(0,0,1150,connected,menu,click,&spots) && mouse.open());
        assert(mouse.update(0,0,1200,offline,menu,click,&spots)==CmdCreate && !mouse.open());
        // Setup page: a click on a row selects it; > changes the value.
        SegmentMenu setup;
        setup.update(SegmentMenu::Menu,-1,false,{});
        mouse.page=MainMenu::Setup;
        spots.clear();
        hud.drawMenu(setup,[&](int,int,int,int,DWORD) {});
        auto armourRow=centre(Hotspots::Field,7);
        armourRow.click=true;
        setup.update(mouse.update(0,0,1300,offline,setup,armourRow,&spots),-1,false,{});
        assert(setup.field==7);
        spots.clear();
        hud.drawMenu(setup,[&](int,int,int,int,DWORD) {});
        Pointer plus{};
        for (int i=0;i<spots.count;++i)
            if (spots.spots[i].kind==Hotspots::Field && spots.spots[i].keys==KeyRight)
                plus={spots.spots[i].x+3,spots.spots[i].y+3,true,true,0};
        assert(plus.click);
        setup.update(mouse.update(0,0,1400,offline,setup,plus,&spots),-1,false,{});
        assert(setup.draft.settings.armour==1);
        // The Order row opens the editor; Back there returns.
        auto order=centre(Hotspots::Field,SegmentMenu::orderField);
        order.click=true;
        setup.update(mouse.update(0,0,1500,offline,setup,order,&spots),-1,false,{});
        assert(setup.editingOrder);
        spots.clear();
        hud.drawMenu(setup,[&](int,int,int,int,DWORD) {});
        auto step=centre(Hotspots::Step,2);
        step.click=true;
        setup.update(mouse.update(0,0,1600,offline,setup,step,&spots),-1,false,{});
        assert(setup.step==2);
        setup.editingOrder=false;
        setup.draft=Segment::fresh(Taxi);
        spots.clear();
        hud.drawMenu(setup,[&](int,int,int,int,DWORD) {});
        for (int i=0;i<spots.count;++i)
            if (spots.spots[i].kind==Hotspots::Field)
                assert(spots.spots[i].index!=1 && spots.spots[i].index!=SegmentMenu::orderField);
        hud.spots=nullptr;
    }
    {
        MenuContext host{};
        host.link=MenuContext::Online;
        host.host=host.canChangeRole=true;
        MainMenu m;
        m.page=MainMenu::Main;
        m.build(host);
        assert(m.focused()==MainMenu::Role && m.update(KeyEnter,0,10,host,menu)==CmdRole);
        host.hostOnly=true;
        m.build(host);
        assert(std::find(m.items,m.items+m.count,MainMenu::Ready)==m.items+m.count);
        assert(std::find(m.items,m.items+m.count,MainMenu::Start)!=m.items+m.count);
    }
    // A guest sees one row for the host's save, with its progress.
    {
        MenuContext guestView{};
        guestView.link=MenuContext::Online;
        guestView.canPrepare=guestView.download=true;
        guestView.progress=42;
        MainMenu g;
        g.build(guestView);
        const char* name{};
        char value[40]{};
        bool found=false;
        for (int i=0;i<g.count;++i)
            if (g.items[i]==MainMenu::Prepare) { found=true; g.focus=i; }
        assert(found);
        g.describe(MainMenu::Prepare,guestView,0,name,value);
        assert(!strcmp(name,"Download host's save") && !strcmp(value,"42%"));
        g.page=MainMenu::Main;
        SegmentMenu idle;
        assert(g.update(KeyEnter,KeyEnter,10,guestView,idle)==CmdPrepare && g.open());
        guestView.progress=100;
        guestView.prepareError="Slot 8 protected. No changes made.";
        g.describe(MainMenu::Prepare,guestView,20,name,value);
        assert(!strcmp(value,"Failed") && strstr(g.hint(guestView),"protected"));
        guestView.racing=guestView.ready=true;
        g.build(guestView);
        g.describe(MainMenu::Ready,guestView,30,name,value);
        assert(!strcmp(name,"Cancel countdown"));
        guestView.running=true;
        g.build(guestView);
        assert(std::find(g.items,g.items+g.count,MainMenu::Ready)==g.items+g.count);
    }
    offset+=bottom;
    spans=ink=0;
    Board board;
    board.route=Route({2,5,0,0});
    board.add(0,{65200,1,1},false);
    board.add(1,{59910,1,0},false);
    board.add(2,{117821,2,1},false);
    board.add(3,{},true);
    board.early=5;
    board.rank();
    // The widest legal name must keep the board inside the panel.
    strcpy_s(board.names[0].data(),13,"Jeff");
    strcpy_s(board.names[1].data(),13,"WWWWWWWWWWWW");
    SplitLog log;
    log.record(1,0,{59000,1});
    log.record(1,1,{59910,1});
    log.record(1,2,{117821,2});
    log.record(1,4,{120000,3});
    log.record(1,5,{185432,3});
    board.compare(log,1);
    assert(board.rows[0].gap==0 && board.rows[1].slot==1 && board.rows[1].gap==910);
    assert(board.rows[2].slot==0 && board.rows[2].gap==6200 && board.rows[3].gap==-1);
    hud.details=false;
    replay.mode=Replay::Idle;
    hud.drawPanel(replay,47297,s,"MESH","P1   HOST   4 ONLINE   F6 002-005",
        "RACE  02:14.821",rect,&board);
    assert(ink>100);
    BITMAPFILEHEADER f{};
    BITMAPINFOHEADER b{};
    f.bfType=0x4D42;
    f.bfOffBits=sizeof(f)+sizeof(b);
    f.bfSize=f.bfOffBits+sizeof(pixels);
    b.biSize=sizeof(b);
    b.biWidth=w;
    b.biHeight=-h;
    b.biPlanes=1;
    b.biBitCount=32;
    FILE* out{};
    if (fopen_s(&out,"hud-preview.bmp","wb")) return 1;
    fwrite(&f,sizeof(f),1,out);
    fwrite(&b,sizeof(b),1,out);
    fwrite(pixels,sizeof(pixels),1,out);
    const auto rc=fclose(out);
    offset=0;
    spans=ink=0;
    for (int i=4;i<8;++i) board.add(i,{i==5 ? 185432ul : 120000ul,3,1},false);
    board.rank();
    board.compare(log,1);
    hud.details=true;
    strcpy_s(board.diagnostic,"Script: INTRO2    Pass: INTRO_1");
    replay.record(0,s);
    hud.drawPanel(replay,47297,s,"MESH","P1   HOST   8 ONLINE   F6 002-005",
        "RACE  02:14.821",rect,&board,{23,999});
    assert(ink>100);
    for (const auto& entry:checkpoints)
    {
        spans=ink=0;
        menu.draft={BYTE(entry.number),BYTE(entry.number),BYTE(entry.satchel),0};
        menu.draft.settings.items=presets[entry.number%std::size(presets)].items;
        menu.field=entry.number%SegmentMenu::fields;
        menu.result=saves::Result(entry.number%7);
        hud.drawMenu(menu,rect);
        assert(ink>100);
    }
    // Ghost tags: slot fallback and the widest legal name.
    for (const char* name:{"P2","Jeff","WWWWWWWWWWWW"})
    {
        spans=ink=0;
        offset=0;
        right=0;
        hud.tag(200,40,name,rect);
        assert(ink>5);
    }
    menu.editingOrder=true;
    menu.draft={2,86,0,Story};
    for (unsigned i=0;i<menu.draft.story().count;++i)
    {
        spans=ink=0;
        menu.step=int(i);
        menu.guest=i%2==0;
        hud.drawMenu(menu,rect);
        assert(ink>100);
    }
    // Finish notices and the final table stay inside a 640 x 480 screen.
    {
        int screenInk=0;
        static DWORD shot[480][640];
        for (auto& row:shot) for (auto& p:row) p=0x6E8E5A;
        auto screen=[&](int x,int y,int width,int height,DWORD color) {
            assert(x>=0 && y>=0 && x+width<=640 && y+height<=480);
            ++screenInk;
            const DWORD a=color>>24;
            for (int j=y;j<y+height;++j)
                for (int i=x;i<x+width;++i)
                {
                    DWORD& p=shot[j][i], c=0;
                    for (int k=0;k<24;k+=8)
                        c|=((((color>>k)&255)*a+((p>>k)&255)*(255-a))/255)<<k;
                    p=c;
                }
        };
        auto save=[&](const char* name) {
            BITMAPFILEHEADER f{};
            BITMAPINFOHEADER b{};
            f.bfType=0x4D42;
            f.bfOffBits=sizeof(f)+sizeof(b);
            f.bfSize=f.bfOffBits+sizeof(shot);
            b.biSize=sizeof(b);
            b.biWidth=640;
            b.biHeight=-480;
            b.biPlanes=1;
            b.biBitCount=32;
            FILE* out{};
            if (fopen_s(&out,name,"wb")) return;
            fwrite(&f,sizeof(f),1,out);
            fwrite(&b,sizeof(b),1,out);
            fwrite(shot,sizeof(shot),1,out);
            fclose(out);
            for (auto& row:shot) for (auto& p:row) p=0x6E8E5A;
        };
        Hotspots compact;
        compact.width=640;
        compact.height=480;
        hud.spots=&compact;
        MenuContext full{};
        full.link=MenuContext::Online;
        full.host=full.roomCode=full.results=full.take=full.canPrepare=full.sharing=true;
        full.prepareError="Slot 8 protected. No changes made.";
        strcpy_s(full.segment,"Whirly Bird Waypoint (air)");
        main.build(full);
        for (int i=0;i<main.count;++i)
            if (main.items[i]==MainMenu::Prepare) main.focus=i;
        hud.drawMain(main,full,9999,"WWWWWWWWWWWW(8)   HOST   8 ONLINE   NO RELAY 089 SPLITS",
            "GhostRun > Share my save + prepare slot 8",screen);
        for (int i=0;i<compact.count;++i)
        {
            const auto& hit=compact.spots[i];
            assert(hit.y>=0 && hit.y+hit.h<=480);
        }
        save("menu-compact.bmp");
        hud.drawMenu(menu,screen);
        save("order-compact.bmp");
        hud.spots=nullptr;
        SegmentMenu loadout;
        loadout.draft.settings.items=presets[6].items;
        loadout.field=9;
        hud.drawMenu(loadout,screen);
        save("loadout-1.bmp");
        loadout.field=20;
        hud.drawMenu(loadout,screen);
        save("loadout-2.bmp");
        Board school;
        school.route=Route(Segment{58,31,0,RaceWin});
        school.add(0,{76540,9,1},false);
        school.add(1,{88540,9,1},false);
        school.add(2,{89100,8,0},false);
        school.schoolTest[0]=10;
        school.schoolTest[1]=3;
        school.rows[1].gap=12000;
        strcpy_s(school.names[0].data(),13,"Jeff");
        strcpy_s(school.names[1].data(),13,"Adsharega");
        strcpy_s(school.names[2].data(),13,"Krzywy");
        assert(!strcmp(school.task(school.rows[0]),"Parachute onto Target"));
        assert(!strcmp(school.task(school.rows[1]),"Circle Airstrip"));
        assert(!strcmp(school.task(school.rows[2]),"Barrel Roll"));
        hud.details=false;
        hud.drawPanel(replay,47297,s,"MESH","P1   HOST   3 ONLINE","RACE  01:34.821",screen,&school);
        save("school-standings.bmp");
        Board hill;
        hill.route=Route(Segment{42,challenge::ChiliadSeries,0,Challenges});
        hill.names=school.names;
        hill.add(0,{0,0,1},false);
        hill.add(1,{0,0,1},false);
        hill.add(2,{},true);
        hill.sub[0]={2,19};
        hill.sub[1]={5,19};
        hill.sub[2]={8,19};
        assert(!hill.progressFor(hill.rows[2]).total);
        hud.drawPanel(replay,47297,s,"MESH","P1   HOST   3 ONLINE","RACE  01:34.821",screen,&hill);
        save("chiliad-standings.bmp");
        MainMenu quick;
        quick.quick=true;
        quick.page=MainMenu::Main;
        full.canReady=full.canStart=true;
        quick.build(full);
        compact.clear();
        hud.spots=&compact;
        hud.drawMain(quick,full,9999,"Jeff   HOST   3 ONLINE","3/3 READY",screen);
        save("quick-compact.bmp");
        DisplayEditor editor;
        editor.open=true;
        editor.row=DisplayEditor::Hue;
        hud.drawEditor(editor,{}, {}, {},screen);
        save("editor-compact.bmp");
        HudStyle style;
        style.values[HudStyle::Size]=50;
        hud.drawPanel(replay,47297,s,"MESH","P1   HOST   3 ONLINE","RACE  01:34.821",screen,&school,{},nullptr,style);
        save("school-small.bmp");
        for (int i=3;i<8;++i) school.add(i,{76540,9,1},false);
        for (auto& name:school.names) strcpy_s(name.data(),13,"WWWWWWWWWWWW");
        const auto square=ui::pixelShape(1920,1080,2560,1440);
        assert(square.x==1 && square.y==1);
        const auto wide=ui::pixelShape(1280,960,1920,1080);
        assert(wide.x==1 && std::abs(wide.y-4.f/3)<.001f);
        for (const auto size:{SIZE{640,448},SIZE{800,600},SIZE{1280,720},SIZE{1366,768},
            SIZE{1920,1080},SIZE{2560,1440},SIZE{3440,1440},SIZE{3840,2160},
            SIZE{1280,960},SIZE{1600,900},SIZE{1600,1200}})
        {
            hud.pixels={};
            if (size.cx==1280 && size.cy==960) hud.pixels=wide;
            if (size.cx==1600 && size.cy==900) hud.pixels=ui::pixelShape(1600,900,1200,900);
            if (size.cx==1600 && size.cy==1200) hud.pixels=ui::pixelShape(1600,1200,1936,1119);
            const auto k=ui::menuScale(size.cx,size.cy,hud.pixels);
            compact.width=size.cx;
            compact.height=size.cy;
            int drawn=0,partial=0;
            auto check=[&](int x,int y,int width,int height,DWORD color) {
                if (x<0 || y<0 || width<=0 || height<=0 || x+width>size.cx || y+height>size.cy)
                    fprintf(stderr,"%ldx%ld escaped: %d,%d %dx%d\n",size.cx,size.cy,x,y,width,height);
                assert(x>=0 && y>=0 && width>0 && height>0 && x+width<=size.cx && y+height<=size.cy);
                ++drawn;
                if (height==1 && (color>>24)>0 && (color>>24)<255) ++partial;
            };
            for (auto* page:{&quick,&main})
            {
                compact.clear();
                hud.drawMain(*page,full,9999,"Jeff   HOST   3 ONLINE","3/3 READY",check);
                assert(compact.count==page->count+1);
                for (int i=0;i<compact.count;++i)
                {
                    const auto& hit=compact.spots[i];
                    assert(hit.x>=0 && hit.y>=0 && hit.x+hit.w<=size.cx && hit.y+hit.h<=size.cy);
                    assert(compact.at(hit.x+hit.w/2,hit.y+hit.h/2)==&hit);
                }
            }
            compact.clear();
            hud.drawMenu(menu,check);
            compact.clear();
            hud.drawMenu(loadout,check);
            hud.drawEditor(editor,{}, {}, {},check,k);
            for (int percent:{50,60,70,80,90,100,130,200})
            {
                style.values[HudStyle::Size]=percent;
                hud.details=true;
                for (int corner=0;corner<4;++corner)
                {
                    style.values[HudStyle::Corner]=corner;
                    drawn=partial=0;
                    hud.drawPanel(replay,47297,s,"MESH","WWWWWWWWWWWW   HOST   8 ONLINE   NO RELAY 089 SPLITS",
                        "RACE  01:34.821",check,&school,{23,999},nullptr,style,size.cx,size.cy);
                    assert(drawn>500 && partial>100);
                    const auto box=hud.editorLayout(size.cx,size.cy,k,corner);
                    assert(hud.previewWidth+int(std::round(k.x*Hud::editorWidth))+32<=size.cx ||
                        hud.previewHeight+int(std::round(k.y*Hud::editorSize(box.rows)))+25<=size.cy);
                    editor.row=corner==0 ? 0 : corner==1 ? int(DisplayEditor::Done) : int(DisplayEditor::Character);
                    hud.drawEditor(editor,style,{}, {},[&](int x,int y,int width,int height,DWORD color) {
                        check(box.left+x,box.top+y,width,height,color);
                    },k,box.rows);
                }
            }
        }
        hud.pixels={};
        hud.details=false;
        hud.spots=nullptr;
        puts("F6 hit testing, native glyph coverage and HUD bounds from 640x448 to 4K passed");
        Board race;
        race.route=Route(Segment{2,5,0,0});
        race.local=1;
        strcpy_s(race.names[0].data(),13,"Jeff");
        strcpy_s(race.names[1].data(),13,"Kacper");
        const unsigned last=race.route.count;
        auto standings=[&](DWORD a,DWORD b,bool aDone,bool bDone,bool bOut=false) -> Board& {
            race.count=0;
            race.add(0,{a,BYTE(aDone ? last : last-1)},false);
            race.add(1,bOut ? Progress{} : Progress{b,BYTE(bDone ? last : last-1)},bOut);
            return race;
        };
        FinishFeed feed;
        feed.update(1000,standings(60000,0,false,false),7);
        assert(!feed.toasts[0].text[0] && !feed.banner && !feed.results);
        feed.update(2000,standings(61000,0,true,false),7);
        assert(strstr(feed.toasts[0].text,"Jeff finished 1st") && !feed.banner && !feed.results);
        feed.update(3000,standings(61000,65500,true,true),7);
        assert(feed.banner && !strcmp(feed.bannerPlace,"2nd of 2") && !strcmp(feed.bannerTime,"01:05.500"));
        assert(feed.results && feed.shown && feed.lineCount==2 && feed.lines[1].gap==4500 && feed.lines[1].local);
        screenInk=0;
        hud.drawFeed(feed,3100,640,480,true,screen);
        assert(screenInk>300);
        save("results-preview.bmp");
        feed.toggle();
        screenInk=0;
        hud.drawFeed(feed,3200,640,480,true,screen);
        assert(screenInk>100 && !feed.shown);
        save("finish-preview.bmp");
        // The table stays after the clock reset, until the next race runs.
        Board empty;
        feed.update(4000,empty,8);
        assert(feed.results);
        feed.update(5000,standings(1000,0,false,false),8);
        assert(!feed.results && !feed.banner);
        // A runner who left is DNF; the table appears once the rest finish.
        feed.update(6000,standings(70000,0,true,false,true),8);
        assert(feed.results && feed.lines[1].dnf && !feed.lines[0].dnf);
        feed.toggle();
        feed.update(6100,standings(70000,69500,true,true),8);
        assert(!feed.shown && feed.lines[0].local && feed.lines[1].gap==500);
        feed.update(6200,standings(100,0,true,false,true),8);
        assert(race.rows[0].slot==1 && !race.rows[0].offline && race.rows[1].progress.split==70000);
        // P1 finishes, then leaves while P2 is racing. A new P1 cannot
        // inherit the place or erase the time already seen for this race.
        feed.update(6300,standings(40000,0,true,false),10);
        race.names[0]={};
        standings(0,44000,false,true).rows[0].offline=true;
        feed.update(6400,race,10);
        assert(feed.results && !feed.lines[0].dnf && feed.lines[0].time==40000);
        assert(!strcmp(feed.lines[0].name,"Jeff") && feed.lines[1].gap==4000);
        assert(!strcmp(feed.bannerPlace,"2nd of 2"));
        feed.begin(11);
        assert(!feed.results);
        // Joining mid-race does not announce earlier finishes.
        FinishFeed late;
        late.update(7000,standings(61000,0,true,false),9);
        assert(!late.toasts[0].text[0]);
        puts("Finish notices and results passed");
    }
    return rc;
}
