// A stand-in for steam_api64.dll with the functions steam.cpp uses, so that two copies of the game on one PC are two Steam
// players. Set METRO_COOP_STEAM_MOCK to this DLL's path and METRO_COOP_MOCK_SLOT to 1 or 2, and to 7 and 8 for a third and a
// fourth player (3 and 4 are a second pair for tests that run at the same time, 5, 6 and 9 are for steam_test; only the
// players of one such group are friends). Lobbies live in shared memory, messages go over UDP inside this PC. METRO_COOP_MOCK_NET="<ms one way> <loss in percent> <KB per second>" makes the way
// as bad as a real one (0 KB = as fast as Steam sends), METRO_COOP_MOCK_NAMES="<player 1>|<player 2>" gives the
// first two other names. It keeps to what Steam's documentation promises and no more: the answer to a call comes only to who waits
// for that call, a player who left has no data (null), a stranger's messages wait until they are accepted. An invite counts
// as accepted at once.
#include <winsock2.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>

#define API extern "C" __declspec(dllexport)

constexpr int kUsers = 9, kKeys = 8, kMembers = 4;
constexpr int kGroup[kUsers] = {0, 0, 1, 1, 2, 2, 0, 0, 2};
constexpr uint64_t kFirstUser = 1001, kFirstLobby = 5001;
constexpr uint16_t kPort = 47900;

struct Member { uint64_t id; char ready[8]; };
struct Lobby { Member members[kMembers]; int limit; char keys[kKeys][2][64]; };  // the first member owns it
struct User { uint64_t seen, lobby, invite; };
struct Shared { volatile LONG lock; User users[kUsers]; Lobby lobbies[kUsers]; };  // lobby n belongs to user n

struct Lock {
    static Shared& mem() {
        static Shared* m = [] {
            HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), "metro_coop_steam_mock9");
            return (Shared*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared));
        }();
        return *m;
    }
    Lock() { while (InterlockedExchange(&mem().lock, 1)) Sleep(0); }
    ~Lock() { mem().lock = 0; }
};

struct CallbackBase {  // the SDK's class as MSVC lays it out
    virtual void result(void*, bool, uint64_t) = 0;
    virtual void event(void*) = 0;
    virtual int size() = 0;
    uint8_t flags;
    int id;
};
struct Message { void* data; int size; uint32_t connection; uint8_t sender[136]; uint8_t rest[64]; };
struct Event { int id; uint8_t data[700]; uint64_t call; };  // call: the answer to that call, 0 = for everybody
struct Packet { uint64_t due, from; int channel; std::string data; };

static int setting(const char* name, int index, int fallback) {
    char v[64] = {};
    int n[3] = {fallback, fallback, fallback};
    if (GetEnvironmentVariableA(name, v, sizeof(v))) sscanf_s(v, "%d %d %d", &n[0], &n[1], &n[2]);
    return n[index];
}
static const int g_slot = setting("METRO_COOP_MOCK_SLOT", 0, 1) - 1;
static const int g_delay = setting("METRO_COOP_MOCK_NET", 0, 0), g_loss = setting("METRO_COOP_MOCK_NET", 1, 0), g_rate = setting("METRO_COOP_MOCK_NET", 2, 0);
static const uint64_t g_me = kFirstUser + g_slot;
static std::atomic<int> g_send_rate{256 << 10};  // bytes per second to one player: Steam's client starts with this, until the game sets SendRateMax. What doesn't fit waits, up to 512 KB

static std::mutex g_mtx;
static std::deque<Event> g_events;
static std::deque<Packet> g_packets;
static std::set<uint64_t> g_accepted, g_asked;
static std::set<CallbackBase*> g_callbacks;
static std::map<uint64_t, CallbackBase*> g_waiting;
static uint64_t g_calls = 0;
static SOCKET g_socket = INVALID_SOCKET;

