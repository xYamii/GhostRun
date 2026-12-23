#include "Live.h"
#include "FrontMenu.h"
#include "NativeMenu.h"
#include "core/packs/Writer.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <memory>

using namespace ghost;

static void put(BYTE* base,unsigned at,const void* value,size_t size) { memcpy(base+at,value,size); }
template<class T> static void put(BYTE* base,unsigned at,T value) { put(base,at,&value,sizeof(value)); }

static void testStory()
{
    assert(storyMission(1) && !storyMission(0) && !storyMission(missionCount+1));
    assert(!strcmp(storyMission(anyPercentEnd)->title,"Keep Your Friends Close"));
    for (unsigned i=0;i<missionCount;++i)
        for (unsigned j=0;j<i;++j)
            assert(missions[i].flag!=missions[j].flag && strcmp(missions[i].thread,missions[j].thread));
    const auto all=StoryOrder::range(1,missionCount);
    assert(all.count==missionCount && all.valid());
    auto twice=StoryOrder::range(1,3);
    twice.ids[2]=1;
    assert(!twice.valid());
}

static void testSegments()
{
    const auto fresh=Segment::startOver();
    assert(fresh.valid() && fresh.newGame() && fresh.story().count==anyPercentEnd);
    assert(Segment{}.valid());
    auto slot=Segment::fromSlot(3);
    assert(slot.valid() && !slot.newGame());
    slot.source=0;
    assert(!slot.valid());                  // a save start needs a source
    auto bad=fresh;
    bad.settings.health=50;
    assert(!bad.valid());                   // a New Game keeps its own health
    bad=fresh; bad.first=2; assert(!bad.valid());
    bad=fresh; bad.reserved[3]=1; assert(!bad.valid());
    assert(lan::setupId(fresh)!=lan::setupId(Segment::startOver(5)));

    SegmentMenu menu;
    menu.update(SegmentMenu::Menu,-1,false,{});
    assert(menu.visible && menu.draft.source==1);
    menu.update(SegmentMenu::Left,-1,false,{});
    assert(menu.draft.newGame() && menu.draft.valid() && menu.draft.first==1);
    assert(menu.skipped(SegmentMenu::startField) && menu.hidden(SegmentMenu::healthField));
    menu.update(SegmentMenu::Right,-1,false,{});
    assert(menu.draft.source==1 && menu.draft.valid());
    menu.setCheckpoint(SegmentMenu::startField,30);
    assert(menu.draft.first==30 && menu.draft.last==30);
    menu.field=SegmentMenu::armourField;
    menu.update(SegmentMenu::Right,-1,false,{});
    assert(menu.draft.settings.armour==1);  // zero armour, chosen explicitly
}

static void testSave()
{
    auto block=std::make_unique<saves::Block>();
    block->fill(0);
    memcpy(block->data()+236,"SCR",4);
    (*block)[1000]=77;
    DWORD sum=0;
    for (DWORD i=0;i<saves::fileSize-4;++i) sum+=(*block)[i];
    memcpy(block->data()+saves::fileSize-4,&sum,4);
    assert(saves::validSave(*block));
    (*block)[1000]=78;
    assert(!saves::validSave(*block));
    (*block)[1000]=77;
    (*block)[saves::size-1]=1;              // transfer padding must stay empty
    assert(!saves::validSave(*block));
    assert(saves::practiceSlot("C:\\x\\GTAVCsf8.b") && !saves::practiceSlot("C:\\x\\GTAVCsf7.b"));
}

