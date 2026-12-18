#pragma once
#include "Menu.h"
#include <string>

namespace ghost
{
struct TitleMenu
{
    enum Page { Closed, Home, Join, Room };
    enum Action { None, Create, Paste, Connect, Copy, Leave };
    Page page=Closed;
    int row{}, width=640,height=480;
    bool connected{},host{},busy{};
    std::string code;
    char status[96]{}, roster[8][32]{};
    int players{};

    void clearCode()
    {
        if (!code.empty()) SecureZeroMemory(code.data(),code.size());
        code.clear();
    }
    void show(Page next)
    {
        clearCode();
        page=next;
        row=0;
        status[0]=0;
    }
    int x() const { return page==Closed ? 20 : (width-360)/2; }
    int y() const { return page==Closed ? 24 : (height-324)/2+48; }
    int w() const { return page==Closed ? 156 : 360; }
    int rows() const { return page==Closed ? 1 : page==Room && !host ? 2 : 3; }
    const char* label(int i) const
    {
        if (page==Closed) return "GhostRun    [F4]";
        if (page==Home) return i==0 ? "Create room" : i==1 ? "Join room" : "Back";
        if (page==Join) return i==0 ? (code.empty() ? "Paste room code    [Ctrl+V]" : "Room code    ********") :
            i==1 ? "Join room" : "Back";
        if (host && !i) return "Copy room code";
        return i==rows()-1 ? "Leave room" : "Back to GTA menu";
    }
    Action input(const Pointer& pointer,unsigned keys,bool paste)
    {
        if (keys & KeyBack)
        {
            show(page==Join ? Home : Closed);
            return None;
        }
        if (page==Join && paste) return Paste;
        const int offset=pointer.y-y();
        const bool hit=pointer.x>=x() && pointer.x<x()+w() && offset>=0 &&
            offset<rows()*36 && offset%36<32;
        if (hit && (pointer.moved || pointer.click)) row=offset/36;
        if (keys & KeyUp) row=(row+rows()-1)%rows();
        if (keys & KeyDown) row=(row+1)%rows();
        if (!(hit && pointer.click) && !(keys & (page==Closed ? KeyMenu : KeyEnter))) return None;
        switch (page)
        {
        case Closed: show(connected || busy ? Room : Home); break;
        case Home:
            if (!row) return Create;
            show(row==1 ? Join : Closed);
            break;
        case Join:
            if (!row) return Paste;
            if (row==1) return Connect;
            show(Home);
            break;
        case Room:
            if (host && !row) return Copy;
            if (row==rows()-1) return Leave;
            show(Closed);
            break;
        }
        return None;
    }
};
}