static Lobby* lobby(uint64_t id) { return id >= kFirstLobby && id < kFirstLobby + kUsers ? &Lock::mem().lobbies[id - kFirstLobby] : nullptr; }
static Member* member(Lobby* b, uint64_t id) {
    for (int i = 0; b && id && i < kMembers; ++i) if (b->members[i].id == id) return &b->members[i];
    return nullptr;
}
static int members(const Lobby* b) { int n = 0; while (b && n < kMembers && b->members[n].id) ++n; return n; }
static void drop(Lobby* b, Member* m) {  // the others move up
    for (; m && m < b->members + kMembers; ++m) *m = m + 1 < b->members + kMembers ? m[1] : Member{};
}
static uint64_t friend_at(int i) {
    for (int u = 0; u < kUsers; ++u) if (u != g_slot && kGroup[u] == kGroup[g_slot] && !i--) return kFirstUser + u;
    return 0;
}
template <class T> static void put(Event& e, int at, T v) { memcpy(e.data + at, &v, sizeof(v)); }
static void raise(const Event& e) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_events.push_back(e);
}

static void receive() {
    static std::map<uint64_t, double> free;  // when each player's line to us has nothing left to send
    for (;;) {
        static char buf[65536];
        sockaddr_in from = {};
        int len = sizeof(from), n = recvfrom(g_socket, buf, sizeof(buf), 0, (sockaddr*)&from, &len);
        if (n < 8) {
            if (n < 0) Sleep(1);  // the other game is not running
            continue;
        }
        const uint64_t id = kFirstUser + ntohs(from.sin_port) - kPort;
        std::lock_guard<std::mutex> lk(g_mtx);
        const double now = (double)GetTickCount64();
        const int channel = *(int*)buf, sends = *(int*)(buf + 4);  // the sender's g_send_rate
        const double rate = g_rate ? (std::min)(sends, g_rate << 10) : sends;
        if (free[id] > now + 1000. * (512 << 10) / rate) continue;  // too much waits
        free[id] = (std::max)(free[id], now) + 1000. * n / rate;
        g_packets.push_back({(uint64_t)free[id] + g_delay, id, channel, std::string(buf + 8, n - 8)});
        if (!g_accepted.count(id) && g_asked.insert(id).second) {
            Event e = {1251};
            put(e, 0, 16), put(e, 4, 8), put(e, 8, id);
            g_events.push_back(e);
        }
    }
}

static void start() {
    static std::once_flag once;
    std::call_once(once, [] {
        WSADATA w;
        WSAStartup(MAKEWORD(2, 2), &w);
        g_socket = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a = {};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons((u_short)(kPort + g_slot));
        bind(g_socket, (sockaddr*)&a, sizeof(a));
        std::thread(receive).detach();
        Lock l;
        l.mem().users[g_slot] = {GetTickCount64()};
        l.mem().lobbies[g_slot] = {};
    });
}

API void SteamAPI_RegisterCallback(CallbackBase* c, int id) { c->flags |= 1; c->id = id; g_callbacks.insert(c); }
API void SteamAPI_RegisterCallResult(CallbackBase* c, uint64_t call) { g_waiting[call] = c; }
API void SteamAPI_RunCallbacks() {
    start();
    {
        Lock l;
        User& me = l.mem().users[g_slot];
        me.seen = GetTickCount64();
        if (me.invite) {
            Event e = {333};
            put(e, 0, me.invite), put(e, 8, kFirstUser + (me.invite - kFirstLobby));
            me.invite = 0;
            raise(e);
        }
    }
    for (;;) {
        Event e;
        {
            std::lock_guard<std::mutex> lk(g_mtx);
            if (g_events.empty()) return;
            e = g_events.front();
            g_events.pop_front();
        }
        if (!e.call) for (CallbackBase* c : g_callbacks) if (c->id == e.id) c->event(e.data);
        if (auto w = g_waiting.find(e.call); w != g_waiting.end()) {
            CallbackBase* c = w->second;
            g_waiting.erase(w);
            if (c->id == e.id) c->result(e.data, false, e.call);
        }
    }
}

API void* SteamAPI_SteamUser_v023() { start(); return (void*)1; }
API void* SteamAPI_SteamUtils_v010() { return (void*)1; }
API void* SteamAPI_SteamFriends_v018() { return (void*)1; }
API void* SteamAPI_SteamMatchmaking_v009() { return (void*)1; }
API void* SteamAPI_SteamNetworkingUtils_SteamAPI_v004() { return (void*)1; }
API void* SteamAPI_SteamNetworkingMessages_SteamAPI_v002() { return (void*)1; }
API void SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess(void*) {}
API bool SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueInt32(void*, int what, int32_t value) {
    if (what == 11) g_send_rate = value;
    return true;
}
API uint32_t SteamAPI_ISteamUtils_GetAppID(void*) { return 480; }
API bool SteamAPI_ISteamUser_BLoggedOn(void*) { return true; }
API uint64_t SteamAPI_ISteamUser_GetSteamID(void*) { return g_me; }

