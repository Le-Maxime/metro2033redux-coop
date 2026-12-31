// Self-check for the lobby and packet layer (src/steam.cpp) without the game: this program starts itself twice more, the
// three are three players of the mock Steam. Player 1 opens a lobby and invites player 2, who gets ready, then player 3; then
// packets go both ways through the hooked socket functions, with loss. Exit code 0 = fine. Run it from the folder it was
// built in.
#undef NDEBUG
#include <cassert>
#include <cstdio>

#include "../src/steam.cpp"

namespace metro_coop {
static CoopStatus g_status;
CoopStatus coop_status() { return g_status; }
void coop_notice(const std::string& text) { printf("  notice: %s\n", text.c_str()); }
std::string presence_text() { return "Riga"; }
static std::string seen(const char* key) {  // by our friends
    static auto get = (const char*(*)(void*, uint64_t, const char*))GetProcAddress(GetModuleHandleA("steam_mock.dll"), "SteamAPI_ISteamFriends_GetFriendRichPresence");
    return get(nullptr, 0, key);
}
static int g_left = 0;
void coop_run(const std::string& commands) {
    assert(commands == "@leave");
    ++g_left;
    steam_leave_lobby();
}

template <class F> static void wait(const char* what, F f) {
    for (int i = 0; i < 1000; ++i) {
        SteamAPI_RunCallbacks();  // in place of the game's frame
        frame();
        if (f()) return;
        Sleep(10);
    }
    printf("  gave up waiting for: %s\n", what);
    exit(1);
}

// The host tells the partner what it has seen, so that nothing here depends on how busy the PC is.
static const HANDLE g_saw_third_leave = CreateEventA(nullptr, FALSE, FALSE, "steam_test_saw_third_leave");
static const HANDLE g_saw_leave = CreateEventA(nullptr, FALSE, FALSE, "steam_test_saw_leave");
static const HANDLE g_saw_back = CreateEventA(nullptr, FALSE, FALSE, "steam_test_saw_back");
static bool told(HANDLE e) { return WaitForSingleObject(e, 0) == WAIT_OBJECT_0; }

static sockaddr_in address(uint32_t ip, uint16_t port) {
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(ip);
    a.sin_port = htons(port);
    return a;
}

// Sends packets to all of "to" until 100 have come from each, all intact and from the right address, and 100 more for the
// other sides' count.
static void talk(SOCKET s, const std::vector<uint32_t>& to) {
    std::map<uint32_t, int> seen;
    int sent = 0, more = 0;
    wait("100 packets from each", [&] {
        char head[4] = {'A', 'B', 'C', 'D'}, body[1100];
        memset(body, ++sent, sizeof(body));
        WSABUF out[2] = {{sizeof(head), head}, {sizeof(body), body}};
        DWORD n = 0, flags = 0;
        for (uint32_t ip : to) {
            sockaddr_in a = address(ip, 1000);
            assert(WSASendTo(s, out, 2, &n, 0, (sockaddr*)&a, sizeof(a), nullptr, nullptr) == 0 && n == sizeof(head) + sizeof(body));
        }
        for (;;) {
            char data[4096];
            WSABUF in = {sizeof(data), data};
            sockaddr_in from = {};
            int len = sizeof(from);
            if (WSARecvFrom(s, &in, 1, &n, &flags, (sockaddr*)&from, &len, nullptr, nullptr)) {
                assert(WSAGetLastError() == WSAEWOULDBLOCK);
                return std::all_of(to.begin(), to.end(), [&](uint32_t ip) { return seen[ip] >= 100; }) && ++more > 100;
            }
            const uint32_t ip = ntohl(from.sin_addr.s_addr);
            assert(n == sizeof(head) + sizeof(body) && !memcmp(data, head, 4) && data[4] == data[n - 1]);
            assert(std::find(to.begin(), to.end(), ip) != to.end() && from.sin_port == htons(1000));
            ++seen[ip];
        }
    });
}

static void play(const std::string& who) {
    const bool host = who == "host";
    WSADATA w;
    assert(WSAStartup(MAKEWORD(2, 2), &w) == 0);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);  // the engine's socket: not blocking
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
    sockaddr_in any = address(INADDR_LOOPBACK, 0);
    bind(s, (sockaddr*)&any, sizeof(any));

