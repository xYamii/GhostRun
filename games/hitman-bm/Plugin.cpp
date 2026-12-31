#include "core/WindowsApi.h"
#include "Address.h"
#include "Direct3D.h"
#include "Ghost.h"
#include "Items.h"
#include "Keys.h"
#include "Overlay.h"
#include "Version.h"
#include <shlobj.h>
#pragma comment(lib,"shell32.lib")

// Installed as dinput8.dll beside HitmanBloodMoney.exe. Every DirectInput
// call goes to the Windows copy.
namespace
{
HMODULE self{};

FARPROC systemInput(const char* name)
{
    static const HMODULE library=[]() -> HMODULE {
        wchar_t path[MAX_PATH]{};
        const UINT length=GetSystemDirectoryW(path,MAX_PATH);
        if (!length || length+13>MAX_PATH) return nullptr;
        wcscat_s(path,L"\\dinput8.dll");
        return LoadLibraryW(path);
    }();
    return library ? GetProcAddress(library,name) : nullptr;
}

void markWindow(IDirect3DSwapChain9* chain)
{
    D3DPRESENT_PARAMETERS settings{};
    if (FAILED(chain->GetPresentParameters(&settings)) || !settings.hDeviceWindow) return;
    const HWND window=GetAncestor(settings.hDeviceWindow,GA_ROOT);
    wchar_t title[200]{};
    GetWindowTextW(window,title,160);
    if (!wcsstr(title,L"[GhostRun injected]"))
    {
        wcscat_s(title,L" [GhostRun injected]");
        SetWindowTextW(window,title);
    }
}

std::wstring ghostFolder()
{
    wchar_t documents[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,documents))) return L"";
    return std::wstring(documents)+L"\\GhostRun\\Hitman Blood Money";
}

// True once per key press, and only while the game window has the focus.
bool pressed(const ghost::bm::Key& key,bool& held)
{
    DWORD process{};
    GetWindowThreadProcessId(GetForegroundWindow(),&process);
    const bool down=key.down(),hit=down && !held && process==GetCurrentProcessId();
    held=down;
    return hit;
}

std::wstring beside(const wchar_t* name)
{
    wchar_t path[MAX_PATH]{};
    const DWORD length=GetModuleFileNameW(self,path,MAX_PATH);
    std::wstring file(path,length<MAX_PATH ? length : 0);
    return file.substr(0,file.find_last_of(L'\\')+1)+name;
}

bool bufferSize(IDirect3DSwapChain9* chain,D3DSURFACE_DESC& size)
{
    IDirect3DSurface9* buffer{};
    if (FAILED(chain->GetBackBuffer(0,D3DBACKBUFFER_TYPE_MONO,&buffer))) return false;
    const bool ok=SUCCEEDED(buffer->GetDesc(&size));
    buffer->Release();
    return ok;
}

void frame(IDirect3DSwapChain9* chain)
{
    static const ghost::BuildLabel build(self);
    static ghost::bm::Overlay overlay;
    static ghost::bm::FrameRate rate;
    static bool marked=false;
    if (!marked) { markWindow(chain); marked=true; }
    LARGE_INTEGER now{},frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    rate.tick(double(now.QuadPart)/double(frequency.QuadPart));

    using namespace ghost::bm;
    static GhostSession session(ghostFolder());
    static KeySettings keys(beside(L"GhostRunBM.ini"));
    static MeshCache meshes;
    static const GameAssets assets;
    static const ItemReader items(assets);
    static bool recordKey=false,ghostKey=false;
    keys.refresh(GetTickCount64());
    const GameState game=observe();
    Pose player;
    const bool playing=game.mission>=0 && readPlayer(player);
    if (playing) items.read(player);
    if (pressed(keys.record,recordKey)) session.toggleRecording();
    if (pressed(keys.show,ghostKey)) session.toggleGhost();
    session.update(game,playing ? &player : nullptr);
    GhostView view{};
    D3DSURFACE_DESC size{};
    const bool visible=playing && session.pose(game,view.pose) && bufferSize(chain,size) &&
        readCamera(view.camera,int(size.Width),int(size.Height));
    view.player=player;
    if (visible)
    {
        meshes.begin(game.mission);
        meshes.dress(view.self,player);
        if (!meshes.dress(view.ghost,view.pose))
            view.ghost.body=view.self.body;     // clothes this level load does not have
    }
    char status[128]{};
    session.status(status,game,playing ? &player : nullptr,keys.record.name,keys.show.name);
    if (!keys.valid) strcat_s(status,"   (check GhostRunBM.ini)");
    else if (visible && !overlay.modelDrawn) strcat_s(status,"   (simple figure)");
    overlay.draw(chain,build.text,game,rate,status,visible ? &view : nullptr);
}
}

extern "C" HRESULT WINAPI ProxyDirectInput8Create(HINSTANCE instance,DWORD version,REFIID id,void** out,IUnknown* outer)
{
    using Function=HRESULT(WINAPI*)(HINSTANCE,DWORD,REFIID,void**,IUnknown*);
    const auto call=reinterpret_cast<Function>(systemInput("DirectInput8Create"));
    return call ? call(instance,version,id,out,outer) : E_FAIL;
}
extern "C" HRESULT WINAPI ProxyDllGetClassObject(REFCLSID type,REFIID id,void** out)
{
    using Function=HRESULT(WINAPI*)(REFCLSID,REFIID,void**);
    const auto call=reinterpret_cast<Function>(systemInput("DllGetClassObject"));
    return call ? call(type,id,out) : CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" HRESULT WINAPI ProxyDllCanUnloadNow() { return S_FALSE; }

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID)
{
    if (reason!=DLL_PROCESS_ATTACH) return TRUE;
    self=module;
    DisableThreadLibraryCalls(module);
    if (ghost::bm::supportedProcess())
        ghost::bm::d3d::install(reinterpret_cast<BYTE*>(ghost::bm::code::present),frame);
    return TRUE;
}
