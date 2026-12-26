#pragma once
// What friends see in Discord and Steam (presence.cpp).
#include <atomic>
#include <string>

namespace metro_coop {

inline std::atomic<bool> g_show_discord = true, g_show_steam = true;  // F7, SETTINGS
void presence_init();         // shows it in Discord while Discord runs, from a thread of its own
std::string presence_text();  // one line for Steam, "" while a level loads

}  // namespace metro_coop
