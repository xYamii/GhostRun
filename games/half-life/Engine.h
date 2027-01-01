#pragma once
#include "core/WindowsApi.h"
#include "core/replay/Position.h"
#include <cstddef>
#include <cstring>

// The WON client.dll of March 2001, as shipped in the speedrunning package.
// It is a plain DLL, unlike the encrypted hw.dll and Steam client, and holds a
// copy of the engine's function table. Nothing here needs the engine's code.
namespace ghost::hl
{
// A cl_entity_s. Only the fields a ghost needs are named.
struct Entity
{
    int index, player;
    BYTE before[680];
    struct State
    {
        int type, number;
        float messageTime;
        int messageNumber;
        Position origin, angles;
        int modelIndex, sequence;
        float frame;
        BYTE unused1[20];
        int renderMode, renderAmount;
        BYTE color[4];
        int renderEffect, moveType;
        float animationTime, frameRate;
        int body;
        BYTE controller[4], blending[4];
        BYTE unused2[72];
        int legs;                               // gaitsequence
        BYTE unused5[152];
    } state;
    BYTE history[1860];
    Position origin, angles;
    BYTE unused3[52];
    void* model;
    BYTE unused4[32];
};
static_assert(sizeof(Entity)==3000 && sizeof(Entity::State)==340);
static_assert(offsetof(Entity,state)==688 && offsetof(Entity,origin)==2888 && offsetof(Entity,model)==2964);
static_assert(offsetof(Entity::State,origin)==16 && offsetof(Entity::State,sequence)==44 &&
    offsetof(Entity::State,renderMode)==72 && offsetof(Entity::State,legs)==184 && offsetof(Entity::State,renderEffect)==84 &&
    offsetof(Entity::State,animationTime)==92 && offsetof(Entity::State,controller)==104);

// cl_enginefunc_t by index. Every call belongs on the game's main thread.
struct Engine
{
    void* const* table{};
    template<class F> F at(size_t index) const { return reinterpret_cast<F>(table[index]); }

    int addCommand(const char* name,void (*handler)()) const { return at<int(*)(const char*,void(*)())>(17)(name,handler); }
    void run(const char* command) const { at<int(*)(const char*)>(20)(command); }
    void fill(int x,int y,int width,int height,int r,int g,int b,int a) const
    {
        at<void(*)(int,int,int,int,int,int,int,int)>(11)(x,y,width,height,r,g,b,a);
    }
    void print(const char* text) const { at<void(*)(const char*,...)>(40)("%s",text); }
    void viewAngles(Position& out) const { at<void(*)(float*)>(34)(&out.x); }
    Entity* player() const { return at<Entity*(*)()>(51)(); }
    float clock() const { return at<float(*)()>(54)(); }
    void* loadModel(const char* name,int& index) const { return at<void*(*)(const char*,int*)>(60)(name,&index); }
    void show(Entity& entity) const { at<int(*)(int,Entity*)>(61)(0,&entity); }   // 0 is ET_NORMAL
    int argumentCount() const { return at<int(*)()>(38)(); }
    const char* argument(int index) const { return at<const char*(*)(int)>(39)(index); }
    bool playingDemo() const { return static_cast<int(* const*)()>(table[85])[1]()!=0; }
    const char* gameFolder() const { return at<const char*(*)()>(71)(); }
    const char* setting(const char* name) const { return at<const char*(*)(const char*)>(16)(name); }
    void screen(int& width,int& height) const
    {
        struct { int size,width,height,flags,fontHeight; short widths[256]; } info{sizeof(info)};
        at<int(*)(void*)>(12)(&info);
        width=info.width;
        height=info.height;
    }
    void color(float r,float g,float b) const { at<void(*)(float,float,float)>(28)(r,g,b); }
    int text(int x,int y,const char* line) const { return at<int(*)(int,int,const char*)>(27)(x,y,line); }
    void measure(const char* line,int& width,int& height) const { at<void(*)(const char*,int*,int*)>(29)(line,&width,&height); }
    // False when the point is behind the camera. x and y run from -1 to 1.
    bool project(Position point,Position& out) const
    {
        const auto triangles=static_cast<void* const*>(table[82]);
        return !reinterpret_cast<int(*)(float*,float*)>(triangles[12])(&point.x,&out.x);
    }
    const char* level() const { return at<const char*(*)()>(74)(); }
};

// The hooks replace the operand of a call the client already makes, in one
// atomic 32-bit write. BXT detours the first bytes of HUD_Redraw and HUD_Key_Event,
// which stay as they are, and neither hooks nor searches for HUD_CreateEntities.
class FrameHook
{
    static constexpr DWORD stamp=984260748, imageSize=0x8D000;
    static constexpr uintptr_t tableAt=0x67078;
    static constexpr size_t tableLength=86;     // entries that must be set before use
    static constexpr BYTE call=0xE8;

public:
    using Function=void(*)();
    struct Site { uintptr_t at; BYTE next; };       // the call, and the byte after it
    static constexpr Site entities{0xBA30,0xE9};    // HUD_CreateEntities: call game objects; jmp voice icons
    static constexpr Site hud{0xAC60+15,0xB8};          // HUD_Redraw: call CHud::Redraw; mov eax,1
    static constexpr Site keys{0x12C50+25,0xC3};        // HUD_Key_Event: call the viewport's KeyInput; ret