static std::unique_ptr<saves::Block> makeSave(BYTE mark)
{
    auto block=std::make_unique<saves::Block>();
    block->fill(0);
    memcpy(block->data()+236,"SCR",4);
    (*block)[1000]=mark;
    DWORD sum=0;
    for (DWORD i=0;i<saves::fileSize-4;++i) sum+=(*block)[i];
    memcpy(block->data()+saves::fileSize-4,&sum,4);
    return block;
}
// Slot 8 is always replaced, and every save it held stays recoverable.
static void testSlot()
{
    namespace fs=std::filesystem;
    const auto folder=fs::temp_directory_path()/("GhostRunVC-"+std::to_string(GetCurrentProcessId()));
    fs::create_directory(folder);
    const auto slot=folder/"GTAVCsf8.b";
    auto put=[&](const BYTE* data,size_t size) {
        std::ofstream(slot,std::ios::binary).write(reinterpret_cast<const char*>(data),size);
    };
    auto read=[](const fs::path& path) {
        std::ifstream in(path,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in),{});
    };
    auto text=[](const saves::Block& b) { return std::string(reinterpret_cast<const char*>(b.data()),saves::fileSize); };
    auto backups=[&](const std::string& content) {
        int n=0;
        for (auto& e:fs::directory_iterator(folder)) n+=e.path().extension()==".grbak" && read(e.path())==content;
        return n;
    };
    auto stage=[&](const saves::Block& b) {
        SaveHash hash{};
        assert(saves::digest(b,hash));
        return saves::commit(slot.c_str(),b,hash);
    };
    const auto own=makeSave(1), first=makeSave(2), second=makeSave(3);
    assert(stage(*first)==saves::Result::Loaded && read(slot)==text(*first));       // empty slot
    put(own->data(),saves::fileSize);
    for (int round=0;round<2;++round)                                                // the player's own save
    {
        assert(stage(*second)==saves::Result::Loaded && read(slot)==text(*second));
        assert(backups(text(*own))==1);
        put(own->data(),saves::fileSize);
    }
    auto damaged=*own;
    damaged[2000]=9;
    put(damaged.data(),saves::fileSize);
    assert(stage(*first)==saves::Result::Loaded && backups(text(damaged))==1);
    put(own->data(),500);                                                            // wrong size
    assert(stage(*first)==saves::Result::Loaded && read(slot)==text(*first));
    assert(backups(text(*own).substr(0,500))==1);
    assert(SetFileAttributesW(slot.c_str(),FILE_ATTRIBUTE_READONLY));
    assert(stage(*second)==saves::Result::Protected && read(slot)==text(*first));
    SetFileAttributesW(slot.c_str(),FILE_ATTRIBUTE_NORMAL);
    fs::remove_all(folder);
}

static std::unique_ptr<saves::Block> makeProgress(int passed)
{
    auto block=makeSave(1);
    for (int i=0;i<passed;++i) (*block)[248+4*missions[i].flag]=1;
    DWORD sum=0;
    for (DWORD i=0;i<saves::fileSize-4;++i) sum+=(*block)[i];
    memcpy(block->data()+saves::fileSize-4,&sum,4);
    return block;
}
// A packed save knows its mission, and Start finds the save to load.
static void testPacks()
{
    namespace fs=std::filesystem;
    const auto file=fs::temp_directory_path()/("GhostRunVC-"+std::to_string(GetCurrentProcessId())+".grpack");
    fs::remove(file);
    const int passed[]={0,0,3,5};
    packs::writeArchive<share::Format>(file,4,[&](size_t i,char (&name)[40]) {
        sprintf_s(name,"Save number %u with a long name",unsigned(i));
        share::Publication files;
        assert(files.publish(*makeProgress(passed[i]),{}));
        return files;
    },[]{});
    auto list=std::make_shared<PackList>();
    packs::append(*list,file.wstring());
    assert(list->size()==4 && (*list)[0].first==1 && (*list)[2].first==4 && (*list)[3].first==6);
    SegmentMenu menu;
    menu.packs=list;
    menu.selectPack(0);
    assert(menu.draft.valid() && menu.draft.first==1 && menu.draft.last==anyPercentEnd);
    menu.selectPack(1);
    menu.setCheckpoint(SegmentMenu::startField,3);      // no save there: play on from the earlier one
    assert(menu.choice==1 && menu.draft.first==3);
    menu.setCheckpoint(SegmentMenu::startField,5);
    assert(menu.choice==2 && menu.draft.first==5);
    menu.setCheckpoint(SegmentMenu::startField,30);
    assert(menu.choice==3 && menu.draft.first==30 && menu.draft.last==30 && menu.draft.valid());
    menu.changeSource(1,false);
    assert(menu.choice==2 && menu.draft.first==4);
    share::Publication files;
    Segment plan=menu.draft;
    assert(packs::prepare(menu.packed(),plan,files)==saves::Result::Loaded && plan.hash!=SaveHash{} && files.verified);
    list.reset();
    menu={};
    fs::remove(file);
}
// The real pack beside the test, when it was built.
static void testRealPack()
{
    if (!std::filesystem::exists("No SSU.grpack")) { puts("skipped: no No SSU.grpack"); return; }
    SegmentMenu menu;
    packs::refresh(GetModuleHandleW(nullptr),menu);
    assert(menu.preset && menu.draft.source==packSource && menu.draft.first==1 && menu.packed());
    const auto path=menu.packed()->path;
    unsigned checked=0;
    for (const auto& item:*menu.packs)
    {
        if (item.path!=path) continue;
        share::Publication files;
        Segment plan=menu.draft;
        plan.first=item.first;
        assert(item.first && packs::prepare(&item,plan,files)==saves::Result::Loaded);
        printf("  %02d %-26s %s\n",item.first,storyMission(item.first)->title,item.label);
        ++checked;
    }
    assert(checked==34);
    for (int id=1;id<=anyPercentEnd;++id)
    {
        menu.setCheckpoint(SegmentMenu::startField,id);
        const int first=menu.packed()->first;
        assert(first==id || ((id==2 || id==3) && first==1));
    }
}

