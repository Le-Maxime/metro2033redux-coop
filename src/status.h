#pragma once
// The contract between the engine code and the in-game UI: what the session is doing right now, short messages for the
// player, and a way to run commands. Everything here can be called from any thread.
#include <string>
#include <vector>

namespace metro_coop {

constexpr unsigned short kCoopProtocol = 11;  // raise it when two builds of the mod can't play together any more

constexpr int kDownSeconds = 30;  // so long a player lies on the ground until it is over

enum class CoopPhase {
    Menu,        // title screen or main menu, no session
    Level,       // a single-player level runs, not hosting
    Hosting,     // hosting, nobody else connected
    Connecting,  // client: waiting for the host's answer
    Loading,     // this game loads a level
    Waiting,     // the world is held until the other player is ready
    Playing,     // both players are in the level
};

struct CoopMate {         // another player whom we see
    int number = 1;       // 1 the host, 2 and more the guests
    std::string name;     // empty = not known
    float x = -1, y = -1; // where it goes in our picture, above their head: 0 to 1 from the left and from the top
};

struct CoopStatus {
    CoopPhase phase = CoopPhase::Menu;
    bool host = false;   // this game runs the server
    int players = 1;     // players in the session, us included
    int places = 2;      // and how many can be: "max_players" in the host's ini
    std::string level;   // e.g. "l04_riga"; empty in the menu
    int ping_ms = -1;    // round trip to the other player, -1 = unknown
    bool partner_paused = false;  // Waiting because the other player paused, not because of loading
    bool for_partner = false;     // the level that loads or stands still is for two ("@lobby"), and the partner is not in yet
    int difficulty = -1;   // of the level that runs: 0 easy, 1 normal, 2 hardcore, 4 ranger, 5 ranger hardcore; -1 no level
    bool survival = false; // the play style: "Survival", else "Spartan"
    bool revive = false;  // the host's rule: whom a hit would kill goes down and can be helped up. Else all go back to the checkpoint
    int down = -1;        // who lies on the ground: 0 this player, 1 another one, -1 nobody
    float down_left = 0;  // seconds until it is over
    float helped = 0;     // 0 to 1: up again
    float down_off = 0, down_turn = 0;  // the way to the partner on the ground: metres, and how far to the right of where we look (radians)
    bool down_near = false;             // near enough to help
    std::string partner;                // the other player's name; empty = not known. With more than one: who is down, else the first of them
    std::vector<CoopMate> mates;        // whose names are in our picture
};
CoopStatus coop_status();

// Short messages for the player ("Player 2 joined"). coop_notice() adds one, the UI takes them, oldest first.
void coop_notice(const std::string& text);
std::vector<std::string> coop_take_notices();

// The chat of a session. coop_say() sends a line to the partner and shows it here, coop_take_chat() gives the UI both players' lines,
// oldest first. UTF-8.
constexpr int kChatLetters = 120, kChatBytes = 3 * kChatLetters;  // as UTF-16, as UTF-8
struct ChatLine { bool own; std::string text; int from = 0; std::string name = {}; };  // from: the slot of who wrote it, and their name if known
void coop_say(const std::string& text);
std::vector<ChatLine> coop_take_chat();

// Runs ';'-separated commands like exec_on_start does, after whatever is still queued: "@host", "@join <ip>",
// "@lobby" (before the level load: phase Waiting with players = 1 from the level's start until the partner is in),
// "@nowait" (end Waiting: go on without the other player), "@tohost", "gameload <save>", "disconnect;server;map 2033\\l04_riga" (dllmain.cpp).
void coop_run(const std::string& commands);
bool coop_passing_title();  // "@pass_title" presses keys for the game right now, an open menu has to let them through

}  // namespace metro_coop
