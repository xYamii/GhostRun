#undef NDEBUG
#include "Direct3D.h"
#include "Ghost.h"
#include "Items.h"
#include "Keys.h"
#include "Overlay.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <vector>
#pragma comment(lib,"d3d9.lib")
#pragma comment(lib,"user32.lib")
using namespace ghost::bm;

static void testMissions()
{
    auto find=[](const char* text) { return playedMission(text,strlen(text)); };
    assert(find("\x02iSCENES\\M00\\M00_MAIN.gms")==0);
    assert(find("Scenes\\M02\\m02_main.gms")==6 && find("SCENES/M13/M13_main")==12);
    assert(find("SCENES\\M01\\M01_premission.gms")==-1 && find("SCENES\\M07\\M07_main")==-1);
    const char post[]="x\\M01\\M01_postmission.gms",main[]="x\\M01\\M01_main.gms";
    assert(postMission(post,sizeof(post)) && !postMission(main,sizeof(main)) && find(post)==-1);
    assert(find("HitmanBloodMoney.gms")==-1 && find("\\M01_mai")==-1 && find("")==-1);
}

static void testRate()
{
    for (const int fps:{60,144})
    {
        FrameRate rate;
        for (int i=0;i<=fps;++i) rate.tick(100+double(i)/fps);
        assert(std::abs(rate.value-fps)<1.5 && rate.tooFast()==(fps>60));
    }
}

template<class T> static void put(uintptr_t at,const T& value) { memcpy(reinterpret_cast<void*>(at),&value,sizeof(value)); }
static Transform identity(Vec at) { return {{0,0,1},{0,1,0},{1,0,0},at}; }

static Pose standing(Vec at)
{
    Pose p;
    p.root=identity(at);
    p.animated=true;
    p.mesh=77;
    for (auto& bone:p.bones) bone=identity({0,95,0});
    static constexpr Vec shape[jointCount]={{0,95,0},{0,135,0},{0,152,0},{0,162,0},
        {-20,145,0},{-34,118,5},{-30,96,22},{20,145,0},{34,118,-5},{30,94,-14},
        {-10,92,0},{-11,50,14},{-11,10,20},{-11,4,34},{10,92,0},{11,50,-4},{11,14,-24},{11,4,-14}};
    for (int j=0;j<jointCount;++j) p.bones[jointBones[j]].position=shape[j];
    return p;
}

static void testCamera()
{
    Camera c;
    const float area[4]={0,0,1600,1200};
    assert(c.set(identity({0,100,-500}),1.1693707f,1,area));
    float x,y;
    c.project(c.view.in({0,100,0}),x,y);
    assert(std::abs(x-800)<.01f && std::abs(y-600)<.01f);
    const float edge=500*std::tan(1.1693707f/2);    // the horizontal field of view ends at the border
    c.project(c.view.in({edge,100,0}),x,y);
    assert(std::abs(x-1600)<.1f);
    c.project(c.view.in({0,100+edge*.75f,0}),x,y);
    assert(std::abs(y)<.1f);                        // up is up, pixels are square at 4:3
    Transform turned{{1,0,0},{0,1,0},{0,0,-1},{7,8,9}};     // as read from the game: a rotation, reversed rows
    const Vec p{3,-4,5},q=turned.in(turned.out(p));
    assert(turned.valid() && length(p-q)<.001f);
    assert(!c.set(identity({}),0,1,area) && !Transform{}.valid());
}

static void testKeys()
{
    Key k;
    assert(Key::parse(L"f9",k) && k.code==VK_F9 && !strcmp(k.name,"F9"));
    assert(Key::parse(L" ctrl + Shift+k ",k) && k.code=='K' && k.ctrl && k.shift && !k.alt && !strcmp(k.name,"Ctrl+Shift+K"));
    assert(Key::parse(L"numpad5",k) && k.code==VK_NUMPAD5 && Key::parse(L"pageup",k) && k.code==VK_PRIOR);
    assert(Key::parse(L"F",k) && k.code=='F' && Key::parse(L"F24",k) && k.code==VK_F24);
    for (const wchar_t* bad:{L"",L"F0",L"F25",L"F9x",L"Ctrl+",L"Numpad",L"Numpad10",L"banana",L"\u0141"}) assert(!Key::parse(bad,k));

    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH,temp);
    const std::wstring file=std::wstring(temp)+L"GhostRunBM-"+std::to_wstring(GetCurrentProcessId())+L".ini";
    ULONGLONG now=1;
    const auto save=[&](const char* text) {
        std::ofstream(file,std::ios::binary)<<text;
        const HANDLE h=CreateFileW(file.c_str(),FILE_WRITE_ATTRIBUTES,0,nullptr,OPEN_EXISTING,0,nullptr);
        const FILETIME stamp{DWORD(now),0x01D00000};    // a new time even within one clock step
        assert(SetFileTime(h,nullptr,nullptr,&stamp));
        CloseHandle(h);
        now+=1000;
    };
    {
        KeySettings keys(file);                     // writes the file with the defaults
        keys.refresh(now);
        assert(keys.valid && keys.record.code==VK_F9 && keys.show.code==VK_F10);
        save("[Keys]\r\nRecord=Ctrl+R\r\nShowGhost=Home\r\n");
        keys.refresh(now);
        assert(keys.valid && !strcmp(keys.record.name,"Ctrl+R") && keys.show.code==VK_HOME);
        save("[Keys]\r\nRecord=banana\r\nShowGhost=Home\r\n");
        keys.refresh(now);
        assert(!keys.valid && keys.record.code==VK_F9 && keys.show.code==VK_HOME);
        save("[Keys]\r\nRecord=F8\r\nShowGhost=F8\r\n");
        keys.refresh(now);
        assert(!keys.valid && keys.record.code==VK_F9 && keys.show.code==VK_F10);
        save("[Keys]\r\nRecord=F5\r\n");
        KeySettings again(file);                    // an existing file is kept
        again.refresh(now);
        assert(again.valid && again.record.code==VK_F5 && again.show.code==VK_F10);
    }
    assert(DeleteFileW(file.c_str()));
}

