#include "lan.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#include "logger.h"
#include "status.h"
#include "steam.h"

namespace metro_coop {

constexpr uint16_t kPort = 2033;
constexpr char kAsk[] = "M33COOP?", kAnswer[] = "M33COOP!";

#pragma pack(push, 1)
struct Packet {  // question and answer have the same size, so a host can't be used to multiply somebody's traffic
    char magic[8];
    uint16_t protocol;  // magic, protocol and id must stay in place in every version
    uint32_t id;        // random per game start: a host seen through two network cards is listed once
    uint16_t port;      // UDP port of the game itself
    uint8_t players;    // how many, and in the upper four bits of how many: a packet of another size gets no answer from an older version
    uint8_t loading;
    char level[32], name[32];  // UTF-8, zero-terminated
};
#pragma pack(pop)

struct Seen { LanGame game; uint64_t at; };
static std::mutex g_mtx;
static std::map<uint32_t, Seen> g_seen;  // by Packet::id
static std::atomic<uint64_t> g_search_until{0};
static std::atomic<uint32_t> g_ping_to{0};
static std::atomic<int> g_ping{-1};
static std::atomic<uint64_t> g_ping_seen{0};
static std::string g_name;
static uint16_t g_game_port = 1000;

// Text from the network: terminated, printable, valid UTF-8.
static bool text_ok(const char* s, size_t cap) {
    size_t n = strnlen(s, cap);
    if (n == cap) return false;
    for (size_t i = 0; i < n; ++i)
        if ((uint8_t)s[i] < 0x20 || s[i] == 0x7F) return false;
    return !n || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, (int)n, nullptr, 0) > 0;
}

// Checks one received answer. ip is where it came from; nothing inside the packet can choose another address.
static bool parse_answer(const char* data, int len, const std::string& ip, uint32_t& id, LanGame& g) {
    if (len < 14 || memcmp(data, kAnswer, 8)) return false;
    Packet p = {};
    memcpy(&p, data, (std::min)((size_t)len, sizeof(p)));
    id = p.id;
    g = {};
    g.address = ip;
    g.compatible = p.protocol == kCoopProtocol;
    if (!g.compatible) return true;
    const int players = p.players & 15, places = p.players >> 4;
    if (len != sizeof(p) || !p.port || players < 1 || places < 2 || players > places || !text_ok(p.level, sizeof(p.level)) ||
        !text_ok(p.name, sizeof(p.name)))
        return false;
    if (p.port != 1000) g.address += ":" + std::to_string(p.port);
    g.name = p.name;
    g.level = p.level;
    g.players = players, g.places = places;
    g.loading = p.loading != 0;
    return true;
}

static void set_text(char (&to)[32], const std::string& s) {
    size_t n = (std::min)(s.size(), sizeof(to) - 1);
    while (n < s.size() && n && (s[n] & 0xC0) == 0x80) --n;  // don't cut a UTF-8 character in half
    memcpy(to, s.data(), n);
}

// The Epic Games launcher starts the game with -epicusername=<name>, or with -epicusername="<name>".
static std::string epic_name(const wchar_t* command_line) {
    std::string name;
    int n = 0;
    wchar_t** args = CommandLineToArgvW(command_line, &n);
    for (int i = 1; args && i < n; ++i) {
        char utf8[128] = {};
        if (!_wcsnicmp(args[i], L"-epicusername=", 14) && WideCharToMultiByte(CP_UTF8, 0, args[i] + 14, -1, utf8, sizeof(utf8), nullptr, nullptr)) name = utf8;
    }
    LocalFree(args);
    return text_ok(name.c_str(), name.size() + 1) ? name : "";
}

// GOG's library: galaxy::api::Friends()->GetPersonaName(), the sixth of its virtual functions (docs.gog.com/galaxyapi). Nothing while nobody is signed in
static std::string gog_name() {
    HMODULE dll = GetModuleHandleA("Galaxy64.dll");
    auto get = dll ? (void* (*)())GetProcAddress(dll, "?Friends@api@galaxy@@YAPEAVIFriends@12@XZ") : nullptr;
    void* friends = get ? get() : nullptr;
    const char* name = friends ? (*(const char* (***)(void*))friends)[5](friends) : nullptr;
    return name && text_ok(name, strlen(name) + 1) ? name : "";
}