static void testTracker()
{
    const Segment plan{1,3,1};
    const Route route(plan);
    assert(route.count==3 && route.autoFinish);
    MissionTracker t;
    t.begin(1,plan);
    Observation o{};
    t.ingest(route,o,0);
    o.active=true;
    t.ingest(route,o,1000);
    assert(t.current().active && !t.current().completed);
    o.active=false;
    t.ingest(route,o,2000);                 // the script ended without a pass
    assert(t.current().failures==1);
    o.passed[0]=1;
    t.ingest(route,o,3000);
    assert(t.current().completed==1 && t.current().split==3000 && t.current().failures==1);
    o.passed[2]=1;                          // third mission before the second
    t.ingest(route,o,4000);
    assert(t.current().completed==1 && t.passedEarly()==3);
    o.passed[1]=1;                          // both complete in one pass
    t.ingest(route,o,5000);
    assert(t.current().completed==3 && t.current().split==5000 && t.current().valid());

    MissionTracker old;
    old.begin(2,plan);
    Observation done{};
    done.passed[0]=1;                       // already passed in the save
    old.ingest(route,done,0);
    old.ingest(route,done,1000);
    assert(!old.current().completed);
}

static void testTelemetry()
{
    BYTE ped[0x600]{},car[0x600]{};
    uintptr_t slot=0;
    Sample s{};
    assert(!sample(uintptr_t(&slot),s));
    const auto pose=[](BYTE* e,float x) {
        put(e,vc::right,Position{1,0,0});
        put(e,vc::forward,Position{0,1,0});
        put(e,vc::up,Position{0,0,1});
        put(e,vc::position,Position{x,2,3});
    };
    pose(ped,10); pose(car,20);
    put(ped,vc::model,WORD(0)); put(ped,vc::health,90.f); put(ped,vc::area,BYTE(4));
    put(car,vc::model,WORD(191)); put(car,vc::type,BYTE(2)); put(car,vc::area,BYTE(4));
    slot=uintptr_t(ped);
    assert(sample(uintptr_t(&slot),s) && !s.riding && s.health==90 && s.position.x==10 && s.area==4);
    Sample target{};
    put(ped,vc::vehicle,uintptr_t(car));
    assert(!entryTarget(uintptr_t(ped),s,target));
    put(ped,vc::pedState,DWORD(vc::EnterCar));
    assert(entryTarget(uintptr_t(ped),s,target)==uintptr_t(car) && target.model==191 && vc::bike(target.model));
    put(ped,vc::inVehicle,BYTE(1));
    assert(sample(uintptr_t(&slot),s) && s.riding && s.model==191 && s.position.x==20);
    put(car,vc::type,BYTE(3));
    assert(!sample(uintptr_t(&slot),s));
}

static void testWire()
{
    Sample s{};
    s.right={1,0,0}; s.forward={0,1,0}; s.up={0,0,1};
    s.riding=true; s.model=vc::lastVehicle;
    lan::State state{};
    state.actor=lan::encode(s);
    assert(lan::valid(state));
    s.model=411;                            // a San Andreas vehicle
    state.actor=lan::encode(s);
    assert(!lan::valid(state));
}

static void testRadar()
{
    const radar::View v{0,0,100,0,1,640,448};
    const auto centre=radar::place(v,0,0),east=radar::place(v,1000,0),north=radar::place(v,0,1000);
    assert(std::abs(centre.x-87)<.01f && std::abs(centre.y-370)<.01f);
    assert(std::abs(east.x-134)<.01f && std::abs(east.y-370)<.01f);
    assert(std::abs(north.x-87)<.01f && std::abs(north.y-332)<.01f);
    // The left margin stays 40 pixels at any resolution.
    assert(std::abs(radar::place({0,0,100,0,1,2560,1440},0,0).x-228)<.01f);
}