static Transform rotation(Vec axis,float angle,Vec at)
{
    const auto turn=[&](Vec v) {
        const Vec cross{axis.y*v.z-axis.z*v.y,axis.z*v.x-axis.x*v.z,axis.x*v.y-axis.y*v.x};
        return v*std::cos(angle)+cross*std::sin(angle)+axis*(dot(axis,v)*(1-std::cos(angle)));
    };
    return {turn({0,0,1}),turn({0,1,0}),turn({1,0,0}),at};
}
static float difference(const Transform& a,const Transform& b)
{
    return length(a.x-b.x)+length(a.y-b.y)+length(a.z-b.z);
}

static void testRotations()
{
    const Vec axes[]={{1,0,0},{0,1,0},{0,0,1},{.6f,.8f,0},{-.48f,.6f,.64f}};
    for (const Vec& axis:axes)
        for (float angle=-3.1f;angle<=3.15f;angle+=.31f)
        {
            Pose p=standing({12345,-678,90}),out;
            p.root=rotation(axis,angle,p.origin());
            p.bones[9]=rotation(axis,-angle,{1,2,3});
            const Transform none=p.root*p.root.inverse();
            assert(difference(none,identity({}))<.001f && length(none.position)<.01f);
            Take take;
            take.add(0,p);
            assert(take.at(0,out) && difference(out.root,p.root)<.012f && difference(out.bones[9],p.bones[9])<.012f);
            assert(length(out.bones[9].position-p.bones[9].position)<.02f && length(out.origin()-p.origin())<.01f);
            // Between two samples the bones stay rigid and turn the short way.
            Pose q=p;
            q.root=rotation(axis,angle+.2f,p.origin());
            take.add(50,q);
            assert(take.at(25,out) && out.root.valid() && difference(out.root,rotation(axis,angle+.1f,{}))<.015f);
        }
}

// A square post on two bones, in the game's own file layout.
struct FakeAssets : Assets
{
    std::map<DWORD,std::vector<BYTE>> blocks;
    std::vector<BYTE> materials;
    static bool copy(const std::vector<BYTE>& from,size_t offset,void* out,size_t size)
    {
        if (offset>from.size() || size>from.size()-offset) return false;
        memcpy(out,from.data()+offset,size);
        return true;
    }
    bool mesh(DWORD handle,size_t offset,void* out,size_t size) const override
    {
        const auto found=blocks.find(handle);
        return found!=blocks.end() && copy(found->second,offset,out,size);
    }
    bool material(size_t offset,void* out,size_t size) const override { return copy(materials,offset,out,size); }
    template<class T> static void set(std::vector<BYTE>& to,size_t at,T value)
    {
        if (to.size()<at+sizeof(T)) to.resize(at+sizeof(T));
        memcpy(&to[at],&value,sizeof(T));
    }
    FakeAssets()
    {
        const DWORD head[]={7<<16,0,0,1,2,2,3};
        for (int i=0;i<7;++i) set(blocks[1],i*4,head[i]);
        set(blocks[1],52,0.f);                  // up to the end of the size box
        set(blocks[2],0,DWORD(0)); set(blocks[2],4,DWORD(4));
        set(blocks[3],0,DWORD(5)); set(blocks[3],4,DWORD(6));
        blocks[4].resize(80);
        set(blocks[4],0,DWORD(28)); set(blocks[4],4,DWORD(7)); set(blocks[4],8,DWORD(8)); set(blocks[4],32,DWORD(9));
        for (int i=0;i<28;++i)
        {
            set(blocks[7],i*64+12,DWORD(i ? i-1 : -1)); set(blocks[7],i*64+63,BYTE(0));
            set(blocks[8],i*48,identity({0,i*5.f,0}));
        }
        for (int i=0;i<26;++i) set(blocks[9],i,BYTE(i+1));      // bone 0 is the ground, 27 has no recorded pose
        for (DWORD object:{5,6})
        {
            auto& b=blocks[object];
            b.resize(64);
            b[2]=8; b[12]=3; b[14]=object==5 ? 1 : 2; b[15]=1;  // the second one is only for far away
            set(b,0x12,WORD(3)); set(b,0x28,DWORD(10)); set(b,0x38,DWORD(2)); set(b,0x3C,DWORD(11));
        }
        set(blocks[10],0,DWORD(12));
        const DWORD shape[]={8,13,24,14},runs[]={12,12,12,27*12};
        for (int i=0;i<4;++i) { set(blocks[12],i*4,shape[i]); set(blocks[11],i*4,runs[i]); }
        for (int i=0;i<8;++i)
        {
            auto& v=blocks[13];
            const float x=i&1 ? 10.f : -10.f,y=i&2 ? 140.f : 0.f,z=i&4 ? 10.f : -10.f;
            set(v,i*52,Vec{x,y,z}); set(v,i*52+12,Vec{i&2 ? 0.f : 1.f,i&2 ? 1.f : 0.f,0});
            set(v,i*52+24,DWORD(3<<8)); set(v,i*52+28,DWORD(0x80FF80)); set(v,i*52+36,x); set(v,i*52+51,BYTE(0));
        }
        const WORD indices[]={2,12,0,1,2,1,3,2,4,5,6,5,7,6,12,0,4,2,4,6,2,1,5,3,5,7,3};
        for (int i=0;i<27;++i) set(blocks[14],i*2,indices[i]);
        // A two-part item, plus a glow that must be left out. Handle 20.
        const DWORD item[]={7<<16,0,0,1,0,3,21,0};
        for (int i=0;i<8;++i) set(blocks[20],i*4,item[i]);
        set(blocks[20],32,Vec{-5,-5,-5}); set(blocks[20],44,Vec{5,25,5});
        for (DWORD i=0;i<3;++i)
        {
            auto& b=blocks[22+i];
            b.resize(64);
            b[2]=8; b[12]=2; b[14]=255;
            set(b,0x12,WORD(i==2 ? 4 : 3)); set(b,0x28,DWORD(25+i)); set(b,0x3C,DWORD(i+2));
            set(blocks[21],i*4,DWORD(22+i)); set(blocks[25+i],0,DWORD(28+i));
            const DWORD square[]={4,31+i,6,34};
            for (int k=0;k<4;++k) set(blocks[28+i],k*4,square[k]);
            for (int k=0;k<4;++k)
            {
                auto& v=blocks[31+i];
                set(v,k*40,Vec{k&1 ? 5.f : -5.f,(k&2 ? 5.f : -5.f)+i*20.f*(i<2),0});
                set(v,k*40+12,DWORD(0x7F7FFF)); set(v,k*40+36,DWORD(0xCDCDCDCD));
            }
        }
        const WORD square[]={1,6,0,1,2,1,3,2};
        for (int i=0;i<8;++i) set(blocks[34],i*2,square[i]);
        const auto tag=[](const char* t) { return DWORD(t[0])<<24|DWORD(t[1])<<16|DWORD(t[2])<<8|DWORD(t[3]); };
        const auto property=[&](size_t at,const char* name,DWORD data,DWORD size,DWORD type) {
            set(materials,at,tag(name)); set(materials,at+4,data); set(materials,at+8,size); set(materials,at+12,type);
        };
        materials.resize(700);
        set(materials,4,DWORD(16)); set(materials,16+3*4,DWORD(64)); set(materials,64+28,DWORD(100));
        property(100,"INST",120,1,3); property(120,"BIND",140,1,3); property(140,"TEXT",160,3,3);
        property(160,"NAME",220,10,1); property(176,"ENAB",1,1,2); property(192,"TXID",42,1,2);
        memcpy(&materials[220],"mapDiffuse",11);
        set(materials,16+4*4,DWORD(300)); set(materials,300+28,DWORD(340));
        property(340,"INST",360,1,3); property(360,"BIND",380,2,3); property(380,"RSTA",420,2,3); property(396,"TEXT",160,3,3);
        property(420,"BENA",1,1,2); property(436,"BMOD",460,3,1);
        memcpy(&materials[460],"ADD",4);
    }
};

