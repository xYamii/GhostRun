#pragma once
#include "Race.h"
#include "core/packs/Transfer.h"
#include "Loadout.h"
#include "Story.h"
#include "Tournaments.h"
#include "core/WindowsApi.h"
#include <bcrypt.h>
#include <shlobj.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <iterator>
#include <string>
#include <vector>
#include <initializer_list>
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"bcrypt.lib")

namespace ghost
{
// Zero keeps the current game value. Armour uses a one-based encoding so
// zero armour can be selected explicitly. Game time and weather are not
// selected through these fields. The LV stadium sets its own weekday.
// Protocol 35 reuses the four old weather/clock bytes for the loadout.
struct Conditions
{
    BYTE health{}, armour{};
    BYTE reserved{}, truckOffset{}; // Protocol 37, deliveries preceding the selected level.
    Loadout items{};

    bool valid() const
    {
        return health<=100 && armour<=101 && !reserved && validLoadout(items);
    }
    bool custom() const { return health || armour || items!=Loadout{}; }
    bool operator==(const Conditions& b) const
    {
        return health==b.health && armour==b.armour && reserved==b.reserved &&
            truckOffset==b.truckOffset && items==b.items;
    }
    // Menu fields 3 to 5 (clock, weather, weather sync) are retired.
    static bool hidden(int field) { return field>=3 && field<=5; }
    void change(int field,int direction,bool fast,bool ctrl=false)
    {
        auto cycle=[&](int value,int maximum,int step) {
            if (!value) return direction>0 ? 1 : maximum;
            const int n=value+direction*step;
            return n<1 || n>maximum ? 0 : n;
        };
        switch (field)
        {
        case 6: health=BYTE(cycle(health,100,fast ? 10 : 1)); break;
        case 7: armour=BYTE(cycle(armour,101,fast ? 10 : 1)); break;
        default: if (field>=8) changeLoadout(items,field-8,direction,fast,ctrl); break;
        }
    }
    void describe(int field,char (&text)[48]) const
    {
        strcpy_s(text,"Original");
        if (field==6 && health) sprintf_s(text,"%d",int(health));
        if (field==7 && armour) sprintf_s(text,"%d",armour-1);
        if (field==8)
        {
            const int i=presetIndex(items);
            strcpy_s(text,i<0 ? "Custom" : presets[i].name);
        }
        if (field>=9 && field<9+int(items.size()))
            if (const auto* w=weaponFor(field-9,items[field-9].type)) strcpy_s(text,w->name);
    }
};
static_assert(sizeof(Conditions)==28);

enum Activity : BYTE { Story, Taxi, Vigilante, Firefighter, Trucking, Courier, CourierSF, CourierLV, RaceWin,
    Paramedic, AllTags, AllSnapshots, AllHorseshoes, AllOysters, AllCollectibles, UniqueStunts, AllHotdogs,
    Challenges, Tournament };

// Each downhill goal selects its own course or sequence.
// Segment::last selects a challenge. Mission::target is its ring or win count.
namespace challenge
{
enum Id : BYTE { BMX=1, NRG, Chiliad, Birdseye, Cobra, ChiliadSeries, ChiliadCustom };
inline constexpr Mission events[]={
    {1,"STUNT","","BMX Challenge",2795,Step::Script,19},
    {1,"STUNT","","NRG-500 Challenge",2796,Step::Script,18},
    {1,"MTBIKER","","Chiliad - Scotch Bonnet",1799,Step::Counter,1},
    {1,"MTBIKER","","Chiliad - Birdseye Winder",1799,Step::Counter,1},
    {1,"MTBIKER","","Chiliad - Cobra Run",1799,Step::Counter,1},
    {1,"MTBIKER","","Chiliad (3 wins)",1799,Step::Counter,3},
    {1,"MTBIKER","","Chiliad (custom)",1799,Step::Counter,3}
};
// Mission 132 uses the one-based G1799 selector for MTROUT1..3.
inline constexpr Mission courses[]={
    {1,"MTBIKER","","Scotch Bonnet Yellow Route",1799,Step::Counter},
    {1,"MTBIKER","","Birdseye Winder",1799,Step::Counter},
    {1,"MTBIKER","","Cobra Run",1799,Step::Counter}
};
inline constexpr BYTE courseCount=BYTE(std::size(courses));
inline constexpr const Mission* course(int id)
{
    return id>=1 && id<=courseCount ? &courses[id-1] : nullptr;
}
inline constexpr const Mission* event(BYTE goal)
{
    return goal && goal<=std::size(events) ? &events[goal-1] : nullptr;
}
inline const char* title(BYTE goal)
{
    const auto* item=event(goal);
    return item ? item->title : "Choose challenge";
}
inline const char* hint(BYTE goal)
{
    if (goal==BMX) return "Ride the BMX at Glen Park. Requires 20% cycling skill.";
    if (goal==NRG) return "Ride the NRG-500 by the dry dock in Easter Basin.";
    return "Mount Chiliad summit, 07:00 to 18:00. Requires 40% cycling skill.";
}
}
// Tournament: a save-based list of 1-25 native races run back to back.
// Segment::order holds native ID + 1 per leg, so
// zero stays padding. The goal (last) is fixed at one finish per leg.
// Races and events: the goal (Segment::last) is 1 for any race tournament
// win, or 2 + an index here for one event. Each passes when its "won" or
// "passed" global rises from 0 during the attempt, as the SA LiveSplit
// autosplitter splits on them. Races are $RACES_WON[i] ($2300+i, CPRACE
// sets it and the pass key only on a first win); 8-Track and Dirt Track
// are race indices 25 and 26. Lowrider and the Badlands races are story.
// CPRACE finishes also count by crossing, even on a repeat or lower place.
inline constexpr Mission raceEvents[]={
    {1,"CPRACE","","Little Loop",2301,Step::Counter},
    {1,"CPRACE","","Backroad Wanderer",2302,Step::Counter},
    {1,"CPRACE","","City Circuit",2303,Step::Counter},
    {1,"CPRACE","","Vinewood",2304,Step::Counter},
    {1,"CPRACE","","Freeway",2305,Step::Counter},
    {1,"CPRACE","","Into the Country",2306,Step::Counter},
    {1,"CPRACE","","Dirtbike Danger",2309,Step::Counter},
    {1,"CPRACE","","Bandito County",2310,Step::Counter},
    {1,"CPRACE","","Go-Go Karting",2311,Step::Counter},
    {1,"CPRACE","","San Fierro Fastlane",2312,Step::Counter},
    {1,"CPRACE","","San Fierro Hills",2313,Step::Counter},
    {1,"CPRACE","","Country Endurance",2314,Step::Counter},
    {1,"CPRACE","","SF to LV",2315,Step::Counter},
    {1,"CPRACE","","Dam Rider",2316,Step::Counter},
    {1,"CPRACE","","Desert Tricks",2317,Step::Counter},
    {1,"CPRACE","","LV Ringroad",2318,Step::Counter},
    {1,"CPRACE","","World War Ace (air)",2319,Step::Counter},
    {1,"CPRACE","","Barnstorming (air)",2320,Step::Counter},
    {1,"CPRACE","","Military Service (air)",2321,Step::Counter},
    {1,"CPRACE","","Chopper Checkpoint (air)",2322,Step::Counter},
    {1,"CPRACE","","Whirly Bird Waypoint (air)",2323,Step::Counter},
    {1,"CPRACE","","Heli Hell (air)",2324,Step::Counter},
    {1,"CPRACE","","8-Track (stadium)",2325,Step::Counter},
    {1,"CPRACE","","Dirt Track (stadium)",2326,Step::Counter},
    {1,"KICKSTA","","Kickstart (stadium)",90,Step::Counter},
    {1,"BLOOD","","Blood Bowl (stadium)",1941,Step::Counter},
    {1,"DSKOOL","","Driving school",86,Step::Counter},
    {1,"BSKOOL","","Bike school",2201,Step::Counter},
    {1,"BOAT","","Boat school",1969,Step::Counter},
    {1,"DESERT5","","Flight school",87,Step::Counter},
};
constexpr BYTE eventCount=BYTE(std::size(raceEvents));
// The event a race goal names, or nullptr for any tournament win.
inline const Mission* raceEvent(BYTE goal)
{
    return goal>=2 && goal-2<eventCount ? &raceEvents[goal-2] : nullptr;
}

inline const char* raceGoalName(BYTE goal)
{
    const auto* event=raceEvent(goal);
    return event ? event->title : "Any race win";
}

// Story rematches leave gaps in the native course IDs. The goal row
// number is not the course to select in GTA's tournament menu.
inline int raceGoalCourse(BYTE goal)
{
    const auto* event=raceEvent(goal);
    if (!event) return -1;
    const int id=int(event->flag)-2300;
    return tournament::course(id) ? id : -1;
}

// US main.scm stores the highest unlocked course separately from the one
// selected on the TV. Left/right variants share a test and a single split.
struct SchoolTest { BYTE id; const char* title; };
struct SchoolStart
{
    WORD flag;
    const Checkpoint& save;
    WORD unlocked,selected;
    static constexpr unsigned maxTests=12;
    SchoolTest tests[maxTests];

