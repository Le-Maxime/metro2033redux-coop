#pragma once
// The in-game co-op menu, the hint that shows its key, the "waiting" line and the short messages (ui.cpp).
#include <cstdint>
#include <string>

namespace metro_coop {

// Hooks the game's present and input functions. ini: path of metro_coop.ini (reads menu_key and join_address).
void ui_init(const std::string& ini);

// Presses a key through the engine's own key handling, so it works without the window's focus. key: the engine's key
// code, see the Key enum in ui.cpp. Used by the menu to pass the title screen, and by tests ("@key").
void ui_press_key(uint32_t key, uint32_t ms, uint32_t delay_ms = 0);
// Tests ("@mouse <x> <y>"): moves the menu's cursor to this pixel.
void ui_move_mouse(float x, float y);


// The co-op save written last: a checkpoint or a level's end ("coop_auto_save"), or the state when hosting began ("coop_session").
std::string ui_newest_save();
// Whether the game has this save, without the "2033_" in front ("coop_l04_riga.player").
bool ui_save_there(const std::string& name);
// A save is being written: the ini keeps the difficulty with it, for the menu.
void ui_rules_of_save(const char* name);

// The title the game shows for a level: "BOURBON" for "l04_riga".
std::string ui_level_name(const std::string& id);
bool ui_level_known(const std::string& id);  // one of the story's levels

// The video at the end of the story, "" until it is due. See video_hook.
std::string& ui_end_video();

}  // namespace metro_coop