static void testModel()
{
    FakeAssets good;
    Model model;
    assert(model.load(good,1) && model.parts.size()==1);
    const auto& part=model.parts[0];
    assert(part.vertices.size()==8 && part.indices.size()==24 && part.texture==42);
    assert(part.vertices[0].bone[0]==1 && part.vertices[2].bone[1]==27 && part.vertices[2].weight[1]==1);

    // The rest pose must give the mesh back, moved by the root. Then the last
    // recorded bone turns and everything below it follows.
    Pose pose;
    pose.root=identity({1000,0,0});
    pose.animated=true;
    for (int i=0;i<poseBones;++i) pose.bones[i]=identity({0,(i+1)*5.f,0});
    std::vector<Transform> skin;
    std::vector<Model::Drawn> drawn;
    model.bend(pose,skin);
    Model::place(part,skin,{0,1,0},{0,100,-300},0,255,drawn);
    for (int i=0;i<8;++i) assert(length(drawn[i].place-part.vertices[i].place-Vec{1000,0,0})<.01f && drawn[i].color>>24==255);
    pose.bones[25]=rotation({0,0,1},3.14159265f/2,{0,130,0});
    model.bend(pose,skin);
    Model::place(part,skin,{0,1,0},{0,100,-300},0,255,drawn);
    assert(length(drawn[0].place-Vec{990,0,-10})<.01f && length(drawn[2].place-Vec{990,120,-10})<.01f);

    // Damaged or half-loaded data is refused, not drawn.
    const auto refused=[&](DWORD block,size_t at,auto value) {
        FakeAssets bad;
        FakeAssets::set(bad.blocks[block],at,value);
        assert(!model.load(bad,1) || model.parts.empty());
    };
    refused(1,2,WORD(6)); refused(1,12,DWORD(0)); refused(1,20,DWORD(100000)); refused(4,0,DWORD(5000));
    refused(7,64*5+12,DWORD(9)); refused(9,3,BYTE(200)); refused(11,4,DWORD(400*12)); refused(12,0,DWORD(9));
    refused(13,24,BYTE(6)); refused(13,12,5.f); refused(13,0,NAN); refused(14,4,WORD(8)); refused(14,2,WORD(3000));
    for (const auto& block:good.blocks)
    {
        if (block.first>=20) break;             // the item
        FakeAssets bad;
        bad.blocks.erase(block.first);
        assert(block.first==6 || !model.load(bad,1));
        bad=FakeAssets();
        bad.blocks[block.first].resize(block.second.size()/2);
        assert(block.first==6 || !model.load(bad,1));
    }
    Model item;
    assert(item.load(good,20,false) && !item.person() && item.parts.size()==2);
    assert(item.parts[0].bone==2 && item.parts[1].bone==3 && item.parts[0].cutoff==-1);
    assert(!item.load(good,20) && !model.load(good,1,false));       // neither passes for the other
    FakeAssets outside;
    FakeAssets::set(outside.blocks[31],0,900.f);
    assert(!item.load(outside,20,false));
    assert(!model.load(GameAssets(),1) && !model.load(GameAssets(),0x80000010) && !GameAssets::texture(5));
}