    static bool supported(HMODULE client)
    {
        const auto base=reinterpret_cast<const BYTE*>(client);
        const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        return nt->FileHeader.TimeDateStamp==stamp && nt->OptionalHeader.SizeOfImage==imageSize;
    }
    static Engine engine(HMODULE client)
    {
        const auto table=reinterpret_cast<void* const*>(reinterpret_cast<uintptr_t>(client)+tableAt);
        for (size_t i=0;i<tableLength;++i) if (!table[i]) return {};
        return {table};
    }
    static BYTE* find(HMODULE client,const Site& site)
    {
        // Not GetProcAddress: BXT answers it with its own functions.
        const auto code=reinterpret_cast<BYTE*>(client)+site.at;
        return code[0]==call && code[5]==site.next ? code : nullptr;
    }
    static Function target(const BYTE* code)
    {
        LONG distance;
        memcpy(&distance,code+1,4);
        return reinterpret_cast<Function>(reinterpret_cast<uintptr_t>(code)+5+distance);
    }
    // Remembers where the call went before redirecting it. False if it already
    // reaches ours or cannot be changed atomically.
    static bool install(BYTE* code,Function ours,Function& before)
    {
        if (!code || target(code)==ours) return false;
        const auto operand=reinterpret_cast<LONG*>(code+1);
        const uintptr_t line=reinterpret_cast<uintptr_t>(operand);
        if (line/64!=(line+3)/64) return false;
        DWORD access{};
        if (!VirtualProtect(operand,4,PAGE_EXECUTE_READWRITE,&access)) return false;
        before=target(code);
        InterlockedExchange(operand,LONG(reinterpret_cast<uintptr_t>(ours)-reinterpret_cast<uintptr_t>(code+5)));
        VirtualProtect(operand,4,access,&access);
        FlushInstructionCache(GetCurrentProcess(),code,5);
        return true;
    }
};

// The WON hl.dll of March 2001 and its copy of the server's function table.
// Only read: BXT stops its timer at the same moment, when DyingThink first runs
// and marks Nihilanth as dying.
struct Server
{
    static constexpr DWORD stamp=983846320, imageSize=0xFE000;
    static constexpr uintptr_t tableAt=0xD74C0;
    static constexpr size_t deadFlag=496;       // edict_t::v.deadflag

    static bool nihilanthDying()
    {
        const HMODULE module=GetModuleHandleW(L"hl.dll");
        if (!module) return false;
        const auto base=reinterpret_cast<const BYTE*>(module);
        const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        if (nt->FileHeader.TimeDateStamp!=stamp || nt->OptionalHeader.SizeOfImage!=imageSize) return false;
        using Find=BYTE*(*)(BYTE*,const char*,const char*);
        const auto find=*reinterpret_cast<const Find*>(base+tableAt+14*sizeof(void*));
        // With no match the engine returns the world, which is never dying.
        const BYTE* boss=find ? find(nullptr,"classname","monster_nihilanth") : nullptr;
        return boss && *reinterpret_cast<const int*>(boss+deadFlag)!=0;
    }
};
}
