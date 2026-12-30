#pragma once
// The game's window and mouse: what it gets wrong there on its own, for one player as well as for two (display.cpp).
#include <string>

namespace metro_coop {

enum class Display { Fullscreen, Borderless, Window };
Display display_mode();
void display_set(Display want);  // from the next frame on; the game's own user.cfg keeps it

int fov();  // from side to side on a 16:9 screen, in degrees; the game's own is 80
void fov_set(int degrees);  // the game's own user.cfg keeps it

bool caps_lock();  // as the window's thread knows it: the game's input runs on any of its threads, and to Windows each has keys of its own

bool raw_mouse();
void raw_mouse_set(bool on);  // the ini keeps it

// Hooks the game's window and mouse functions. ini: path of metro_coop.ini. Any thread, and only the first call counts: from DirectInput8Create, when the
// game has a window but no picture yet, else (tests) with everything else.
void display_init(const std::string& ini);

}  // namespace metro_coop