// Lays out a held item the way the game does: pool, groups and attachment list.
static void testItems()
{
    static BYTE memory[0x20000];
    const auto m=uintptr_t(memory);
    const uintptr_t gameData=m+0x1000,player=m+0x8000,animation=m+0x9400,bones=m+0xA000,list=m+0xC000,
        all=m+0xD000,pool=m+0xD100,reuse=m+0xD200,objects=m+0xE000,owners=m+0x10000,modifier=m+0x11000;
    const uintptr_t globals[]={gameData,all};
    const auto dataAt=uintptr_t(&globals[0]),objectsAt=uintptr_t(&globals[1]);
    put(gameData+game::player,player); put(player+hitman::model,animation); put(player+hitman::attached,list);
    put(animation+model::bones,bones);
    put(all+0xC,pool);
    const DWORD shape[]={0x70,20,DWORD(objects),DWORD(reuse)};
    put(pool+4,shape);
    const auto thing=[&](int slot,DWORD parent,DWORD mesh,DWORD control,WORD next,Transform t) {
        const uintptr_t at=objects+slot*0x70;
        put(at,t); put(at+geom::parent,DWORD(parent)); put(at+geom::mesh,mesh); put(at+geom::control,control);
        put(at+geom::next,next); put(at+geom::object,owners+slot*0x100);
        return at;
    };
    // Slot 4 was reused twice: references are slot+1 plus 20 for each reuse.
    put(reuse+4*2,WORD(2));
    const uintptr_t item=thing(4,0,0,0x3344082,0,identity({999,0,0}));
    const uintptr_t inner=thing(5,DWORD(item),0,0x3344082,8,identity({0,1,0}));
    put(owners+0x400+0x3C,inner);
    thing(7,DWORD(item),20,0x40339082,9,identity({0,0,2}));
    thing(8,DWORD(item),20,0x40339482,0,identity({}));              // hidden
    put(owners+0x500+0x3C,thing(6,DWORD(inner),20,0x9082,0,identity({3,0,0})));
    put(owners+0x700+hitman::attached,modifier); put(modifier+4,DWORD(0x3144));

    FakeAssets assets;
    assets.blocks[4].resize(80);
    FakeAssets::set(assets.blocks[4],16,DWORD(40)); FakeAssets::set(assets.blocks[4],20,DWORD(41));
    FakeAssets::set(assets.blocks[41],32,BYTE(11));                 // left hand bone
    const Transform turned=rotation({0,1,0},.5f,{});
    FakeAssets::set(assets.blocks[40],27*36,BYTE(0));
    memcpy(&(assets.blocks[40]=std::vector<BYTE>(28*36))[11*36],&turned,36);
    put(bones+11*48,turned*identity({}));                           // cancels the correction above
    put(bones+11*48+36,Vec{30,90,5});
    put(list+0x14,DWORD(2));
    put(list+0x18,DWORD(1)); put(list+0x18+4,DWORD(32));            // an object that is gone
    put(list+0x50,DWORD(4+1+40)); put(list+0x50+4,DWORD(32)); put(list+0x50+8,identity({0,-10,0}));
    Pose pose=standing({});
    pose.mesh=1;
    const ItemReader reader(assets,objectsAt);
    reader.read(pose,dataAt);
    assert(pose.props[0].mesh==20 && pose.props[1].mesh==20 && !pose.props[2].mesh);
    assert(length(pose.props[0].place.position-Vec{33,81,5})<.01f && !pose.props[0].hidden);
    assert(length(pose.props[1].place.position-Vec{30,80,7})<.01f && pose.props[1].hidden==0x3144);

    // Items survive a recording, and a pose without them has none.
    Take take,copy;
    Pose out;
    take.mission=3;
    take.add(0,pose);
    pose.props[1].place.position.x+=10;
    std::swap(pose.props[0],pose.props[1]);
    take.add(50,pose);
    pose.props[0]=pose.props[1]={};
    take.add(100,pose);
    assert(copy.decode(take.encode()) && copy.at(25,out));
    assert(out.props[1].mesh==20 && out.props[1].hidden==0x3144 && length(out.props[1].place.position-Vec{35,80,7})<.02f);
    assert(copy.at(100,out) && !out.props[0].mesh);

    // Files from before items had shorter samples.
    const auto bytes=take.encode();
    std::vector<BYTE> old(bytes.begin(),bytes.begin()+16);
    for (int i=0;i<3;++i) old.insert(old.end(),bytes.begin()+16+i*448,bytes.begin()+16+i*448+348);
    old[12]=348&255; old[13]=348>>8;
    assert(copy.decode(old) && copy.samples.size()==3 && copy.at(0,out) && out.mesh==1 && !out.props[0].mesh);

    put(objects+5*0x70+geom::parent,DWORD(0));                      // broken links and garbage are survived
    pose.mesh=1;
    reader.read(pose,dataAt);
    assert(!pose.props[0].mesh);
    put(list+0x14,DWORD(5000));
    reader.read(pose,dataAt);
    put(player+hitman::attached,uintptr_t(16));
    reader.read(pose,dataAt);
    assert(!pose.props[0].mesh);
}

// Unpacked level files, when they are given: 47 himself, with his textures.
struct LevelAssets : Assets
{
    std::vector<char> prm,mat,tex;
    explicit LevelAssets(const std::string& stem)
    {
        const auto read=[&](const char* type) {
            std::ifstream file(stem+type,std::ios::binary);
            return std::vector<char>{std::istreambuf_iterator<char>(file),{}};
        };
        prm=read(".PRM"); mat=read(".MAT"); tex=read(".TEX");
        assert(!prm.empty() && !mat.empty() && !tex.empty());
    }
    template<class T> static T get(const std::vector<char>& from,size_t at)
    {
        T value;
        assert(at+sizeof(T)<=from.size());
        memcpy(&value,&from[at],sizeof(T));
        return value;
    }
    static bool copy(const std::vector<char>& from,size_t at,void* out,size_t size)
    {
        if (at>from.size() || size>from.size()-at) return false;
        memcpy(out,&from[at],size);
        return true;
    }
    DWORD count() const { return get<DWORD>(prm,4); }
    bool mesh(DWORD handle,size_t offset,void* out,size_t size) const override
    {
        if (!handle || handle>=count()) return false;
        const size_t entry=get<DWORD>(prm,0)+handle*16;
        const DWORD at=get<DWORD>(prm,entry),length=get<DWORD>(prm,entry+4);
        return offset<=length && size<=length-offset && copy(prm,at+offset,out,size);
    }
    bool material(size_t offset,void* out,size_t size) const override { return copy(mat,offset,out,size); }
    IDirect3DTexture9* texture(IDirect3DDevice9* device,unsigned id) const
    {
        size_t at=get<DWORD>(tex,get<DWORD>(tex,0)+id*4);
        const DWORD size=get<DWORD>(tex,at+16),width=size>>16,height=size&0xFFFF;
        if (get<DWORD>(tex,at+4)!=0x52474241) return nullptr;   // plain RGBA only
        at+=36+strlen(&tex[at+36])+5;
        IDirect3DTexture9* made{};
        assert(SUCCEEDED(device->CreateTexture(width,height,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&made,nullptr)));
        D3DLOCKED_RECT area{};
        made->LockRect(0,&area,nullptr,0);
        for (DWORD y=0;y<height;++y)
            for (DWORD x=0;x<width;++x)
            {
                const DWORD c=get<DWORD>(tex,at+(size_t(y)*width+x)*4);
                reinterpret_cast<DWORD*>(static_cast<BYTE*>(area.pBits)+y*area.Pitch)[x]=(c&0xFF00FF00)|(c&255)<<16|(c>>16&255);
            }
        made->UnlockRect(0);
        return made;
    }
};

