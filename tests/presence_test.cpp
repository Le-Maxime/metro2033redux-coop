// Self-check for what Discord and Epic Games get (src/presence.cpp), with stand-ins: a pipe of our own for Discord's app, functions of our own for Epic's library. Exit code 0 = fine.
#undef NDEBUG
#include <cassert>
#include <cstdio>

#include "../src/presence.cpp"

namespace metro_coop {
static CoopStatus g_status;
static SteamLobby g_lobby;
CoopStatus coop_status() { return g_status; }
SteamLobby steam_lobby() { return g_lobby; }
std::string ui_level_name(const std::string& id) { return id == "l01_hunter" ? "8 DAYS EARLIER" : id; }

static HANDLE g_discord;
static std::string heard(uint32_t kind) {  // the next frame at Discord's end, "" if there is none
    uint32_t head[2];
    DWORD n = 0;
    if (!PeekNamedPipe(g_discord, nullptr, 0, nullptr, &n, nullptr) || !n) return "";
    assert(ReadFile(g_discord, head, 8, &n, nullptr) && n == 8 && head[0] == kind);
    std::string json(head[1], ' ');
    assert(ReadFile(g_discord, json.data(), head[1], &n, nullptr) && n == head[1]);
    return json;
}
static void say(uint32_t kind, const std::string& json) {
    const uint32_t head[2] = {kind, (uint32_t)json.size()};
    DWORD n = 0;
    assert(WriteFile(g_discord, head, 8, &n, nullptr) && WriteFile(g_discord, json.data(), head[1], &n, nullptr));
}
static std::string step(int times = 2) {  // as if enough time had passed
    while (times--) {
        g_next_try = g_next_send = 0;
        discord_step("\\\\.\\pipe\\coop-presence-test-");
    }
    return heard(MESSAGE);
}
static bool has(const std::string& json, const char* part) { return json.find(part) != std::string::npos; }

static std::string g_epic;  // the text at Epic's end, "!" before one that was refused
static int g_epic_says = 0, g_epic_open = 0;
static void check_epic() {
    static const char* text;
    EOS_Platform_GetPresenceInterface = [](void* platform) { return platform == (void*)1 ? (void*)2 : nullptr; };
    EOS_Presence_CreatePresenceModification = [](void* presence, const EpicOptions* o, void** change) {
        assert(presence == (void*)2 && o->version == 1 && o->first == (void*)3);
        *change = (void*)4;
        return ++g_epic_open, 0;
    };
    EOS_PresenceModification_SetRawRichText = [](void* change, const EpicOptions* o) {
        assert(change == (void*)4 && o->version == 1 && strlen(text = (const char*)o->first) < 256);
        return 0;
    };
    EOS_Presence_SetPresence = [](void* presence, const EpicOptions* o, void*, void (*done)(const int*)) {
        assert(presence == (void*)2 && o->version == 1 && o->first == (void*)3 && o->second == (void*)4);
        g_epic = (g_epic_says ? "!" : "") + std::string(text);
        done(&g_epic_says);
    };
    EOS_PresenceModification_Release = [](void* change) { assert(change == (void*)4), --g_epic_open; };
    EOS_EResult_ToString = [](int) { return "EOS_InvalidAuth"; };
    const auto step = [](int times = 2) {
        g_epic = "-";
        while (times--) epic_step((void*)1, (void*)3);
        assert(!g_epic_open);
        return g_epic;
    };
    assert(step(1) == "-" && step(1) == "In the menu" && step() == "-");  // only what lasts, and only once
    g_status.phase = CoopPhase::Loading;
    assert(step() == "-");  // the old one stays while a level loads
    g_status.phase = CoopPhase::Playing;
    g_status.level = "l01_hunter";
    g_status.players = 2;
    g_epic_says = 3;
    assert(step() == "!8 Days Earlier, Co-op (2 of 2)");
    g_epic_says = 0;
    g_show_epic = false;  // F7, SETTINGS
    assert(step() == "" && step() == "-");
    g_show_epic = true;
    assert(step() == "8 Days Earlier, Co-op (2 of 2)");
    g_status = {};
}

static void check() {
    g_next_try = 0;
    discord_step("\\\\.\\pipe\\coop-presence-test-");
    assert(g_pipe == INVALID_HANDLE_VALUE);  // Discord does not run
    const auto start = [] { g_discord = CreateNamedPipeA("\\\\.\\pipe\\coop-presence-test-3", PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, 1, 65536, 65536, 0, nullptr); };
    start();
    g_next_try = 0;
    discord_step("\\\\.\\pipe\\coop-presence-test-");
    assert(heard(HELLO) == "{\"v\":1,\"client_id\":\"1586408813735444657\"}");
    assert(step().empty());  // not before Discord is ready
    say(MESSAGE, "{\"cmd\":\"DISPATCH\",\"data\":{},\"evt\":\"READY\",\"nonce\":null}");
    std::string got = step();
    assert(has(got, "\"cmd\":\"SET_ACTIVITY\"") && has(got, "\"details\":\"In the menu\",\"timestamps\"") && presence_text() == "In the menu");
    assert(step().empty());  // nothing new

    g_lobby.state = SteamLobby::Open;
    g_lobby.players.resize(1);
    assert(has(step(), "\"state\":\"Co-op lobby\",\"party\":{\"size\":[1,2]}") && presence_text() == "In the menu, Co-op lobby (1 of 2)");
    g_status.phase = CoopPhase::Loading;
    g_status.level = "l01_hunter";
    assert(step().empty() && presence_text().empty());
    g_status.phase = CoopPhase::Playing;
    g_status.players = 2;
    assert(has(step(), "\"details\":\"8 Days Earlier\",\"state\":\"Co-op\",\"party\":{\"size\":[2,2]}"));
    g_status.phase = CoopPhase::Menu;  // on the way through a reload
    assert(step(1).empty());
    g_status.phase = CoopPhase::Playing;
    assert(step().empty());
    g_lobby = {};
    g_status.phase = CoopPhase::Level;
    g_status.level = "my\\\"map";
    assert(has(step(), "\"details\":\"mymap\",\"state\":\"Single player\",\"timestamps\""));

    say(PING, "{\"n\":7}");
    discord_step("\\\\.\\pipe\\coop-presence-test-");
    assert(heard(PONG) == "{\"n\":7}");

    g_show_discord = false;  // F7, SETTINGS
    assert(step().empty() && g_pipe == INVALID_HANDLE_VALUE);
    CloseHandle(g_discord);
    start();
    assert(step().empty() && g_pipe == INVALID_HANDLE_VALUE);
    g_show_discord = true;
    discord_step("\\\\.\\pipe\\coop-presence-test-");
    assert(!heard(HELLO).empty());

    CloseHandle(g_discord);
    assert(step().empty() && g_pipe == INVALID_HANDLE_VALUE);  // Discord was closed: look for it again later
    puts("fine");
}
}  // namespace metro_coop

int main() { metro_coop::check_epic(), metro_coop::check(); }
