#include "Live.h"
#include <cassert>
#include <fstream>
#include <limits>

using namespace ghost;
using namespace ghost::iii;

void executable(const wchar_t* path)
{
    std::ifstream file(path,std::ios::binary);
    std::vector<char> image((std::istreambuf_iterator<char>(file)),{});
    auto get=[&](uintptr_t address,auto& out) {
        const size_t offset=address-base;
        if (offset>image.size() || sizeof(out)>image.size()-offset) return false;
        memcpy(&out,image.data()+offset,sizeof(out));
        return true;
    };
    assert(matches(get));
    for (const auto& [call,target]:{std::pair{displayCall,display},std::pair{passedCall,checkpoint},
                                   std::pair{timerCall,timerUpdate},std::pair{processCall,gameProcess}})
    {
        DWORD delta{};
        assert(get(call+1,delta) && call+5+delta==target);
        image[call-base]^=1;
        assert(!matches(get));
        image[call-base]^=1;
    }
    puts("GTA III executable and original call targets verified");
}

Sample actor()
{
    Sample s{};
    s.right.x=s.forward.y=s.up.z=1;
    return s;
}

void telemetry()
{
    volatile BYTE flags=1;
    {
        ScopedFlag existing(flags,1);
        ScopedFlag controls(flags,8);
        assert(flags==9);
        flags|=4;
    }
    assert(flags==5);
    BYTE ped[0x400]{},car[0x100]{};
    auto put=[](BYTE* ptr,const auto& value){ memcpy(ptr,&value,sizeof(value)); };
    uintptr_t slot=uintptr_t(ped);
    ped[type]=3;
    car[type]=2;
    put(ped+health,86.f);
    put(ped+armour,31.f);
    put(ped+vehicle,uintptr_t(car));
    for (auto p:{ped,car})
    {
        put(p+4,actor().right);
        put(p+0x14,actor().forward);
        put(p+0x24,actor().up);
    }
    Sample s{};
    assert(sample(uintptr_t(&slot),s) && s.health==86 && s.armour==31 && !s.riding);
    static Replay replay;
    replay.record(100,s);
    put(ped+0x34,4.f);
    assert(sample(uintptr_t(&slot),s));
    replay.capture(150,s);
    ped[inVehicle]=1;
    car[model]=126;
    put(car+0x34,42.f);
    assert(sample(uintptr_t(&slot),s) && s.riding && s.model==126 && s.position.x==42);
    replay.capture(200,s);
    replay.play(500);
    assert(replay.pose(525,0,s) && !s.riding && s.position.x==2);
    assert(replay.pose(600,0,s) && s.riding && s.position.x==42);
    car[model]=151;
    assert(!sample(uintptr_t(&slot),s));
    car[model]=90;
    put(car+4,std::numeric_limits<float>::quiet_NaN());
    assert(!sample(uintptr_t(&slot),s));
    slot=0;
    assert(!sample(uintptr_t(&slot),s));
}