API int SteamAPI_ISteamFriends_GetFriendCount(void*, int) { int n = 0; while (friend_at(n)) ++n; return n; }
API uint64_t SteamAPI_ISteamFriends_GetFriendByIndex(void*, int i, int) { return friend_at(i); }
API int SteamAPI_ISteamFriends_GetFriendPersonaState(void*, uint64_t id) {
    Lock l;
    const uint64_t seen = l.mem().users[id - kFirstUser].seen;
    return seen && GetTickCount64() - seen < 60000;
}
API const char* SteamAPI_ISteamFriends_GetFriendPersonaName(void*, uint64_t id) {
    static const char* names[kUsers] = {"Artyom", "Bourbon", "Khan", "Ulman", "Artyom", "Bourbon", "Khan", "Ulman", "Khan"};
    static char given[2][32] = {};
    static const bool once = [] {
        char v[64] = {};
        return GetEnvironmentVariableA("METRO_COOP_MOCK_NAMES", v, sizeof(v)) && sscanf_s(v, "%31[^|]|%31[^|]", given[0], 32, given[1], 32) == 2;
    }();
    const uint64_t n = id - kFirstUser;
    return n >= kUsers ? "[unknown]" : once && n < 2 ? given[n] : names[n];
}
API bool SteamAPI_ISteamFriends_GetFriendGamePlayed(void*, uint64_t id, uint8_t* info) {
    if (!SteamAPI_ISteamFriends_GetFriendPersonaState(nullptr, id)) return false;
    Lock l;
    *(uint64_t*)info = 480;
    *(uint64_t*)(info + 16) = l.mem().users[id - kFirstUser].lobby;
    return true;
}
API void SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog(void*, uint64_t) {}
static std::map<std::string, std::string> g_presence;
API bool SteamAPI_ISteamFriends_SetRichPresence(void*, const char* key, const char* value) { g_presence[key] = value; return true; }
API const char* SteamAPI_ISteamFriends_GetFriendRichPresence(void*, uint64_t, const char* key) { return g_presence[key].c_str(); }  // our own only

API uint64_t SteamAPI_ISteamMatchmaking_CreateLobby(void*, int, int limit) {
    const uint64_t id = kFirstLobby + g_slot;
    {
        Lock l;
        *lobby(id) = {{{g_me}}, limit};
        l.mem().users[g_slot].lobby = id;
    }
    Event made = {513}, in = {504};
    put(made, 0, 1), put(made, 8, id), put(in, 0, id), put(in, 16, 1);
    raise(in);
    made.call = ++g_calls;
    raise(made);
    return made.call;
}
API uint64_t SteamAPI_ISteamMatchmaking_JoinLobby(void*, uint64_t id) {
    Lock l;
    Lobby* b = lobby(id);
    const int n = members(b), answer = !n ? 2 : n >= b->limit || n == kMembers ? 4 : 1;
    if (answer == 1) {
        b->members[n] = {g_me};
        l.mem().users[g_slot].lobby = id;
    }
    Event in = {504};
    put(in, 0, id), put(in, 16, answer);
    in.call = ++g_calls;
    raise(in);
    return in.call;
}
API void SteamAPI_ISteamMatchmaking_LeaveLobby(void*, uint64_t id) {
    Lock l;
    l.mem().users[g_slot].lobby = 0;
    Lobby* b = lobby(id);
    drop(b, member(b, g_me));
}
API bool SteamAPI_ISteamMatchmaking_InviteUserToLobby(void*, uint64_t id, uint64_t who) {
    Lock l;
    l.mem().users[who - kFirstUser].invite = id;
    return true;
}
API bool SteamAPI_ISteamMatchmaking_RequestLobbyData(void*, uint64_t) { return true; }
API uint64_t SteamAPI_ISteamMatchmaking_GetLobbyOwner(void*, uint64_t id) { Lock l; return lobby(id) ? lobby(id)->members[0].id : 0; }
API int SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(void*, uint64_t id) {
    Lock l;
    Lobby* b = lobby(id);
    for (int i = members(b) - 1; i >= 0; --i)  // Steam drops a player whose game is gone
        if (GetTickCount64() - l.mem().users[b->members[i].id - kFirstUser].seen > 60000) drop(b, &b->members[i]);
    return members(b);
}
API uint64_t SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(void*, uint64_t id, int i) { Lock l; return lobby(id)->members[i].id; }
API const char* SteamAPI_ISteamMatchmaking_GetLobbyData(void*, uint64_t id, const char* key) {
    static thread_local char out[4][64];
    static thread_local int turn = 0;
    char* text = out[++turn & 3];
    *text = 0;
    Lock l;
    if (Lobby* b = lobby(id); members(b))
        for (auto& k : b->keys) if (!strcmp(k[0], key)) strcpy_s(text, 64, k[1]);
    return text;
}
API bool SteamAPI_ISteamMatchmaking_SetLobbyData(void*, uint64_t id, const char* key, const char* value) {
    Lock l;
    Lobby* b = lobby(id);
    if (!b || b->members[0].id != g_me) return false;  // the owner only
    for (auto& k : b->keys) {
        if (*k[0] && strcmp(k[0], key)) continue;
        strncpy_s(k[0], key, _TRUNCATE);
        strncpy_s(k[1], value, _TRUNCATE);
        return true;
    }
    return false;
}
API const char* SteamAPI_ISteamMatchmaking_GetLobbyMemberData(void*, uint64_t id, uint64_t who, const char*) {
    static thread_local char out[8];
    Lock l;
    const Member* m = member(lobby(id), who);
    if (!m) return nullptr;
    strcpy_s(out, m->ready);
    return out;
}
API void SteamAPI_ISteamMatchmaking_SetLobbyMemberData(void*, uint64_t id, const char*, const char* value) {
    Lock l;
    if (Member* m = member(lobby(id), g_me)) strncpy_s(m->ready, value, _TRUNCATE);
}