// Lays out the game's objects in memory and reads them back.
static void testReading()
{
    static BYTE memory[0x20000];
    const auto m=uintptr_t(memory);
    const uintptr_t system=m,gameData=m+0x1000,player=m+0x8000,ground=m+0x9000,hero=m+0x9100,level=m+0x9200,
        animation=m+0x9400,toIndex=m+0x9800,toId=m+0x9900,bones=m+0xA000,cam=m+0xC000,camGeom=m+0xC400;
    const uintptr_t globals[]={system,gameData};
    const auto systemAt=uintptr_t(&globals[0]),dataAt=uintptr_t(&globals[1]);
    put(gameData+game::player,player); put(gameData+game::camera,cam);
    put(player,data::hitmanTable); put(player+hitman::geometry,ground); put(player+hitman::model,animation);
    put(ground,identity({})); put(ground+geom::parent,hero);
    put(hero,Transform{{1,0,0},{0,1,0},{0,0,-1},{1000,20,300}}); put(hero+geom::parent,level);
    put(level,identity({5,0,0})); put(level+geom::parent,uintptr_t(0));
    put(animation+model::idToIndex,toIndex); put(animation+model::indexToId,toId); put(animation+model::bones,bones);
    for (int id=0;id<26;++id)
    {
        put(toIndex+id,BYTE(id*3+1)); put(toId+(id*3+1)*2,WORD(id));
        put(bones+(id*3+1)*48,identity({0,float(id),10}));
    }
    put(hero+geom::mesh,DWORD(1234));               // the innermost object without a mesh is skipped
    Pose pose;
    assert(readPlayer(pose,dataAt) && pose.animated && pose.mesh==1234);
    assert(length(pose.origin()-Vec{1005,20,300})<.01f);
    assert(length(pose.joint(Head)-Vec{1015,25,300})<.01f && length(pose.joint(RToe)-Vec{1015,33,300})<.01f);
    put(toId+(5*3+1)*2,WORD(9));                    // a mapping that disagrees is not trusted
    assert(readPlayer(pose,dataAt) && !pose.animated && length(pose.joint(Head)-Vec{1005,182,300})<.01f);
    put(cam,data::cameraTable); put(cam+camera::geometry,camGeom); put(cam+camera::fieldOfView,1.f);
    put(cam+camera::aspect,.75f);
    const int area[]={0,0,1600,1200};
    put(cam+camera::area,area); put(system+sys::resolution,area[2]); put(system+sys::resolution+4,area[3]);
    put(camGeom,identity({1,2,3})); put(camGeom+geom::parent,uintptr_t(0));
    Camera c;
    assert(readCamera(c,800,600,systemAt,dataAt) && c.width==800 && c.height==600 && c.view.position.y==2);
    put(gameData+game::player,uintptr_t(16));       // garbage must fail, not crash
    put(gameData+game::camera,uintptr_t(0));
    assert(!readPlayer(pose,dataAt) && !readCamera(c,800,600,systemAt,dataAt));
}

static void testGhost()
{
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH,temp);
    const std::wstring root=std::wstring(temp)+L"GhostRunBM-"+std::to_wstring(GetCurrentProcessId()),folder=root+L"\\a";
    GameState now{1,0,false};
    auto walk=[](DWORD ms) { return standing({ms*.2f,0,100}); };
    auto run=[&](GhostSession& s,DWORD from,DWORD to) {
        for (DWORD t=from;t<to;t+=7) { now={1,t,false}; const Pose p=walk(t); s.update(now,&p); }
    };
    Pose out;
    {
        GhostSession s(folder);
        s.toggleRecording();
        s.update({-1,99999,false},nullptr);         // armed in the menu
        run(s,0,3000);
        run(s,0,5000);                              // restart: only the second attempt counts
        now={1,5000,false};
        for (int i=0;i<20;++i) { const Pose p=walk(5000); s.update(now,&p); }    // paused
        s.update({-1,10,false},nullptr);            // loading: nothing is lost
        assert(s.armed);
        s.update({-1,10,true},nullptr);             // results screen saves
        assert(!s.armed);
        for (DWORD t:{0u,1234u,4900u})
        {
            assert(s.pose({1,t,false},out));
            assert(length(out.origin()-walk(t).origin())<.2f && length(out.joint(LHand)-walk(t).joint(LHand))<.3f);
            assert(out.animated && out.mesh==77);
        }
        assert(!s.pose({1,9000,false},out) && !s.pose({2,1000,false},out));
        s.toggleGhost();
        assert(!s.pose({1,1000,false},out));
    }
    GhostSession next(folder);                      // a new game session finds the file
    next.update({1,0,false},nullptr);
    assert(next.pose({1,2000,false},out) && length(out.origin()-walk(2000).origin())<.2f);
    next.toggleRecording();
    run(next,0,500);
    next.toggleRecording();                         // too short: the old ghost stays
    assert(next.pose({1,2000,false},out));
    WIN32_FIND_DATAW found{};
    int files=0;
    const HANDLE search=FindFirstFileW((folder+L"\\*.gbg").c_str(),&found);
    assert(search!=INVALID_HANDLE_VALUE);
    do { ++files; DeleteFileW((folder+L"\\"+found.cFileName).c_str()); } while (FindNextFileW(search,&found));
    FindClose(search);
    assert(files==1 && RemoveDirectoryW(folder.c_str()) && RemoveDirectoryW(root.c_str()));

    Take take,copy;
    take.mission=3;
    for (DWORD t=0;t<1000;t+=50) take.add(t,walk(t));
    auto bytes=take.encode();
    assert(copy.decode(bytes) && copy.samples.size()==20 && copy.mission==3);
    bytes.pop_back();
    assert(!copy.decode(bytes) && !copy.decode({}));
    take.samples[5].time=0;
    assert(!copy.decode(take.encode()));
    take.rewind(300); take.add(2000,walk(2000));    // a jump in time is not bridged
    assert(!take.at(1000,out));
}