    HMODULE mock = LoadLibraryA("steam_mock.dll");
    assert(mock);
#define X(ret, name, args) assert(name = (ret(*) args)GetProcAddress(mock, #name));
    STEAM_API(X)
#undef X
    wait("Steam", [] { return steam_problem().empty(); });
    if (who == "third") {
        wait("an invite", [] { return steam_lobby().state >= SteamLobby::Open; });
        assert(steam_lobby().players.size() == 3 && steam_lobby().players[0].host && steam_lobby().players[1].ready && steam_lobby().players[2].me);
        wait("the host's level", [] { return steam_host_runs(); });
        talk(s, {0xF0000001});
        steam_leave_lobby();
        wait("no lobby", [] { return steam_lobby().state == SteamLobby::None; });
    } else if (host) {
        g_status.places = 3;
        steam_create_lobby();
        steam_set_pick("Riga", "HARDCORE, SURVIVAL");
        wait("the lobby", [] { return steam_lobby().state == SteamLobby::Open; });
        assert(steam_lobby().host && steam_lobby().players.size() == 1 && steam_lobby().players[0].me);
        wait("both friends", [] { auto f = steam_friends(); return f.size() == 2 && f[0].in_game && f[1].in_game; });
        steam_invite(steam_friends()[0].id);
        wait("the partner to be ready", [] { auto l = steam_lobby(); return l.players.size() == 2 && l.players[1].ready; });
        assert(steam_lobby().players[1].name == "Bourbon" && steam_friends()[0].lobby == 0);
        assert(seen("status") == "Riga" && seen("steam_player_group") == std::to_string(g_id) && seen("steam_player_group_size") == "2");
        g_show_steam = false;  // F7, SETTINGS
        wait("nothing to see", [] { return seen("status").empty() && seen("steam_player_group").empty() && seen("steam_player_group_size").empty(); });
        g_show_steam = true;
        steam_invite(steam_friends()[1].id);
        wait("the third player", [] { return steam_lobby().players.size() == 3; });
        assert(steam_lobby().players[2].name == "Khan" && steam_lobby().places == 3);
        g_status.phase = CoopPhase::Loading;
        g_status.level = "l08_market";  // the host plays alone while the lobby waits
        wait("Starting", [] { return steam_lobby().state == SteamLobby::Starting; });
        assert(steam_lobby().level.empty());
        g_status.level = "l04_riga", g_status.for_partner = true;
        g_status.phase = CoopPhase::Level;  // between the end of the load and hosting
        for (int i = 0; i < 40; ++i) { frame(); Sleep(10); }
        assert(steam_lobby().state == SteamLobby::Starting);
        g_status.host = true;
        talk(s, {0xF0000002, 0xF0000003});
        wait("the ping", [] { return steam_ping() == 60; });
        wait("the third player to leave", [] { return steam_lobby().players.size() == 2; });
        SetEvent(g_saw_third_leave);
        wait("the partner to leave", [] { return steam_lobby().players.size() == 1; });
        SetEvent(g_saw_leave);
        wait("the partner to come back", [] { return steam_lobby().players.size() == 2; });
        SetEvent(g_saw_back);
        wait("the partner to leave again", [] { return steam_lobby().players.size() == 1; });
        steam_leave_lobby();
        wait("no lobby", [] { return steam_lobby().state == SteamLobby::None; });
        wait("no group", [] { return seen("steam_player_group").empty(); });
    } else {
        wait("an invite", [] { return steam_lobby().state >= SteamLobby::Open; });
        assert(!steam_lobby().host && steam_lobby().players.size() == 2 && steam_lobby().players[0].host && !steam_lobby().players[1].ready);
        assert(steam_lobby().pick == "Riga" && steam_lobby().rules == "HARDCORE, SURVIVAL");
        steam_set_ready(true);
        wait("the level that the host loads", [] { return steam_lobby().level == "l04_riga"; });
        wait("the host's level", [] { return steam_host_runs(); });
        assert(steam_lobby().level.empty());
        talk(s, {0xF0000001});
        wait("the host to see the third one leave", [] { return told(g_saw_third_leave); });
        // the host's next invite comes while we play, so the session ends first
        g_status.phase = CoopPhase::Playing;
        const uint64_t lobby = g_id;
        g_id = 0;  // as if it was another lobby
        g_invite = lobby;
        wait("the end of the session", [] { return g_left == 1 && !steam_in_lobby(); });
        for (int i = 0; i < 40; ++i) { frame(); Sleep(10); }
        assert(g_left == 1 && !steam_in_lobby());
        SteamAPI_ISteamMatchmaking_LeaveLobby(g_match, lobby);
        wait("the host to see that", [] { return told(g_saw_leave); });
        g_status.phase = CoopPhase::Menu;
        wait("the lobby again", [] { return steam_in_lobby(); });
        wait("the host to see us again", [] { return told(g_saw_back); });
        // a lobby that is ready only after we gave up on it must not keep us in
        steam_leave_lobby();
        steam_create_lobby();
        steam_leave_lobby();
        for (int i = 0; i < 40; ++i) { SteamAPI_RunCallbacks(); frame(); Sleep(10); }
        assert(!g_id && !SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_match, 5002));
    }
    printf("%s fine\n", who.c_str());
}
}  // namespace metro_coop

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) return metro_coop::play(argv[1]), 0;
    SetEnvironmentVariableA("METRO_COOP_MOCK_NET", "30 5");
    PROCESS_INFORMATION guests[2] = {};
    for (int i = 0; i < 2; ++i) {
        SetEnvironmentVariableA("METRO_COOP_MOCK_SLOT", i ? "9" : "6");
        STARTUPINFOA si = {sizeof(si)};
        std::string cmd = std::string("\"") + argv[0] + (i ? "\" third" : "\" partner");
        assert(CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &guests[i]));
    }
    SetEnvironmentVariableA("METRO_COOP_MOCK_SLOT", "5");
    metro_coop::play("host");
    DWORD failed = 0;
    for (auto& g : guests) {
        DWORD code = 1;
        WaitForSingleObject(g.hProcess, 20000);
        GetExitCodeProcess(g.hProcess, &code);
        failed |= code;
    }
    return (int)failed;
}