static void testMenus()
{
    TitleMenu t;
    t.host=t.connected=true;
    t.editor.draft=Segment::fromSlot(1);
    t.show(TitleMenu::Setup);
    t.describeSetup();
    assert(t.rows()==6 && !strcmp(t.label(0),"Save   Slot 1") && !strcmp(t.label(4),"Share save"));
    assert(t.activate(4)==TitleMenu::Publish);
    t.activate(1);
    assert(t.page==TitleMenu::Picker && t.picker.field==2);
    t.chooseMission(3);
    assert(t.page==TitleMenu::Setup && t.editor.draft.first==3 && t.row==1);
    t.adjust(0,-1,false);
    t.describeSetup();
    assert(t.editor.draft.newGame() && t.rows()==5 && !strcmp(t.label(0),"Save   New Game"));
    assert(!strncmp(t.label(1),"Finish",6) && !strcmp(t.label(3),"Share route"));
    t.activate(2);
    assert(t.page==TitleMenu::Advanced && t.rows()==2);
    t.activate(0);
    assert(t.page==TitleMenu::OrderPage && t.rows()==9);
    t.back(); t.back();
    assert(t.page==TitleMenu::Setup && t.row==2);
    for (auto page:{TitleMenu::Home,TitleMenu::Room,TitleMenu::Setup,TitleMenu::Advanced,
                    TitleMenu::Picker,TitleMenu::OrderPage,TitleMenu::ConditionsPage})
    {
        t.show(page);
        if (page==TitleMenu::Picker) t.picker.open(t.editor.draft,3);
        t.describeSetup();
        const front::Page view(t);
        assert(view.back==t.rows()-1 && view.back<9);
    }
}

// Every signature, call site and menu row the plugin depends on.
static void testExecutable(const char* path)
{
    FILE* file{};
    if (fopen_s(&file,path,"rb") || !file) { printf("skipped: no executable at %s\n",path); return; }
    std::vector<BYTE> exe(6000000);
    exe.resize(fread(exe.data(),1,exe.size(),file));
    fclose(file);
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS32*>(exe.data()+
        reinterpret_cast<const IMAGE_DOS_HEADER*>(exe.data())->e_lfanew);
    const auto at=[&](uintptr_t address) -> const BYTE* {
        const auto* section=IMAGE_FIRST_SECTION(nt);
        for (int i=0;i<nt->FileHeader.NumberOfSections;++i,++section)
        {
            const uintptr_t start=nt->OptionalHeader.ImageBase+section->VirtualAddress;
            if (address>=start && address<start+section->SizeOfRawData)
                return exe.data()+section->PointerToRawData+(address-start);
        }
        assert(false);
        return nullptr;
    };
    for (const auto& s:vc::signatures) assert(!memcmp(at(s.at),s.bytes,sizeof(s.bytes)));
    using namespace vc::code;
    const uintptr_t calls[][2]={
        {0x4A59AE,render2d},{0x4A56A7,timerUpdate},{0x4A56C0,gameProcess},{0x4A5A58,afterFade},
        {0x4A3FB1,timerInitialise},{0x4A402F,genericLoad},{0x60036D,gameShutdown},{0x499BDF,menuSwitch},{0x4A5653,menuDraw},
        {0x4A5A4E,menuDraw},{0x4A55A8,menuProcess},{0x4A3D53,menuProcess},{0x4AAFEA,updateMouse},
        {0x55AC7E,drawBlips},{0x49B5F7,getText},{0x49C1C4,getText},{0x49E1F6,getText},{0x49E2B5,getText},
        {0x49E42C,getText},{0x49E4AD,getText},{0x49E4CA,getText},{0x49E96A,getText},{0x49EC04,getText},
        {0x49ECCF,getText},{0x49EDD4,getText},{0x49EE54,getText},{0x49EEC5,getText},{0x49EF6C,getText},
        {0x49F009,getText},
        // The New Game action calls these in the order dispatchLoad repeats.
        {0x499B3D,audioDestroy},{0x499B47,audioService},{0x499B5B,audioEffects},{0x499B67,audioMusic},
        {0x499B87,menuToggle},{0x499B97,audioReset},
    };
    for (const auto& call:calls)
    {
        const BYTE* p=at(call[0]);
        DWORD offset{};
        memcpy(&offset,p+1,4);
        assert(p[0]==0xE8 && call[0]+5+offset==call[1]);
    }
    for (int page:{vc::menu::startPage,vc::menu::pausePage})
    {
        NativeScreen screen{};
        memcpy(&screen,at(vc::data::menuTable+page*sizeof(screen)),sizeof(screen));
        const auto original=screen;
        assert(page==vc::menu::startPage ? insertGhostRow(screen,"FEM_MM") : insertGhostRow(screen,"FET_PAU"));
        assert(!insertGhostRow(screen,"FEM_MM") && !insertGhostRow(screen,"FET_PAU"));
        int row=0;
        while (memcmp(screen.items[row].key,ghostKey,8)) ++row;
        assert(screen.items[row].target==ghostTarget && !memcmp(&screen.items[row+1],&original.items[row],18));
    }
    puts("executable checked");
}

int main(int argc,char** argv)
{
    testStory();
    testSegments();
    testSave();
    testSlot();
    testPacks();
    testRealPack();
    testTracker();
    testTelemetry();
    testWire();
    testRadar();
    testMenus();
    if (argc>1) testExecutable(argv[1]);
    puts("VC tests passed");
}
