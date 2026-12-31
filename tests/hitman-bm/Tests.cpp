#undef NDEBUG
#include "Direct3D.h"
#include "Ghost.h"
#include "Overlay.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <iterator>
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

static Pose standing(Vec at)
{
    Pose p;
    p.origin=at;
    p.animated=true;
    static constexpr Vec shape[jointCount]={{0,95,0},{0,135,0},{0,152,0},{0,162,0},
        {-20,145,0},{-34,118,5},{-30,96,22},{20,145,0},{34,118,-5},{30,94,-14},
        {-10,92,0},{-11,50,14},{-11,10,20},{-11,4,34},{10,92,0},{11,50,-4},{11,14,-24},{11,4,-14}};
    for (int j=0;j<jointCount;++j) p.joints[j]=at+shape[j];
    return p;
}

static Transform identity(Vec at) { return {{0,0,1},{0,1,0},{1,0,0},at}; }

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

// Lays out the game's objects in memory and reads them back.
template<class T> static void put(uintptr_t at,const T& value) { memcpy(reinterpret_cast<void*>(at),&value,sizeof(value)); }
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
    Pose pose;
    assert(readPlayer(pose,dataAt) && pose.animated);
    assert(length(pose.origin-Vec{1005,20,300})<.01f);
    assert(length(pose.joints[Head]-Vec{1015,25,300})<.01f && length(pose.joints[RToe]-Vec{1015,33,300})<.01f);
    put(toId+(5*3+1)*2,WORD(9));                    // a mapping that disagrees is not trusted
    assert(readPlayer(pose,dataAt) && !pose.animated && length(pose.joints[Head]-Vec{1005,182,300})<.01f);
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
            assert(length(out.origin-walk(t).origin)<.2f && length(out.joints[LHand]-walk(t).joints[LHand])<.3f);
        }
        assert(!s.pose({1,9000,false},out) && !s.pose({2,1000,false},out));
        s.toggleGhost();
        assert(!s.pose({1,1000,false},out));
    }
    GhostSession next(folder);                      // a new game session finds the file
    next.update({1,0,false},nullptr);
    assert(next.pose({1,2000,false},out) && length(out.origin-walk(2000).origin)<.2f);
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
    assert(overlay.draw(chain,"GhostRunBM test",shownState,rate,"REC 00:12.3   F6 stop and save",&view));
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

static void testDrawing(int width,int height)
{
    const HWND window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,width,height,nullptr,nullptr,nullptr,nullptr);
    auto* direct=Direct3DCreate9(D3D_SDK_VERSION);
    assert(direct);
    D3DPRESENT_PARAMETERS settings{};
    settings.BackBufferWidth=width;
    settings.BackBufferHeight=height;
    settings.BackBufferFormat=D3DFMT_X8R8G8B8;
    settings.SwapEffect=D3DSWAPEFFECT_COPY;
    settings.hDeviceWindow=window;
    settings.Windowed=TRUE;
    settings.EnableAutoDepthStencil=TRUE;
    settings.AutoDepthStencilFormat=D3DFMT_D24S8;
    settings.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device{};
    assert(SUCCEEDED(direct->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING,&settings,&device)));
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
            BITMAPFILEHEADER file{0x4D42,DWORD(54+image.size()*4),0,0,54};
            BITMAPINFOHEADER info{40,width,-height,1,32,BI_RGB,0,0,0,0,0};
            std::ofstream out(name,std::ios::binary);
            out.write(reinterpret_cast<char*>(&file),14).write(reinterpret_cast<char*>(&info),40)
               .write(reinterpret_cast<char*>(image.data()),std::streamsize(image.size()*4));
        }
        assert(cyan>width*height/400);
        Camera camera;
        const float area[4]={0,0,float(width),float(height)};
        assert(camera.set(identity({0,150,-450}),1.1693707f,1,area));
        for (int j=0;j<jointCount;++j)          // nothing is drawn over the player
        {
            float x,y;
            camera.project(camera.view.in(standing({-15,0,-170}).joints[j]),x,y);
            if (x>=0 && x<width && y>=0 && y<height) assert((image[size_t(y)*width+size_t(x)]&0xFFFFFF)==0x204060);
        }
        assert(amber>100 && (image.back()&0xFFFFFF)==0x204060);
        for (IUnknown* object:{static_cast<IUnknown*>(copy),static_cast<IUnknown*>(target),
            static_cast<IUnknown*>(back),static_cast<IUnknown*>(chain)}) object->Release();
        assert(SUCCEEDED(device->Reset(&settings)));    // fails if the overlay kept anything
    }
    assert(!device->Release());
    direct->Release();
    DestroyWindow(window);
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
    rate.tick(0);
    for (int i=1;i<=72;++i) rate.tick(i/144.);
    testDrawing(640,480);
    testDrawing(1600,1200);
    assert(argc>1);
    testProxy(argv[1]);
    if (argc>2)
    {
        std::ifstream file(argv[2],std::ios::binary);
        std::vector<char> image{std::istreambuf_iterator<char>(file),{}};
        assert(image.size()==imageSize && matches(uintptr_t(image.data())));
        image[0x48BC97-base]^=1;
        assert(!matches(uintptr_t(image.data())));
        puts("Signatures match the unpacked image");
    }
    puts("Blood Money tests passed");
}
