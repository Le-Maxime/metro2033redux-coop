// What friends see in Discord and Steam: the level, alone or co-op, how many of two. Discord's app listens on a pipe inside
// this PC and takes JSON (github.com/discord/discord-rpc, documentation/hard-mode.md), so there is no library to ship and
// nothing for a player to set up.
#include "presence.h"

#include <windows.h>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <thread>
#include <utility>

#include "logger.h"
#include "status.h"
#include "steam.h"
#include "ui.h"

namespace metro_coop {

constexpr char kDiscordApp[] = "1586408813735444657";  // public. Its name and icon in Discord's developer portal are what Discord shows

struct Presence {
    std::string where, what;
    int players = 0, places = 2;  // 0 players = plays alone
};

static Presence presence() {
    const CoopStatus s = coop_status();
    const SteamLobby lobby = steam_lobby();
    Presence p;
    if (s.phase == CoopPhase::Loading || s.phase == CoopPhase::Connecting) return p;  // friends go on seeing what was before
    const bool session = s.phase != CoopPhase::Menu && s.phase != CoopPhase::Level, open = lobby.state >= SteamLobby::Open;
    p.where = s.level.empty() ? "In the menu" : ui_level_name(s.level);
    for (size_t i = p.where.size(); i-- > 1;)  // the game's titles are all capitals
        if (isalpha((uint8_t)p.where[i - 1])) p.where[i] = (char)tolower((uint8_t)p.where[i]);
    std::erase_if(p.where, [](char c) { return c == '"' || c == '\\' || (uint8_t)c < ' '; });  // somebody's own map can have any name
    p.what = session ? "Co-op" : open ? "Co-op lobby" : s.level.empty() ? "" : "Single player";
    p.players = session ? s.players : open ? (int)lobby.players.size() : 0;
    p.places = open ? lobby.places : s.places;
    return p;
}

std::string presence_text() {
    const Presence p = presence();
    return p.where + (p.what.empty() ? "" : ", " + p.what) + (p.players ? " (" + std::to_string(p.players) + " of " + std::to_string(p.places) + ")" : "");
}

static std::string activity() {
    static const std::string since = std::to_string(time(nullptr));
    const Presence p = presence();
    if (p.where.empty()) return "";
    return "{\"details\":\"" + p.where + "\"" + (p.what.empty() ? "" : ",\"state\":\"" + p.what + "\"") +
           (p.players ? ",\"party\":{\"size\":[" + std::to_string(p.players) + "," + std::to_string(p.places) + "]}" : "") + ",\"timestamps\":{\"start\":" + since + "}}";
}

// A frame is its kind and the length of the JSON behind it, both u32.
enum : uint32_t { HELLO, MESSAGE, GOODBYE, PING, PONG };
static HANDLE g_pipe = INVALID_HANDLE_VALUE;
static uint64_t g_next_try = 0, g_next_send = 0;

static bool send_frame(uint32_t kind, const std::string& json) {
    const uint32_t head[2] = {kind, (uint32_t)json.size()};
    const std::string m = std::string((const char*)head, 8) + json;
    DWORD n = 0;
    return WriteFile(g_pipe, m.data(), (DWORD)m.size(), &n, nullptr) && n == m.size();
}
static bool read_frame(uint32_t& kind, std::string& json) {
    const auto all = [](char* to, DWORD left) {
        for (DWORD n = 0; left; left -= n, to += n) if (!ReadFile(g_pipe, to, left, &n, nullptr) || !n) return false;
        return true;
    };
    uint32_t head[2];
    if (!all((char*)head, 8) || head[1] > 0x10000) return false;
    kind = head[0];
    json.resize(head[1]);
    return all(json.data(), head[1]);
}

static void discord_step(const std::string& pipe) {  // once a second
    static std::string shown, last;
    static bool ready = false;
    const uint64_t now = GetTickCount64();
    if (g_pipe == INVALID_HANDLE_VALUE) {
        if (!g_show_discord) g_next_try = 0;
        if (!g_show_discord || now < g_next_try) return;
        g_next_try = now + 15000;
        for (int i = 0; i < 10 && g_pipe == INVALID_HANDLE_VALUE; ++i)
            g_pipe = CreateFileA((pipe + std::to_string(i)).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (g_pipe == INVALID_HANDLE_VALUE) return;  // Discord does not run
        shown.clear();
        ready = false;
        send_frame(HELLO, "{\"v\":1,\"client_id\":\"" + std::string(kDiscordApp) + "\"}");
        return;
    }
    DWORD waiting = 0;
    bool up = g_show_discord;  // without the pipe Discord shows nothing
    while (up && (up = PeekNamedPipe(g_pipe, nullptr, 0, nullptr, &waiting, nullptr)) && waiting) {
        uint32_t kind = 0;
        std::string json;
        if (!(up = read_frame(kind, json) && kind != GOODBYE)) break;
        if (kind == PING) send_frame(PONG, json);
        if (json.find("\"evt\":\"READY\"") != std::string::npos) ready = true, LOG_INFO("discord: ready");  // the rest is about the user: not for a log
        if (json.find("\"evt\":\"ERROR\"") != std::string::npos) LOG_WARN("discord: " + json.substr(0, 300));
    }
    if (up && ready && now >= g_next_send) {
        const std::string a = activity();  // twice the same: a reload goes through the menu for a moment
        if (a == std::exchange(last, a) && !a.empty() && a != shown) {
            shown = a;
            g_next_send = now + 4000;  // Discord takes five in 20 s
            up = send_frame(MESSAGE, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(GetCurrentProcessId()) + ",\"activity\":" + a +
                                     "},\"nonce\":\"" + std::to_string(now) + "\"}");
            LOG_INFO("discord: " + a);
        }
    }
    if (up) return;
    CloseHandle(g_pipe);
    g_pipe = INVALID_HANDLE_VALUE;
    LOG_INFO("discord: gone");
}

void presence_init() {
    std::thread([] { for (;; Sleep(1000)) discord_step("\\\\.\\pipe\\discord-ipc-"); }).detach();
}

}  // namespace metro_coop
