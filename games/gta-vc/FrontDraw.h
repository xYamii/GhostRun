#pragma once
#include "FrontMenu.h"

namespace ghost::front
{
// R, G, B, A in the order expected by RenderWare.
constexpr DWORD rgba(BYTE r,BYTE g,BYTE b,BYTE a=255)
{
    return DWORD(r)|(DWORD(g)<<8)|(DWORD(b)<<16)|(DWORD(a)<<24);
}
constexpr DWORD ink=rgba(38,8,48),pink=rgba(255,112,200),cream=rgba(255,241,251),
    cyan=rgba(125,229,245),muted=rgba(196,170,212),mint=rgba(146,240,196),
    gold=rgba(255,216,112),coral=rgba(255,122,122),line=rgba(255,112,200,80);
enum Face { Body, Menu };

// Small single-colour, pixel-aligned menu symbols. Merge horizontal runs
// into strips so no texture dictionary or external icon font is needed.
template<class Canvas>
void symbol(Canvas& c,Mark mark,float x,float y,DWORD color,float unit=1.5f)
{
    static constexpr BYTE masks[][8]={
        {},
        {128,224,248,254,254,248,224,128}, // play
        {24,24,24,255,255,24,24,24},
        {0,191,0,191,0,191,0,0},
        {188,255,255,188,128,128,128,128},
        {60,66,66,255,231,231,255,255},
        {0,16,48,127,255,48,16,0},
        {240,128,132,158,159,132,128,240},
        {0,1,3,134,204,120,48,0},
        {255,129,129,129,129,129,129,255},
        {3,7,14,28,56,112,224,192},
        {0,48,24,12,12,24,48,0},
        {0,126,126,126,126,126,126,0}
    };
    const auto& mask=masks[int(mark)];
    for (int j=0;j<8;++j)
        for (int i=0;i<8;)
        {
            if (!(mask[j]&(128>>i))) { ++i; continue; }
            const int start=i++;
            while (i<8 && (mask[j]&(128>>i))) ++i;
            c.rect({x+(start-4)*unit,y+(j-4)*unit,(i-start)*unit,unit},color);
        }
}

template<class Canvas>
void draw(Canvas& c,const Page& page,const char* version)
{
    const auto& t=page.form;
    const bool room=page.lobby;
    // Leave the strip with the game's own logo clear, GhostRun sits beside it.
    c.rect({0,64,640,384},rgba(28,6,48,110));
    c.rect({24,66,592,360},rgba(26,10,42,238));

    // A little running ghost, built from the same untextured strips as the icons.
    constexpr float g=150;
    c.rect({g+25,19,14,3},pink);
    c.rect({g+21,22,22,4},pink);
    c.rect({g+18,26,28,20},pink);
    c.rect({g+14,41,9,8},pink);
    c.rect({g+28,46,7,4},pink);
    c.rect({g+40,46,6,3},pink);
    c.rect({g+30,30,4,8},ink);
    c.rect({g+39,30,4,8},ink);
    c.rect({g+6,28,8,3},cyan);
    c.rect({g,35,14,3},pink);
    c.text(g+56,34,190,31,Menu,cream,"GhostRun");
    c.text(606,36,200,12,Body,cyan,version,true);
    c.rect({34,91,572,1},line);
    c.rect({34,90,32,2},pink);
    const char* heading=room ? (*t.lobbyName ? t.lobbyName : "Private lobby") :
        page.home ? "Online races" : page.heading;
    c.text(35,78,room ? 243.f : 440.f,16,Menu,pink,heading);
    if (room)
    {
        char seats[16]{};
        sprintf_s(seats,"%d / 8",t.players);
        c.text(596,78,48,14,Menu,cyan,seats,true);
        c.text(533,78,242,13,Body,cyan,t.routeName,true);
        c.text(46,102,200,11,Body,muted,"PLAYER");
        c.text(266,102,110,11,Body,muted,"ROLE");
        c.text(456,102,90,11,Body,muted,"TO HOST",true);
        c.text(582,102,100,11,Body,muted,"STATUS",true);
        for (int i=0;i<t.players;++i)
        {
            const auto& person=t.people[i];
            const float y=121.f+18*i;
            c.rect({34,y-9,572,18},rgba(120,60,150,i%2 ? 42 : 86));
            if (person.local) c.rect({34,y-9,2,18},pink);
            char name[32]{},ping[16]{};
            sprintf_s(name,"%s%s",person.name,person.local ? "   (you)" : "");
            if (person.ping) sprintf_s(ping,"%d ms",person.ping);
            else strcpy_s(ping,"-");
            const bool watching=person.organizer || (t.running && !person.racing);
            const bool starting=!person.seat && !person.organizer && person.synced && !t.running;
            const char* state=watching ? "Watching" : t.running ? "Racing" :
                person.ready ? "Ready" : !person.synced ? "Syncing" : starting ? "Hosting" : "Waiting";
            c.text(46,y,207,14,Body,person.local ? gold : cream,name);
            c.text(266,y,114,13,Body,cyan,person.seat ? "Runner" : person.organizer ? "Host only" : "Host + runner");
            c.text(456,y,68,13,Body,muted,ping,true);
            c.text(582,y,110,13,Body,watching ? muted : t.running || person.ready ? mint : cyan,state,true);
            if (!watching && person.ready && !t.running) symbol(c,Mark::Tick,595,y,mint,1.2f);
        }
        c.rect({34,259,572,1},line);
    }
    for (int i=0;i<=page.back;++i)
    {
        const auto& r=page.rows[i];
        const Rect b=r.box;
        const bool active=i==page.selected;
        const float y=b.y+b.h*.5f,end=b.x+b.w;
        const DWORD fg=active ? ink : r.disabled ? muted : cream;
        DWORD accent=pink;
        if (r.mark==Mark::Lock || r.mark==Mark::Flag) accent=gold;
        if (r.mark==Mark::Tick) accent=mint;
        if (r.mark==Mark::Exit || r.mark==Mark::Stop) accent=coral;
        if (active) accent=ink;
        c.rect(b,active ? (page.editor==i ? gold : pink) : rgba(66,30,92,203));
        if (active) c.rect({b.x,b.y,3,b.h},cream);
        if (r.mark!=Mark::None) symbol(c,r.mark,b.x+16,y,accent);
        const float left=b.x+(r.mark==Mark::None ? 12 : 32);
        const bool compact=page.grid || i==page.back;
        const bool result=page.missions && i>0 && i<page.back-int(page.paged);
        float size=compact ? 14.f : b.h>34 ? 18.f : 16.f;
        if (result)
        {
            c.text(left,y,46,13,Body,active ? ink : muted,r.label);
            c.text(left+52,y,end-left-64,16,Body,fg,r.value);
        }
        else
        {
            const float split=compact ? end-125 : end-304;
            const float limit=*r.value || r.arrows ? split : end;
            c.text(left,y,limit-left-6,size,page.players ? Body : Menu,fg,r.label);
            if (r.arrows)
            {
                symbol(c,Mark::Back,split+16,y,accent,1.4f);
                symbol(c,Mark::Next,end-16,y,accent,1.5f);
            }
            if (*r.value)
            {
                const float pad=r.arrows ? 32.f : 10.f;
                c.text(end-pad,y,end-split-2*pad,compact ? 13.f : 15.f,Body,
                    active ? ink : r.disabled ? muted : cyan,r.value,true);
            }
        }
    }
    c.rect({34,384,572,1},line);
    const char* summary=t.showRoomSummary ? t.roomSummary : t.readiness;
    const char* hint=page.hint;
    if (room && page.back<=6 && !strcmp(hint,summary))
        hint="Return to GTA to stay connected to the lobby.";
    if (!strcmp(hint,"Press Enter to search by mission name or number."))
        hint="Click the mission to search by name or number.";
    if (page.missions && t.picker.count && !t.picker.typing)
        hint="Click Search to filter, or select a mission.";
    c.text(605,406,397,12,Body,muted,hint,true);
    if (room && page.back<=6)
        c.text(35,369,565,13,Body,cyan,summary);
    else if (page.profile)
    {
        c.text(46,262,536,14,Body,cyan,"Nickname   1 to 12 characters, no parentheses");
        c.text(46,286,536,13,Body,muted,"Relay example   relay.example.com:29571");
        c.text(46,307,536,13,Body,muted,"Select Relay and press Backspace to switch back to LAN.");
    }
    else if (page.home)
        c.text(35,369,565,13,Body,muted,"Private rooms are hidden from the lobby browser.");
    else if (page.paged)
        c.text(35,376,565,11,Body,muted,"Scroll or use left / right to change pages");
}
}