static Overlay overlay;
static FrameRate rate;
static GameState shownState{1,83400};
static int frames;
static void frame(IDirect3DSwapChain9* chain)
{
    ++frames;
    D3DPRESENT_PARAMETERS p{};
    chain->GetPresentParameters(&p);
    GhostView view{};
    const float area[4]={0,0,float(p.BackBufferWidth),float(p.BackBufferHeight)};
    assert(view.camera.set(identity({0,150,-450}),1.1693707f,1,area));
    view.pose=standing({40,0,0});
    view.player=standing({-15,0,-170});         // partly in front of the ghost
    assert(overlay.draw(chain,"GhostRunBM test",shownState,rate,"REC 00:12.3   F9 stop and save",&view));
}

// The game's own instructions around Present, up to its device-lost test.
using GamePresent=HRESULT(__cdecl*)(IDirect3DSwapChain9*);
static GamePresent gamePresent()
{
    static const BYTE body[]={0x8B,0x44,0x24,0x04,0x8B,0x08,0x6A,0,0x6A,0,0x6A,0,0x6A,0,0x6A,0,0x50,0xFF,0x51,0x0C,
        0x3D,0x68,0x08,0x76,0x88,0xC3};
    static BYTE* code=[] {
        auto* memory=static_cast<BYTE*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
        assert(memory);
        memcpy(memory,body,sizeof(body));
        assert(!d3d::install(memory,frame) && d3d::install(memory+14,frame));
        assert(!d3d::install(memory+14,frame) && !memcmp(memory+20,body+20,6));
        return memory;
    }();
    return reinterpret_cast<GamePresent>(code);
}

// Another program that keeps its own hook in the Direct3D table. Ours must run
// once per frame beside it and never re-enter it.
using Present=HRESULT(STDMETHODCALLTYPE*)(IDirect3DSwapChain9*,const RECT*,const RECT*,HWND,const RGNDATA*,DWORD);
static Present rivalNext;
static int rivalCalls,rivalDepth;
static HRESULT STDMETHODCALLTYPE rivalPresent(IDirect3DSwapChain9* chain,const RECT* a,const RECT* b,HWND c,const RGNDATA* d,DWORD e);
static void rivalHook(IDirect3DSwapChain9* chain)
{
    void** slot=*reinterpret_cast<void***>(chain)+3;
    if (*slot==reinterpret_cast<void*>(&rivalPresent)) return;
    DWORD access{};
    assert(VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&access));
    rivalNext=reinterpret_cast<Present>(*slot);
    *slot=reinterpret_cast<void*>(&rivalPresent);
    VirtualProtect(slot,sizeof(*slot),access,&access);
}
static HRESULT STDMETHODCALLTYPE rivalPresent(IDirect3DSwapChain9* chain,const RECT* a,const RECT* b,HWND c,const RGNDATA* d,DWORD e)
{
    ++rivalCalls;
    assert(++rivalDepth==1);
    rivalHook(chain);
    const HRESULT result=rivalNext(chain,a,b,c,d,e);
    --rivalDepth;
    return result;
}

static void saveImage(const char* name,const std::vector<DWORD>& image,int width,int height)
{
    BITMAPFILEHEADER file{0x4D42,DWORD(54+image.size()*4),0,0,54};
    BITMAPINFOHEADER info{40,width,-height,1,32,BI_RGB,0,0,0,0,0};
    std::ofstream out(name,std::ios::binary);
    out.write(reinterpret_cast<char*>(&file),14).write(reinterpret_cast<char*>(&info),40)
       .write(reinterpret_cast<const char*>(image.data()),std::streamsize(image.size()*4));
}

static IDirect3DDevice9* makeDevice(int width,int height,D3DPRESENT_PARAMETERS& settings,D3DMULTISAMPLE_TYPE smooth=D3DMULTISAMPLE_NONE)
{
    const HWND window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,width,height,nullptr,nullptr,nullptr,nullptr);
    auto* direct=Direct3DCreate9(D3D_SDK_VERSION);
    assert(direct);
    settings.BackBufferWidth=width;
    settings.BackBufferHeight=height;
    settings.BackBufferFormat=D3DFMT_X8R8G8B8;
    settings.SwapEffect=smooth ? D3DSWAPEFFECT_DISCARD : D3DSWAPEFFECT_COPY;
    settings.MultiSampleType=smooth;
    settings.hDeviceWindow=window;
    settings.Windowed=TRUE;
    settings.EnableAutoDepthStencil=TRUE;
    settings.AutoDepthStencilFormat=D3DFMT_D24S8;
    settings.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device{};
    assert(SUCCEEDED(direct->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING,&settings,&device)));
    direct->Release();
    return device;
}

