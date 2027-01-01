#pragma once
#include "core/network/Topics.h"

namespace ghost::hl
{
// GhostRun.ini beside the recordings. The room code in it is a password.
//   [Player] Name=Anna
//            Start=map c1a0        how a full run starts
//            RelayTransport=tcp    optional: auto (default), udp or tcp
//   [Host]   Relay=relay.example.com:29571
//   [Room]   Code=GRT1-...         the last room
class Settings
{
    std::wstring path;
    std::string read(const wchar_t* section,const wchar_t* key) const
    {
        wchar_t text[256]{};
        GetPrivateProfileStringW(section,key,L"",text,256,path.c_str());
        return lan::invite::narrow(text);
    }
    bool write(const wchar_t* section,const wchar_t* key,const std::string& value) const
    {
        const size_t folder=path.rfind(L'\\');
        for (size_t i=3;i<=folder;++i)
            if (path[i]==L'\\') CreateDirectoryW(path.substr(0,i).c_str(),nullptr);
        return WritePrivateProfileStringW(section,key,std::wstring(value.begin(),value.end()).c_str(),path.c_str())!=0;
    }
public:
    explicit Settings(const std::wstring& folder) : path(folder+L"\\GhostRun.ini") {}
    std::string relay() const { return read(L"Host",L"Relay"); }
    std::string room() const { return read(L"Room",L"Code"); }
    lan::RelayConfig::Transport transport() const { return lan::invite::loadSettings(path.c_str()).transport; }
    void remember(const std::string& relay,const std::string& code) const
    {
        if (!relay.empty()) write(L"Host",L"Relay",relay);
        write(L"Room",L"Code",code);
    }
    bool setRelay(const std::string& text) const
    {
        topics::Code code;
        return topics::parseRelay(text,code) && write(L"Host",L"Relay",text);
    }
    bool rename(const std::string& name) const
    {
        RunnerName clean{};
        return cleanName(name.c_str(),name.size(),clean) && write(L"Player",L"Name",name);
    }
    // Starts BXT's timer along with ours.
    static std::string timer() { return GetModuleHandleW(L"BunnymodXT.dll") ? ";bxt_timer_reset;bxt_timer_start" : ""; }
    std::string startCommand() const
    {
        const std::string saved=read(L"Player",L"Start");
        return saved.empty() ? "map c1a0"+timer() : saved;
    }
    bool setStartCommand(const std::string& command) const
    {
        return !command.empty() && command.size()<200 && command.find_first_of("\r\n")==std::string::npos &&
            write(L"Player",L"Start",command);
    }
    // The saved name, or else the one set in the game.
    RunnerName name(const char* gameName) const
    {
        RunnerName clean{};
        const std::string saved=read(L"Player",L"Name");
        if (cleanName(saved.c_str(),saved.size(),clean)) return clean;
        if (gameName && cleanName(gameName,strlen(gameName),clean)) return clean;
        cleanName("Runner",6,clean);
        return clean;
    }
};
}
