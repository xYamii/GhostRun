#pragma once
#include "core/WindowsApi.h"
#include <cstdint>

// GTA Vice City, Japanese retail build (5,157,888 bytes, PE timestamp
// 0x40758BC6). Speedrunners use it because it is the fastest version. Every
// value was read from that executable. Data sits 0x2FF8 below the US 1.0
// addresses, code moves irregularly. Nothing here may be used until
// matches() has recognised the executable.
namespace ghost::vc
{
namespace data
{
constexpr uintptr_t players=0x947D30;           // CWorld::Players[0], ped pointer first
constexpr uintptr_t scriptSpace=0x81E288;       // $n is at +4*n
constexpr uintptr_t activeScripts=0x972340;     // CRunningScript list head
constexpr uintptr_t userPause=0xA0DB46, codePause=0xA0DB87;
constexpr uintptr_t replayMode=0xA0DB06;        // 1 while F3 plays
constexpr uintptr_t fade=0x7E1FA0;              // 0 clear, 255 black
constexpr uintptr_t viewMatrix=0x7E1F00;        // TheCamera.m_viewMatrix
constexpr uintptr_t cameraForward=0x7E16A0;     // TheCamera's matrix, second row
constexpr uintptr_t sceneCamera=0x80D0C4;       // RwCamera*
constexpr uintptr_t width=0x9B18F4, height=0x9B18F8;
constexpr uintptr_t padControls=0x7D8CB8+0xF0;  // DisablePlayerControls of pad 0
constexpr uintptr_t mouse=0x94A790;             // CMouseControllerState
constexpr uintptr_t menu=0x866638;              // FrontEndMenuManager
constexpr uintptr_t menuTable=0x6D5E30;         // 226 bytes per screen
constexpr uintptr_t text=0x948228;              // TheText
constexpr uintptr_t audio=0xA0DB9C;             // DMAudio
constexpr uintptr_t timer=0x971B34;             // game time, ms
constexpr uintptr_t loadName=0xA09EAC;          // file GenericLoad opens
constexpr uintptr_t vehiclePool=0xA0CDF4;
constexpr uintptr_t modelInfos=0x92A4D0;
constexpr uintptr_t streaming=0x94ADE0;         // 20 bytes per model, load state first
constexpr uintptr_t skinGeometry=0x7870C0, skinAtomic=0x7870BC; // RpSkin plugin offsets
constexpr uintptr_t radarOrigin=0x701734, radarRange=0x971BF4;
constexpr uintptr_t invertMouse=0xA0DA5C;       // X, then Y
constexpr uintptr_t radarCos=0x701840, radarSin=0x70183C;
}

namespace code
{
constexpr uintptr_t timerUpdate=0x4D0870, timerInitialise=0x4D0C70, gameProcess=0x4A3D30,
    gameShutdown=0x4A4300;
constexpr uintptr_t render2d=0x4A5AB0, afterFade=0x5568E0;
constexpr uintptr_t genericLoad=0x61A4A0;
constexpr uintptr_t menuProcess=0x499FB5, menuInput=0x4965D3, menuSwitch=0x498378,
    menuDraw=0x4A30CE, menuToggle=0x498DE8;
constexpr uintptr_t updateMouse=0x4AD140;
constexpr uintptr_t getText=0x584E60;
constexpr uintptr_t drawBlips=0x4C3B20;
constexpr uintptr_t drawRect=0x5779E0;
constexpr uintptr_t im2dPrimitive=0x648C40, im2dNear=0x648BB0, im2dFar=0x648BC0;
constexpr uintptr_t renderState=0x648BD0;
constexpr uintptr_t requestModel=0x40E6B0;
constexpr uintptr_t frameName=0x5804E0;         // GetFrameNodeName
constexpr uintptr_t fontScale=0x550860, fontColor=0x5507A0, fontStyle=0x5505F0, fontAlpha=0x5505D0,
    fontSlant=0x5505E0, fontPropOn=0x550640, fontLeft=0x550660, fontNoBack=0x5506F0,
    fontShadow=0x550530, fontWrap=0x550720, fontPrint=0x551600, fontWidth=0x550970, fontFlush=0x550880;
constexpr uintptr_t audioService=0x5F9A30, audioDestroy=0x5F9960, audioEffects=0x5F98A0,
    audioMusic=0x5F9870, audioReset=0x5F94B0;
constexpr uintptr_t favouriteRadio=0x85F468;    // ten floats cleared by New Game
}

// Byte offsets inside CMenuManager.
namespace menu
{
constexpr unsigned shutdownRequested=0x11, startRequested=0x12, option=0x30, active=0x38,
    wantRestart=0x39, wantLoad=0x3C, notLoaded=0x6C, screen=0xF8, saveSlot=0x100;
constexpr int startPage=29, pausePage=32, blankPage=1, loadingPage=12;
}

struct Signature { uintptr_t at; BYTE bytes[10]; };
inline constexpr Signature signatures[]={
    {code::getText,{0x53,0x55,0x89,0xCB,0x83,0xEC,0x40,0x8B,0x43,0x04}},
    {code::drawRect,{0x8B,0x44,0x24,0x04,0x53,0x8B,0x5C,0x24,0x0C,0x53}},
    {code::fontPrint,{0x53,0x83,0xEC,0x10,0x8B,0x5C,0x24,0x20,0x66,0x83}},
    {code::fontWidth,{0xD9,0x05,0x70,0x45,0x69,0x00,0x53,0x83,0xEC,0x10}},
    {code::fontStyle,{0x0F,0xBF,0x44,0x24,0x04,0x83,0xF8,0x04,0x77,0x3F}},
    {code::updateMouse,{0x53,0x83,0xEC,0x20,0x89,0x4C,0x24,0x08,0xE8,0xC3}},
    {code::menuSwitch,{0x53,0x55,0x89,0xCD,0x8B,0x5C,0x24,0x0C,0x68,0xFF}},
    {code::menuInput,{0x30,0xD2,0x53,0x56,0x57,0x55,0x89,0xCD,0x83,0xEC}},
    {code::menuProcess,{0x53,0x89,0xCB,0xB9,0x90,0x16,0x7E,0x00,0xE8,0xE5}},
    {code::menuDraw,{0x53,0x89,0xCB,0xFF,0x35,0x88,0xAA,0x68,0x00,0xE8}},
    {code::genericLoad,{0x53,0x56,0x57,0x55,0x83,0xEC,0x70,0xC7,0x05,0x2C}},
    {code::afterFade,{0x53,0x56,0x55,0x83,0xEC,0x60,0x6A,0x01,0x6A,0x09}},
    {code::render2d,{0x53,0x83,0xEC,0x70,0x6A,0x00,0x6A,0x06,0xE8,0x13}},
    {code::gameProcess,{0x53,0x55,0xE8,0xA9,0x72,0x00,0x00,0xE8,0xE4,0x23}},
    {code::requestModel,{0x8B,0x4C,0x24,0x04,0x53,0x56,0x57,0x55,0x89,0xCD}},
};
}