static void testDrawing(int width,int height)
{
    D3DPRESENT_PARAMETERS settings{};
    auto* device=makeDevice(width,height,settings);
    for (int pass=0;pass<2;++pass)              // second pass after a Reset
    {
        IDirect3DSwapChain9* chain{};
        IDirect3DSurface9 *back{},*copy{},*target{};
        assert(SUCCEEDED(device->GetSwapChain(0,&chain)));
        device->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xFF204060,1,0);
        device->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE);
        device->SetRenderState(D3DRS_CULLMODE,D3DCULL_CW);
        const D3DVIEWPORT9 view{5,6,70,80,0,1};
        device->SetViewport(&view);
        rivalHook(chain);
        const int before=frames,rivals=rivalCalls;
        for (int i=0;i<50;++i)
        {
            // Redraw like the game does, or see-through colours add up.
            const D3DVIEWPORT9 whole{0,0,DWORD(width),DWORD(height),0,1};
            device->SetViewport(&whole);
            device->Clear(0,nullptr,D3DCLEAR_TARGET,0xFF204060,1,0);
            device->SetViewport(&view);
            assert(SUCCEEDED(gamePresent()(chain)));
        }
        assert(frames==before+50 && rivalCalls==rivals+50);
        DWORD depth{},cull{};
        D3DVIEWPORT9 after{};
        device->GetRenderState(D3DRS_ZENABLE,&depth);
        device->GetRenderState(D3DRS_CULLMODE,&cull);
        device->GetViewport(&after);
        assert(depth==D3DZB_TRUE && cull==D3DCULL_CW && !memcmp(&view,&after,sizeof(view)));
        assert(SUCCEEDED(chain->GetBackBuffer(0,D3DBACKBUFFER_TYPE_MONO,&back)));
        assert(SUCCEEDED(device->GetRenderTarget(0,&target)) && target==back);
        assert(SUCCEEDED(device->CreateOffscreenPlainSurface(width,height,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&copy,nullptr)));
        assert(SUCCEEDED(device->GetRenderTargetData(back,copy)));
        D3DLOCKED_RECT pixels{};
        assert(SUCCEEDED(copy->LockRect(&pixels,nullptr,D3DLOCK_READONLY)));
        int amber=0,cyan=0;
        std::vector<DWORD> image(size_t(width)*height);
        for (int y=0;y<height;++y)
        {
            memcpy(&image[size_t(y)*width],static_cast<BYTE*>(pixels.pBits)+y*pixels.Pitch,size_t(width)*4);
            for (int x=0;x<width;++x) {
                amber+=(image[size_t(y)*width+x]&0xFFFFFF)==0xFFC400;
                const DWORD c=image[size_t(y)*width+x];     // cyan at 60% over the background
                cyan+=std::abs(int(c>>16&255)-0x2D)<3 && std::abs(int(c>>8&255)-0x96)<3 && std::abs(int(c&255)-0xB1)<3;
            }
        }
        copy->UnlockRect();
        {
            char name[40]{};
            sprintf_s(name,"bm-overlay-%d.bmp",height);
            saveImage(name,image,width,height);
        }
        assert(cyan>width*height/400);
        Camera camera;
        const float area[4]={0,0,float(width),float(height)};
        assert(camera.set(identity({0,150,-450}),1.1693707f,1,area));
        for (int j=0;j<jointCount;++j)          // nothing is drawn over the player
        {
            float x,y;
            camera.project(camera.view.in(standing({-15,0,-170}).joint(j)),x,y);
            if (x>=0 && x<width && y>=0 && y<height) assert((image[size_t(y)*width+size_t(x)]&0xFFFFFF)==0x204060);
        }
        assert(amber>100 && (image.back()&0xFFFFFF)==0x204060);
        for (IUnknown* object:{static_cast<IUnknown*>(copy),static_cast<IUnknown*>(target),
            static_cast<IUnknown*>(back),static_cast<IUnknown*>(chain)}) object->Release();
        assert(SUCCEEDED(device->Reset(&settings)));    // fails if the overlay kept anything
    }
    assert(!device->Release());
    DestroyWindow(settings.hDeviceWindow);
}

static std::map<unsigned,IDirect3DTexture9*> loaded;