static std::string player_name() {
    if (!g_name.empty() && text_ok(g_name.c_str(), g_name.size() + 1)) return g_name;
    // the game has loaded and started this DLL itself; the name is the one Steam shows to other players anyway
    HMODULE steam = GetModuleHandleA("steam_api64.dll");
    auto name = steam ? (const char* (*)(void*))GetProcAddress(steam, "SteamAPI_ISteamFriends_GetPersonaName") : nullptr;
    for (const char* version : {"SteamAPI_SteamFriends_v018", "SteamAPI_SteamFriends_v017"}) {
        auto get = name ? (void* (*)())GetProcAddress(steam, version) : nullptr;
        void* friends = get ? get() : nullptr;  // null while Steam isn't running
        if (const char* n = friends ? name(friends) : nullptr; n && *n) return n;
    }
    const std::string gog = gog_name();
    return gog.empty() ? epic_name(GetCommandLineW()) : gog;
}
std::string lan_player_name() {
    char name[32] = {};
    set_text(name, player_name());
    return name;
}
bool lan_text_ok(const std::string& text, size_t bytes) { return text.size() <= bytes && strlen(text.c_str()) == text.size() && text_ok(text.c_str(), text.size() + 1); }
bool lan_name_ok(const std::string& name) { return lan_text_ok(name, 31); }

static SOCKET open_socket(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return s;
    BOOL on = TRUE;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&on, sizeof(on));
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof(on));  // two hosts on one PC (tests)
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (bind(s, (sockaddr*)&a, sizeof(a)) == 0) return s;
    LOG_WARN("lan: can't open UDP " + std::to_string(port) + ": " + std::to_string(WSAGetLastError()));
    closesocket(s);
    return INVALID_SOCKET;
}

// One question to every PC on each network this PC is on (255.255.255.255 would only use the first card), and to
// this PC itself.
static void ask_everyone(SOCKET s, const Packet& p) {
    INTERFACE_INFO nets[32];
    DWORD bytes = 0;
    if (WSAIoctl(s, SIO_GET_INTERFACE_LIST, nullptr, 0, nets, sizeof(nets), &bytes, nullptr, nullptr)) return;
    for (DWORD i = 0; i < bytes / sizeof(nets[0]); ++i) {
        if (!(nets[i].iiFlags & IFF_UP)) continue;
        sockaddr_in to = nets[i].iiAddress.AddressIn;
        to.sin_port = htons(kPort);
        if (!(nets[i].iiFlags & IFF_LOOPBACK)) to.sin_addr.s_addr |= ~nets[i].iiNetmask.AddressIn.sin_addr.s_addr;
        sendto(s, (const char*)&p, sizeof(p), 0, (sockaddr*)&to, sizeof(to));
    }
}

static double now_ms() {
    LARGE_INTEGER t, second;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&second);
    return 1000. * t.QuadPart / second.QuadPart;
}