API void SteamAPI_SteamNetworkingIdentity_SetSteamID64(uint8_t* i, uint64_t id) { *(int*)i = 16; *(int*)(i + 4) = 8; *(uint64_t*)(i + 8) = id; }
API uint64_t SteamAPI_SteamNetworkingIdentity_GetSteamID64(const uint8_t* i) { return *(const int*)i == 16 ? *(const uint64_t*)(i + 8) : 0; }
API bool SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser(void*, const uint8_t* who) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_accepted.insert(SteamAPI_SteamNetworkingIdentity_GetSteamID64(who));
    return true;
}
API int SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo(void*, const uint8_t* who, void*, int* status) {
    std::lock_guard<std::mutex> lk(g_mtx);
    return status[1] = 2 * g_delay, status[0] = g_accepted.count(SteamAPI_SteamNetworkingIdentity_GetSteamID64(who)) ? 3 : 0;
}
API int SteamAPI_ISteamNetworkingMessages_SendMessageToUser(void*, const uint8_t* who, const void* data, uint32_t n, int, int channel) {
    const uint64_t id = SteamAPI_SteamNetworkingIdentity_GetSteamID64(who);
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_accepted.insert(id);  // sending to somebody accepts them
    }
    if (rand() % 100 < g_loss) return 1;
    const int head[] = {channel, g_send_rate};
    std::string p((const char*)head, sizeof(head));
    p.append((const char*)data, n);
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    to.sin_port = htons((u_short)(kPort + (id - kFirstUser)));
    sendto(g_socket, p.data(), (int)p.size(), 0, (sockaddr*)&to, sizeof(to));
    return 1;
}
API int SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel(void*, int channel, Message** out, int) {
    std::lock_guard<std::mutex> lk(g_mtx);
    for (auto p = g_packets.begin(); p != g_packets.end() && p->due <= GetTickCount64(); ++p) {
        if (p->channel != channel || !g_accepted.count(p->from)) continue;
        auto* m = new Message{};
        m->size = (int)p->data.size();
        m->data = memcpy(new char[m->size], p->data.data(), m->size);
        SteamAPI_SteamNetworkingIdentity_SetSteamID64(m->sender, p->from);
        *out = m;
        g_packets.erase(p);
        return 1;
    }
    return 0;
}
API void SteamAPI_SteamNetworkingMessage_t_Release(Message* m) { delete[] (char*)m->data; delete m; }