void race()
{
    Live host,guest;
    lan::Config cfg{};
    cfg.host.s_addr=htonl(INADDR_LOOPBACK);
    cfg.keys[1].fill(42);
    assert(host.net.open(cfg));
    cfg.slot=1;
    cfg.port=host.net.localPort();
    assert(guest.net.open(cfg));
    const auto s=actor();
    DWORD now=100;
    auto tick=[&](bool start=false,bool pass=false,bool manual=false,bool stop=false) {
        guest.tick(now,Format::stock,&s,guest.lobby.round() && !guest.lobby.isReady(),
            false,false,false,manual);
        host.tick(now,Format::stock,&s,!host.lobby.isReady(),start,stop,pass,false);
        Sleep(1);
        now+=50;
    };
    for (int i=0;i<60;++i) tick();
    assert(host.net.tracks[1].stamp && guest.net.tracks[0].stamp);
    assert(host.lobby.startable() && guest.lobby.isReady());
    tick(true);
    assert(host.lobby.participants()==3 && !host.lobby.inRace());
    assert(host.lobby.countdown(now,0)==3);
    tick(false,true);
    assert(!host.progress.completed);
    for (int i=0;i<65;++i) tick();
    assert(host.lobby.inRace() && guest.lobby.inRace());
    assert(host.lobby.countdown(now,0)==0 && guest.lobby.countdown(now,1)==0);
    tick(false,true);
    const auto time=host.progress.split;
    assert(time && !host.progress.manual);
    tick(false,true,true);
    for (int i=0;i<8;++i) tick();
    assert(host.progress.split==time && guest.progress.manual);
    assert(host.results.results && guest.results.results);
    assert(host.results.lines[0].slot==0 && guest.results.lines[1].slot==1);
    auto state=guest.net.tracks[0].current;
    assert(Protocol::valid(state));
    state.padding[0]=1;
    assert(!Protocol::valid(state));
    state.padding[0]=0;
    state.actor.position.z=std::numeric_limits<float>::infinity();
    assert(!Protocol::valid(state));
    tick(false,false,false,true);
    for (int i=0;i<5;++i) tick();
    assert(!guest.lobby.active() && !guest.progress.completed && !host.progress.completed);
    host.leave();
    guest.leave();
    host.tick(now,Format::stock,&s,false,true,false,false,false);
    assert(host.lobby.participants()==1);
    host.tick(now+100,Format::stock,nullptr,false,false,false,false,false);
    assert(!host.lobby.active());
}

void packsTest(const wchar_t* folder,DWORD script)
{
    const std::wstring path=std::wstring(folder)+(script==Format::stock ?
        L"\\Practice.gr3pack" : L"\\Toughened.gr3pack");
    Reader reader;
    assert(!Reader{}.open(path.c_str()));
    assert(reader.open(path.c_str(),"GR3PAK1"));
    for (DWORD i=0;i<reader.header.count;++i)
    {
        Publication entry;
        SaveHash hash{};
        assert(reader.load(i,entry,hash));
        assert(Format::word(entry.data.data()+204)==script);
        assert(Format::length(entry.data.data())==(script==Format::stock ? 201820u : 201824u));
    }
    printf("Verified %lu GTA III saves for script %lx\n",reader.header.count,script);
}

void staging()
{
    auto save=std::make_unique<Format::Block>();
    auto data=save->data();
    auto put=[&](unsigned offset,DWORD value){ memcpy(data+offset,&value,4); };
    put(68,201729);
    put(192,20000-192);
    put(200,20000-200);
    put(204,Format::stock);
    memcpy(data+196,"SCR",4);
    memcpy(data+208,"\x02\0\x01",3);
    put(211,Format::stock);
    DWORD offset=0;
    for (int i=0;i<22;++i)
    {
        DWORD size=i==0 ? 20000 : i==21 ? 21728 : 8000;
        put(offset,size);
        offset+=size+4;
    }
    DWORD sum=0;
    for (DWORD i=0;i<offset;++i) sum+=data[i];
    put(offset,sum);
    Publication entry;
    assert(entry.publish(*save,{}));
    data[310]^=1;
    assert(!Format::validSave(*save));
    data[310]^=1;
    data[Format::saveSize-1]=1;
    assert(!Format::validSave(*save));
    std::ofstream("GTA3sf8.b")<<"existing";
    assert(!stage(".\\GTA3sf",entry,Format::toughened));
    assert(stage(".\\GTA3sf",entry,Format::stock)==7);
    assert(stage(".\\GTA3sf",entry,Format::stock)==7);
    std::string original;
    assert(std::ifstream("GTA3sf8.b")>>original && original=="existing");
    std::ifstream saved("GTA3sf7.b",std::ios::binary);
    std::vector<char> copy((std::istreambuf_iterator<char>(saved)),{});
    assert(copy.size()==201820 && !memcmp(copy.data(),data,copy.size()));
}

int wmain(int argc,wchar_t** argv)
{
    telemetry();
    race();
    staging();
    if (argc>1 && *argv[1]) executable(argv[1]);
    if (argc>2 && *argv[2])
    {
        packsTest(argv[2],Format::stock);
        packsTest(argv[2],Format::toughened);
    }
    puts("GTA III telemetry, replay, network race and save staging passed");
}