static void lan_thread() {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa)) return;
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    const uint32_t id = t.LowPart ^ (GetCurrentProcessId() << 12);
    SOCKET ask = INVALID_SOCKET, host = INVALID_SOCKET;
    uint64_t next_ask = 0, next_open = 0, next_ping = 0;
    double pinged = 0;
    for (;;) {
        const uint64_t now = GetTickCount64();
        const CoopStatus st = coop_status();
        const bool answer = st.host && (!steam_in_lobby() || st.places > 2);  // with room for three, somebody without Steam may come to a lobby's game
        if (answer && host == INVALID_SOCKET && now >= next_open) {
            host = open_socket(kPort);
            next_open = now + 10000;
        } else if (!answer && host != INVALID_SOCKET) {
            closesocket(host);
            host = INVALID_SOCKET;
        }
        if (now < g_search_until && now >= next_ask) {
            next_ask = now + 1000;
            if (ask == INVALID_SOCKET) ask = open_socket(0);
            Packet p = {};
            memcpy(p.magic, kAsk, 8);
            p.protocol = kCoopProtocol;
            if (ask != INVALID_SOCKET) ask_everyone(ask, p);
        }
        if (const uint32_t to = g_ping_to; to && now >= next_ping) {
            next_ping = now + 1000;
            if (ask == INVALID_SOCKET) ask = open_socket(0);
            Packet p = {};
            memcpy(p.magic, kAsk, 8);
            p.protocol = kCoopProtocol;
            sockaddr_in a = {};
            a.sin_family = AF_INET;
            a.sin_port = htons(kPort);
            a.sin_addr.s_addr = to;
            pinged = now_ms();
            if (ask != INVALID_SOCKET) sendto(ask, (const char*)&p, sizeof(p), 0, (sockaddr*)&a, sizeof(a));
        }
        fd_set ready;
        FD_ZERO(&ready);
        for (SOCKET s : {host, ask}) if (s != INVALID_SOCKET) FD_SET(s, &ready);
        timeval wait = {0, 200000};
        if (!ready.fd_count) { Sleep(200); continue; }
        if (select(0, &ready, nullptr, nullptr, &wait) <= 0) continue;
        for (SOCKET s : {host, ask}) {
            if (s == INVALID_SOCKET || !FD_ISSET(s, &ready)) continue;
            char buf[256];
            sockaddr_in from = {};
            int from_len = sizeof(from);
            int n = recvfrom(s, buf, sizeof(buf), 0, (sockaddr*)&from, &from_len);
            if (n <= 0) continue;  // e.g. WSAECONNRESET: nobody on this PC hosts
            if (s == host) {
                if (n != sizeof(Packet) || memcmp(buf, kAsk, 8)) continue;
                Packet p = {};  // answered whatever the asker's version is: it can then say that ours is different
                memcpy(p.magic, kAnswer, 8);
                p.protocol = kCoopProtocol;
                p.id = id;
                p.port = g_game_port;
                p.players = (uint8_t)(st.players | st.places << 4);
                p.loading = st.phase == CoopPhase::Loading;
                set_text(p.level, st.level);
                set_text(p.name, player_name());
                if (!p.name[0]) set_text(p.name, "Host");
                sendto(host, (const char*)&p, sizeof(p), 0, (sockaddr*)&from, from_len);
            } else {
                char ip[INET_ADDRSTRLEN] = {};
                inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
                uint32_t from_id;
                LanGame g;
                if (!parse_answer(buf, n, ip, from_id, g)) continue;
                if (from.sin_addr.s_addr == g_ping_to && pinged) g_ping = (std::max)(1, (int)(now_ms() - pinged + .5)), g_ping_seen = now, pinged = 0;
                std::lock_guard<std::mutex> lk(g_mtx);
                if (g_seen.size() < 32 || g_seen.count(from_id)) g_seen[from_id] = {g, now};
            }
        }
    }
}

void lan_init(const std::string& player_name, uint16_t game_port) {
    g_name = player_name;
    g_game_port = game_port;
    std::thread(lan_thread).detach();
}

std::vector<LanGame> lan_games() {
    const uint64_t now = GetTickCount64();
    g_search_until = now + 2000;
    std::vector<LanGame> out;
    std::lock_guard<std::mutex> lk(g_mtx);
    std::erase_if(g_seen, [&](auto& s) { return now - s.second.at > 4000; });
    for (auto& [id, s] : g_seen) out.push_back(s.game);
    return out;
}

void lan_ping_to(uint32_t ip) { if (g_ping_to.exchange(ip) != ip) g_ping_seen = 0; }
int lan_ping() { return g_ping_seen && GetTickCount64() - g_ping_seen < 5000 ? g_ping.load() : -1; }

std::string lan_own_address() {
    // connecting a UDP socket sends nothing, it only makes Windows pick the network card
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &a.sin_addr);
    int len = sizeof(a);
    char ip[INET_ADDRSTRLEN] = {};
    if (s != INVALID_SOCKET && connect(s, (sockaddr*)&a, len) == 0 && getsockname(s, (sockaddr*)&a, &len) == 0)
        inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
    if (s != INVALID_SOCKET) closesocket(s);
    return ip;
}

}  // namespace metro_coop