// One overlay frame with the real renderer. Returns the picture.
static std::vector<DWORD> drawModel(IDirect3DDevice9* device,int width,int height,const GhostView& view)
{
    IDirect3DSwapChain9* chain{};
    IDirect3DSurface9 *back{},*flat{},*copy{};
    assert(SUCCEEDED(device->GetSwapChain(0,&chain)) && SUCCEEDED(chain->GetBackBuffer(0,D3DBACKBUFFER_TYPE_MONO,&back)));
    device->Clear(0,nullptr,D3DCLEAR_TARGET,0xFF204060,1,0);
    device->SetRenderState(D3DRS_STENCILENABLE,FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    D3DMATRIX lens{},after{};
    lens._11=5;
    device->SetTransform(D3DTS_PROJECTION,&lens);
    assert(overlay.draw(chain,"GhostRunBM test",shownState,rate,"F9 record",&view));
    DWORD stencil=1,write=0;
    device->GetRenderState(D3DRS_STENCILENABLE,&stencil);
    device->GetRenderState(D3DRS_COLORWRITEENABLE,&write);
    device->GetTransform(D3DTS_PROJECTION,&after);
    assert(!stencil && write==15 && !memcmp(&lens,&after,sizeof(lens)));
    assert(SUCCEEDED(device->CreateRenderTarget(width,height,D3DFMT_X8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&flat,nullptr)));
    assert(SUCCEEDED(device->StretchRect(back,nullptr,flat,nullptr,D3DTEXF_NONE)));
    assert(SUCCEEDED(device->CreateOffscreenPlainSurface(width,height,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&copy,nullptr)));
    assert(SUCCEEDED(device->GetRenderTargetData(flat,copy)));
    D3DLOCKED_RECT pixels{};
    assert(SUCCEEDED(copy->LockRect(&pixels,nullptr,D3DLOCK_READONLY)));
    std::vector<DWORD> image(size_t(width)*height);
    for (int y=0;y<height;++y)
        memcpy(&image[size_t(y)*width],static_cast<BYTE*>(pixels.pBits)+y*pixels.Pitch,size_t(width)*4);
    copy->UnlockRect();
    for (IUnknown* object:{static_cast<IUnknown*>(copy),static_cast<IUnknown*>(flat),static_cast<IUnknown*>(back),
        static_cast<IUnknown*>(chain)}) object->Release();
    return image;
}

static void testModelDrawing(D3DMULTISAMPLE_TYPE smooth)
{
    const int width=800,height=600;
    D3DPRESENT_PARAMETERS settings{};
    auto* device=makeDevice(width,height,settings,smooth);
    Model model;
    assert(model.load(FakeAssets(),1));
    GhostView view{};
    const float area[4]={0,0,float(width),float(height)};
    assert(view.camera.set(identity({0,70,-450}),1.1693707f,1,area));
    view.ghost.body=view.self.body=&model;
    view.texture=[](unsigned) -> IDirect3DTexture9* { return nullptr; };
    for (Pose* p:{&view.pose,&view.player})
    {
        p->animated=true;
        for (int i=0;i<poseBones;++i) p->bones[i]=identity({0,(i+1)*5.f,0});
    }
    view.pose.root=identity({0,0,0});
    view.player.root=identity({0,-60,-200});            // in front, over the lower half
    const auto at=[&](const std::vector<DWORD>& image,Vec p) {
        float x,y;
        view.camera.project(view.camera.view.in(p),x,y);
        return image[size_t(y)*width+size_t(x)]&0xFFFFFF;
    };
    Model item;
    assert(item.load(FakeAssets(),20,false));
    view.ghost.props[0]=&item;
    view.pose.props[0]={20,1<<3,identity({60,100,0})};      // the upper part is hidden
    for (int pass=0;pass<2;++pass)
    {
        const auto image=drawModel(device,width,height,view);
        assert(overlay.modelDrawn);
        assert(at(image,{0,130,-10})!=0x204060);        // the ghost
        assert(at(image,{0,40,-10})==0x204060);         // the player in front of it stays clean
        assert(at(image,{60,130,-10})==0x204060);
        assert(at(image,{60,100,0})!=0x204060 && at(image,{60,120,0})==0x204060);       // the held item
        assert(SUCCEEDED(device->Reset(&settings)));    // nothing of ours is left in the device
    }
    view.ghost.body=nullptr;                                 // no mesh: the simple figure
    view.pose=standing({0,0,0});
    drawModel(device,width,height,view);
    assert(!overlay.modelDrawn);
    assert(!device->Release());
    DestroyWindow(settings.hDeviceWindow);
}

static void testLevel(const char* stem)
{
    const LevelAssets level(stem);
    int found=0;
    for (DWORD handle=1;handle<level.count();++handle)
    {
        DWORD head[7]{},properties[2]{},skeleton[20]{};
        if (!level.mesh(handle,0,head,sizeof(head)) || head[0]>>16!=7 || !(head[3]&1) ||
            !level.mesh(head[4],0,properties,8) || !level.mesh(properties[1],0,skeleton,80) || skeleton[0]!=99) continue;
        Model model;
        assert(model.load(level,handle));
        size_t vertices=0,triangles=0;
        for (const auto& p:model.parts) { vertices+=p.vertices.size(); triangles+=p.indices.size()/3; }
        printf("Player mesh %lu: %zu parts, %zu vertices, %zu triangles\n",handle,model.parts.size(),vertices,triangles);

        const int width=1600,height=1200;
        D3DPRESENT_PARAMETERS settings{};
        auto* device=makeDevice(width,height,settings);
        for (const auto& p:model.parts) if (!loaded.count(p.texture)) loaded[p.texture]=level.texture(device,p.texture);
        BYTE index[poseBones]{};
        assert(level.mesh(skeleton[8],0,index,sizeof(index)));
        GhostView view{};
        const float area[4]={0,0,float(width),float(height)};
        assert(view.camera.set(identity({0,95,-260}),1.1693707f,1,area));
        view.ghost.body=view.self.body=&model;
        view.texture=[](unsigned id) { return loaded[id]; };
        for (int i=0;i<poseBones;++i) assert(level.mesh(skeleton[2],index[i]*48u,&view.pose.bones[i],48));
        view.pose.animated=true;
        view.player=view.pose;
        view.pose.root=rotation({0,1,0},3.14159265f,{-90,0,0});
        view.player.root=rotation({0,1,0},.5f,{95,0,0});    // the empty shape shows the cut-out
        const Transform elbow=view.pose.bones[16];
        const Transform swing=rotation({1,0,0},1.4f,{})*identity(elbow.position*-1);
        for (int i=16;i<20;++i)
        {
            view.pose.bones[i]=swing*view.pose.bones[i];
            view.pose.bones[i].position=view.pose.bones[i].position+elbow.position;
        }
        auto image=drawModel(device,width,height,view);
        assert(overlay.modelDrawn);
        saveImage("bm-model.bmp",image,width,height);
        view.pose.root=rotation({0,1,0},2.2f,{60,0,40});
        saveImage("bm-model-cut.bmp",drawModel(device,width,height,view),width,height);
        LARGE_INTEGER from{},to{},frequency{};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&from);
        for (int i=0;i<60;++i)
        {
            std::vector<Transform> skin;
            std::vector<Model::Drawn> out;
            model.bend(view.pose,skin);
            for (const auto& p:model.parts) Model::place(p,skin,{0,1,0},{0,100,-300},0,255,out);
        }
        QueryPerformanceCounter(&to);
        printf("Bending the mesh takes %.2f ms\n",double(to.QuadPart-from.QuadPart)*1000/double(frequency.QuadPart)/60);
        for (auto& t:loaded) if (t.second) t.second->Release();
        loaded.clear();
        assert(!device->Release());
        DestroyWindow(settings.hDeviceWindow);
        ++found;
    }
    assert(found);
}

static void testProxy(const char* path)
{
    const HMODULE plugin=LoadLibraryA(path);    // must stay off in this process
    assert(plugin && !supportedProcess());
    using Function=HRESULT(WINAPI*)(HINSTANCE,DWORD,REFIID,void**,IUnknown*);
    const auto call=reinterpret_cast<Function>(GetProcAddress(plugin,"DirectInput8Create"));
    const GUID directInput8W={0xBF798031,0x483A,0x4DA2,{0xAA,0x99,0x5D,0x64,0xED,0x36,0x97,0x00}};
    IUnknown* input{};
    assert(call && SUCCEEDED(call(GetModuleHandleW(nullptr),0x800,directInput8W,reinterpret_cast<void**>(&input),nullptr)));
    input->Release();
}

int main(int argc,char** argv)
{
    testMissions();
    testRate();
    testCamera();
    testReading();
    testGhost();
    testKeys();
    testRotations();
    testModel();
    testItems();
    rate.tick(0);
    for (int i=1;i<=72;++i) rate.tick(i/144.);
    testDrawing(640,480);
    testDrawing(1600,1200);
    testModelDrawing(D3DMULTISAMPLE_NONE);
    testModelDrawing(D3DMULTISAMPLE_4_SAMPLES);
    assert(argc>1);
    testProxy(argv[1]);
    for (int i=2;i+1<argc;i+=2)
    {
        if (!strcmp(argv[i],"--level")) { testLevel(argv[i+1]); continue; }
        std::ifstream file(argv[i+1],std::ios::binary);
        std::vector<char> image{std::istreambuf_iterator<char>(file),{}};
        assert(image.size()==imageSize && matches(uintptr_t(image.data())));
        image[0x48BC97-base]^=1;
        assert(!matches(uintptr_t(image.data())));
        puts("Signatures match the unpacked image");
    }
    puts("Blood Money tests passed");
}
