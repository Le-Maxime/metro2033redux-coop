#pragma once
// Finds co-op games on the local network. A hosting game listens on UDP 2033 and answers broadcast questions with its
// level, player count and player name. Nothing is sent unless a player opens the join page or asks this host.
#include <cstdint>
#include <string>
#include <vector>

namespace metro_coop {

struct LanGame {
    std::string address;     // for "@join": "192.168.1.20", or "192.168.1.20:1002" if the host uses another game port
    std::string name;        // the host's player name, UTF-8
    std::string level;       // e.g. "l04_riga"
    int players = 1, places = 2;  // and for how many it is
    bool loading = false;    // the host is loading a level right now
    bool compatible = true;  // false: another version of the mod, only address is filled in
};

// player_name: what others see; empty = the name in the store, else "Host". game_port: the UDP port this game hosts on.
void lan_init(const std::string& player_name, uint16_t game_port);

// This player's name for the other one, UTF-8, at most 31 bytes; empty = not known. And a check for one that came over the network.
std::string lan_player_name();
bool lan_name_ok(const std::string& name);
bool lan_text_ok(const std::string& text, size_t bytes);  // the same for any line of text

// Hosts that answered in the last 4 s. Calling this keeps the search running (one question per second).
std::vector<LanGame> lan_games();

// The way to a host on UDP and back, in ms, asked once a second. In the game's own network code an answer waits for the next frame and the next send of both
// games, so a cable looked like 50 ms. ip as in sockaddr_in, 0 = nobody. -1 = no answer: over the internet UDP 2033 is mostly closed.
void lan_ping_to(uint32_t ip);
int lan_ping();

// This PC's address on its main network, to tell the other player. Empty without a network.
std::string lan_own_address();

}  // namespace metro_coop
