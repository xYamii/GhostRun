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
    struct Bone { short turn[3],place[3]; };
    struct Item { DWORD mesh,hidden; Bone place; };
    // Props came last, so GBG2 files are the same samples cut short.
    struct Sample { DWORD time; Vec place; Bone root; Bone bones[poseBones]; DWORD animated,mesh; Item props[maxProps]; };
    static constexpr size_t withoutProps=348;
    static constexpr DWORD interval=50,longestGap=250,maxSamples=20*60*60;   // an hour, 31 MB
    static constexpr float precision=64;        // steps per centimetre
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
        Sample s{};
        s.time=time;
        s.place=pose.root.position;
        s.animated=pose.animated;
        s.mesh=pose.mesh;
        for (int i=0,n=0;i<maxProps;++i)
            if (pose.props[i].mesh && pack(pose.props[i].place,s.props[n].place))
            {
                s.props[n].mesh=pose.props[i].mesh;
                s.props[n++].hidden=pose.props[i].hidden;
            }
        Transform root=pose.root;
        root.position={};
        if (!pack(root,s.root)) return;
        for (int i=0;i<poseBones;++i) if (!pack(pose.bones[i],s.bones[i])) return;
        samples.push_back(s);
    }
    bool at(DWORD time,Pose& pose) const
    {
        const auto next=std::upper_bound(samples.begin(),samples.end(),time,
            [](DWORD t,const Sample& s) { return t<s.time; });
        if (next==samples.begin()) return false;
        const Sample& a=*(next-1);
        if (time-a.time>longestGap || (next==samples.end() && time!=a.time)) return false;
        const bool blend=next!=samples.end() && next->time-a.time<=longestGap && length(next->place-a.place)<=300;
        const Sample& b=blend ? *next : a;
        const float f=blend ? float(time-a.time)/float(b.time-a.time) : 0;
        pose.root=mix(a.root,b.root,f);
        pose.root.position=a.place+(b.place-a.place)*f;
        for (int i=0;i<poseBones;++i) pose.bones[i]=mix(a.bones[i],b.bones[i],f);
        pose.animated=a.animated!=0;
        pose.mesh=a.mesh;
        for (int i=0;i<maxProps;++i)
        {
            const Item& from=a.props[i];
            const Item* to=&from;               // follow the same item into the next sample
            for (const Item& item:b.props) if (item.mesh==from.mesh && item.hidden==from.hidden) { to=&item; break; }
            pose.props[i]={from.mesh,from.hidden,from.mesh ? mix(from.place,to->place,f) : Transform{}};
        }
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
        if (header.magic!=magic || header.mission<0 || header.mission>=missionCount ||
            (header.size!=sizeof(Sample) && header.size!=withoutProps) ||
            header.count<2 || header.count>maxSamples ||
            bytes.size()!=sizeof(header)+size_t(header.count)*header.size) return false;
        std::vector<Sample> read(header.count);
        for (size_t i=0;i<read.size();++i)
        {
            memcpy(&read[i],bytes.data()+sizeof(header)+i*header.size,header.size);
            if (!(length(read[i].place)<1e6f) || (i && read[i].time<=read[i-1].time)) return false;
        }
        mission=header.mission;
        samples.swap(read);
        return true;
    }

private:
    struct Header { DWORD magic; int mission; DWORD count,size; };
    static constexpr DWORD magic=0x32474247;    // GBG2. GBG1 held joints only
    struct Turn { float x,y,z,w; };

    // Unit quaternion with w kept positive, so three numbers are enough.
    static bool pack(const Transform& t,Bone& out)
    {
        const float m[3][3]={{t.x.x,t.y.x,t.z.x},{t.x.y,t.y.y,t.z.y},{t.x.z,t.y.z,t.z.z}};
        float q[4];
        const float trace=m[0][0]+m[1][1]+m[2][2];
        if (trace>0)
        {
            const float s=std::sqrt(trace+1)*2;
            q[3]=s/4; q[0]=(m[2][1]-m[1][2])/s; q[1]=(m[0][2]-m[2][0])/s; q[2]=(m[1][0]-m[0][1])/s;
        }
        else
        {
            const int i=m[0][0]>m[1][1] && m[0][0]>m[2][2] ? 0 : m[1][1]>m[2][2] ? 1 : 2,j=(i+1)%3,k=(i+2)%3;
            const float s=std::sqrt(1+m[i][i]-m[j][j]-m[k][k])*2;
            q[i]=s/4; q[3]=(m[k][j]-m[j][k])/s; q[j]=(m[j][i]+m[i][j])/s; q[k]=(m[k][i]+m[i][k])/s;
        }
        const float n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
        if (!(n>.5f && n<2)) return false;
        const float place[]={t.position.x*precision,t.position.y*precision,t.position.z*precision};
        for (int a=0;a<3;++a)
        {
            if (!(std::abs(place[a])<32767)) return false;
            out.turn[a]=short(std::lround(q[a]/(q[3]<0 ? -n : n)*32767));
            out.place[a]=short(std::lround(place[a]));
        }
        return true;
    }
    static Turn turn(const Bone& b)
    {
        const float x=b.turn[0]/32767.f,y=b.turn[1]/32767.f,z=b.turn[2]/32767.f,rest=1-x*x-y*y-z*z;
        return {x,y,z,rest>0 ? std::sqrt(rest) : 0};
    }
    static Transform mix(const Bone& from,const Bone& to,float f)
    {
        const Turn a=turn(from),b=turn(to);
        const float g=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0 ? -f : f;
        float x=a.x*(1-f)+b.x*g,y=a.y*(1-f)+b.y*g,z=a.z*(1-f)+b.z*g,w=a.w*(1-f)+b.w*g;
        const float n=std::sqrt(x*x+y*y+z*z+w*w);
        if (n>.0001f) { x/=n; y/=n; z/=n; w/=n; } else { x=y=z=0; w=1; }
        const auto place=[&](int i) { return (from.place[i]*(1-f)+to.place[i]*f)/precision; };
        return {{2*(x*z+w*y),2*(y*z-w*x),1-2*(x*x+y*y)},{2*(x*y-w*z),1-2*(x*x+z*z),2*(y*z+w*x)},
            {1-2*(y*y+z*z),2*(x*y+w*z),2*(x*z-w*y)},{place(0),place(1),place(2)}};
    }
};
static_assert(sizeof(Take::Sample)==448 && offsetof(Take::Sample,props)==Take::withoutProps);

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
    void status(char (&text)[128],const GameState& game,const Pose* player,const char* record,const char* show) const
    {
        const DWORD ms=recording.duration();
        if (noticeFrames) strcpy_s(text,notice);
        else if (armed && recording.mission<0) sprintf_s(text,"REC starts with the level   %s cancel",record);
        else if (armed) sprintf_s(text,"REC %02u:%02u.%u%s   %s stop and save",ms/60000,ms/1000%60,ms/100%10,
            player && !player->animated ? " (no bones)" : "",record);
        else if (game.mission>=0 && ghost.mission==game.mission)
            sprintf_s(text,"%s record   %s %s ghost",record,show,shown ? "hide" : "show");
        else sprintf_s(text,"%s record",record);
    }
};
}
