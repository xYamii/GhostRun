#pragma once
#include "Topics.h"

// The public list of topic rooms. An entry holds the room's secret: in the open,
// or sealed with a password that the relay never sees.
namespace ghost::topics
{
#pragma pack(push,1)
struct Listing
{
    struct Identity
    {
        RelayId room;
        char name[25];
        BYTE game, locked, zero;
    } header;
    BYTE nonce[12], tag[16], payload[32];
    char segment[32];
    BYTE players;                   // the relay counts them
};
struct PageHeader { uint64_t request; BYTE count, zero; WORD more; };
struct BrowseRequest { Up up; BYTE game, zero; WORD cursor; BYTE padding[1096]; };
#pragma pack(pop)
constexpr size_t pageRows=8, pageBytes=sizeof(Down)+sizeof(PageHeader)+pageRows*sizeof(Listing);
static_assert(sizeof(Listing)==137 && pageBytes==1116 && sizeof(BrowseRequest)==pageBytes);
constexpr BYTE listKind=4, browseKind=5, pageKind=5;
constexpr size_t lobbyNameLimit=24, passwordLimit=32;

inline bool validText(const char* text,size_t size,bool required)
{
    const size_t length=strnlen(text,size);
    if (length==size || (required && !length)) return false;
    if (length && (text[0]==' ' || text[length-1]==' ')) return false;
    return std::all_of(text,text+length,[](char c) { return c>=' ' && c<='}' && c!='%'; });
}
inline bool valid(const Listing& item,BYTE game)
{
    return item.header.game==game && item.header.locked<=1 && validText(item.header.name,sizeof(item.header.name),true) &&
        validText(item.segment,sizeof(item.segment),false) && item.players && item.players<=lan::capacity;
}
// Seals or opens the secret. Takes a while with a password: use a worker thread.
inline bool protect(Listing& item,Secret& secret,const std::string& password,bool seal)
{
    if (password.size()>passwordLimit || item.header.locked!=BYTE(!password.empty())) return false;
    if (password.empty())
    {
        if (seal) memcpy(item.payload,secret.data(),32);
        else memcpy(secret.data(),item.payload,32);
    }
    else
    {
        BCRYPT_ALG_HANDLE alg{};
        Secret key{};
        lan::Cipher cipher;
        const bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)>=0 &&
            BCryptDeriveKeyPBKDF2(alg,reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())),ULONG(password.size()),
                item.header.room.data(),16,600000,key.data(),ULONG(key.size()),0)>=0 &&
            cipher.open(key) && cipher.crypt(item,secret,seal);
        if (alg) BCryptCloseAlgorithmProvider(alg,0);
        cipher.close();
        SecureZeroMemory(key.data(),key.size());
        if (!ok) return false;
    }
    return Keys(secret).room==item.header.room;
}

// Asks the relay for every lobby. Blocks for up to about 5 seconds.
inline bool browse(const Code& relay,Transport transport,BYTE game,std::vector<Listing>& out)
{
    out.clear();
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2,2),&wsa)) return false;
    struct Stop { ~Stop() { WSACleanup(); } } stop;
    SOCKADDR_INET address{};
    if (!resolve(relay,address)) return false;
    for (const bool tcp:{false,true})
    {
        if (tcp ? transport==lan::RelayConfig::udpOnly : transport==lan::RelayConfig::tcpOnly) continue;
        Link link;
        if (!link.open(address,tcp)) continue;
        out.clear();
        BrowseRequest ask{{upMagic,version,browseKind,0,0},game,0,0,{}};
        bool answered=false;
        for (int tries=0;tries<3;)
        {
            if (!lan::randomClient(ask.up.cookie) || !link.send(&ask,sizeof(ask))) break;
            bool page=false, lost=false;
            const auto until=GetTickCount64()+700;
            while (!page && !lost && GetTickCount64()<until)
            {
                if (!link.wait(50) && tcp) break;
                std::vector<BYTE> packet;
                int got;
                while (!page && (got=link.next(packet))!=0)
                {
                    if (got<0) { lost=true; break; }
                    Down down;
                    PageHeader head;
                    if (packet.size()!=pageBytes) continue;
                    memcpy(&down,packet.data(),sizeof(down));
                    memcpy(&head,packet.data()+sizeof(down),sizeof(head));
                    if (down.magic!=downMagic || down.version!=version || down.kind!=pageKind ||
                        head.request!=ask.up.cookie || head.count>pageRows) continue;
                    for (size_t i=0;i<head.count;++i)
                    {
                        Listing item;
                        memcpy(&item,packet.data()+sizeof(down)+sizeof(head)+i*sizeof(item),sizeof(item));
                        if (valid(item,game)) out.push_back(item);
                    }
                    page=answered=true;
                    if (!head.more || head.more<=ask.cursor || out.size()>=256) return true;
                    ask.cursor=head.more;
                }
            }
            if (lost) break;
            tries=page ? 0 : tries+1;
        }
        if (answered) return true;
    }
    return false;
}
}