    unsigned count() const
    {
        unsigned n=0;
        while (n<std::size(tests) && tests[n].id) ++n;
        return n;
    }
    BYTE testNumber(int id,bool allowVariant) const
    {
        if (id<=0) return 0;
        for (BYTE i=0;i<std::size(tests) && tests[i].id;++i)
            if (tests[i].id==id || (allowVariant && id==tests[i].id-1)) return BYTE(i+1);
        return 0;
    }
};
// Match the school's pass flag, independently of its position in the menu.
inline constexpr SchoolStart schools[]={
    {86,schoolSaves[0],
        53,247,{{1,"The 360"},{2,"The 180"},{4,"Whip and Terminate"},{5,"Pop and Control"},
            {7,"Burn and Lap"},{9,"Cone Coil"},{10,"The '90'"},{11,"Wheelie Weave"},
            {13,"Spin and Go"},{14,"P.I.T. Maneuver"},{15,"Alley Oop"},{16,"City Slicking"}}},
    // BSKOOL returns CJ here, west of the TV. The east wall is at x=1175.56.
    {2201,schoolSaves[1],
        2162,247,{{1,"The 360"},{2,"The 180"},{3,"The Wheelie"},{4,"Jump & Stop"},
            {5,"The Stoppie"},{6,"Jump & Stoppie"}}},
    // In the office aisle, southeast of the trigger and clear of the desk.
    {1969,schoolSaves[2],
        1962,8189,{{1,"Basic Seamanship"},{2,"Plot a Course"},{3,"Fresh Slalom"},
            {4,"Flying Fish"},{5,"Land, Sea and Air"}}},
    {87,schoolSaves[3],
        1952,1953,{{1,"Takeoff"},{2,"Land Plane"},{4,"Circle Airstrip"},{6,"Circle and Land"},
            {7,"Helicopter Takeoff"},{8,"Land Helicopter"},{9,"Destroy Targets"},
            {10,"Loop-the-Loop"},{11,"Barrel Roll"},{12,"Parachute onto Target"}}},
};

struct Goal
{
    const char* name;
    const char* unit;
    BYTE maximum;
};
inline constexpr Goal goals[]={
    {"Story","",0},{"Taxi","fares",50},{"Vigilante","levels",12},
    {"Firefighter","levels",12},{"Trucking","deliveries",8},
    {"LS Courier","runs",4},{"SF Courier","runs",4},{"LV Courier","runs",4},
    {"Races and schools","win",BYTE(1+eventCount)},
    {"Paramedic","levels",12},{"All tags","tags",100},{"All snapshots","snapshots",50},
    {"All horseshoes","horseshoes",50},{"All oysters","oysters",50},
    {"All collectibles","collectibles",250},{"69/70 Unique Stunts","jumps",70},
    {"All hotdogs","hotdogs",20},
    {"Challenges","",BYTE(std::size(challenge::events))},{"Race tournaments","race",1}
};

// Race tournaments need the native launcher and per-attempt finish.
// Until those are verified in gameplay the
// host can only choose the mode with [Development] RaceTournaments=1.
// Guests still accept and display a host's list.
inline bool tournamentsEnabled=false;

inline constexpr char stuntGoal[]="69 completed, 70 found";

inline constexpr bool courier(BYTE id) { return id>=Courier && id<=CourierLV; }
inline constexpr bool startsNewGame(BYTE activity)
{
    return activity && activity<std::size(goals) && activity!=Trucking && !courier(activity) && activity!=RaceWin &&
        activity!=Challenges && activity!=Tournament;
}

static_assert(std::size(checkpointSplits)==lastCheckpoint+1);
struct V1Replay { int first,last; const char* path; const char* sha256; };
inline constexpr V1Replay v1Replays[]={
#include "V1Replays.inc"
};
inline constexpr const V1Replay* v1Replay(int number)
{
    for (const auto& entry:v1Replays) if (entry.first<=number && number<=entry.last) return &entry;
    return nullptr;
}
// Only this marker and the selected save's hash travel in a Segment.
// Pack filenames and entry numbers are local to the person choosing them.
constexpr BYTE packSource=255;
enum class Practice { None, Race, Chiliad, BMX, NRG, CourierLS, CourierSF, CourierLV };
struct PracticeSave { const char* name; const char* sha256; };
inline constexpr PracticeSave practiceSaves[]={
#include "RaceStarts.inc"
};
static_assert(std::size(practiceSaves)==size_t(Practice::CourierLV));
// These entries have no attachments. The slot and pack entry digests match.
inline Practice practiceSave(const SaveHash& hash)
{
    char hex[65]{};
    saves::hexDigest(hash,hex);
    for (size_t i=0;i<std::size(practiceSaves);++i)
        if (!strcmp(hex,practiceSaves[i].sha256)) return Practice(i+1);
    return Practice::None;
}
struct Segment
{
    BYTE first{}, last{}, satchel{}, activity{};
    Conditions settings{};
    BYTE source{};
    SaveHash hash{};
    StoryOrder order{};
    // Checkpoint 1 is reserved for a native New Game. No file or loadout.
    bool bigSmoke() const { return first==1 && activity==Story; }
    bool newGame() const { return bigSmoke() || (first==1 && startsNewGame(activity)); }
    const SchoolStart* school() const
    {
        if (activity==RaceWin)
            if (const auto* event=raceEvent(last))
                for (const auto& start:schools) if (start.flag==event->flag) return &start;
        return nullptr;
    }
    const SchoolStart* schoolStart() const
    {
        const auto* start=school();
        return !source && start && first==start->save.number ? start : nullptr;
    }
    const char* builtinHash() const
    {
        if (const auto* start=schoolStart()) return start->save.sha256;
        const auto* cp=lookup(satchel!=0,first);
        return cp ? cp->sha256 : nullptr;
    }
    bool ringChallenge() const { return activity==Challenges && (last==challenge::BMX || last==challenge::NRG); }
    bool downhill() const { return activity==Challenges && last>=challenge::Chiliad; }
    BYTE downhillCourse(unsigned step) const
    {
        if (!downhill()) return 0;
        if (customChiliad()) return step<order.count ? order.ids[step] : 0;
        if (last==challenge::ChiliadSeries) return step<challenge::courseCount ? BYTE(step+1) : 0;
        return step ? 0 : BYTE(last-challenge::Chiliad+1);
    }
    bool customChiliad() const { return activity==Challenges && last==challenge::ChiliadCustom; }
    template<size_t N>
    void chiliadLabel(char (&text)[N]) const
    {
        const auto* course=challenge::course(order.ids[0]);
        if (order.count==1 && course) strcpy_s(text,course->title);
        else
        {
            static constexpr const char* names[]={"","Bonnet","Birdseye","Cobra"};
            text[0]=0;
            for (int i=0;i<order.count && i<challenge::courseCount;++i)
            {
                if (i) strcat_s(text," / ");
                if (challenge::course(order.ids[i])) strcat_s(text,names[order.ids[i]]);
            }
        }
    }
    static Segment fresh(BYTE id)
    {
        return startsNewGame(id) ? Segment{1,goals[id].maximum,0,id} : Segment{};
    }
    // DLC Missions has its own menu entry. The checkpoint already identifies
    // the route on the wire, so both mission lists use the same split tracker.
    bool dlcMissions() const { return activity==Story && sideMission(first); }
    const char* splitLabel() const { return dlcMissions() ? "DLC splits" : "Story splits"; }
    bool fullGoal() const { return last==goals[activity].maximum; }
    const char* activityName() const
    {
        if (dlcMissions()) return "DLC Missions";
        if (!fullGoal())
        {
            switch (activity)
            {
            case AllTags: return "Tags";
            case AllSnapshots: return "Snapshots";
            case AllHorseshoes: return "Horseshoes";
            case AllOysters: return "Oysters";
            case AllCollectibles: return "Collectibles";
            case UniqueStunts: return "Unique Stunts";
            case AllHotdogs: return "Hotdogs";
            }
        }
        return goals[activity].name;
    }
    void goalLabel(char (&text)[48]) const
    {
        if (bigSmoke())
        {
            if (last==1) strcpy_s(text,"Big Smoke");
            else sprintf_s(text,"Big Smoke to %03u",unsigned(last));
            return;
        }
        if (activity==Challenges)
        {
            strcpy_s(text,challenge::title(last));
            return;
        }
        if (activity==UniqueStunts && fullGoal()) { strcpy_s(text,stuntGoal); return; }
        if (activity==Trucking && last==1) { strcpy_s(text,"1 delivery"); return; }
        if (activity==Tournament)
        {
            sprintf_s(text,"%u race%s",legs(),legs()==1 ? "" : "s");
            return;
        }
        const auto* unit=goals[activity].unit;
        // The other units all form the plural by adding 's'.
        sprintf_s(text,"%u %.*s",unsigned(last),int(strlen(unit))-int(last==1),unit);
    }
    // Story, tournament and custom Chiliad routes use the same order field.
    bool ordered() const { return !activity || activity==Tournament || customChiliad(); }
    StoryOrder story() const
    {
        if (activity) return {};
        return order.count ? order : StoryOrder::range(first,last);
    }
    // Both peers can identify the shared practice save without a local
    // pack. Named goals use the native grid and finish line.
    int namedCourse() const
    {
        return activity==RaceWin && source==packSource && practiceSave(hash)==Practice::Race ? raceGoalCourse(last) : -1;
    }
    unsigned legs() const { return activity==Tournament ? order.count : unsigned(namedCourse()>=0); }
    int leg(unsigned i) const
    {
        if (activity==Tournament) return i<order.count ? order.ids[i]-1 : -1;
        return i==0 ? namedCourse() : -1;
    }
    static StoryOrder playlist(std::initializer_list<int> ids)
    {
        StoryOrder list;
        for (int id:ids) if (list.count<tournament::maxLegs) list.ids[list.count++]=BYTE(id+1);
        return list;
    }
    // Count 1-25, every entry a native course, zero tail. Repeats are fine.
    bool validPlaylist() const
    {
        if (!order.count || order.count>tournament::maxLegs) return false;
        for (unsigned i=0;i<order.ids.size();++i)
        {
            const BYTE id=order.ids[i];
            if (i>=order.count ? id!=0 : id<1 || id>tournament::courseCount) return false;
        }
        return true;
    }
    static Segment tournamentFrom(Segment save,StoryOrder list)
    {
        save.activity=Tournament;
        save.satchel=0;
        save.last=1;
        save.order=list;
        return save;
    }
    bool valid() const
    {
        if (settings.truckOffset && (activity!=Trucking || source!=packSource ||
            settings.truckOffset+last>goals[Trucking].maximum ||
            (hash!=SaveHash{} && practiceSave(hash)!=Practice::Race))) return false;
        if (activity==Tournament)
        {
            if (!validPlaylist() || last!=1) return false;
        }
        else if (customChiliad())
        {
            if (!order.count || order.count>challenge::courseCount) return false;
            unsigned seen=0;
            for (unsigned i=0;i<order.ids.size();++i)
            {
                const auto id=order.ids[i];
                if (i>=order.count) { if (id) return false; continue; }
                if (!challenge::course(id) || (seen & (1u<<id))) return false;
                seen|=1u<<id;
            }
        }
        else if (!order.valid() || (order.count && (activity || !first ||
            std::find(order.ids.begin(),order.ids.end(),1)!=order.ids.end()))) return false;
        if (!settings.valid() || (!first && (settings.custom() || source)) ||
            activity>=std::size(goals) || satchel || (source>7 && source!=packSource) ||
            (!source && hash!=SaveHash{})) return false;
        if (bigSmoke()) return !source && !settings.custom() && !order.count && last && last<firstSide;
        if (startsNewGame(activity)) return newGame() && !source &&
            !settings.custom() && last && last<=goals[activity].maximum;
        if (activity) return first>=2 && first<=lastCheckpoint && last && last<=goals[activity].maximum;
        if (!first) return !last;
        return first>=2 && last>=first && last<=lastCheckpoint && sideMission(first)==sideMission(last);
    }
    bool operator==(const Segment& b) const
    {
        return first==b.first && last==b.last && satchel==b.satchel &&
            activity==b.activity && settings==b.settings && source==b.source && hash==b.hash && order==b.order;
    }
};
static_assert(sizeof(Segment)==158);

namespace saves
{
constexpr DWORD size=202752;
using Block=std::array<BYTE,size>;

inline bool validSave(const Block& data)
{
    if (memcmp(data.data(),"BLOCK",5)) return false;
    DWORD total{},stored{};
    for (DWORD i=0;i<size-4;++i) total+=data[i];
    memcpy(&stored,data.data()+size-4,4);
    return total==stored;
}

inline bool readSource(const wchar_t* path,Block& block,SaveHash& hash)
{
    File file;
    file.h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    return file.h!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(file.h,&info) &&
        !(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && !info.nFileSizeHigh &&
        info.nFileSizeLow==size && file.read(block) && validSave(block) && digest(block,hash);
}

// Check the exact file before leaving the current game. GenericLoad verifies
// the bytes GTA actually consumed again, including padding.
inline bool matchesSlot(const wchar_t* path,const Segment& plan)
{
    if (!plan.first || !plan.valid() || plan.newGame()) return false;
    auto data=std::unique_ptr<Block>(new(std::nothrow) Block);
    SaveHash hash{};
    if (!data || !readSource(path,*data,hash)) return false;
    if (plan.source) return plan.hash==hash;
    const auto* expected=plan.builtinHash();
    char hex[65]{};
    hexDigest(hash,hex);
    return expected && !strcmp(hex,expected);
}

// A local receipt lets a later session distinguish our last custom copy
// from an unrelated slot. Never replace a foreign or linked receipt.
class Receipt
{
    struct Record { char magic[8]="GRSA-V1"; SaveHash hash{}; };
    File file;
public:
    SaveHash previous{};
    bool open(const wchar_t* slot,bool create)
    {
        wchar_t path[MAX_PATH]{};
        if (wcslen(slot)+10>=MAX_PATH) return false;
        swprintf_s(path,L"%ls.grstamp",slot);
        file.h=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,
            create ? OPEN_ALWAYS : OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (file.h==INVALID_HANDLE_VALUE) return false;
        if (create && GetLastError()!=ERROR_ALREADY_EXISTS) return true;
        BY_HANDLE_FILE_INFORMATION info{};
        Record record{};
        DWORD n{};
        if (!GetFileInformationByHandle(file.h,&info) || info.nNumberOfLinks!=1 ||
            (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
            info.nFileSizeLow!=sizeof(record) || !ReadFile(file.h,&record,sizeof(record),&n,nullptr) ||
            n!=sizeof(record) || memcmp(record.magic,"GRSA-V1",8)) return false;
        previous=record.hash;
        return true;
    }
    bool save(SaveHash hash)
    {
        Record record{};
        record.hash=hash;
        DWORD n{};
        return SetFilePointerEx(file.h,{},nullptr,FILE_BEGIN) &&
            WriteFile(file.h,&record,sizeof(record),&n,nullptr) && n==sizeof(record) &&
            FlushFileBuffers(file.h);
    }
};

inline Result commit(const wchar_t* slot,const Block& data,const SaveHash* custom)
{
    SaveHash hash{};
    if (!digest(data,hash) || (custom && (*custom!=hash || !validSave(data)))) return Result::Corrupt;
    Receipt receipt;
    File existing;
    existing.h=CreateFileW(slot,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    const bool replacing=existing.h!=INVALID_HANDLE_VALUE;
    if (replacing)
    {
        BY_HANDLE_FILE_INFORMATION info{};
        auto old=std::make_unique<Block>();
        char hex[65]{};
        SaveHash oldHash{};
        if (!GetFileInformationByHandle(existing.h,&info) || info.nNumberOfLinks!=1 ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            info.nFileSizeHigh || info.nFileSizeLow!=size || !existing.read(*old) ||
            !digest(*old,oldHash) || !digest(*old,hex))
            return Result::Protected;
        if (oldHash==hash) return Result::Loaded;
        bool known=practiceSave(oldHash)!=Practice::None;
        for (const auto& entry:checkpoints)
            if (!strcmp(hex,entry.sha256)) known=true;
        for (const auto& start:schoolSaves)
            if (!strcmp(hex,start.sha256)) known=true;
        static constexpr const char* legacyHashes[]={
#include "LegacyV1Hashes.inc"
        };
        if (!known)
            for (const char* legacy:legacyHashes)
                if (!strcmp(hex,legacy)) { known=true; break; }
        if (!known && (!receipt.open(slot,false) || receipt.previous!=oldHash))
            return Result::Protected;
        if (custom && known && !receipt.open(slot,true)) return Result::Protected;
        // Keep one recoverable copy per distinct managed save.
        wchar_t backup[MAX_PATH]{};
        if (wcslen(slot)+24>=MAX_PATH) return Result::Failed;
        swprintf_s(backup,L"%ls.%.16hs.grbak",slot,hex);
        File copy;
        copy.h=CreateFileW(backup,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (copy.h==INVALID_HANDLE_VALUE)
        {
            if (GetLastError()!=ERROR_FILE_EXISTS) return Result::Failed;
            auto check=std::make_unique<Block>();
            SaveHash saved{};
            if (!readSource(backup,*check,saved) || saved!=oldHash) return Result::Protected;
        }
        else
        {
            DWORD n{};
            if (!WriteFile(copy.h,old->data(),size,&n,nullptr) || n!=size || !FlushFileBuffers(copy.h))
                return Result::Failed;
        }
        auto write=[&](const Block& block) {
            DWORD n{};
            return SetFilePointerEx(existing.h,{},nullptr,FILE_BEGIN) &&
                WriteFile(existing.h,block.data(),size,&n,nullptr) && n==size &&
                FlushFileBuffers(existing.h);
        };
        if (write(data) && (custom ? receipt.save(hash) : known || receipt.save({})))
            return Result::Loaded;
        write(*old);
        return Result::Failed;
    }
    if (GetLastError()!=ERROR_FILE_NOT_FOUND) return Result::Protected;
    wchar_t temp[MAX_PATH]{};
    if (wcslen(slot)+12>=MAX_PATH) return Result::Failed;
    swprintf_s(temp,L"%ls.grtmp",slot);
    File tmp;
    tmp.h=CreateFileW(temp,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (tmp.h==INVALID_HANDLE_VALUE) return Result::Failed;
    DWORD written{};
    bool ok=WriteFile(tmp.h,data.data(),size,&written,nullptr) && written==size &&
        FlushFileBuffers(tmp.h);
    tmp.close();
    if (ok && custom) ok=receipt.open(slot,true) && receipt.save(hash);
    if (ok && MoveFileExW(temp,slot,MOVEFILE_WRITE_THROUGH)) return Result::Loaded;
    if (ok && custom) receipt.save(receipt.previous);
    DeleteFileW(temp);
    return Result::Failed;
}

inline bool practiceSlot(const char* path)
{
    const char* name=path;
    for (;*path;++path)
        if (*path=='\\' || *path=='/') name=path+1;
    return !_stricmp(name,"GTASAsf8.b");
}

// Observe GenericLoad's sequential reads. The final buffer can contain
// unused padding, which is still part of the catalogue's SHA-256 digest.
class LoadCheck
{
    std::unique_ptr<Block> data;
    void* stream{};
    DWORD used{};
public:
    void begin(const char* path)
    {
        stream=nullptr;
        used=0;
        data.reset(practiceSlot(path) ? new(std::nothrow) Block : nullptr);
    }
    bool active() const { return bool(data); }
    void observe(void* file,const BYTE* buffer,DWORD count,DWORD offset,DWORD length)
    {
        if (!data) return;
        if (!file || (stream && stream!=file) || length!=size || offset!=used ||
            !count || count>size-used)
        {
            data.reset();
            return;
        }
        stream=file;
        memcpy(data->data()+used,buffer,count);
        used+=count;
    }
    template<class Read>
    void beforeClose(void* file,Read read)
    {
        if (!data) return;
        if (!stream || stream!=file ||
            (used<size && read(file,data->data()+used,size-used)!=size-used))
            data.reset();
        else used=size;
    }
    bool finish(bool ok,Segment plan)
    {
        auto block=std::move(data);
        if (plan.source)
        {
            SaveHash hash{};
            return ok && block && used==size && plan.first && plan.valid() &&
                validSave(*block) && digest(*block,hash) && hash==plan.hash;
        }
        const auto* expected=plan.builtinHash();
        char hex[65]{};
        return ok && block && used==size && expected && plan.valid() &&
            digest(*block,hex) && !strcmp(hex,expected);
    }
};

using Transfer=BlockTransfer<Block,validSave>;
constexpr DWORD chunks=Transfer::chunks;

inline Result stageCustom(const wchar_t* slot,Segment& plan,bool guest,Transfer& transfer)
{
    if (!plan.valid() || !plan.source || plan.source==packSource) return Result::Unavailable;
    if (guest)
    {
        if (!transfer.verified || !transfer.block || transfer.hash!=plan.hash) return Result::Unavailable;
        return commit(slot,*transfer.block,&plan.hash);
    }
    wchar_t source[MAX_PATH]{};
    const auto length=wcslen(slot);
    if (length<3 || length>=MAX_PATH || wcscmp(slot+length-3,L"8.b")) return Result::Unavailable;
    wcscpy_s(source,slot);
    source[length-3]=wchar_t(L'0'+plan.source);
    Transfer snapshot;
    snapshot.block=std::make_unique<Block>();
    if (!readSource(source,*snapshot.block,snapshot.hash)) return Result::Corrupt;
    const auto result=commit(slot,*snapshot.block,&snapshot.hash);
    if (result==Result::Loaded)
    {
        plan.hash=snapshot.hash;
        snapshot.verified=true;
        transfer=std::move(snapshot);
    }
    return result;
}

inline bool slotPath(wchar_t (&slot)[MAX_PATH])
{
    constexpr wchar_t suffix[]=L"\\GTA San Andreas User Files\\GTASAsf8.b";
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,slot)) ||
        wcslen(slot)+std::size(suffix)>MAX_PATH) return false;
    wcscat_s(slot,suffix);
    return true;
}
inline Result stageLocal(Segment& plan,bool guest,Transfer& transfer)
{
    wchar_t slot[MAX_PATH]{};
    return slotPath(slot) ? stageCustom(slot,plan,guest,transfer) : Result::Failed;
}
}

struct PackItem
{
    std::wstring path;
    SaveHash indexHash{};
    DWORD index{};
    char label[48]{};
    bool native{},reference{};
    Practice practice{};
};
using PackList=std::vector<PackItem>;

struct SegmentMenu
{
    Segment selected{}, draft{2,5,0,0};
    // Keep the save selection local while cycling past New Game routes.
    Segment savedDraft{2,5,0,0};
    int savedChoice=-1;
    std::shared_ptr<const PackList> packs;
    int choice=-1,selectedChoice=-1;
    const PackItem* packed() const
    {
        return draft.source==packSource && packs && size_t(choice)<packs->size() ? &(*packs)[choice] : nullptr;
    }
    const char* packLabel() const
    {
        const auto* item=packed();
        if (!guest && item && item->practice==Practice::Race)
        {
            if (draft.activity==Trucking) return "RaceStarts / Trucking";
            if (draft.activity==RaceWin && draft.last>1 && raceGoalCourse(draft.last)<0 && !draft.school())
                return "RaceStarts / Stadium";
        }
        return guest ? "Host pack" : item ? item->label :
            practiceStart()!=Practice::None ? "Check RaceStarts.grpack" : "Pack missing or changed";
    }
    Practice practiceStart() const
    {
        if (draft.activity==Challenges)
            return draft.last==challenge::BMX ? Practice::BMX :
                draft.last==challenge::NRG ? Practice::NRG : Practice::Chiliad;
        if (draft.activity==Courier) return Practice::CourierLS;
        if (draft.activity==CourierSF) return Practice::CourierSF;
        if (draft.activity==CourierLV) return Practice::CourierLV;
        if (draft.activity==Tournament || draft.activity==Trucking ||
            (draft.activity==RaceWin && !draft.school())) return Practice::Race;
        return Practice::None;
    }
    void choosePractice()
    {
        // Follow goal changes only for the built-in starts and RaceStarts.
        // Personal slots and unrelated packs are explicit host choices.
        if (!packs || (draft.source && draft.source!=packSource)) return;
        const auto* current=packed();
        if (current && current->practice==Practice::None) return;
        const auto wanted=practiceStart();
        if (wanted==Practice::None && !draft.source) return;
        choice=-1;
        draft.hash={};
        draft.source=wanted==Practice::None ? 0 : packSource;
        if (!draft.source) return;
        for (size_t i=0;i<packs->size();++i)
            if ((*packs)[i].practice==wanted) { choice=int(i); break; }
    }
    saves::Result result{};
    bool visible{}, guest{}, locked{}, online{}, mismatch{};
    bool confirmed{}, editingOrder{};
    // A guest asked for the host's save: write slot 8 once it arrives.
    bool autoApply{};
    int step{};
    int field=1;
    static constexpr int sourceField=9+int(Loadout{}.size()), orderField=sourceField+1, fields=orderField+1;
    // Rows top to bottom. Up and Down follow this order.
    static constexpr int layout[]={sourceField,0,1,2,orderField,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20};
    int downloaded=-1;
    enum Key : unsigned { Menu=64, Up=128, Down=256, Left=512, Right=1024, Apply=2048, Fast=4096, Ctrl=8192,
        Insert=16384, Order=32768, Remove=65536 };

    bool hasOrder() const { return draft.first && !draft.bigSmoke() && draft.ordered(); }
    bool tournament() const { return draft.activity==Tournament; }
    bool truckLevels() const
    {
        if (draft.activity!=Trucking || draft.source!=packSource) return false;
        const auto* item=packed();
        return item && !guest ? item->practice==Practice::Race : practiceSave(draft.hash)==Practice::Race;
    }
    int goalLimit() const { return goals[draft.activity].maximum-draft.settings.truckOffset; }
    bool raceList() const { return tournament() || draft.customChiliad(); }
    bool hidden(int f) const
    {
        if (draft.newGame()) return f!=0 && f!=2 && !(draft.bigSmoke() && f==1);
        // A race list replaces Start and Goal with the Order row.
        if (tournament()) return Conditions::hidden(f) || f==1 || f==2;
        return Conditions::hidden(f) || (draft.activity && ((f==1 && !truckLevels()) || (f==orderField && !draft.customChiliad())));
    }
    void builtinLabel(char (&text)[48]) const
    {
        const auto* cp=lookup(false,draft.first);
        const char* rep=v1Replay(draft.first) ? " +REP" : "";
        const char* pack=sideMission(draft.first) ? "DLC" : "V1";
        if (const auto* start=draft.schoolStart()) sprintf_s(text,"V1   %s%s",start->save.name,rep);
        else if (draft.activity && cp) sprintf_s(text,"%s %03d   %.28s%s",pack,cp->number,cp->name,rep);
        else sprintf_s(text,"%s%s",pack,rep);
    }
    // Rows shown but not selectable in the current draft.
    bool skipped(int f) const
    {
        return hidden(f) || (f==1 && draft.source && draft.order.count) ||
            (f==2 && draft.order.count && !draft.activity) || (f==orderField && !hasOrder());
    }

    // A search result and an arrow change must select the same starting save.
    void setGoal(int number)
    {
        if (guest || locked || !draft.activity || skipped(2)) return;
        draft.last=BYTE(std::clamp(number,1,goalLimit()));
        if (const auto* start=draft.school()) draft.first=BYTE(start->save.number);
        choosePractice();
        if (draft.activity==Challenges)
        {
            if (!draft.customChiliad()) draft.order={};
            else if (!draft.order.count) draft.order=Segment::playlist({0,1,2});
            step=0;
        }
        result=saves::Result::None;
    }

    void setCheckpoint(int target,int number)
    {
        if (guest || locked || draft.activity || (target!=1 && target!=2) || skipped(target)) return;
        const BYTE id=BYTE(draft.dlcMissions() ? std::clamp(number,firstSide,lastCheckpoint) :
            std::clamp(number,1,firstSide-1));
        if (id==1)
        {
            draft={1,1};
            choice=-1;
            step=0;
        }
        else if (target==1) { draft.first=id; if (draft.last<id) draft.last=id; }
        else { draft.last=id; if (draft.first>id) draft.first=id; }
        result=saves::Result::None;
    }

    const char* orderWarning() const
    {
        const auto& list=draft.order;
        if (!list.count || draft.activity) return nullptr;
        for (int i=0;i<list.count;++i)
            if (!draft.source && list.ids[i]<canonical(draft.first))
                return "A split may already be done in this save.";
        for (int i=1;i<list.count;++i)
            if (list.ids[i]<list.ids[i-1])
                return "Changed order. Check mission prerequisites.";
        return "Check that the save allows this mission order.";
    }

    // Insert adds the first unused Chiliad course or a copy of a tournament
    // race. Ctrl + Remove keeps only the focused race. Never empty the list.
    void updatePlaylist(unsigned keys,int move,int direction)
    {
        auto list=draft.order;
        if (!list.count) return;
        const bool edit=!guest && !locked;
        step=std::clamp(step,0,int(list.count)-1);
        if (edit && (keys&Remove) && (keys&Ctrl))
        {
            const BYTE id=list.ids[step];
            list={};
            list.ids[0]=id;
            list.count=1;
            step=0;
        }
        else if (edit && (keys&Remove) && list.count>1)
        {
            for (int i=step;i+1<list.count;++i) list.ids[i]=list.ids[i+1];
            list.ids[--list.count]=0;
            if (step==list.count) --step;
        }
        else if (edit && (keys&Insert) && list.count<(draft.customChiliad() ? challenge::courseCount : tournament::maxLegs))
        {
            BYTE id=list.ids[step];
            if (draft.customChiliad())
            {
                id=1;
                while (std::find(list.ids.begin(),list.ids.end(),id)!=list.ids.end()) ++id;
            }
            ++step;
            for (int i=list.count;i>step;--i) list.ids[i]=list.ids[i-1];
            list.ids[step]=id;
            ++list.count;
        }
        else if (move)
        {
            const int jump=keys&Fast && !(keys&Ctrl) ? 10 : 1;
            const int dest=std::clamp(step+move*jump,0,int(list.count)-1);
            if (!edit || !(keys&Ctrl) || step==dest) { step=dest; return; }
            std::swap(list.ids[step],list.ids[dest]);
            step=dest;
        }
        else if (edit && direction && draft.customChiliad())
        {
            // Swapping with an existing course keeps the order duplicate-free.
            const BYTE id=BYTE((list.ids[step]-1+direction+challenge::courseCount)%challenge::courseCount+1);
            auto end=list.ids.begin()+list.count;
            auto other=std::find(list.ids.begin(),end,id);
            if (other!=end) *other=list.ids[step];
            list.ids[step]=id;
        }
        else if (edit && direction)
            list.ids[step]=BYTE(tournament::cycle(list.ids[step]-1,direction,(keys&Fast)!=0)+1);
        else return;
        draft.order=list;
        result=saves::Result::None;
    }

    void updateOrder(unsigned keys,int move,int direction)
    {
        if (raceList()) { updatePlaylist(keys,move,direction); return; }
        auto list=draft.story();
        const bool edit=!guest && !locked;
        if (edit && (keys&Remove) && (keys&Ctrl))
        {
            draft.order={};
            step=0;
        }
        else if (edit && (keys&Remove) && list.count>1)
        {
            for (int i=step;i+1<list.count;++i) list.ids[i]=list.ids[i+1];
            list.ids[--list.count]=0;
            if (step==list.count) --step;
            draft.order=list;
        }
        else if (edit && (keys&Insert) && list.count<list.ids.size())
        {
            const auto next=list.choice(list.count ? list.ids[step] : canonical(draft.first),1,1);
            if (!next) return;
            if (list.count) ++step;
            for (int i=list.count;i>step;--i) list.ids[i]=list.ids[i-1];
            list.ids[step]=next;
            ++list.count;
            draft.order=list;
        }
        else if (move && list.count)
        {
            const int jump=keys&Fast && !(keys&Ctrl) ? 10 : 1;
            const int dest=std::clamp(step+move*jump,0,int(list.count)-1);
            if (edit && (keys&Ctrl) && step!=dest)
            {
                std::swap(list.ids[step],list.ids[dest]);
                draft.order=list;
            }
            else { step=dest; return; }
            step=dest;
        }
        else if (edit && direction && list.count && list.count<list.ids.size())
        {
            const auto next=list.choice(list.ids[step],direction,keys&Fast ? 10 : 1);
            if (!next) return;
            list.ids[step]=next;
            draft.order=list;
        }
        else return;
        result=saves::Result::None;
    }

    void update(unsigned keys, int slot, bool running, Segment host)
    {
        if (guest!=(slot>0)) { *this={}; guest=slot>0; }
        online=slot>=0;
        locked=running;
        if (guest && !(host==selected))
        {
            editingOrder=false;
            step=0;
            confirmed=false;
            autoApply=false;
            downloaded=-1;
            draft=selected=host;
            if (hidden(field) || draft.newGame()) field=draft.newGame() ? 0 : tournament() ? orderField : 2;
            result=saves::Result::None;
        }
        if (keys & Menu)
        {
            editingOrder=false;
            visible=!visible;
            if (visible)
            {
                draft=guest || selected.first ? selected : Segment{2,5,0,0};
                if (hidden(field) || draft.newGame()) field=draft.newGame() ? 0 : tournament() ? orderField : 2;
                choice=selectedChoice;
                result=saves::Result::None;
            }
            return;
        }
        if (!visible) return;
        if ((keys&Order) && hasOrder())
        {
            editingOrder=!editingOrder;
            if (!editingOrder) field=orderField;
            step=0;
            return;
        }
        const int move=(keys & Down ? 1 : 0)-(keys & Up ? 1 : 0);
        const int direction=(keys & Right ? 1 : 0)-(keys & Left ? 1 : 0);
        if (editingOrder) { updateOrder(keys,move,direction); return; }
        // Guests and locked menus can still move, to review rows and the order.
        if (move)
        {
            constexpr int rows=int(std::size(layout));
            int at=0;
            while (at<rows && layout[at]!=field) ++at;
            for (int n=0;n<rows;++n)
            {
                at=(at+move+rows)%rows;
                if (!skipped(layout[at])) break;
            }
            field=layout[at];
        }
        if (guest || locked) return;
        if (field==orderField && (keys&Remove) && draft.order.count && !draft.activity)
        {
            draft.order={};
            result=saves::Result::None;
            return;
        }
        if (!direction || field==orderField || skipped(field)) return;
        result=saves::Result::None;
        if (field==sourceField)
        {
            // Activities only have a goal. Their built-in spawn is part of Save.
            if (draft.activity && !draft.source && (keys&Fast))
            {
                draft.first=BYTE(std::clamp(int(draft.first)+direction,2,lastCheckpoint));
                return;
            }
            // Left from V1 browses packs, right selects personal slots.
            const int count=packs ? int(packs->size()) : 0;
            int position=draft.source==packSource && choice>=0 ? -1-choice : draft.source==packSource ? 0 : draft.source;
            position+=direction;
            if (position < -count) position=7;
            if (position>7) position=-count;
            if (position<0 && (keys&Fast) && draft.source==packSource)
                position=std::clamp(position+9*direction,-count,-1);
            choice=position<0 ? -1-position : -1;
            draft.source=position<0 ? packSource : BYTE(position);
            draft.settings.truckOffset=0;
            draft.hash={};
        }
        else if (field>=6) draft.settings.change(field,direction,(keys & Fast)!=0,(keys & Ctrl)!=0);
        else if (!field)
        {
            // Show Story, DLC Missions, then the regular activities.
            const int count=1+int(std::size(goals))-int(!tournamentsEnabled && draft.activity!=Tournament);
            const int current=draft.activity ? draft.activity+1 : int(draft.dlcMissions());
            const int next=(current+direction+count)%count;
            const BYTE id=next<2 ? BYTE(Story) : BYTE(next-1);
            draft.settings.truckOffset=0;
            if (startsNewGame(id))
            {
                if (!draft.newGame()) { savedDraft=draft; savedChoice=choice; }
                draft=Segment::fresh(id);
                choice=-1;
                return;
            }
            if (startsNewGame(draft.activity))
            {
                draft=savedDraft;
                choice=savedChoice;
            }
            draft.order={};
            step=0;
            if (id==Story)
            {
                const bool dlc=next==1;
                if (sideMission(draft.first)!=dlc) draft.first=dlc ? firstSide : 2;
                draft.last=draft.first;
            }
            else
            {
                if (draft.bigSmoke()) draft.first=2;
                draft.last=1;
            }
            draft.activity=id;
            if (id==Tournament) draft.order=Segment::playlist({1});
            if (courier(id)) draft.last=goals[id].maximum;
            choosePractice();
        }
        else if (field==1 && truckLevels())
        {
            auto& offset=draft.settings.truckOffset;
            const int levels=goals[Trucking].maximum;
            offset=BYTE((offset+direction+levels)%levels);
            draft.last=BYTE((std::min)(int(draft.last),goalLimit()));
        }
        else
        {
            if (!draft.activity && draft.order.count && (field==2 || draft.source)) return;
            const int value=field==1 ? draft.first : draft.last;
            const int next=value+direction*(keys & Fast ? 10 : 1);
            if (draft.activity)
            {
                const bool quantity=draft.activity!=RaceWin && draft.activity!=Challenges;
                if (quantity && value==goalLimit() && direction>0) setGoal(1);
                else if (quantity && value==1 && direction<0) setGoal(goalLimit());
                else setGoal(next);
            }
            else setCheckpoint(field,next);
        }
    }

    // Download progress of the host's save: -1 none, -2 failed, else percent.
    void track(const saves::Transfer& transfer)
    {
        downloaded=guest && draft.source && transfer.block && transfer.hash==draft.hash ?
            (transfer.failed ? -2 : int(transfer.count*100/saves::chunks)) : -1;
        if (downloaded==-2) autoApply=false;
    }
    // Apply comes from Enter in the setup page; prepare from the main menu,
    // which uses the current selection. A guest's first press downloads
    // the host's save and slot 8 is written as soon as it is verified.
    bool apply(unsigned keys,saves::Transfer& transfer,bool prepare=false)
    {
        track(transfer);
        if (prepare && !visible) { draft=selected; choice=selectedChoice; }
        const bool pressed=prepare || (visible && !editingOrder && (keys&Apply) &&
            !(keys&(Menu|Order|Left|Right)));
        const bool arrived=autoApply && downloaded==100;
        if ((!pressed && !arrived) || locked || mismatch || !draft.first || !draft.source || draft.source==packSource)
            return false;
        if (draft.source && guest && downloaded!=100)
        {
            result=saves::Result::None;
            if (downloaded<0) { transfer.begin(draft.hash); downloaded=0; }
            autoApply=true;
            return false;
        }
        autoApply=false;
        if (draft.source && online && !guest && !(keys&Ctrl)) return false;
        result=saves::stageLocal(draft,guest,transfer);
        confirmed=result==saves::Result::Loaded;
        if (!confirmed || guest || selected==draft) return false;
        selected=draft;
        selectedChoice=choice;
        return true;
    }
    const char* message() const
    {
        if (mismatch) return "Route mismatch. Match the host's ASI and pack.";
        if (locked) return "Stop the race to change saves.";
        if (!draft.first) return "Waiting for the host to select a segment.";
        if (draft.newGame()) return !online ? "Create a lobby for a solo New Game run." :
            confirmed && selected==draft ? "New Game ready. Return to the lobby." :
            "The opening cutscene counts. Skips are allowed.";
        switch (result)
        {
        case saves::Result::Loaded: return "Slot 8 ready. Use GTA's Load Game menu.";
        case saves::Result::Missing: return draft.source==packSource && !packed() && practiceStart()!=Practice::None ?
            "Install the updated RaceStarts.grpack or select another save." :
            draft.source==packSource ? "Pack changed. Reopen setup and select again." :
            sideMission(draft.first) ? "SideMissions.grpack missing beside the plugin." : "V1.grpack missing beside the plugin.";
        case saves::Result::Unavailable: return "Save unavailable. Check the segment and retry.";
        case saves::Result::Corrupt: return draft.source==packSource ? "Invalid pack entry. Rebuild the pack." :
            draft.source ? "Check the selected save and its checksum." :
            sideMission(draft.first) ? "Invalid SideMissions.grpack." : "Invalid V1.grpack. Check saves and replays.";
        case saves::Result::Protected: return "Slot 8 protected. No changes made.";
        case saves::Result::ReplayFailed: return "Cannot replace replay.rep. Check file and retry.";
        case saves::Result::Failed: return "Could not write slot 8. Check the save folder.";
        default:
            if (draft.source && guest) return downloaded==-2 ? "Check failed. Enter to retry." :
                "Only accept saves from a trusted host.";
            if (draft.source) return "The selected source slot stays unchanged.";
            return "Use an empty slot 8 or a practice checkpoint.";
        }
    }
};
}
