#pragma once
// Direct access to 4A engine functions (Metro 2033 Redux, Steam Next-Gen build): engine log capture + console commands.
#include <string>
#include <cstdint>

namespace metro_coop {

// Finds engine functions by pattern and hooks the engine line logger (slog) so every engine log line
// is appended to engine_log_path. Safe to call once; returns false if a pattern was not found.
bool engine_init(const std::string& engine_log_path);

// Queues one console command string; it runs on the game's window thread at its next PeekMessageA call
// (same console path the game uses for "-map"/"-server" on the command line). Any-thread safe.
bool engine_exec(const std::string& cmd);

// Keep a co-op session running while the window is unfocused (no "GAME PAUSED"); alone = also what one plays alone, for tests.
void engine_keep_active(bool alone);
void engine_set_fps_limit(uint32_t fps);  // 0 = none

// One-line diagnostics for the heartbeat: MP flag (1 = network game), net frame count, players vector size.
std::string engine_stats();
void engine_log_acts_again();  // tests: the log stops after 20000 script actions; count from 0 again

// Arm a wait for an engine log line containing text; engine_wait_log_hit() turns true once one is logged.
void engine_wait_log(const std::string& text);
bool engine_wait_log_hit();

// A "gameload" has loaded the save's level and still reads the save itself. A save the game writes when a level starts has no
// such second step.
bool engine_reads_save();
bool engine_loads();  // a map or a save, right now
// "gameload <save>" is about to run.
void engine_save_chosen(const char* save);
// Runs the engine's "gameload", also for somebody who has only played co-op.
uint64_t engine_gameload(uint64_t(__fastcall* load)(void*, const char*), void* command, const char* save);

// Level starts seen since engine_init ("loader_finish: mapstate_running"; the main menu counts as one).
int engine_level_starts();

// Host: who is dead, so that both have to go back to the last checkpoint. 0 nobody, 1 our own player, 2 the partner.
int engine_who_died();
// Host: says so on both screens. Client: whether the host has said so lately, then it is about to be gone for a while.
void engine_tell_death(int who);
bool engine_host_reloads();
// A player whom a hit would kill goes down and the other one can help. Host: the choice for its sessions. Asked by a client: the host's.
void engine_set_revive(bool on);
bool engine_revive();
// Client in a network game with its own controlled body (false once the host is gone).
bool engine_client_in_session();
// Client: the host turned us away: 1 it has no free place, 2 its next level still loads. Told once.
int engine_refused();
// Client: the host changed the level and we wait for it (engine traffic paused, process kept).
bool engine_level_following();
bool engine_loaded_ahead();  // the level that the host still loads is in, and waits at the loading screen
// Client: the host's new level is ready (consumes the signal). dllmain then runs "disconnect;@follow_done;@join".
bool engine_level_ready();
// "max_players" in the ini: 2 to 4, the host included. 4 has never been tried.
void engine_set_max_players(int n);
// This game runs the network server (it hosted; the ENet host survives story level changes).
bool engine_hosting();
bool engine_hosts_here();  // and it is the running level that is hosted

// Hooks the creation of the engine's network host. port: its local UDP port, for a second copy on the same PC; 0 = the
// engine's own, 1000.
bool engine_set_bind_port(uint16_t port);

// Queues one message on our own channel over the engine's ENet connection (sent on the net thread at its next service call).
// to: a bit for each player's slot, only for the host to say. type 1/2 = ping/pong self-check. Any-thread safe; false if the queue is full.
bool engine_msg_send(uint8_t type, const void* data, size_t len, uint32_t to = ~0u);
void engine_tick();

} // namespace metro_coop
