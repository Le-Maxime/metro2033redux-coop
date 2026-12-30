#pragma once
// Steam lobbies, invites and Steam's relayed connection for the session, through the steam_api64.dll the game itself
// loads. No IP addresses and no open ports. Everything here can be called from any thread; nothing here blocks.
#include <cstdint>
#include <string>
#include <vector>

namespace metro_coop {

struct SteamPlayer {
    uint64_t id = 0;
    std::string name;    // UTF-8
    bool me = false;
    bool host = false;
    bool ready = false;  // pressed READY; always true for the host
};

struct SteamLobby {
    enum State { None, Entering, Open, Starting, Running };
    State state = None;                // Entering: being created or joined. Starting: the host loads the level.
                                       // Running: the host's level runs, a partner in the lobby joins it by itself
    bool host = false;                 // we own it
    std::string pick;                  // what the host is going to play, for display ("Riga", "Last checkpoint: Riga")
    std::string rules;                 // and how hard ("HARDCORE, SURVIVAL"), "" = not known yet
    bool revive = false;               // the host's rule, see CoopStatus
    std::string level;                 // Starting: the one that the host loads ("l04_riga"), so that the partner's game loads it at the same time
    std::vector<SteamPlayer> players;  // the host first
    int places = 2;                    // for so many
};

struct SteamFriend {
    uint64_t id = 0;
    std::string name;     // UTF-8
    bool in_game = false; // plays Metro 2033 Redux right now
    uint64_t lobby = 0;   // in a lobby of this mod with a free place: steam_join_lobby(lobby)
    bool invited = false; // steam_invite() was called for them in this lobby
};

// Why lobbies can't be used right now, for the player ("Steam is not running"); empty = they can.
std::string steam_problem();

SteamLobby steam_lobby();
// Friends who are online: first those with a lobby to join, then those in this game, then the rest. Refreshed every
// two seconds while somebody calls this.
std::vector<SteamFriend> steam_friends();

void steam_create_lobby();                    // for friends, with CoopStatus::places
void steam_join_lobby(uint64_t lobby);        // also runs by itself when the player accepts an invite or "Join Game"
void steam_leave_lobby();                     // "@leave" does this too
void steam_set_ready(bool ready);             // partner
void steam_set_pick(const std::string& text, const std::string& rules);  // host
void steam_invite(uint64_t friend_id);        // the friend gets a normal Steam invite
void steam_invite_overlay();                  // Steam's own invite window

// For the session code (dllmain.cpp, engine.cpp, lan.cpp).
constexpr char kSteamHost[] = "240.0.0.1";    // "connect" goes to the lobby's host with this address
void steam_tick();                            // main loop: hooks Steam as soon as the game has loaded it
bool steam_in_lobby();
int steam_ping();                             // the way to the other player and back in ms, as Steam measures it; -1 = not connected
void steam_drop_packets();                   // a new network host starts: a late "disconnect" of the last session would end its first connect
bool steam_host_runs();                       // partner: the host's level runs, so join it

}  // namespace metro_coop
