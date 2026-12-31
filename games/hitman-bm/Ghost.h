#pragma once
#include "Pose.h"
#include "Telemetry.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace ghost::bm
{
// One attempt at one mission, sampled 20 times a second on the level clock.
// Playback uses the same clock, so a ghost pauses and restarts with the level.
class Take
{
public:
    struct Sample { DWORD time; Vec origin; short joints[jointCount][3]; };
    static constexpr DWORD interval=50,longestGap=250,maxSamples=20*60*120;
    static constexpr float precision=16;        // steps per centimetre
    int mission=-1;
    std::vector<Sample> samples;

    void clear() { mission=-1; samples.clear(); }
    DWORD duration() const { return samples.empty() ? 0 : samples.back().time-samples.front().time; }

    // A restart or a loaded save moves the clock back: drop what it undid.
    void rewind(DWORD time)
    {
        while (!samples.empty() && samples.back().time>time) samples.pop_back();
    }
    void add(DWORD time,const Pose& pose)
    {
        if (samples.size()>=maxSamples || (!samples.empty() && time<samples.back().time+interval)) return;
        Sample s{time,pose.origin,{}};
        for (int j=0;j<jointCount;++j)
        {
            const Vec d=(pose.joints[j]-pose.origin)*precision;
            const float axes[]={d.x,d.y,d.z};
            for (int a=0;a<3;++a)
            {
                if (!(std::abs(axes[a])<32767)) return;
                s.joints[j][a]=short(std::lround(axes[a]));
            }
        }
        samples.push_back(s);
    }
    bool at(DWORD time,Pose& pose) const
    {
        const auto next=std::upper_bound(samples.begin(),samples.end(),time,
            [](DWORD t,const Sample& s) { return t<s.time; });
        if (next==samples.begin()) return false;
        const Sample& a=*(next-1);
        if (time-a.time>longestGap || (next==samples.end() && time!=a.time)) return false;
        unpack(a,pose);
        if (next==samples.end() || next->time-a.time>longestGap || length(next->origin-a.origin)>300) return true;
        Pose b;
        unpack(*next,b);
        const float f=float(time-a.time)/float(next->time-a.time);
        pose.origin=pose.origin+(b.origin-pose.origin)*f;
        for (int j=0;j<jointCount;++j) pose.joints[j]=pose.joints[j]+(b.joints[j]-pose.joints[j])*f;
        return true;
    }

    std::vector<BYTE> encode() const
    {
        const Header header{magic,mission,DWORD(samples.size()),sizeof(Sample)};
        std::vector<BYTE> bytes(sizeof(header)+samples.size()*sizeof(Sample));
        memcpy(bytes.data(),&header,sizeof(header));
        if (!samples.empty()) memcpy(bytes.data()+sizeof(header),samples.data(),samples.size()*sizeof(Sample));
        return bytes;
    }
    bool decode(const std::vector<BYTE>& bytes)
    {
        Header header{};
        if (bytes.size()<sizeof(header)) return false;
        memcpy(&header,bytes.data(),sizeof(header));
        if (header.magic!=magic || header.mission<0 || header.mission>=missionCount || header.size!=sizeof(Sample) ||
            header.count<2 || header.count>maxSamples ||
            bytes.size()!=sizeof(header)+size_t(header.count)*sizeof(Sample)) return false;
        std::vector<Sample> read(header.count);
        memcpy(read.data(),bytes.data()+sizeof(header),read.size()*sizeof(Sample));
        for (size_t i=0;i<read.size();++i)
            if (!(length(read[i].origin)<1e6f) || (i && read[i].time<=read[i-1].time)) return false;
        mission=header.mission;
        samples.swap(read);
        return true;
    }

private:
    struct Header { DWORD magic; int mission; DWORD count,size; };
    static constexpr DWORD magic=0x31474247;    // GBG1
    static void unpack(const Sample& s,Pose& pose)
    {
        pose.origin=s.origin;
        pose.animated=true;
        for (int j=0;j<jointCount;++j)
            pose.joints[j]=s.origin+Vec{float(s.joints[j][0]),float(s.joints[j][1]),float(s.joints[j][2])}*(1/precision);
    }
};
static_assert(sizeof(Take::Sample)==124);

// One new file per recording, so nothing is ever overwritten. The names sort
// by date and the newest one is played.
class GhostFolder
{
    std::wstring folder;
    static std::wstring prefix(int mission)
    {
        wchar_t text[8]{};
        swprintf_s(text,L"M%02d ",missions[mission].folder);
        return text;
    }
public:
    explicit GhostFolder(std::wstring path) : folder(std::move(path)) {}
    bool save(const Take& take) const
    {
        for (size_t i=3;i<=folder.size();++i)   // create each level
            if (i==folder.size() || folder[i]==L'\\') CreateDirectoryW(folder.substr(0,i).c_str(),nullptr);
        SYSTEMTIME t{};
        GetLocalTime(&t);
        wchar_t stamp[40]{};
        swprintf_s(stamp,L"%04d-%02d-%02d %02d-%02d-%02d-%03d.gbg",t.wYear,t.wMonth,t.wDay,
            t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
        const std::wstring path=folder+L"\\"+prefix(take.mission)+stamp,partial=path+L".part";
        const auto bytes=take.encode();
        const HANDLE file=CreateFileW(partial.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file==INVALID_HANDLE_VALUE) return false;
        DWORD written{};
        const bool complete=WriteFile(file,bytes.data(),DWORD(bytes.size()),&written,nullptr) && written==bytes.size();
        CloseHandle(file);
        if (complete && MoveFileW(partial.c_str(),path.c_str())) return true;
        DeleteFileW(partial.c_str());
        return false;
    }
    bool newest(int mission,Take& take) const
    {
        std::vector<std::wstring> names;
        WIN32_FIND_DATAW found{};
        const HANDLE search=FindFirstFileW((folder+L"\\"+prefix(mission)+L"*.gbg").c_str(),&found);
        if (search==INVALID_HANDLE_VALUE) return false;
        do names.emplace_back(found.cFileName); while (FindNextFileW(search,&found));
        FindClose(search);
        std::sort(names.rbegin(),names.rend());
        for (const auto& name:names)
        {
            const HANDLE file=CreateFileW((folder+L"\\"+name).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
            if (file==INVALID_HANDLE_VALUE) continue;
            LARGE_INTEGER size{};
            std::vector<BYTE> bytes;
            DWORD got{};
            bool read=GetFileSizeEx(file,&size) && size.QuadPart<32*1024*1024;
            if (read)
            {
                bytes.resize(size_t(size.QuadPart));
                read=ReadFile(file,bytes.data(),DWORD(bytes.size()),&got,nullptr) && got==bytes.size();
            }
            CloseHandle(file);
            Take candidate;
            if (read && candidate.decode(bytes) && candidate.mission==mission) { take=std::move(candidate); return true; }
        }
        return false;
    }
};

class GhostSession
{
    GhostFolder folder;
    Take recording,ghost;
    int loaded=-1;
    const char* notice="";
    unsigned noticeFrames{};

    void say(const char* text) { notice=text; noticeFrames=300; }
    void finish()
    {
        armed=false;
        if (recording.duration()<1000) say("Recording too short, not saved");
        else
        {
            say(folder.save(recording) ? "Ghost saved" : "GHOST NOT SAVED: cannot write to Documents");
            ghost=recording;
            loaded=ghost.mission;
        }
        recording.clear();
    }
public:
    bool armed{},shown=true;
    explicit GhostSession(std::wstring path) : folder(std::move(path)) {}

    void toggleRecording()
    {
        if (armed) { finish(); return; }
        recording.clear();
        armed=true;
    }
    void toggleGhost() { shown=!shown; }

    // `player` is null while no level is running.
    void update(const GameState& game,const Pose* player)
    {
        if (noticeFrames) --noticeFrames;
        if (armed && recording.mission>=0 && (game.finished || (game.mission>=0 && game.mission!=recording.mission)))
            finish();
        if (game.mission<0) return;
        if (game.mission!=loaded)
        {
            loaded=game.mission;
            ghost.clear();
            folder.newest(loaded,ghost);
        }
        if (!armed || !player) return;
        recording.mission=game.mission;
        recording.rewind(game.milliseconds);
        recording.add(game.milliseconds,*player);
    }
    bool pose(const GameState& game,Pose& out) const
    {
        return shown && game.mission>=0 && ghost.mission==game.mission && ghost.at(game.milliseconds,out);
    }
    void status(char (&text)[96],const GameState& game,const Pose* player) const
    {
        const DWORD ms=recording.duration();
        if (noticeFrames) strcpy_s(text,notice);
        else if (armed && recording.mission<0) strcpy_s(text,"REC starts with the level   F6 cancel");
        else if (armed) sprintf_s(text,"REC %02u:%02u.%u%s   F6 stop and save",ms/60000,ms/1000%60,ms/100%10,
            player && !player->animated ? " (no bones)" : "");
        else if (game.mission>=0 && ghost.mission==game.mission)
            sprintf_s(text,"F6 record   F7 %s ghost",shown ? "hide" : "show");
        else strcpy_s(text,"F6 record");
    }
};
}
