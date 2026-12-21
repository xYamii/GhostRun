#pragma once
#include "Invite.h"

namespace ghost::lan::directory
{
constexpr int discoveryPort=29572;
constexpr DWORD queryMagic=0x514C5247, replyMagic=0x414C5247; // GRLQ, GRLA
constexpr int nameLimit=24, passwordLimit=32;
struct Credentials { Secret key; RelayId token; };
// The public identity is authenticated along with the sealed guest credentials.
// The host's private relay token is never part of a listing.
#pragma pack(push,1)
struct Listing
{
    struct Identity
    {
        RelayId id;
        char name[nameLimit+1];
        BYTE protocol,locked,relay;
    } header;
    BYTE nonce[12],tag[16],payload[sizeof(Credentials)];
    BYTE players;
};
struct Packet
{
    DWORD magic;
    BYTE protocol,count;
    WORD cursor;
    uint64_t request;
    Listing entries[8];
};
#pragma pack(pop)
static_assert(sizeof(Listing)==121 && sizeof(Packet)==984);
struct Entry
{
    Listing listing{};
    in_addr host{};
    int port{};
};
inline bool validName(const char* name)
{
    if (!name[0] || name[0]==' ') return false;
    size_t i=0;
    for (;i<=nameLimit && name[i];++i)
        if (name[i]<' ' || name[i]>'}' || name[i]=='%') return false;
    return i<=nameLimit && name[i-1]!=' ';
}
inline bool valid(const Listing& item,BYTE protocol,bool relay)
{
    const auto& h=item.header;
    return h.protocol==protocol && h.relay==BYTE(relay) && h.locked<=1 && h.id!=RelayId{} &&
        validName(h.name) && item.players && item.players<=capacity;
}
inline bool protect(Listing& item,Credentials& guest,const std::string& password,bool seal)
{
    if (item.header.locked!=BYTE(!password.empty()) || password.size()>passwordLimit) return false;
    if (password.empty())
    {
        if (seal) memcpy(item.payload,&guest,sizeof(guest));
        else memcpy(&guest,item.payload,sizeof(guest));
        return true;
    }
    // Per-lobby random ID as salt. Password work runs on the browser worker.
    BCRYPT_ALG_HANDLE alg{};
    Secret key{};
    Cipher cipher;
    const bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)>=0 &&
        BCryptDeriveKeyPBKDF2(alg,reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())),
            ULONG(password.size()),item.header.id.data(),16,600000,key.data(),ULONG(key.size()),0)>=0 &&
        cipher.open(key) && cipher.crypt(item,guest,seal);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    cipher.close();
    SecureZeroMemory(key.data(),key.size());
    return ok;
}
inline bool endpoint(const invite::Settings& settings,Config& cfg)
{
    if (settings.relay.empty()) return true;
    std::string host;
    if (!invite::splitRelay(invite::narrow(settings.relay),host,cfg.port)) return false;
    auto& addr=cfg.relay.address;
    if (host.front()=='[')
    {
        addr.si_family=AF_INET6;
        addr.Ipv6.sin6_port=htons(u_short(cfg.port));
        if (InetPtonA(AF_INET6,host.substr(1,host.size()-2).c_str(),&addr.Ipv6.sin6_addr)!=1) return false;
    }
    else if (InetPtonA(AF_INET,host.c_str(),&addr.Ipv4.sin_addr)==1)
    {
        addr.si_family=AF_INET;
        addr.Ipv4.sin_port=htons(u_short(cfg.port));
    }
    else if (!resolveRelay(std::wstring(host.begin(),host.end()).c_str(),cfg.port,addr)) return false;
    cfg.relay.enabled=true;
    cfg.relay.transport=settings.transport;
    return true;
}
// Listed rooms live only in memory. Don't overwrite a saved private room.
inline const char* configure(Config& cfg,const invite::Settings& settings,BYTE protocol,
                             Entry& entry,const std::string& password,bool create)
{
    auto& item=entry.listing;
    auto& h=item.header;
    if (!validName(h.name)) return "Enter a lobby name.";
    if (!endpoint(settings,cfg)) return "Check the relay address.";
    if (!create && (!valid(item,protocol,cfg.relay.enabled) || item.players>=capacity))
        return "Lobby unavailable. Refresh the list.";
    if (!cfg.relay.enabled)
    {
        if (create)
        {
            const auto ip=settings.address.empty() ? invite::lanAddress() : invite::narrow(settings.address);
            if (InetPtonA(AF_INET,ip.c_str(),&entry.host)!=1) return "Check the LAN address.";
            entry.port=settings.port;
        }
        cfg.host=entry.host;
        cfg.port=entry.port;
        if (!privateAddress(cfg.host) || cfg.port<1024 || cfg.port>65535) return "Check LAN address and port.";
    }
    Credentials keys{};
    struct Clear { Credentials& keys; ~Clear() { SecureZeroMemory(&keys,sizeof(keys)); } } clear{keys};
    if (create)
    {
        item.players=1;
        h.protocol=protocol;
        h.locked=BYTE(!password.empty());
        h.relay=BYTE(cfg.relay.enabled);
        if (!invite::random(&keys,sizeof(keys)) || !invite::random(&cfg.relay.token,16))
            return "Could not create lobby.";
        h.id=invite::label("ghostrun room",cfg.relay.token);
        if (!valid(item,protocol,cfg.relay.enabled)) return "Could not create lobby.";
    }
    if (!protect(item,keys,password,create))
        return create ? "Could not protect this lobby." : "Wrong password or lobby changed.";
    if (keys.key==Secret{} || !roomKeys(keys.key,cfg)) return "Invalid lobby.";
    cfg.slot=create ? 0 : capacity;
    cfg.join=!create;
    if (cfg.relay.enabled)
    {
        if (keys.token==RelayId{}) return "Invalid lobby.";
        cfg.relay.room=h.id;
        if (!create) cfg.relay.token=keys.token;
        else for (int i=1;i<capacity;++i) cfg.relay.guests[i]=invite::label("ghostrun slot",keys.token);
    }
    return nullptr;
}
}
