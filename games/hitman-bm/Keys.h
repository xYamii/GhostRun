#pragma once
#include "core/WindowsApi.h"
#include <cstdio>
#include <cwchar>
#include <string>

namespace ghost::bm
{
struct Key
{
    int code{};
    bool ctrl{},shift{},alt{};
    char name[32]{};
    bool operator==(const Key& k) const { return code==k.code && ctrl==k.ctrl && shift==k.shift && alt==k.alt; }

    // "F9", "Ctrl+K", "Numpad5", "Insert"
    static bool parse(const wchar_t* text,Key& out)
    {
        struct Named { const wchar_t* text; int code; };
        static constexpr Named named[]={{L"Insert",VK_INSERT},{L"Delete",VK_DELETE},{L"Home",VK_HOME},{L"End",VK_END},
            {L"PageUp",VK_PRIOR},{L"PageDown",VK_NEXT},{L"Up",VK_UP},{L"Down",VK_DOWN},{L"Left",VK_LEFT},{L"Right",VK_RIGHT},
            {L"Pause",VK_PAUSE},{L"ScrollLock",VK_SCROLL},{L"Backspace",VK_BACK},{L"Tab",VK_TAB},{L"Mouse4",VK_XBUTTON1},
            {L"Mouse5",VK_XBUTTON2}};
        Key key;
        std::wstring rest;
        for (const wchar_t* p=text;*p;++p) if (*p!=L' ' && *p!=L'\t') rest+=*p;
        const auto take=[&](const wchar_t* prefix) {
            const size_t n=wcslen(prefix);
            if (_wcsnicmp(rest.c_str(),prefix,n)) return false;
            rest.erase(0,n);
            return true;
        };
        for (;;)
        {
            if (take(L"Ctrl+")) key.ctrl=true;
            else if (take(L"Shift+")) key.shift=true;
            else if (take(L"Alt+")) key.alt=true;
            else break;
        }
        int number{};
        wchar_t extra{};
        if (rest.size()==1 && ((rest[0]>='0' && rest[0]<='9') || (towupper(rest[0])>='A' && towupper(rest[0])<='Z')))
        {
            key.code=towupper(rest[0]);
            rest[0]=wchar_t(key.code);
        }
        else if (towupper(rest[0])=='F' && swscanf_s(rest.c_str()+1,L"%d%c",&number,&extra,1)==1 && number>=1 && number<=24)
        {
            key.code=VK_F1+number-1;
            rest[0]=L'F';
        }
        else if (!_wcsnicmp(rest.c_str(),L"Numpad",6) && rest.size()==7 && rest[6]>='0' && rest[6]<='9')
            key.code=VK_NUMPAD0+rest[6]-'0';
        else for (const auto& n:named) if (!_wcsicmp(rest.c_str(),n.text)) { key.code=n.code; rest=n.text; }
        if (!key.code) return false;
        sprintf_s(key.name,"%s%s%s%ls",key.ctrl ? "Ctrl+" : "",key.shift ? "Shift+" : "",key.alt ? "Alt+" : "",rest.c_str());
        out=key;
        return true;
    }
    // Extra modifiers are ignored: a player may be holding Shift to sneak.
    bool down() const
    {
        const auto held=[](int k) { return GetAsyncKeyState(k)<0; };
        return held(code) && (!ctrl || held(VK_CONTROL)) && (!shift || held(VK_SHIFT)) && (!alt || held(VK_MENU));
    }
};

// GhostRunBM.ini beside the plugin. Edits apply while the game runs.
class KeySettings
{
    std::wstring file;
    FILETIME seen{};
    ULONGLONG checked{};

    static Key preset(const wchar_t* text) { Key k; Key::parse(text,k); return k; }
    void load()
    {
        const auto read=[&](const wchar_t* name,const wchar_t* fallback,Key& key) {
            wchar_t text[64]{};
            GetPrivateProfileStringW(L"Keys",name,fallback,text,64,file.c_str());
            if (Key::parse(text,key)) return true;
            key=preset(fallback);
            return false;
        };
        valid=read(L"Record",L"F9",record);
        valid=read(L"ShowGhost",L"F10",show) && valid;
        if (record==show) { record=preset(L"F9"); show=preset(L"F10"); valid=false; }
    }
public:
    Key record=preset(L"F9"),show=preset(L"F10");
    bool valid=true;

    explicit KeySettings(std::wstring path) : file(std::move(path))
    {
        static constexpr char text[]="; GhostRunBM keys. Changes apply as soon as you save this file.\r\n"
            "; F1 to F24, A to Z, 0 to 9, Numpad0 to Numpad9, Insert, Delete, Home, End,\r\n"
            "; PageUp, PageDown, Up, Down, Left, Right, Pause, ScrollLock, Backspace, Tab,\r\n"
            "; Mouse4, Mouse5. Add Ctrl+, Shift+ or Alt+ in front if you like.\r\n"
            "[Keys]\r\nRecord=F9\r\nShowGhost=F10\r\n";
        const HANDLE out=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (out==INVALID_HANDLE_VALUE) return;  // already there, or a read-only folder
        DWORD written{};
        WriteFile(out,text,sizeof(text)-1,&written,nullptr);
        CloseHandle(out);
    }
    void refresh(ULONGLONG now)
    {
        if (checked && now-checked<1000) return;
        checked=now;
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (!GetFileAttributesExW(file.c_str(),GetFileExInfoStandard,&info) ||
            !CompareFileTime(&info.ftLastWriteTime,&seen)) return;
        seen=info.ftLastWriteTime;
        load();
    }
};
}
