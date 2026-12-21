#pragma once
#include "Directory.h"
#include <thread>
#include <memory>

namespace ghost::lan
{
// Connecting reads the room file on a worker thread: looking up a relay's DNS name
// can take seconds, and the game must keep running meanwhile. The thread
// only fills this job; the game thread opens the connection afterwards.
struct ConfigJob
{
    std::wstring path;
    Config cfg{};
    directory::Listing listing{};
    bool ok{};
    volatile LONG done{};
    ConfigJob()=default;
    ConfigJob(const ConfigJob&)=delete;
    ~ConfigJob() { SecureZeroMemory(&cfg,sizeof(cfg)); }
    bool finished() { return InterlockedCompareExchange(&done,0,0)!=0; }
    // Starts the load. A cancelled job is simply dropped: the thread keeps
    // its own reference and frees the job when it ends.
    static std::shared_ptr<ConfigJob> start(const wchar_t* path)
    {
        auto job=std::make_shared<ConfigJob>();
        job->path=path;
        std::thread([job] {
            job->ok=load(job->path.c_str(),job->cfg);
            InterlockedExchange(&job->done,1);
        }).detach();
        return job;
    }
};

// Shared file/clipboard workflow. The game supplies its settings filename.
struct RoomFiles
{
    const char* notice{};
    DWORD noticeAt{};
    char noticeText[64]{};
    // GhostRunLAN.ini and GhostRunRoomCode.txt exist (checked once a second).
    bool roomFile{}, roomCode{};
    DWORD filesCheckedAt{};
    static bool beside(HMODULE self,const wchar_t* name,wchar_t (&file)[MAX_PATH])
    {
        const auto n=GetModuleFileNameW(self,file,MAX_PATH);
        auto slash=n && n<MAX_PATH ? wcsrchr(file,L'\\') : nullptr;
        return slash && !wcscpy_s(slash+1,MAX_PATH-size_t(slash-file)-1,name);
    }
    void say(DWORD now,const char* text)
    {
        strcpy_s(noticeText,text);
        notice=noticeText;
        noticeAt=now;
    }
    // Join: save the copied room code, then connect. Create: make a new
    // room and copy its code. The host's own code on the clipboard never makes the host
    // a guest of its own room.
    template<class Clipboard>
    bool rooms(HMODULE self,DWORD now,bool create,const wchar_t* settingsName,const std::string* pasted=nullptr)
    {
        wchar_t lanFile[MAX_PATH]{}, settingsFile[MAX_PATH]{}, codeFile[MAX_PATH]{};
        if (!beside(self,L"GhostRunLAN.ini",lanFile) || !beside(self,settingsName,settingsFile) ||
            !beside(self,L"GhostRunRoomCode.txt",codeFile)) { say(now,"Plugin folder path too long."); return false; }
        filesCheckedAt=0;
        if (!create)
        {
            std::string clip, own;
            invite::Invite code{}, mine{};
            if ((!pasted && !Clipboard::read(clip)) || !invite::unpack(pasted ? *pasted : clip,code))
            {
                say(now,"Copy a room code first, then choose Join.");
                return false;
            }
            const bool same=invite::readFile(codeFile,own) && invite::unpack(own,mine) && mine.secret==code.secret;
            SecureZeroMemory(&mine.secret,sizeof(mine.secret));
            if (same)
            {
                SecureZeroMemory(&code.secret,sizeof(code.secret));
                say(now,"That is your own room. Choose Reconnect.");
                return false;
            }
            const bool saved=invite::writeFile(lanFile,invite::guestConfig(code));
            SecureZeroMemory(&code.secret,sizeof(code.secret));
            if (!saved) say(now,"Could not save the room code.");
            return saved;
        }
        invite::Room room;
        const char* error="";
        if (!invite::create(invite::loadSettings(settingsFile),room,error)) { say(now,error); return false; }
        if (!invite::writeFile(lanFile,room.hostConfig) ||
            !invite::writeFile(codeFile,"Room code: "+room.code+"\r\n"))
        {
            say(now,"Could not write the room files.");
            return false;
        }
        say(now,Clipboard::write(room.code) ? "Room code copied. Paste it to your friends." :
            "Room ready. Code in GhostRunRoomCode.txt");
        return true;
    }
    template<class Clipboard>
    bool copyCode(HMODULE self,DWORD now)
    {
        wchar_t codeFile[MAX_PATH]{};
        std::string text;
        invite::Invite code{};
        if (!beside(self,L"GhostRunRoomCode.txt",codeFile) || !invite::readFile(codeFile,text) ||
            !invite::unpack(text,code))
        {
            say(now,"No room code found.");
            return false;
        }
        std::string value=invite::pack(code);
        SecureZeroMemory(&code.secret,sizeof(code.secret));
        const bool ok=Clipboard::write(value);
        say(now,ok ? "Room code copied." : "Could not copy the room code.");
        SecureZeroMemory(value.data(),value.size());
        SecureZeroMemory(text.data(),text.size());
        return ok;
    }
    void checkFiles(HMODULE self,DWORD now)
    {
        if (filesCheckedAt && now-filesCheckedAt<1000) return;
        filesCheckedAt=now|1;
        wchar_t file[MAX_PATH]{};
        roomFile=beside(self,L"GhostRunLAN.ini",file) && GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES;
        roomCode=beside(self,L"GhostRunRoomCode.txt",file) && GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES;
    }
};
}
