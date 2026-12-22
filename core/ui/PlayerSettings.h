#pragma once
#include "core/network/Invite.h"

namespace ghost
{
// Shared by both frontends. Only the field being committed is written.
// Room credentials and advanced transport options live outside this form.
class PlayerSettings
{
    std::wstring path;
    std::string values[2],draft;
    int field=-1,noticeRow=-1;
    const char* notice{};
    bool replace{},loaded{},renamed{};
    mutable char lines[2][80]{};

    void error(const char* message)
    {
        notice=message;
        noticeRow=field;
    }
public:
    bool initialized() const { return loaded; }
    void load(const wchar_t* file)
    {
        *this={};
        loaded=true;
        if (!file || !*file) return;
        path=file;
        const auto settings=lan::invite::loadSettings(file);
        values[0]=settings.name.data();
        values[1]=lan::invite::narrow(settings.relay);
    }
    bool editing() const { return field>=0; }
    void begin(int i)
    {
        if (path.empty() || editing() || i<0 || i>1) return;
        field=i;
        draft=values[i];
        replace=true;
        notice=nullptr;
    }
    const char* label(int i) const
    {
        if (i<0 || i>1) return "";
        const auto& text=field==i ? draft : values[i];
        const char* empty=i ? "LAN" : "Default";
        const bool typing=field==i && !replace;
        auto& line=lines[i];
        sprintf_s(line,"%s   %.69s%s",i ? "Relay" : "Nickname",
            text.empty() && !typing ? empty : text.c_str(),typing ? "_" : "");
        for (auto& ch:line) if (ch=='~') ch='-';
        return line;
    }
    const char* hint(int row) const
    {
        if (loaded && path.empty()) return "Cannot find the settings file beside the plugin.";
        if (notice && row==noticeRow) return notice;
        if (editing()) return "Type or paste with Ctrl+V. Enter saves. Esc cancels.";
        if (!row) return "Your nickname updates immediately, even in a lobby.";
        if (row==1) return "Relay changes apply to the next lobby.";
        return "Return to GhostRun.";
    }
    void type(char c)
    {
        if (!editing()) return;
        notice=nullptr;
        if (replace) { draft.clear(); replace=false; }
        if (c=='\b')
        {
            if (!draft.empty()) draft.pop_back();
        }
        else if (c>=' ' && c<='~' && draft.size()<128) draft+=c;
    }
    void finishEdit(bool save)
    {
        if (!editing()) return;
        notice=nullptr;
        if (!save || replace) { field=-1; return; }
        const auto first=draft.find_first_not_of(' ');
        const std::string value=first==std::string::npos ? "" :
            draft.substr(first,draft.find_last_not_of(' ')-first+1);
        if (!field)
        {
            RunnerName name{};
            if (!cleanName(value.data(),value.size(),name))
                return error("Use 1 to 12 printable ASCII characters without parentheses.");
            // The profile API strips matching outer quotes on read.
            if (value.size()>1 && value.front()==value.back() && (value.front()=='"' || value.front()=='\''))
                return error("Remove the quotes around your nickname.");
        }
        else if (!value.empty())
        {
            std::string host;
            int port{};
            if (!lan::invite::splitRelay(value,host,port))
                return error("Use host:port with port 1024 to 65535, or leave empty for LAN.");
        }
        const std::wstring wide(value.begin(),value.end());
        if (!WritePrivateProfileStringW(field ? L"Host" : L"Player",field ? L"Relay" : L"Name",
                                         wide.c_str(),path.c_str()))
            return error("Cannot save. Check write access to the settings file.");
        const auto saved=lan::invite::loadSettings(path.c_str());
        if (field ? saved.relay!=wide : value!=saved.name.data())
            return error("Could not verify the saved value. Check the settings file.");
        values[field]=value;
        if (!field) renamed=true;
        notice=field ? (value.empty() ? "LAN is now the default." : "Relay saved for the next lobby.") :
            "Nickname saved.";
        noticeRow=field;
        field=-1;
    }
    void applyNickname(RunnerName& current)
    {
        if (!renamed) return;
        cleanName(values[0].data(),values[0].size(),current);
        renamed=false;
    }
};
}
