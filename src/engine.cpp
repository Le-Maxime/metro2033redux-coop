// 4A engine access. RVAs are for metro_nextgen_patched.exe (SHA-256 097df1a2...); functions are found by pattern.
//   slog       RVA 0x65C0C0  void slog(const char* line)            - raw line logger, called by rlog (printf) at 0x65C460
//   GetConsole RVA 0x667E40  console* GetConsole()                  - global at RVA 0xFBD770
//   console->vtbl[0x40/8](console, const char* cmd)                 - execute command string (used for "-map"/"-server")
#include "engine.h"
#include "logger.h"
#include "status.h"
#include "steam.h"
#include "MinHook.h"

#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <intrin.h>
#include <share.h>
#include <mutex>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <utility>
#include <atomic>
#include <optional>

namespace metro_coop {

static FILE* g_engine_log = nullptr;
static std::mutex g_engine_log_mutex;
using slog_t = void(__fastcall*)(const char*);
static slog_t g_slog_orig = nullptr;
using get_console_t = void*(__fastcall*)();
static get_console_t g_get_console = nullptr;
using peek_t = BOOL(WINAPI*)(LPMSG, HWND, UINT, UINT, UINT);
static peek_t g_peek_orig = nullptr;
static BOOL WINAPI peek_hook(LPMSG m, HWND h, UINT a, UINT b, UINT r);
static uint16_t g_connect_port = 0;  // see host_connect_hook
static void set_connect_port(uint16_t port);
static bool install_player_slot_fix();
static void install_netframe_counter();
static bool g_minimal = false;  // `metro_coop/minimal`: automation hooks only (see engine_init)
static int holster_stray(uint8_t* e, int mode);
static int local_slot();
static void guns_received(std::vector<std::vector<uint8_t>>& out);
static uint8_t* controlled();
static void engine_watch_net_time();
void engine_watch_write(uintptr_t addr);
static void pad_command(const std::string& args);
static void aim_command(unsigned id, unsigned ms);
static bool is_player(uint8_t* e);
static LONG CALLBACK av_veh(EXCEPTION_POINTERS* e);
static std::atomic<int> g_spawn_slot{-1};      // pending body spawn (engine_tick runs it at g_spawn_at)
static std::atomic<uint64_t> g_spawn_at{0};
static std::atomic<bool> g_spawn_force{false};  // respawn: spawn even though the slot still has a (dead) actor
// Engine MP flag (RVA 0xFBDF2A). net start (RVA 0x6B7EA0): with an address arg it sets the flag and connects as a
// client; without one it becomes the network server only if this flag is already 1, else a local-only game.
// So hosting = "@mp 1" then "server" (no arg).
static uint8_t* g_mp_flag = nullptr;
static std::atomic<bool> g_host_gone{false};  // client: the host left (ENet disconnect) or changed the level
// Client: the host changed the level (change_map_cl). Until the host says its new level is ready (MSG_LEVEL), the
// ENet link stays up for our channel but engine packets are dropped both ways, so neither side applies the other
// level's state. Then dllmain runs "disconnect; @join" in this process (FINDINGS 5).
static std::atomic<bool> g_level_follow{false};
static std::atomic<bool> g_level_ready{false};
// net_core global (RVA 0xFD5020): +0 ENetHost* host (1 = local-only marker), +8 local player index, +0x18 players.
struct PlayersVec { void* array; uint16_t capacity; uint16_t size; };
static PlayersVec* g_players = nullptr;
using resize_t = bool(__fastcall*)(PlayersVec*, uint32_t);
static resize_t g_resize = nullptr;  // RVA 0x4E8B0, constructs/destroys entries
// Every game save (console "gamesave [name]" = RVA 0x53D70, checkpoints from RVA 0x519C0) is
// (*g_savemgr)->vtbl[0x110](g_savemgr, name), g_savemgr at RVA 0xFBD7A8. A save written with the MP flag set
// can't be loaded (crash RVA 0x3174B/0x3175A); one written with the flag cleared loads (FINDINGS 6). The call
// only queues the save (RVA 0x672130: name at +0x1D98, state +0x1D90 = 1); a later frame serializes it (RVA 0x6756D0),
// see serialize_hook.
using save_t = uintptr_t(__fastcall*)(void*, const char*);
static save_t g_save_orig = nullptr;
static bool g_saving = false;                        // game thread: a game save is being serialized right now
static std::atomic<bool> g_checkpoint_saved{false};  // a loadable auto_save was written while networked
// Every body a joiner had in this level, dead ones too (root + children, from @spawn_player): id -> entity, null until
// game_tick looks it up. The engine reuses ids, so the entity has to match too. The save loop (RVA 0x3CD210) leaves them out: a
// hosted save that held the body crashed on load (AV at RVA 0x108BE89). Patch: at RVA 0x3CD59C (per-entity
// "save or skip" decision, entity in rsi) a stub asks save_skip_body and jumps to the loop's next entity
// (RVA 0x3CD9AD) for body entities, else runs the two replaced instructions and continues.
static std::unordered_map<uint16_t, uint8_t*> g_bodies;  // game thread
static uint64_t g_bodies_at = 0;                         // game thread: when to look up the new ones, 0 = nothing to do
static bool __fastcall save_skip_body(uint8_t* ent) {
    // only game saves: the same loop writes the qsave a joining client loads, which must hold the body
    auto b = g_saving ? g_bodies.find(*(uint16_t*)(ent + 0x108)) : g_bodies.end();
    return b != g_bodies.end() && (!b->second || b->second == ent);
}
static void install_save_skip(uint8_t* exe) {
    uint8_t* at = exe + 0x3CD59C;
    if (memcmp(at, "\x45\x85\xE4\x0F\x84\x43\x01\x00\x00", 9) != 0) { LOG_ERROR("engine: save loop bytes differ"); return; }
    uint8_t* stub = nullptr;  // within +-2 GB of the exe for a rel32 jmp
    for (uintptr_t a = ((uintptr_t)exe - 0x100000) & ~0xFFFFull; !stub && a > (uintptr_t)exe - 0x70000000; a -= 0x10000)
        stub = (uint8_t*)VirtualAlloc((void*)a, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!stub) { LOG_ERROR("engine: no stub memory near the exe"); return; }
    uint8_t code[] = {
        0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,  // push rax rcx rdx r8 r9 r10 r11
        0x55, 0x48, 0x89, 0xE5, 0x48, 0x83, 0xE4, 0xF0, 0x48, 0x83, 0xEC, 0x20,  // push rbp; mov rbp,rsp; align; shadow
        0x48, 0x89, 0xF1,                                      // mov rcx, rsi
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,                    // mov rax, save_skip_body   (offset 28)
        0xFF, 0xD0, 0x48, 0x89, 0xEC, 0x5D, 0x84, 0xC0,        // call rax; mov rsp,rbp; pop rbp; test al,al
        0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58,  // pops (flags kept)
        0x74, 0x0E, 0xFF, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  // jz +14; jmp [0x3CD9AD]   (offset 63)
        0x45, 0x85, 0xE4, 0x75, 0x0E, 0xFF, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  // test r12d; jnz +14; jmp [0x3CD6E8] (offset 82)
        0xFF, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,        // jmp [0x3CD5A5]   (offset 96)
    };
    auto put = [&](size_t off, const void* v) { memcpy(code + off, &v, 8); };
    put(28, (const void*)&save_skip_body);
    put(63, exe + 0x3CD9AD);
    put(82, exe + 0x3CD6E8);
    put(96, exe + 0x3CD5A5);
    memcpy(stub, code, sizeof(code));
    DWORD old;
    VirtualProtect(at, 9, PAGE_EXECUTE_READWRITE, &old);
    uint8_t jmp[9] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90};
    int32_t rel = (int32_t)(stub - (at + 5));
    memcpy(jmp + 1, &rel, 4);
    memcpy(at, jmp, 9);
    VirtualProtect(at, 9, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 9);
    LOG_INFO("engine: save loop skips the joiner's body");
}
// Level change worker RVA 0x540C0 ("disconnect 1; [server 1;] map <level>"): story transitions run console
// "change_map <level>"; a host keeps its ENet session through it, and its net code then sends clients
// "change_map_cl <level>". A client that follows loads the level itself and crashed applying the level's
// .player data (AV RVA 0x3CA468, FINDINGS 5). So a client in a session skips it and counts the host as gone:
// dllmain restarts it and it joins the host's new level like after a host death.
// Session 13: instead it follows in this process (g_level_follow above); the restart is the fallback.
static void tracks_dump(bool raw);
static void key_run_remote(const std::string& args);  // "@key_press <owner id hex> <count> <index> <class rva hex> <action hex> <1|2>"
static void act_run_local(const std::string& args);  // "@act <slot code> <owner id hex> <count> <index> <class rva hex> <age ms> [1 = don't wait for the animation]"
static void act_pending_run();
static void game_tick();
static void msg_forget_peers();
using change_map_t = void(__fastcall*)(const char*);
static change_map_t g_change_map_orig = nullptr;
static void __fastcall change_map_hook(const char* level) {
    // a second call follows after the net state was reset (verified), so once rejoining, block every one
    // The MP flag is already 0 here (the client's level-change code clears it, expecting the worker to load the
    // level). The net frame (RVA 0x6BB150) only runs while it is set, so put it back: our channel must keep running.
    if (g_level_follow || (g_mp_flag && local_slot() >= 1 && g_players && g_players->size >= 2)) {
        LOG_INFO(std::string("engine: host changes level to ") + (level ? level : "?") + ", following (mp was " +
                 std::to_string(g_mp_flag ? *g_mp_flag : -1) + ")");
        g_level_follow = true;
        if (g_mp_flag) *g_mp_flag = 1;
        return;
    }
    LOG_INFO(std::string("engine: change level to ") + (level ? level : "?"));
    g_change_map_orig(level);
}
// RVA 0x3CA400 (virtual, no direct callers) replaces the controlled player *(g_level+0x38) with the one in a level's
// "<level>.player" carry-over data (chunk_player_data). A client loading the host's level after a story level
// change has no controlled entity yet and crashed on the null (AV RVA 0x3CA468); its body comes from the host.
using player_data_t = uintptr_t(__fastcall*)(void*, void*, int);
static player_data_t g_player_data_orig = nullptr;
static uintptr_t __fastcall player_data_hook(void* a, void* data, int flag) {
    uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA (g_level)
    if (lvl && !*(void**)(lvl + 0x38)) {
        LOG_INFO("engine: level player data skipped (no controlled entity)");
        return 1;
    }
    // Host on a story level change: the record creator RVA 0x6A5B90 gives the carried-over items low ids
    // (0x0..0x23: record ids < 0x100 kept, children from the low pool RVA 0x4B170), and a client joining that
    // world crashed in the qsave load (FINDINGS 5). While hosting, three patches send every record through the
    // normal allocator RVA 0x4BBE0 (ids >= 0x100, old->new pair in the remap map) and remap low parent ids too.
    struct { uint32_t rva; const char* orig; const char* patch; int n; } p[] = {
        {0x6A5DA3, "\x0F\x86\x9D\x01\x00\x00", "\x90\x90\x90\x90\x90\x90", 6},  // id < 0x100: no keep-as-is branch
        {0x6A5E23, "\x74\x0E", "\xEB\x0E", 2},                                // child: 0x4BBE0, not the low pool
        {0x6A5F8C, "\xB9\x00\x01\x00\x00", "\xB9\x00\x00\x00\x00", 5},        // parent remap from id 0, not 0x100
    };
    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
    bool patch = engine_hosting();
    for (auto& q : p) patch = patch && memcmp(exe + q.rva, q.orig, q.n) == 0;
    if (engine_hosting() && !patch) {
        LOG_INFO("engine: level player data skipped (hosting, unknown exe bytes)");
        return 1;
    }
    auto put = [&](bool on) {
        for (auto& q : p) {
            DWORD old;
            VirtualProtect(exe + q.rva, q.n, PAGE_EXECUTE_READWRITE, &old);
            memcpy(exe + q.rva, on ? q.patch : q.orig, q.n);
            VirtualProtect(exe + q.rva, q.n, old, &old);
        }
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    };
    if (patch) put(true);
    uintptr_t r = g_player_data_orig(a, data, flag);
    if (patch) {
        put(false);
        LOG_INFO("engine: level player data applied with new ids (hosting)");
    }
    return r;
}
// Serializes the world: bool f(mgr, buffer, mode), mode 0 = game save, 1 = the qsave for a joining client. Returns 0
// when it can't save right now; the engine asks again next frame. A hosted game save must be written with the MP flag
// cleared (above), but with the flag cleared the engine refuses while network events are queued (count at net_core+0x112),
// so wait for an empty queue with the flag still set: the net frame that empties it only runs with the flag. (Clearing it
// from the request on stalled l11_dry's checkpoint for 15 s and the client dropped out.)
using serialize_t = uint32_t(__fastcall*)(void*, void*, uint32_t);
static serialize_t g_serialize_orig = nullptr;
static void act_replay_make();
// A save holds the engine's timed calls (RVA 0xFC10B8: lock, entries +8, count +0x12; an entry is 24 bytes, the call at +8).
// One for a script block without a script (+0x10) crashes the save (RVA 0x7534B5): seen on the host when the partner joined
// again after both had died. Such a block is gone, so its calls are taken out with the engine's own remove (RVA 0x694200).
static int drop_dead_timers() {
    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
    uint8_t* list = exe + 0xFC10B8;
    if (memcmp(exe + 0x7534B5, "\x48\x8B\x49\x58", 4) != 0) return 0;
    uint64_t dead[16][2]; int n = 0;
    while (InterlockedCompareExchange((volatile LONG*)list, -1, 0)) YieldProcessor();
    for (int i = 0; i < *(uint16_t*)(list + 0x12) && n < 16; ++i) {
        const uint64_t* call = (const uint64_t*)(*(uint8_t**)(list + 8) + 24 * i + 8);
        if (!(call[0] >> 63) || (call[0] & 3)) continue;  // not a script block
        uint64_t script = 0;
        __try { script = *(uint64_t*)((call[0] & ~(1ull << 63)) + 0x10); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        if (!script) { dead[n][0] = call[0]; dead[n++][1] = call[1]; }
    }
    *(volatile LONG*)list = 0;
    for (int i = 0; i < n; ++i) ((uint64_t(__fastcall*)(void*, void*))(exe + 0x694200))(list, dead[i]);
    return n;
}
// A player's own inventory (vtable RVA 0xB2D218) saves one byte more, _fsm_update_mode at its end, than the inventory of
// somebody else's body (vtable RVA 0xB2CF10) loads. The joiner loads the host's body as the latter, so it read everything
// after that byte shifted by one. Often it got back in step by luck; with a crosshair spread of 0 it crashed.
using inv_save_t = uint64_t(__fastcall*)(void*, uint8_t**);
static inv_save_t g_inv_save_orig = nullptr;
static std::atomic<bool> g_join_save{false};
static uint64_t __fastcall inv_save_hook(void* inv, uint8_t** stream) {
    uint64_t r = g_inv_save_orig(inv, stream);
    if (g_join_save) --*(uint8_t**)(*(uint8_t**)(*stream + 0x90) + 8);  // the buffer's write position
    return r;
}
static uint32_t __fastcall serialize_hook(void* mgr, void* buf, uint32_t mode) {
    if (int n = drop_dead_timers()) LOG_INFO("engine: saving without " + std::to_string(n) + " timed calls of deleted scripts");
    if (mode == 1) {
        act_replay_make();
        g_join_save = true;
        uint32_t r = g_serialize_orig(mgr, buf, mode);
        g_join_save = false;
        return r;
    }
    if (mode != 0 || !g_mp_flag || !*g_mp_flag || local_slot() != 0) return g_serialize_orig(mgr, buf, mode);
    if (*(uint16_t*)((uint8_t*)g_players - 0x18 + 0x112)) return 0;
    *g_mp_flag = 0;
    g_saving = true;
    uint32_t r = g_serialize_orig(mgr, buf, mode);
    g_saving = false;
    *g_mp_flag = 1;
    LOG_INFO("engine: hosted game save serialized: " + std::to_string(r));
    return r;
}
// RVA 0x7531B0 finds the script block a save refers to; for a missing entity it stops the game, unless its last argument
// (silent) is set. A checkpoint leaves the joiner's body out (above), but not a timed script call that waits for that body,
// and such a save could not be loaded. Silent, the callers skip the reference.
using script_block_t = void*(__fastcall*)(uint16_t, void*, uint16_t, uint32_t);
static script_block_t g_script_block_orig = nullptr;
static void* __fastcall script_block_hook(uint16_t entity, void* name, uint16_t index, uint32_t silent) {
    void* block = g_script_block_orig(entity, name, index, 1);
    if (!block && !silent) LOG_INFO("engine: loading without the script call of missing entity " + std::to_string(entity));
    return block;
}
static uintptr_t __fastcall save_hook(void* mgr, const char* name) {
    uint8_t mp = g_mp_flag ? *g_mp_flag : 0;
    // A joiner's game is a copy of the host's world: its saves would replace the player's own progress with an
    // unloadable or meaningless save, so a client in a session writes none.
    if (mp && *(int32_t*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFD5028) > 0) {  // net_core local index
        LOG_INFO(std::string("engine: save '") + (name ? name : "?") + "' skipped (client)");
        return 0;
    }
    // Checkpoints while hosting go to their own slot so the player's real "auto_save" keeps their own progress
    if (mp && name && !strcmp(name, "auto_save")) name = "coop_auto_save";
    // RVA 0x672130 drops a request while +0x1D90 is busy, so only a request that gets queued clears the flag
    int busy = *(int*)((uint8_t*)mgr + 0x1D90);
    LOG_INFO(std::string("engine: save '") + (name ? name : "?") + "' mp=" + std::to_string(mp) + " state=" + std::to_string(busy));
    if (name && !strcmp(name, "coop_session")) g_checkpoint_saved = false;  // @host: new restart point
    uintptr_t r = g_save_orig(mgr, name);
    if (mp && *(int*)((uint8_t*)mgr + 0x1D90) == 1 && busy != 1 && name && !strcmp(name, "coop_auto_save"))
        g_checkpoint_saved = true;
    return r;
}
// With the MP flag on (byte at RVA 0xFBDF2A) the players live by deathmatch rules (FINDINGS 9). The checks for that
// (byte ptr [rip+disp]) read a byte that is always 0 instead, the lowest one of the constant 1.0f:
// - A player's own inventory gives every type of gun a fixed slot, swaps whatever is in that slot and can't draw a third gun.
// - Every bullet that reaches a player hurts, and cracks the gas mask. In the story chance decides about both, and on the
//   lowest difficulty more than half of the bullets miss.
// One more rule has no check of its own: the other player's body throws out an item when another one takes its slot. All ammo
// shares one slot and most guns another, so the partner's body kept one gun and one kind of ammo. What a player drops comes
// with MSG_GUNS, see guns_sync.
static void story_rules(uint8_t* exe) {
    static const struct { uint32_t disp; int tail; } check[] = {  // disp: RVA of the displacement, tail: from there to the next instruction
        {0x1E312D, 4}, {0x1E317C, 4}, {0x1E31BD, 4}, {0x1E3274, 5},                                // what a hit does to a player
        {0x1E3CF2, 4}, {0x1E3DCD, 4},                                                              // ... and to the gas mask
        {0x25CBBF, 4}, {0x25CD58, 5},                                                              // the slot for a new item
        {0x4E637E, 5}, {0x4E67F2, 5}, {0x4E69D1, 5}, {0x4E6EDD, 5}, {0x4E73F1, 5}, {0x4E8625, 4},  // the weapon keys
        {0x4E96E0, 5}, {0x4E9901, 4},                                                              // taking a gun
        {0x748B69, 4}};                                                                            // what a player drops is deleted after 10 s
    const uint32_t mp_flag = 0xFBDF2A, zero = 0xE69124, rule = 0x25C571;
    bool ok = *(uint32_t*)(exe + zero) == 0x3F800000 && memcmp(exe + rule, "\x75\x1A\x49\x8B\x3F", 5) == 0;
    for (auto& c : check) ok = ok && *(int32_t*)(exe + c.disp) == (int32_t)(mp_flag - c.disp - c.tail);
    if (!ok) { LOG_ERROR("engine: story rules: bytes differ"); return; }
    auto put = [&](uint32_t rva, const void* bytes, size_t n) {
        DWORD old;
        if (!VirtualProtect(exe + rva, n, PAGE_EXECUTE_READWRITE, &old)) return;
        memcpy(exe + rva, bytes, n);
        VirtualProtect(exe + rva, n, old, &old);
    };
    for (auto& c : check) { int32_t disp = zero - c.disp - c.tail; put(c.disp, &disp, 4); }
    put(rule, "\xEB", 1);  // jne -> jmp
}

static void install_save_hook() {
    static bool done = false;
    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
    // shortcut: fixed RVA for this exe build (checked against the gamesave handler's bytes)
    if (done || memcmp(exe + 0x53D81, "\x48\x8B\x0D", 3) != 0) return;
    void** mgr = *(void***)(exe + 0xFBD7A8);
    if (!mgr) return;
    void* fn = ((void**)*mgr)[0x110 / 8];
    done = true;  // one attempt
    install_save_skip(exe);
    if (memcmp(exe + 0x540C0, "\x40\x53\x48\x83\xEC\x20\x48\x8B\xD9", 9) == 0 &&
        MH_CreateHook(exe + 0x540C0, (LPVOID)&change_map_hook, (LPVOID*)&g_change_map_orig) == MH_OK &&
        MH_EnableHook(exe + 0x540C0) == MH_OK)
        LOG_INFO("engine: level change hook installed");
    else LOG_ERROR("engine: level change hook failed");
    if (memcmp(exe + 0x3CA400, "\x48\x8B\xC4\x55\x41\x55\x41\x56\x41\x57", 10) == 0 &&
        MH_CreateHook(exe + 0x3CA400, (LPVOID)&player_data_hook, (LPVOID*)&g_player_data_orig) == MH_OK &&
        MH_EnableHook(exe + 0x3CA400) == MH_OK)
        LOG_INFO("engine: level player data guard installed");
    else LOG_ERROR("engine: level player data guard failed");
    if (memcmp(exe + 0x6756D0, "\x40\x53\x57\x41\x57\x48\x83\xEC\x40", 9) != 0 ||
        MH_CreateHook(exe + 0x6756D0, (LPVOID)&serialize_hook, (LPVOID*)&g_serialize_orig) != MH_OK ||
        MH_EnableHook(exe + 0x6756D0) != MH_OK)
        LOG_ERROR("engine: serialize hook failed");
    if (memcmp(exe + 0x4E1FE0, "\x48\x89\x5C\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xEC\x20\x48\x8B\xF9", 18) != 0 ||
        MH_CreateHook(exe + 0x4E1FE0, (LPVOID)&inv_save_hook, (LPVOID*)&g_inv_save_orig) != MH_OK ||
        MH_EnableHook(exe + 0x4E1FE0) != MH_OK)
        LOG_ERROR("engine: inventory save hook failed");
    story_rules(exe);
    if (memcmp(exe + 0x7531B0, "\x40\x56\x57\x41\x57\xB8\x10\x11\x00\x00", 10) != 0 ||
        MH_CreateHook(exe + 0x7531B0, (LPVOID)&script_block_hook, (LPVOID*)&g_script_block_orig) != MH_OK ||
        MH_EnableHook(exe + 0x7531B0) != MH_OK)
        LOG_ERROR("engine: script block hook failed");
    bool ok = MH_CreateHook(fn, (LPVOID)&save_hook, (LPVOID*)&g_save_orig) == MH_OK && MH_EnableHook(fn) == MH_OK;
    char b[96];
    snprintf(b, sizeof(b), "engine: save hook at RVA 0x%llX %s", (unsigned long long)((uint8_t*)fn - exe), ok ? "ok" : "FAILED");
    LOG_INFO(b);
}
// After a map loads the engine waits in "mapstate_loaded_and_waiting" (game paused, so net isn't serviced) until a
// key press calls loader_finish(&g_loader) (RVA 0x69E4C0, g_loader RVA 0xFBDEA0; input callback at RVA 0x69E310).
// "@finish_load" makes that call directly.
using loader_finish_t = void(__fastcall*)(void*);
static loader_finish_t g_loader_finish = nullptr;
static void* g_loader = nullptr;
using pause_pop_t = void(__fastcall*)(void*, void**);
static pause_pop_t g_pause_pop = nullptr;  // RVA 0x664380 POP PAUSE(engine, &reason)
// Level signals: igame_level_signal(nullptr, &name_handle, nullptr, 0) (RVA 0x70EE60); name handles come from the
// string container: str_shared(*g_strc (RVA 0xFBD588), chars, len, 0) (RVA 0x656DB0).
using str_shared_t = void*(__fastcall*)(void*, const char*, uint32_t, uint64_t);
static str_shared_t g_str_shared = nullptr;
static void** g_strc = nullptr;
// Hold: both games stand still until both have loaded, so scripts and cutscenes start together (FINDINGS 4.1), and
// when one player pauses. It is a pause with our own reason on the engine's pause stack (g_loader+0x16FE0 {void** handles;
// u16 cap; u16 size}). A paused engine still runs its net frame; it only stops sending, see send_job_hook.
enum : uint8_t { RUNNING = 0, LOADING = 1, PAUSED = 2 };      // MSG_STATE payload
static std::atomic<uint8_t> g_partner{RUNNING};               // the other game's last state
static std::atomic<bool> g_partner_died{false};              // host: a script killed the client's player (MSG_DIED)
static std::atomic<bool> g_partner_here{false};               // host: a client is connected; client: always
constexpr uint32_t kFull = 0x4C4C5546;                        // host to a third player: the reason why it is disconnected
static std::atomic<bool> g_refused{false};                    // that player's side
bool engine_refused() { return g_refused.exchange(false); }
static std::atomic<uint64_t> g_expect_until{0};               // host: wait for a client that is about to (re)join
static std::atomic<uint64_t> g_lobby_until{0};                // "@lobby": a game about to host stands still for a partner until then
static std::atomic<bool> g_hold_off{false};                   // "@nowait": don't hold again before the next level
static const uint32_t kLoadLimitMs = 120000;                  // nobody waits longer than this for a level load
static std::atomic<bool> g_held{false};
static std::string g_dump_dir;                                // folder of this DLL's logs, for "@savectl"
static uint32_t* g_net_time = nullptr;                       // game clock in ms, RVA 0xFC1124
static std::atomic<uint32_t> g_hold_from{0};                  // host: a new level is not held before this game time
static void* g_hold_reason = nullptr;
static void hold(bool on) {  // game thread
    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
    if (on == g_held || !g_loader || !g_pause_pop || !g_str_shared) return;
    if (memcmp(exe + 0x664480, "\x48\x89\x5C\x24\x10\x48\x89\x74\x24\x18", 10) != 0) return;  // PUSH PAUSE, fixed RVA
    if (!g_hold_reason) g_hold_reason = g_str_shared(*g_strc, "coop", 4, 0);
    (on ? (pause_pop_t)(exe + 0x664480) : g_pause_pop)(g_loader, &g_hold_reason);
    g_held = on;
    LOG_INFO(on ? "hold: waiting for the other player" : "hold: go");
}
// Takes every pause with this reason (null = every pause but our own) off that stack. A handle is a string object, its
// characters are at +0x14.
static void unpause(const char* reason) {  // game thread
    if (!g_loader || !g_pause_pop) return;
    auto* base = (uint8_t*)g_loader;
    for (int i = *(uint16_t*)(base + 0x16FEA) - 1; i >= 0; --i) {
        void* h = (*(void***)(base + 0x16FE0))[i];
        const char* name = h ? (const char*)h + 0x14 : "?";
        if (reason ? strcmp(name, reason) != 0 : h == g_hold_reason && g_held) continue;
        LOG_INFO(std::string("engine: unpause '") + name + "'");
        g_pause_pop(g_loader, &h);
    }
}
static bool paused_by_player() {  // any pause reason but ours
    auto* st = (uint8_t*)g_loader + 0x16FE0;
    int n = g_loader ? *(uint16_t*)(st + 10) : 0;
    return n > (g_held ? 1 : 0);
}
static bool death_menu() {  // open in our game: its pause is called "ui_menu [die_in_game]". Any thread, hence the __try.
    __try {
        auto* st = (uint8_t*)g_loader + 0x16FE0;
        for (int i = g_loader ? *(uint16_t*)(st + 10) - 1 : -1; i >= 0; --i)
            if (uint8_t* h = (*(uint8_t***)st)[i]) if (strstr((const char*)h + 0x14, "die_in_game")) return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
static bool has_body() {  // our slot is linked (state 5) to the entity we control; a loading client briefly controls the map's own player
    uint8_t* e = controlled();
    int i = local_slot();
    uint8_t* p = g_players && i >= 0 && i < g_players->size ? (uint8_t*)g_players->array + i * 0x70 : nullptr;
    return e && p && ((*(uint32_t*)(p + 0x68) >> 16) & 7) == 5 && *(uint16_t*)(p + 0x64) == *(uint16_t*)(e + 0x108);
}
static int slot_state(int i) {  // 1 host starting, 2 connected, 3 has the host's level, 4 waiting for a body, 5 has one, 6 left
    if (!g_players || i < 0 || i >= (int)g_players->size) return 0;
    return *(uint32_t*)((uint8_t*)g_players->array + i * 0x70 + 0x68) >> 16 & 7;
}
static bool in_lobby() { return local_slot() < 1 && !g_partner_here && GetTickCount64() < g_lobby_until; }
static bool want_hold() {
    if (!g_mp_flag || !g_players) return false;
    // The host died or left: the world stands still until we join again or leave. Without the host our own scripts and
    // creatures would run, and they killed the player in a world that is about to be thrown away.
    if (g_host_gone) return true;
    if (g_hold_off) return false;
    if (g_net_time && (int32_t)(*g_net_time - g_hold_from) < 0) return false;
    if (in_lobby()) return true;
    if (local_slot() >= 1) return *g_mp_flag && !g_level_follow && (!has_body() || g_partner != RUNNING);
    return engine_hosting() && (g_partner_here ? g_partner != RUNNING : GetTickCount64() < g_expect_until);
}
// RVA 0x69E4C0: a loaded level starts to run. Hold it if the other player isn't there yet: the client from its first frame,
// the host after 200 ms. The level's scripts set the scene in the first frames, and a car has no position before the game
// ran: held from the first frame, l33_d6 attached the players to a car at (0, 0, 0) and they fell to their death.
static loader_finish_t g_loader_finish_orig = nullptr;
static std::atomic<bool> g_report_loaded{false};  // client: see engine_tick
static uint8_t* g_seen_actors[4] = {};   // actors seen by aim_hook
static void __fastcall loader_finish_hook(void* engine) {
    if (g_partner_here && engine_hosting()) {  // the client drops its connection and comes back with the new level
        g_partner_here = false;
        g_expect_until = GetTickCount64() + kLoadLimitMs;
    }
    g_hold_off = false;
    memset(g_seen_actors, 0, sizeof(g_seen_actors));  // the last level's are gone, also when the player pressed "any key"
    g_hold_from = local_slot() >= 1 || !g_net_time ? 0 : *g_net_time + 200;
    if (want_hold()) hold(true);
    g_loader_finish_orig(engine);
    // It took one "loader" pause off, but CONTINUE after a hosted session loads two levels: the one of the auto save the
    // engine keeps in memory, then the one in the file (it differs, we save as "coop_auto_save"). The game stayed paused.
    unpause("loader");
    g_report_loaded = local_slot() >= 1;
}
using level_signal_t = void(__fastcall*)(void*, void**, void*, uint32_t);
static level_signal_t g_level_signal = nullptr;
using net_start_t = uint64_t(__fastcall*)(void*, const char*);
static net_start_t g_net_start = nullptr;  // RVA 0x6B7EA0 (this, address or nullptr)
// link_actor(net_player*, u16 entity id) (RVA 0x6B89F0): set_actor_id (RVA 0x4C330: +0x64 = id, drops +0x58 handle)
// and slot state |= 0x50000. The server's player spawner (RVA 0x6F6210) calls it after spawning a player entity,
// but only when net_core+8 == 0 (server), so a single-player level never links its actor to slot 0.
using link_actor_t = void(__fastcall*)(void*, uint16_t);
static link_actor_t g_link_actor = nullptr;
using actor_of_t = void***(__fastcall*)(void*, int);
static actor_of_t g_actor_of = nullptr;  // RVA 0x6B93F0: resolves +0x64 via g_server into the +0x58 handle, returns &+0x58

// "@wait_log <text>": dllmain's command runner arms this and waits until an engine log line contains <text>.
static std::mutex g_wait_mutex;
static std::string g_wait_text;
static std::atomic<bool> g_wait_hit{false};
void engine_wait_log(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_wait_mutex);
    g_wait_text = text;
    g_wait_hit = false;
}
bool engine_wait_log_hit() { return g_wait_hit; }
bool engine_reads_save() {
    uint8_t* mgr = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD7A8);
    return mgr && *(uint32_t*)(mgr + 0x1D90) >= 5;  // 5 to 7: reading, 1 to 4: writing
}

// Count of "loader_finish: mapstate_running" lines = level starts since injection (the main menu is one too).
static std::atomic<int> g_level_starts{0};
int engine_level_starts() { return g_level_starts; }
static std::mutex g_status_mtx;
static std::string g_level_name;                  // e.g. "l04_riga"; empty = the menu (g_status_mtx)
static std::vector<std::string> g_notices;        // for the UI (g_status_mtx)
static std::atomic<bool> g_level_running{false};  // the last level load has finished
static std::atomic<int> g_ping_ms{-1};            // last ping -> pong time
static std::atomic<uint64_t> g_ping_at{0};
static void level_loading(const char* path) {     // path = "2033\l04_riga\level"
    std::string p(path);
    size_t a = p.find('\\'), b = a == std::string::npos ? a : p.find('\\', a + 1);
    std::lock_guard<std::mutex> lk(g_status_mtx);
    g_level_name = b == std::string::npos ? "" : p.substr(a + 1, b - a - 1);
    if (g_level_name == "000") g_level_name.clear();  // the main menu
    g_level_running = false;
}

// Name of an entity (+0x110 -> string object, chars at +0x14); "?" if unreadable. Diagnostics only.
static const char* entity_name(uint8_t* e) {
    __try {
        uint8_t* n = e ? *(uint8_t**)(e + 0x110) : nullptr;
        return n ? (const char*)n + 0x14 : "?";
    } __except (EXCEPTION_EXECUTE_HANDLER) { return "?"; }
}

// Reads a u32 that may be unmapped; false if it faults. Diagnostics only.
static bool safe_u32(const void* p, uint32_t* out) {
    __try { *out = *(const uint32_t*)p; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// A living creature or player (its friend-or-foe check, vtbl+0x318, is RVA 0x220CF0): the id of its current enemy, FFFF for
// none, -1 for anything else. Diagnostics only.
static int unit_enemy(uint8_t* e) {
    __try {
        if ((*(uint8_t***)e)[0x318 / 8] != (uint8_t*)GetModuleHandleA(nullptr) + 0x220CF0 || *(float*)(e + 0x308) <= 0) return -1;
        void** h = *(void***)(*(uint8_t**)(e + 0xA38) + 0xA60);
        return h && *h ? *(uint16_t*)((uint8_t*)*h + 0x68) : 0xFFFF;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// How many script triggers wait for the player to use this entity: the cast to a usable object (RVA 0x1F6970) + 0x3BA
static int use_listeners(uint8_t* e) {
    __try {
        uint8_t* u = ((uint8_t*(__fastcall*)(void*))((uint8_t*)GetModuleHandleA(nullptr) + 0x1F6970))(e + 0xA0);
        return u ? *(uint16_t*)(u + 0x3BA) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// g_server's entity with this id (table *(g_server+0x10), 16-byte entries, entity at +8, count u16 at +0x1A), or null
static uint8_t* entity_by_id(unsigned id) {
    uint8_t* server = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD850);  // shortcut: fixed RVA
    for (int i = 0; server && i < *(uint16_t*)(server + 0x1A); ++i) {
        uint8_t* x = *(uint8_t**)(*(uint8_t**)(server + 0x10) + i * 16 + 8);
        if (x && *(uint16_t*)(x + 0x108) == id) return x;
    }
    return nullptr;
}
static uint8_t* controlled() {
    uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA (as @goto)
    return lvl ? *(uint8_t**)(lvl + 0x38) : nullptr;
}
static int local_slot() { return g_players ? *(int32_t*)((uint8_t*)g_players - 0x18 + 8) : -1; }

static void act_log_clear();
static void blocks_dump(const std::string& text);
static int g_track_id = -1;
static std::atomic<bool> g_client_world{false};  // the current level was loaded to join a host
static void __fastcall slog_hook(const char* s) {
    if (const char* m = s ? strstr(s, "loading content\\maps\\") : nullptr) level_loading(m + 21);
    if (s && strstr(s, "creating main scene")) {  // a map or save load, before its entities exist
        act_log_clear();
        g_client_world = g_mp_flag && *g_mp_flag && local_slot() != 0;
    }
    if (s && strstr(s, "loader_finish: mapstate_running")) {
        ++g_level_starts;
        g_level_running = true;
        g_bodies.clear();  // new level: old bodies gone
    }
    if (s && !g_wait_hit) {
        std::lock_guard<std::mutex> lock(g_wait_mutex);
        if (!g_wait_text.empty() && strstr(s, g_wait_text.c_str())) g_wait_hit = true;
    }
    if (g_engine_log && s) {
        std::lock_guard<std::mutex> lock(g_engine_log_mutex);
        // Collapse repeats: after @link_actor the weapon UI update (RVA 0x526AA0) logs "!No ammo item..." every frame
        // (~4000 lines/s), which made engine.log huge and slow.
        static std::string last;
        static unsigned repeats = 0;
        if (last == s) { ++repeats; g_slog_orig(s); return; }
        if (repeats) fprintf(g_engine_log, "    (previous line repeated %u more times)\n", repeats);
        last = s;
        repeats = 0;
        SYSTEMTIME t;
        GetLocalTime(&t);
        fprintf(g_engine_log, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        fputs(s, g_engine_log);
        fputc('\n', g_engine_log);
        fflush(g_engine_log);
    }
    g_slog_orig(s);
}

// First match of "48 8B ? ?" ('?' = wildcard byte) in the executable sections of metro.exe.
static std::optional<uintptr_t> find(const char* sig) {
    std::vector<int> pat;  // -1 = wildcard
    for (const char* p = sig; *p;) {
        if (*p == ' ') { ++p; continue; }
        if (*p == '?') { pat.push_back(-1); while (*p == '?') ++p; continue; }
        pat.push_back((int)strtoul(p, (char**)&p, 16));
    }
    auto* base = (uint8_t*)GetModuleHandleA(nullptr);
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) || sec->Misc.VirtualSize < pat.size()) continue;
        uint8_t* p = base + sec->VirtualAddress;
        for (size_t i = 0, n = sec->Misc.VirtualSize - pat.size(); i <= n; ++i) {
            size_t j = 0;
            while (j < pat.size() && (pat[j] < 0 || p[i + j] == pat[j])) ++j;
            if (j == pat.size()) return (uintptr_t)(p + i);
        }
    }
    return std::nullopt;
}

bool engine_init(const std::string& engine_log_path) {
    auto slog = find("40 53 B8 ? ? ? ? E8 ? ? ? ? 48 2B E0 0F B6 01 45 33 C0");
    auto gc = find("48 83 EC 28 48 8B 05 ? ? ? ? 48 85 C0 0F 85 ? ? ? ? 48 89 5C 24 38 48 89 74 24 40 48 89 7C 24 20 "
                   "E8 ? ? ? ? 48 8B C8 48 8B F8 FF 80 00 01 00 00 FF 15 ? ? ? ? 48 8B 4F 38 BA 28 21 00 00");
    if (gc) g_get_console = (get_console_t)*gc;
    if (auto mp = find("48 85 ED 74 0A B0 01 88 05 ? ? ? ? EB 07 0F B6 05"))  // mov [rip+disp], al at +7
        g_mp_flag = (uint8_t*)(*mp + 13 + *(int32_t*)(*mp + 9));
    LOG_INFO(std::string("engine: mp flag ") + (g_mp_flag ? "found" : "NOT FOUND"));
    if (auto lf = find("85 C0 74 1E 48 8B 03 48 8B CB FF 50 18 85 C0 74 11 48 8D 0D ? ? ? ? 48 83 C4 20 5B E9")) {
        g_loader = (void*)(*lf + 24 + *(int32_t*)(*lf + 20));                       // lea rcx,[rip+disp]
        g_loader_finish = (loader_finish_t)(*lf + 34 + *(int32_t*)(*lf + 30));     // jmp rel32
    }
    LOG_INFO(std::string("engine: loader_finish ") + (g_loader_finish ? "found" : "NOT FOUND"));
    if (auto pp = find("48 89 5C 24 08 57 48 83 EC 20 48 8B 02 48 8B D9 33 C9 48 8B FA 48 85 C0 48 8D 50 14 48 0F 44 D1"))
        g_pause_pop = (pause_pop_t)*pp;
    if (auto sc = find("48 8B 0D ? ? ? ? 48 8D 15 ? ? ? ? 45 33 C9 48 89 7C 24 40 41 B8 07 00 00 00 E8")) {
        g_strc = (void**)(*sc + 7 + *(int32_t*)(*sc + 3));
        g_str_shared = (str_shared_t)(*sc + 33 + *(int32_t*)(*sc + 29));
    }
    if (auto ls = find("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 30 48 8B 35 ? ? ? ? "
                       "41 8B E9 4D 8B F0 48 8B FA FF 15"))
        g_level_signal = (level_signal_t)*ls;
    LOG_INFO(std::string("engine: level signal ") + (g_level_signal && g_str_shared ? "found" : "NOT FOUND"));
    if (auto ns = find("48 89 4C 24 08 55 48 81 EC A0 01 00 00 48 83 3D ? ? ? ? 00 48 8B EA"))
        g_net_start = (net_start_t)*ns;
    LOG_INFO(std::string("engine: slog ") + (slog ? "found" : "NOT FOUND") + ", GetConsole " + (gc ? "found" : "NOT FOUND"));
    if (!slog) return false;

    g_dump_dir = engine_log_path.substr(0, engine_log_path.find_last_of("\\/") + 1);
    g_engine_log = _fsopen(engine_log_path.c_str(), "w", _SH_DENYNO);  // shared so tests can read it live
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) return false;
    if (MH_CreateHook((LPVOID)*slog, (LPVOID)&slog_hook, (LPVOID*)&g_slog_orig) != MH_OK ||
        MH_EnableHook((LPVOID)*slog) != MH_OK) {
        LOG_ERROR("engine: slog hook failed");
        return false;
    }
    if (g_loader_finish && (MH_CreateHook((LPVOID)g_loader_finish, (LPVOID)&loader_finish_hook, (LPVOID*)&g_loader_finish_orig) != MH_OK ||
                            MH_EnableHook((LPVOID)g_loader_finish) != MH_OK))
        LOG_ERROR("engine: loader_finish hook failed");
    LOG_INFO("engine: engine log -> " + engine_log_path + (g_engine_log ? "" : " (OPEN FAILED)"));
    ((slog_t)*slog)("metro_coop: slog hook self-test");  // must show up as the first engine.log line

    // Diagnostics: file `metro_coop/minimal` in the game folder keeps only the automation hooks (engine log, main-thread
    // console, pad, keep-active) and skips every game-logic hook, for single-player baselines (session 14).
    if (GetFileAttributesA("metro_coop/minimal") != INVALID_FILE_ATTRIBUTES) {
        g_minimal = true;
        LOG_INFO("engine: MINIMAL mode (metro_coop/minimal): game-logic hooks not installed");
    } else {
        install_player_slot_fix();
        install_netframe_counter();
    }

    LPVOID peek = (LPVOID)GetProcAddress(GetModuleHandleA("user32.dll"), "PeekMessageA");
    if (MH_CreateHook(peek, (LPVOID)&peek_hook, (LPVOID*)&g_peek_orig) != MH_OK || MH_EnableHook(peek) != MH_OK) {
        LOG_ERROR("engine: PeekMessageA hook failed - console commands disabled");
        g_peek_orig = nullptr;
    }
    return gc.has_value();
}

// Console commands must run on the game's window/main thread (calling from our thread crashed inside "server 1").
// They are queued here and drained from the game's own PeekMessageA calls on the thread that owns the game window.
static std::mutex g_cmd_mutex;
static std::vector<std::string> g_cmd_queue;
static std::atomic<bool> g_cmd_pending{false};
static HWND g_game_hwnd = nullptr;
static DWORD game_window_thread() {
    struct Ctx { DWORD tid = 0; HWND h = nullptr; } ctx;
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        DWORD pid; DWORD tid = GetWindowThreadProcessId(h, &pid);
        char cls[32];
        if (pid == GetCurrentProcessId() && GetClassNameA(h, cls, sizeof(cls)) && !strcmp(cls, "_uengine_")) {
            ((Ctx*)l)->tid = tid; ((Ctx*)l)->h = h; return FALSE;
        }
        return TRUE;
    }, (LPARAM)&ctx);
    g_game_hwnd = ctx.h;
    return ctx.tid;
}

// The game pauses ("GAME PAUSED", game clock RVA 0xFC1124 stops) when its window loses focus. In a network game that
// freezes the engine's send timer, so nothing is ever sent. With keep_active we swallow the deactivation messages.
static bool g_keep_active = false;
static WNDPROC g_wndproc_orig = nullptr;
static LRESULT CALLBACK wndproc_hook(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if ((msg == WM_ACTIVATEAPP && !w) || (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) || msg == WM_KILLFOCUS)
        return 0;
    return CallWindowProcA(g_wndproc_orig, h, msg, w, l);
}
// The pause comes from polling GetForegroundWindow (the only focus API metro.exe imports), so the message filter
// above isn't enough: report our game window as foreground too.
using gfw_t = HWND(WINAPI*)();
static gfw_t g_gfw_orig = nullptr;
// Only metro.exe's own focus check gets the fake answer: other modules in the process (DirectInput decides from the
// real foreground window whether it may hold the mouse) must see the truth, or after Alt-Tab the game kept the mouse
// (cursor hidden, clicks swallowed; owner report 2026-11-13).
static HWND WINAPI gfw_hook() {
    static HMODULE exe = GetModuleHandleA(nullptr);
    HMODULE from = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)_ReturnAddress(), &from);
    if (from == exe) return g_game_hwnd ? g_game_hwnd : g_gfw_orig();
    static HMODULE logged[8] = {};  // diagnostics: once per other module that asks
    int k = 0;
    while (k < 8 && logged[k] && logged[k] != from) ++k;
    if (from && k < 8 && !logged[k]) {
        logged[k] = from;
        char n[MAX_PATH] = "?";
        GetModuleFileNameA(from, n, MAX_PATH);
        LOG_INFO(std::string("engine: GetForegroundWindow called from ") + n + " (real answer)");
    }
    return g_gfw_orig();
}
// While one of its menus is open the game pulls the mouse back into its window (RVA 0x534F40, 0x535550). It thinks it
// always has the focus, so after Alt-Tab the mouse was trapped there.
static BOOL(WINAPI* g_set_cursor_orig)(int, int) = nullptr;
static BOOL WINAPI set_cursor_hook(int x, int y) {
    return (g_gfw_orig ? g_gfw_orig() : GetForegroundWindow()) == g_game_hwnd ? g_set_cursor_orig(x, y) : TRUE;
}

void engine_keep_active() {
    g_keep_active = true;
    LPVOID gfw = (LPVOID)GetProcAddress(GetModuleHandleA("user32.dll"), "GetForegroundWindow");
    if (MH_CreateHook(gfw, (LPVOID)&gfw_hook, (LPVOID*)&g_gfw_orig) != MH_OK || MH_EnableHook(gfw) != MH_OK)
        LOG_ERROR("engine: GetForegroundWindow hook failed");
    LPVOID scp = (LPVOID)GetProcAddress(GetModuleHandleA("user32.dll"), "SetCursorPos");
    if (MH_CreateHook(scp, (LPVOID)&set_cursor_hook, (LPVOID*)&g_set_cursor_orig) != MH_OK || MH_EnableHook(scp) != MH_OK)
        LOG_ERROR("engine: SetCursorPos hook failed");
}

// Client: ride along when the host's body rides something (l03_chase handcar). In single player the level script
// attaches 'player' to the handcar (parent handle +0x118, target = parent entity + 0xA0, so its +0x68 is the parent's
// id +0x108; RVA 0x6DD360). Both sides see the host's body with that parent. The joiner's body gets no parent, and
// attaching it did not move it (its controller keeps its own position), so we move it ourselves. Not while the
// client's own script has attached its body (after l03's vision it does, onto the host's spot): forcing both crashed
// the client (AV RVA 0x79CA22, 2026-11-13). shortcut: the client keeps its place beside the host and can't walk around on
// the vehicle; upgrade: find how the single-player player is carried (drezina code, "vs_start_drezina").
static uint8_t* parent_of(uint8_t* e) {
    void** ph = *(void***)(e + 0x118);
    return ph && *ph ? (uint8_t*)*ph - 0xA0 : nullptr;
}
// The engine's attach, RVA 0x6DD360 (entity, &out handle, &parent handle, &flags), with no parent.
static bool detach(uint8_t* e) {
    uint8_t* fn = (uint8_t*)GetModuleHandleA(nullptr) + 0x6DD360;
    if (fn[0] != 0x40 || fn[3] != 0x56) return false;
    void *out = nullptr, *none = nullptr;
    uint8_t flags = 0;
    ((void*(__fastcall*)(void*, void**, void**, uint8_t*))fn)(e, &out, &none, &flags);
    return true;
}
// Client: the host's body, else null.
static uint8_t* host_body() {
    if (local_slot() < 1 || g_players->size < 2) return nullptr;
    return entity_by_id(*(uint16_t*)((uint8_t*)g_players->array + 0x64));
}
// Client: the host's last footsteps, one point per 1.2 m walked. A spot the host stood on is free floor, so that is
// where our body goes when it has to join the host (new body, F8, too far behind). While the host hasn't walked yet, sits or
// rides, that is its own spot: anywhere else we may stand in a wall, or in the picture of a scene. Players don't push each
// other, and partner_hide_update keeps the other body out of our view.
static float g_steps[3][3] = {};  // [0] = newest
static int g_steps_n = 0;
static void track_host() {
    uint8_t* h = host_body();
    if (!h) { g_steps_n = 0; return; }
    float* p = (float*)(h + 0xF0);
    float d2 = 0;
    if (g_steps_n) for (int i = 0; i < 3; ++i) d2 += (p[i] - g_steps[0][i]) * (p[i] - g_steps[0][i]);
    if (g_steps_n && d2 < 1.44f) return;
    if (d2 > 25) g_steps_n = 0;  // teleported or a new level: the old steps are elsewhere
    memmove(g_steps[1], g_steps[0], sizeof(g_steps[0]) * 2);
    memcpy(g_steps[0], p, 12);
    if (g_steps_n < 3) ++g_steps_n;
}
static void go_to_host() {
    uint8_t *h = host_body(), *e = controlled();
    if (!h || !e || h == e) return;
    float* p = (float*)(h + 0xF0);
    alignas(16) float m[16];
    memcpy(m, h + 0xC0, sizeof(m));  // face the same way as the host
    m[3] = m[7] = m[11] = 0; m[15] = 1;
    int k = 0;
    for (; k < g_steps_n; ++k) {
        float dx = g_steps[k][0] - p[0], dz = g_steps[k][2] - p[2];
        if (dx * dx + dz * dz > 1 && dx * dx + dz * dz < 16) break;
    }
    bool step = k < g_steps_n && !parent_of(h);
    memcpy(m + 12, step ? g_steps[k] : p, 12);
    using set_xform_t = void(__fastcall*)(void*, float*, int);
    (*(set_xform_t**)e)[0x190 / 8](e, m, 0);
    char b[128];
    snprintf(b, sizeof(b), "engine: to host: (%.1f,%.1f,%.1f), %s", m[12], m[13], m[14], step ? "its footsteps" : "its spot");
    LOG_INFO(b);
}
static int player_cam(bool* exclusive);
static void to_axes(const uint8_t* vehicle, const float* point, float* out) {  // world point -> the vehicle's own axes
    const float* m = (const float*)(vehicle + 0xC0);  // rows right, up, forward, position
    for (int i = 0; i < 3; ++i)
        out[i] = (point[0] - m[12]) * m[4 * i] + (point[1] - m[13]) * m[4 * i + 1] + (point[2] - m[14]) * m[4 * i + 2];
}

static void ride_follow() {
    static uint8_t* ride = nullptr;  // parent we follow
    static float off[3] = {}, start[3] = {};  // off: our place in the vehicle's own axes, so that it turns with it
    static bool moving = false;      // the parent left its start spot (l04's bar seat only sways ~0.2 m; pinning our
                                     // body to it was the "client can't move in Riga" bug)
    static uint64_t next_check = 0;
    uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA (as @goto)
    uint8_t* me = lvl ? *(uint8_t**)(lvl + 0x38) : nullptr;
    if (!me) { ride = nullptr; return; }
    bool boards = false;
    uint8_t* host = nullptr;
    if (g_players && g_players->size >= 2 && *(int32_t*)((uint8_t*)g_players - 0x18 + 8) >= 1)
        host = entity_by_id(*(uint16_t*)((uint8_t*)g_players->array + 0x64));
    if (GetTickCount64() >= next_check) {
        next_check = GetTickCount64() + 250;
        uint8_t* hp = host && host != me ? parent_of(host) : nullptr;
        // The client's own script may attach our body to the same vehicle on the host's exact spot (l03 after the
        // vision). Two bodies on one spot show the host's gun inside our view ("two weapons"). Detach ours (attach
        // to no parent) and put it 0.9 m to the host's side; the follow below then carries it. Not in a scene (the camera
        // is attached too, l04's bar seat): there both play the one Artyom. The camera follows the body a frame later,
        // hence two checks in a row.
        static int shared = 0;
        bool excl;
        shared = hp && parent_of(me) == hp && player_cam(&excl) != 5 ? shared + 1 : 0;
        if (shared >= 2) {
            float dx = *(float*)(me + 0xF0) - *(float*)(host + 0xF0), dz = *(float*)(me + 0xF8) - *(float*)(host + 0xF8);
            if (dx * dx + dz * dz < 0.36f && detach(me)) {
                alignas(16) float m[16];
                memcpy(m, me + 0xC0, sizeof(m));
                m[12] = *(float*)(host + 0xF0) + *(float*)(host + 0xC0) * 0.9f;  // host's right row (+0xC0)
                m[13] = *(float*)(host + 0xF4);
                m[14] = *(float*)(host + 0xF8) + *(float*)(host + 0xC8) * 0.9f;
                using set_xform_t = void(__fastcall*)(void*, float*, int);
                (*(set_xform_t**)me)[0x190 / 8](me, m, 0);
                LOG_INFO("engine: ride: moved our body off the host's spot");
            }
        }
        if (!hp || parent_of(me)) hp = nullptr;
        // only near the host: a scripted teleport (l03's vision) puts our body far away, and following then drags it back
        if (hp) {
            float dx = *(float*)(me + 0xF0) - *(float*)(host + 0xF0), dz = *(float*)(me + 0xF8) - *(float*)(host + 0xF8);
            if (dx * dx + dz * dz > 25) hp = nullptr;
        }
        if (hp != ride) {
            ride = hp;
            moving = false;
            if (ride) {
                memcpy(start, ride + 0xF0, sizeof(start));
                to_axes(ride, (float*)(me + 0xF0), off);
            }
            LOG_INFO(std::string("engine: ride ") + (ride ? entity_name(ride + 0xA0) : "off"));
        }
        // On board is next to the host: whoever joined during the ride sits on the host's spot (both guns in one view) or
        // would float along outside. Not in a scene, as above.
        if (ride && moving && player_cam(&excl) != 5) {
            float seat[3];
            to_axes(ride, (float*)(host + 0xF0), seat);
            float dx = off[0] - seat[0], dz = off[2] - seat[2], d2 = dx * dx + dz * dz;
            if (d2 < 0.36f || d2 > 1.7f) {
                for (int i = 0; i < 3; ++i) seat[i] = *(float*)(host + 0xF0 + 4 * i) + (i == 1 ? 0 : *(float*)(host + 0xC0 + 4 * i) * 0.9f);
                to_axes(ride, seat, off);
                boards = true;
                LOG_INFO("engine: ride: on board next to the host");
            }
        }
    }
    if (!ride) return;
    if (!moving) {
        float dx = *(float*)(ride + 0xF0) - start[0], dz = *(float*)(ride + 0xF8) - start[2];
        if (dx * dx + dz * dz < 1) return;
        moving = true;
        LOG_INFO("engine: ride moves, following");
    }
    alignas(16) float m[16];
    memcpy(m, me + 0xC0, sizeof(m));
    const float* axes = (const float*)(ride + 0xC0);
    for (int i = 0; i < 3; ++i) m[12 + i] = axes[12 + i] + off[0] * axes[i] + off[1] * axes[4 + i] + off[2] * axes[8 + i];
    // a jump of more than 5 m since our last set is a script teleport: stop following (re-checked every 250 ms)
    {
        float dx = *(float*)(me + 0xF0) - m[12], dz = *(float*)(me + 0xF8) - m[14];
        if (!boards && dx * dx + dz * dz > 25) { ride = nullptr; LOG_INFO("engine: ride off (teleported)"); return; }
    }
    using set_xform_t = void(__fastcall*)(void*, float*, int);
    (*(set_xform_t**)me)[0x190 / 8](me, m, 0);
}

// Diagnostics (session 14, `@hook_item`): log an item's virtual calls, only for the registered items, capped.
// Six-argument pass-through: extra stack slots are harmless when the original takes fewer.
static uint8_t* g_probe_items[8] = {};
static int g_probe_items_n = 0;
// item interface slots 0-5; weapon entity slots 6-7 (HUD hand-over check / hand-over in the shared draw RVA 0x2A0260)
static const int k_item_probe_offs[8] = {0xD0, 0xD8, 0xE8, 0x178, 0x180, 0x240, 0x1348, 0x1300};
using item_virt_t = uint64_t(__fastcall*)(uint8_t*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
static item_virt_t g_item_probe_orig[8] = {};
template <int I>
static uint64_t __fastcall item_probe_hook(uint8_t* self, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    static int logged = 0;
    if (I == 0 && g_probe_items_n >= 2 && self == g_probe_items[0]) {
        // the shared draw RVA 0x2A0260 (item = self, entity = self - 0x430) skips the HUD hand-over when: item+0x630
        // handle set, item+0x88 null, entity vtbl+0xED0 != 0, no parent (entity+0x118), byte *(entity+0x1B8)+0x11B2 == 0,
        // or parent != controlled entity + 0xA0. Log them all before the draw.
        uint8_t* en = self - 0x430;
        uint8_t** h630 = *(uint8_t***)(self + 0x630);
        uint8_t** ph = *(uint8_t***)(en + 0x118);
        uint8_t* p1b8 = *(uint8_t**)(en + 0x1B8);
        uint8_t* ctl = controlled();
        int ed0 = ((int(__fastcall*)(uint8_t*))(*(void***)en)[0xED0 / 8])(en);
        char buf[200];
        snprintf(buf, sizeof(buf), "draw checks: en=%s h630=%p/%p i88=%p ed0=%d parent=%p 11B2=%d ctl+A0=%p match=%d",
                 en == g_probe_items[1] ? "ok" : "MISMATCH", h630, h630 ? *h630 : nullptr, *(void**)(self + 0x88), ed0,
                 ph ? *ph : nullptr, p1b8 ? p1b8[0x11B2] : -1, ctl ? ctl + 0xA0 : nullptr, ph && ctl && *ph == ctl + 0xA0);
        LOG_INFO(buf);
    }
    uint64_t r = g_item_probe_orig[I](self, a, b, c, d, e);
    for (int k = 0; k < g_probe_items_n; ++k)
        if (self == g_probe_items[k] && logged < 300) {
            ++logged;
            char buf[144];
            snprintf(buf, sizeof(buf), "item probe +0x%X obj%d a2=%llX a3=%llX ret=%llX caller RVA 0x%llX", k_item_probe_offs[I], k,
                     (unsigned long long)a, (unsigned long long)b, (unsigned long long)(r & 0xFFFFFFFF),
                     (unsigned long long)((uintptr_t)_ReturnAddress() - (uintptr_t)GetModuleHandleA(nullptr)));
            LOG_INFO(buf);
        }
    return r;
}
static void install_item_probes(void** vt, int from, int to) {
    static const LPVOID hooks[8] = {(LPVOID)&item_probe_hook<0>, (LPVOID)&item_probe_hook<1>, (LPVOID)&item_probe_hook<2>,
                                    (LPVOID)&item_probe_hook<3>, (LPVOID)&item_probe_hook<4>, (LPVOID)&item_probe_hook<5>,
                                    (LPVOID)&item_probe_hook<6>, (LPVOID)&item_probe_hook<7>};
    static LPVOID targets[8] = {};  // one trampoline per slot: only the first item class's functions get hooked
    for (int i = from; i < to; ++i) {
        LPVOID t = vt[k_item_probe_offs[i] / 8];
        if (!targets[i]) {
            if (MH_CreateHook(t, hooks[i], (LPVOID*)&g_item_probe_orig[i]) == MH_OK && MH_EnableHook(t) == MH_OK) targets[i] = t;
        } else if (targets[i] != t) {
            LOG_WARN("engine: hook_item: slot +0x" + std::to_string(k_item_probe_offs[i]) + " differs for this class, not logged");
        }
    }
}

static BOOL WINAPI peek_hook(LPMSG m, HWND h, UINT a, UINT b, UINT r) {
    static DWORD main_tid = 0;
    if (g_keep_active && !g_wndproc_orig) {
        if (!main_tid) main_tid = game_window_thread();
        if (g_game_hwnd && GetCurrentThreadId() == main_tid) {
            g_wndproc_orig = (WNDPROC)SetWindowLongPtrA(g_game_hwnd, GWLP_WNDPROC, (LONG_PTR)&wndproc_hook);
            // the window usually started unfocused, so the game already saw a deactivation: replay an activation
            CallWindowProcA(g_wndproc_orig, g_game_hwnd, WM_ACTIVATEAPP, TRUE, 0);
            CallWindowProcA(g_wndproc_orig, g_game_hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
            CallWindowProcA(g_wndproc_orig, g_game_hwnd, WM_SETFOCUS, 0, 0);
            LOG_INFO("engine: keep_active window hook installed");
        }
    }
    if (g_players) {
        if (!main_tid) main_tid = game_window_thread();
        if (GetCurrentThreadId() == main_tid) game_tick();
    }
    if (g_players && g_players->size >= 2) {
        if (!main_tid) main_tid = game_window_thread();
        if (GetCurrentThreadId() == main_tid) {
            // A client that has no body yet gets the host's level change in a single call, and the engine clears the flag
            // after it (see change_map_hook): "level ready" would never arrive.
            if (g_level_follow && g_mp_flag) *g_mp_flag = 1;
            track_host(), ride_follow();
        }
    }
    if (g_cmd_pending) {
        if (!main_tid) main_tid = game_window_thread();
        if (GetCurrentThreadId() == main_tid) {
            std::vector<std::string> cmds;
            { std::lock_guard<std::mutex> lock(g_cmd_mutex); cmds.swap(g_cmd_queue); g_cmd_pending = false; }
            using exec_t = void(__fastcall*)(void*, const char*);
            for (auto& c : cmds) {
                // A "disconnect" while the loader thread works (RVA 0xFBDFC0: 1 = a map, 4 = a save) frees what that thread
                // uses: heap crash at RVA 0x65856A. At 2 = "press any key" the next map would never load. So it waits here,
                // with everything behind it, until the level that loads is in and running.
                const int loader = *(int*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBDFC0);  // shortcut: fixed RVA
                if (c == "disconnect" && (loader == 1 || loader == 4 || loader == 2)) {
                    if (loader == 2 && g_loader_finish) g_loader_finish(g_loader);
                    std::lock_guard<std::mutex> lock(g_cmd_mutex);
                    g_cmd_queue.insert(g_cmd_queue.begin(), std::make_move_iterator(&c), std::make_move_iterator(cmds.data() + cmds.size()));
                    g_cmd_pending = true;
                    break;
                }
                if (c.rfind("@mp ", 0) == 0) {  // our pseudo-command: set the engine's MP flag (see g_mp_flag)
                    if (g_mp_flag) *g_mp_flag = (uint8_t)atoi(c.c_str() + 4);
                    LOG_INFO("engine: mp flag = " + std::to_string(g_mp_flag ? *g_mp_flag : -1));
                    continue;
                }
                if (c == "@watch_net_time") {  // diagnostics: who writes the net send clock?
                    engine_watch_net_time();
                    continue;
                }
                if (c.rfind("@watch ", 0) == 0) {  // diagnostics: "@watch <rva hex>" = hardware write-watch
                    engine_watch_write((uintptr_t)GetModuleHandleA(nullptr) + strtoull(c.c_str() + 7, nullptr, 16));
                    continue;
                }
                if (c.rfind("@signal ", 0) == 0) {  // raise a level signal (MetroDeveloper binds "mp_respawn" to key B)
                    std::string name = c.substr(8);
                    // signal() dereferences g_level (RVA 0xFBD820, read at +0x1A in it); no level -> crash
                    void* level = g_level_signal ? *(void**)((uint8_t*)g_level_signal + 0x21 + *(int32_t*)((uint8_t*)g_level_signal + 0x1D)) : nullptr;
                    if (!level) LOG_WARN("engine: signal '" + name + "' skipped (no level)");
                    else if (g_str_shared) {
                        void* h = g_str_shared(*g_strc, name.c_str(), (uint32_t)name.size(), 0);
                        LOG_INFO("engine: signal '" + name + "'");
                        g_level_signal(nullptr, &h, nullptr, 0);
                    }
                    continue;
                }
                if (c.rfind("@pad ", 0) == 0) { pad_command(c.substr(5)); continue; }
                if (c.rfind("@title ", 0) == 0) {  // rename this instance's window (runs on the window thread)
                    static std::string title;
                    title = c.substr(7);
                    EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM) -> BOOL {
                        if (IsWindowVisible(w) && !GetParent(w)) SetWindowTextA(w, title.c_str());
                        return TRUE;
                    }, 0);
                    continue;
                }
                if (c.rfind("@place ", 0) == 0) {
                    // "@place left|right": windowed only. left = left edge of its monitor; right = just right of the
                    // "Metro Redux [host]" window when that runs on this PC (else the monitor's right edge). Next to
                    // the host instead of the monitor edge because the game is not DPI aware: with display scaling
                    // it sees a 2560 px monitor as 1920 px wide.
                    static bool right;
                    right = c.substr(7) == "right";
                    EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM) -> BOOL {
                        if (!IsWindowVisible(w) || GetParent(w) || !(GetWindowLongA(w, GWL_STYLE) & WS_CAPTION)) return TRUE;
                        if (IsIconic(w)) ShowWindow(w, SW_SHOWNOACTIVATE);  // unfocused copies start minimized
                        MONITORINFO mi{sizeof(mi)};
                        GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi);
                        RECT r, h;
                        GetWindowRect(w, &r);
                        int x = mi.rcWork.left - 7;  // visible edge at the monitor edge (7 px invisible border)
                        HWND host = right ? FindWindowA(nullptr, "Metro Redux [host]") : nullptr;
                        if (host && host != w && GetWindowRect(host, &h)) x = h.right - 14;  // 2 x 7 px invisible border
                        else if (right) x = mi.rcWork.right - (r.right - r.left);
                        SetWindowPos(w, nullptr, x, mi.rcWork.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                        return TRUE;
                    }, 0);
                    continue;
                }
                if (c.rfind("@aim ", 0) == 0) {
                    unsigned id = 0xFFFF, ms = 3000;  // "@aim <id hex|s<slot>> [ms]"
                    int slot = -1;
                    if (c[5] == 's') {
                        sscanf_s(c.c_str() + 6, "%d %u", &slot, &ms);
                        if (g_players && slot >= 0 && slot < g_players->size)
                            id = *(uint16_t*)((uint8_t*)g_players->array + slot * 0x70 + 0x64);
                    } else sscanf_s(c.c_str() + 5, "%x %u", &id, &ms);
                    aim_command(id, ms);
                    continue;
                }
                if (c.rfind("@watch_slot ", 0) == 0) {  // diagnostics: who assigns an actor id to net player <idx>?
                    int i = atoi(c.c_str() + 12);
                    if (g_players && i < g_players->size)
                        engine_watch_write((uintptr_t)g_players->array + i * 0x70 + 0x64);
                    continue;
                }
                if (c.rfind("@players ", 0) == 0) {  // experiment: resize net_core.players with the engine's resize
                    if (g_players && g_resize) {
                        LOG_INFO("engine: players " + std::to_string(g_players->size) + " -> " + c.substr(9));
                        g_resize(g_players, (uint32_t)atoi(c.c_str() + 9));
                    }
                    continue;
                }
                if (c == "@level_ready") {  // host, after re-hosting a new level: tell clients to rejoin now
                    engine_msg_send(4 /* MSG_LEVEL */, "", 0);
                    LOG_INFO("engine: level ready sent");
                    continue;
                }
                if (c == "@bye") {  // host, before it leaves: clients leave too, instead of restarting to join again
                    if (engine_hosting()) engine_msg_send(8 /* MSG_BYE */, "", 0);
                    continue;
                }
                if (c == "@follow_done") {  // client, right after its "disconnect": engine traffic flows again
                    g_level_follow = false;
                    g_host_gone = false;  // our own disconnect may have looked like the host leaving
                    hold(false);
                    g_partner_here = false;  // and it gives us no ENet event: without this the next "@lobby" would not hold
                    g_partner = RUNNING;
                    g_expect_until = 0;
                    msg_forget_peers();
                    continue;
                }
                if (c == "@net_host") {
                    // Experiment: turn an already-loaded single-player level (which has the player actor; MP-mode loads
                    // don't spawn one) into a network server without unloading it. net start (RVA 0x6B7EA0) returns
                    // early while net_core.host is set (1 = local-only marker), so clear it, set the MP flag, call it
                    // with no address -> server, player slot 0.
                    if (g_net_start && g_players && g_mp_flag) {
                        void** host = (void**)((uint8_t*)g_players - 0x18);
                        LOG_INFO("engine: net_host (net_core.host was " + std::to_string((uintptr_t)*host) + ")");
                        if ((uintptr_t)*host == 1) *host = nullptr;
                        *g_mp_flag = 1;
                        uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA
                        void* ctl_before = lvl ? *(void**)(lvl + 0x38) : nullptr;
                        g_net_start(nullptr, nullptr);
                        // It adds a second slot 0 behind ours. Drop it at once: a partner who is already knocking comes in
                        // with the next frame and would get the slot after it.
                        if (g_resize) g_resize(g_players, 1);
                        // Link slot 0 to the SP player in the same frame: with the MP flag set, the controlled entity
                        // *(g_level+0x38) goes null until slot 0 has an actor, and l19_defence crashed at RVA 0x361292
                        // (reads it every frame) before a separate "@link_actor" ran (verified 13:53).
                        if (ctl_before && g_link_actor && g_players->size > 0)
                            g_link_actor((uint8_t*)g_players->array, *(uint16_t*)((uint8_t*)ctl_before + 0xA0 + 0x68));
                        char b2[96];
                        snprintf(b2, sizeof(b2), "engine: net_host ctl %p -> %p", ctl_before, lvl ? *(void**)(lvl + 0x38) : nullptr);
                        LOG_INFO(b2);
                        // note: slot 0's actor link (+0x58 handle / +0x64 id) is empty (0xFFFF) both before and after,
                        // even in plain SP - the SP actor is not tied to a net_player (verified 05:05).
                    }
                    continue;
                }
                if (c.rfind("@link_actor", 0) == 0) {
                    // "@link_actor [slot] [id hex]": tie net player <slot> (default 0) to an actor. Without an id it
                    // uses the single-player actor *(g_level+0x38) (RVA 0xFBD820): handles point at entity+0xA0 and
                    // the entity id is a u16 at +0x68 from there (see player lookup RVA 0x6B78F0).
                    int slot = 0; unsigned id = 0xFFFF;
                    sscanf(c.c_str() + 11, "%d %x", &slot, &id);
                    uint8_t* level = g_level_signal ? *(uint8_t**)((uint8_t*)g_level_signal + 0x21 + *(int32_t*)((uint8_t*)g_level_signal + 0x1D)) : nullptr;
                    uint8_t* player = level ? *(uint8_t**)(level + 0x38) : nullptr;
                    if (!player) player = g_seen_actors[0];  // first actor seen by the aim hook
                    if (id == 0xFFFF && player) id = *(uint16_t*)(player + 0xA0 + 0x68);
                    char buf[200];
                    snprintf(buf, sizeof(buf), "engine: link_actor slot %d id 0x%X (level %p player %p)", slot, id, level, player);
                    LOG_INFO(buf);
                    if (g_link_actor && g_players && slot < g_players->size && id != 0xFFFF) {
                        uint8_t* s = (uint8_t*)g_players->array + slot * 0x70;
                        g_link_actor(s, (uint16_t)id);
                        // check: does the id resolve back to the same actor? (handles point at entity+0xA0)
                        void** h = g_actor_of ? *g_actor_of(s, 1) : nullptr;
                        // entity name: handle at +0x110, chars at +0x14 ("no empty slot for player [%s]" in RVA 0x6B04C0)
                        snprintf(buf, sizeof(buf), "engine: link_actor check: resolves to %p '%s'/'%s' (want %p '%s')",
                                 h && *h ? *h : nullptr, h && *h ? entity_name((uint8_t*)*h) : "",
                                 h && *h ? entity_name((uint8_t*)*h - 0xA0) : "", player, entity_name(player));
                        LOG_INFO(buf);
                    }
                    continue;
                }
                if (c.rfind("@spawn_player", 0) == 0 || c.rfind("@spawn ", 0) == 0) {
                    // "@spawn <id hex>" (server only): same path for any entity, with is_player=0 and slot -1 like
                    // the engine's "spawn N copies" (RVA 0x6951C0, call at RVA 0x69547D).
                    // "@spawn_player [slot]" (server only): spawn a copy of the SP player for net player <slot>
                    // (default 1) the way the engine's player spawner (RVA 0x6F6210) does it: build clone id triples
                    // {src id, new id, parent} with RVA 0x6A9A80, then queue a reliable spawn event with RVA 0x6BA940
                    // (is_player=1: links the slot to the new root id right away; the event is executed locally by
                    // RVA 0x6B2490 and replicated to clients).
                    // shortcut: fixed RVAs for one exe build (SHA-256 097df1a2...), checked by prologue bytes.
                    int slot = 1;
                    unsigned src_id = 0xFFFF;
                    bool is_player = c[6] == '_';
                    if (is_player) sscanf(c.c_str() + 13, "%d", &slot);
                    else { sscanf(c.c_str() + 7, "%x", &src_id); slot = -1; }
                    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
                    uint8_t* player = is_player ? g_seen_actors[0] : entity_by_id(src_id);
                    void* server = *(void**)(exe + 0xFBD850);
                    bool ok = exe[0x6A9A80] == 0x66 && exe[0x6BA940] == 0x48 && exe[0x6BA941] == 0x8B;
                    char buf[200];
                    snprintf(buf, sizeof(buf), "engine: spawn_player slot %d from %p '%s' (server %p, players %d, ok %d)",
                             slot, player, entity_name(player), server, g_players ? g_players->size : -1, ok);
                    LOG_INFO(buf);
                    if (is_player && c.find(" force") == std::string::npos && g_players && slot < g_players->size &&
                        *(uint16_t*)((uint8_t*)g_players->array + slot * 0x70 + 0x64) != 0xFFFF) {
                        LOG_INFO("engine: spawn_player skipped, slot already has an actor");
                    } else if (ok && player && server && g_players && (!is_player || slot < g_players->size)) {
                        struct { void* data; uint16_t cap; uint16_t size; } list{};
                        void* src = *(void**)(player + 0xA0);  // entity's handle object
                        void* none = nullptr;
                        using triples_t = void(__fastcall*)(void*, void**, void*, uint16_t);
                        using spawn_ev_t = void(__fastcall*)(void*, uint8_t, void*, void**, void**, void**, int, int, int,
                                                             uint8_t, int, void*, void*);
                        ((triples_t)(exe + 0x6A9A80))(server, &src, &list, 0xFFFF);
                        uint16_t n = list.size;
                        uint16_t root = n ? ((uint16_t*)list.data)[(n - 1) * 3 + 1] : 0xFFFF;
                        for (uint16_t i = 0; is_player && i < n; ++i) g_bodies[((uint16_t*)list.data)[i * 3 + 1]] = nullptr;
                        g_bodies_at = GetTickCount64() + 3000;  // they exist once the host has run its own spawn event
                        snprintf(buf, sizeof(buf), "engine: spawn_player %u entities, root new id 0x%X", n, root);
                        LOG_INFO(buf);
                        std::string names = "engine: spawn_player sources:";  // diagnostics (FINDINGS 3.1)
                        for (uint16_t i = 0; i < n; ++i) {
                            uint16_t sid = ((uint16_t*)list.data)[i * 3];
                            uint8_t* se = entity_by_id(sid);
                            snprintf(buf, sizeof(buf), " %X:%s", sid, se ? entity_name(se + 0xA0) : "-");
                            names += buf;
                        }
                        LOG_INFO(names);
                        // arg7 (event word5 bit 0): script spawners (e.g. RVA 0x4F7050) pass 1, the player spawn 0
                        if (n) ((spawn_ev_t)(exe + 0x6BA940))(nullptr, 0, &list, &src, &none, &none, !is_player, is_player, slot,
                                                             0, 0, nullptr, nullptr);
                        // shortcut: list.data leaks (a few bytes per spawn); the engine frees it with its own allocator.
                    }
                    continue;
                }
                if (c.rfind("@dump", 0) == 0) {
                    // "@dump [name filter | net | use | units | near <metres from the camera>]": log id, name, position of g_server's entities (table *(g_server+0x10),
                    // 16-byte entries with the entity at +8, count u16 at +0x1A; walked like the save job RVA 0x3CD210)
                    std::string filter = c.size() > 6 ? c.substr(6) : "";
                    uint8_t* server = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD850);  // shortcut: fixed RVA
                    int n = server ? *(uint16_t*)(server + 0x1A) : 0, shown = 0;
                    float near_r = filter.rfind("near ", 0) == 0 ? (float)atof(filter.c_str() + 5) : 0;
                    const float* cam = (float*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFC1170);
                    for (int i = 0; i < n && shown < (near_r ? 1000 : 64); ++i) {
                        uint8_t* e = *(uint8_t**)(*(uint8_t**)(server + 0x10) + i * 16 + 8);
                        const char* name = e ? entity_name(e + 0xA0) : "?";
                        if (!e) continue;
                        if (near_r) {
                            float* p = (float*)(e + 0xF0), x = p[0] - cam[0], y = p[1] - cam[1], z = p[2] - cam[2];
                            if (x * x + y * y + z * z > near_r * near_r) continue;
                        } else if (filter == "net") {  // only the networked entities (net_core+0x168, see ctl_str)
                            uint8_t* nc = g_players ? (uint8_t*)g_players - 0x18 : nullptr;
                            bool in = false;
                            for (int k = 0; nc && k < *(uint16_t*)(nc + 0x172) && !in; ++k)
                                in = *(uint16_t*)(*(uint8_t**)(nc + 0x168) + k * 16) == *(uint16_t*)(e + 0x108);
                            if (!in) continue;
                        } else if (filter == "use") {  // only what a script waits for the player to use
                            if (!use_listeners(e)) continue;
                        } else if (filter == "units") {  // living creatures, awake ones only
                            if (!e[0x321] || unit_enemy(e) < 0 || (*(uint32_t*)(e + 0x10C) & 0x40)) continue;
                        } else if (!filter.empty() && !strstr(name, filter.c_str())) continue;
                        char buf[200];
                        // f = flags +0x10C (8 = networked, 0x20/0x204 checked by make-relevant RVA 0x747F60);
                        // b6/b7 = bytes written by the activate/deactivate update RVA 0x6D6DA0
                        // h = health float at +0x308 (loader RVA 0x21C130 reads "health" there; meaningful for
                        // entities of that class only)
                        // fwd = x/z of the matrix forward row (+0xE0), shows a door's rotation
                        // p = parent id: handle at +0x118 (attach/detach RVA 0x6DD360), id u16 at handle target +0x68
                        void** ph = *(void***)(e + 0x118);
                        unsigned pid = ph && *ph ? *(uint16_t*)((uint8_t*)*ph + 0x68) : 0xFFFF;
                        snprintf(buf, sizeof(buf), "engine: dump %X '%s' (%.2f,%.2f,%.2f) fwd=(%.2f,%.2f) f=%X b6=%u b7=%u h=%.3f p=%X",
                                 *(uint16_t*)(e + 0x108), name, *(float*)(e + 0xF0), *(float*)(e + 0xF4),
                                 *(float*)(e + 0xF8), *(float*)(e + 0xE0), *(float*)(e + 0xE8), *(uint32_t*)(e + 0x10C),
                                 e[0xB6], e[0xB7], *(float*)(e + 0x308), pid);
                        if (filter == "units") snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), " team=%u enemy=%X", e[0x321], unit_enemy(e));
                        LOG_INFO(buf);
                        ++shown;
                    }
                    LOG_INFO("engine: dump done, " + std::to_string(n) + " entities, " + std::to_string(shown) + " shown");
                    continue;
                }
                if (c.rfind("@use ", 0) == 0) {  // "@use <id hex>": our player uses this entity, as with the use key
                    // RVA 0x6B0F90(net_core, user, target, 2 = begin + end, 0): a client sends it to the host, the host
                    // queues it for both. Handles: entity+0xA0. "@use <id> <op>": 0 = take (derived)
                    unsigned id = 0xFFFF, op = 2;
                    sscanf_s(c.c_str() + 5, "%x %x", &id, &op);
                    uint8_t *exe = (uint8_t*)GetModuleHandleA(nullptr), *e = entity_by_id(id);
                    LOG_INFO("engine: use " + c.substr(5) + (e ? " '" + std::string(entity_name(e + 0xA0)) + "'" : " (no such entity)"));
                    if (e && controlled())
                        ((uint64_t(__fastcall*)(void*, void*, void*, uint32_t, uint8_t))(exe + 0x6B0F90))(exe + 0xFD5020, controlled() + 0xA0, e + 0xA0, op, 0);
                    continue;
                }
                if (c.rfind("@holster_stray ", 0) == 0) {  // "@holster_stray <id hex|ctl> [mode]" (see holster_stray)
                    uint8_t* e = c.compare(15, 3, "ctl") == 0 ? controlled() : entity_by_id(strtoul(c.c_str() + 15, nullptr, 16));
                    size_t sp = c.find(' ', 15);
                    holster_stray(e, sp == std::string::npos ? 0 : atoi(c.c_str() + sp + 1));
                    continue;
                }
                if (c.rfind("@hook_item ", 0) == 0) {
                    // "@hook_item <id hex>": log calls of this item's virtuals (draw +0xD0/+0xD8, holster +0xE8,
                    // +0x178/+0x180, hide +0x240) with time and caller (FINDINGS 9, weapon switch)
                    uint8_t* e = entity_by_id(strtoul(c.c_str() + 11, nullptr, 16));
                    using cast_t = uint8_t*(__fastcall*)(uint8_t*);
                    uint8_t* item = e ? ((cast_t)(*(void***)e)[0x6F0 / 8])(e) : nullptr;
                    if (!item || g_probe_items_n >= 7) { LOG_WARN("engine: hook_item: no item"); continue; }
                    g_probe_items[g_probe_items_n++] = item;  // objN: even N = item interface, odd N = its entity
                    g_probe_items[g_probe_items_n++] = e;
                    void** vt = *(void***)item;
                    uintptr_t base = (uintptr_t)GetModuleHandleA(nullptr);
                    install_item_probes(vt, 0, 6);
                    install_item_probes(*(void***)e, 6, 8);
                    char b[128];
                    snprintf(b, sizeof(b), "engine: hook_item %X item=%p vt RVA %llX draw RVA %llX", *(uint16_t*)(e + 0x108), item,
                             (unsigned long long)((uintptr_t)vt - base), (unsigned long long)((uintptr_t)vt[0xD0 / 8] - base));
                    LOG_INFO(b);
                    continue;
                }
                if (c.rfind("@resolve_links ", 0) == 0) {
                    // "@resolve_links <id hex|ctl>": run the engine's lazy link resolver (RVA 0x34B50, link* -> 1 if
                    // resolved) on the player's six entity links (+0x1740.. hands, knife, torch, heap, timer,
                    // timer_2033). A cloned body has null handles there (FINDINGS 9).
                    uint8_t* e = c.compare(15, 3, "ctl") == 0 ? controlled() : entity_by_id(strtoul(c.c_str() + 15, nullptr, 16));
                    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
                    if (!e || exe[0x34B50] != 0x40 || exe[0x34B56] != 0x48) { LOG_WARN("engine: resolve_links: no entity / bad build"); continue; }
                    using resolve_t = char(__fastcall*)(uint8_t*);
                    std::string out = "engine: resolve_links " + std::to_string(*(uint16_t*)(e + 0x108)) + ":";
                    for (unsigned off = 0x1740; off <= 0x1790; off += 0x10)
                        out += ((resolve_t)(exe + 0x34B50))(e + off) ? " 1" : " 0";
                    LOG_INFO(out);
                    continue;
                }
                if (c.rfind("@links ", 0) == 0) {  // diagnostics: "@links <id hex>": entity ids behind the player's
                    // hands/knife/torch/heap/timer links (+0x1740.., loader RVA 0x1DB3D0), for base e and e+0xA0
                    unsigned id = 0;
                    sscanf(c.c_str() + 7, "%x", &id);
                    uint8_t* e = entity_by_id(id);
                    for (int base = 0; e && base <= 0xA0; base += 0xA0) {
                        std::string out = "engine: links " + std::to_string(id) + " base+" + std::to_string(base) + ":";
                        for (unsigned off = 0x1740; off <= 0x17A0; off += 0x10) {
                            uint32_t lo, hi, t_lo, t_hi, idw = 0;
                            char b[32] = " ?";
                            if (safe_u32(e + base + off, &lo) && safe_u32(e + base + off + 4, &hi)) {
                                uint8_t* ph = (uint8_t*)(((uint64_t)hi << 32) | lo);
                                if (!ph) snprintf(b, sizeof(b), " null");
                                else if (safe_u32(ph, &t_lo) && safe_u32(ph + 4, &t_hi)) {
                                    uint8_t* t = (uint8_t*)(((uint64_t)t_hi << 32) | t_lo);
                                    snprintf(b, sizeof(b), t && safe_u32(t + 0x68, &idw) ? " %X" : " t0", idw & 0xFFFF);
                                }
                            }
                            out += b;
                            if (safe_u32(e + base + off + 8, &idw)) {  // link: {handle*, u16 id, bool valid}
                                snprintf(b, sizeof(b), "[%X/%u]", idw & 0xFFFF, (idw >> 16) & 0xFF);
                                out += b;
                            }
                        }
                        LOG_INFO(out);
                    }
                    continue;
                }
                if (c.rfind("@inv ", 0) == 0) {
                    // "@inv <id hex>": the body's inventory (*(e+0xB70)): state byte at +8 (low 5 bits = active slot,
                    // 0x20 = gas mask; applied by RVA 0x25DB20). Items as the slot getter RVA 0x25C740 walks them:
                    // owner = *(*(inv+0x28)+8), handles at owner+0x150 (count u16 +0x15A) -> entity+0xA0; item
                    // interface = entity vtbl+0x6F0, slot byte at item+0xAA, item vtbl+0x48 = usable.
                    uint8_t* e = c.compare(5, 3, "ctl") == 0 ? controlled() : entity_by_id(strtoul(c.c_str() + 5, nullptr, 16));
                    uint8_t* inv = e ? *(uint8_t**)(e + 0xB70) : nullptr;
                    if (!inv) { LOG_WARN("engine: inv: no entity/inventory"); continue; }
                    uint8_t* owner = *(uint8_t**)(*(uint8_t**)(inv + 0x28) + 8);
                    std::string out = "engine: inv state=" + std::to_string(inv[8]) + ":";
                    for (int k = 0; owner && k < *(uint16_t*)(owner + 0x15A); ++k) {
                        uint8_t* t = **(uint8_t***)(*(uint8_t**)(owner + 0x150) + k * 8);
                        if (!t) continue;
                        uint8_t* it_e = t - 0xA0;
                        using vf_t = uint8_t*(__fastcall*)(void*);
                        uint8_t* item = ((vf_t)(*(void***)it_e)[0x6F0 / 8])(it_e);
                        char b[112];
                        snprintf(b, sizeof(b), " %X'%s'f%X", *(uint16_t*)(it_e + 0x108), entity_name(t), *(uint32_t*)(it_e + 0x10C));
                        out += b;
                        if (item) {
                            snprintf(b, sizeof(b), "=s%u", item[0xAA]);
                            out += b;
                        }
                    }
                    LOG_INFO(out);
                    continue;
                }
                if (c.rfind("@invst ", 0) == 0) {
                    // diagnostics: "@invst <id hex|ctl>": single-player inventory state stack (FINDINGS 9): up to 3
                    // states of 0x1E0 bytes at inv+0x100, count u16 at inv+0x6A0; state u16 +0 = weapon index (0..3 ->
                    // slot 1/2/16/6, else 22 = none, RVA 0x4EBE00); plus inv+0x8A8/0x8A9 and the vtbl+0x300 state byte
                    uint8_t* e = c.compare(7, 3, "ctl") == 0 ? controlled() : entity_by_id(strtoul(c.c_str() + 7, nullptr, 16));
                    uint8_t* inv = e ? *(uint8_t**)(e + 0xB70) : nullptr;
                    if (!inv) { LOG_WARN("engine: invst: no entity/inventory"); continue; }
                    uint8_t st = 0;
                    using get_t = void(__fastcall*)(void*, uint8_t*);
                    ((get_t)(*(void***)inv)[0x300 / 8])(inv, &st);
                    uintptr_t vt = (uintptr_t)*(void**)inv - (uintptr_t)GetModuleHandleA(nullptr);
                    char b[160];
                    snprintf(b, sizeof(b), "engine: invst vt=%llX st=%X 8A8=%X 8A9=%X 6B0=%X 6B2=%X n=%u:", (unsigned long long)vt, st,
                             inv[0x8A8], inv[0x8A9], *(uint16_t*)(inv + 0x6B0), inv[0x6B2], *(uint16_t*)(inv + 0x6A0));
                    std::string out = b;
                    for (int k = 0; vt == 0xB2D218 && k < 3; ++k) {
                        uint8_t* s = inv + 0x100 + k * 0x1E0;
                        snprintf(b, sizeof(b), " [w%X f%02X%02X%02X %02X%02X%02X%02X%02X%02X%02X]", *(uint16_t*)s, s[0x18], s[0x19],
                                 s[0x1A], s[0x1B], s[0x1C], s[0x1D], s[0x1E], s[0x1F], s[0x20], s[0x21]);
                        out += b;
                        out += "{";  // raw bytes 0..0x21 (session 14: select RVA 0x4EB890 branches on +2 and +0x18..+0x21)
                        for (int j = 0; j < 0x22; ++j) { snprintf(b, sizeof(b), "%02X", s[j]); out += b; }
                        out += "}";
                    }
                    LOG_INFO(out);
                    continue;
                }
                if (c.rfind("@ids ", 0) == 0) {  // diagnostics: "@ids <from hex> <to hex>": existing entities in an id range
                    unsigned lo = 0, hi = 0;
                    sscanf(c.c_str() + 5, "%x %x", &lo, &hi);
                    std::string out = "engine: ids";
                    for (unsigned id = lo; id <= hi && id < 0xFFFF; ++id)
                        if (uint8_t* x = entity_by_id(id)) {
                            char b[96];
                            snprintf(b, sizeof(b), " %X'%s'f%X", id, entity_name(x + 0xA0), *(uint32_t*)(x + 0x10C));
                            out += b;
                        }
                    LOG_INFO(out);
                    continue;
                }
                if (c.rfind("@health ", 0) == 0) {  // tests: "@health <v>" sets our own body's health float (+0x308)
                    // not a dead one's: the engine cannot bring a player back to life (crash at RVA 0x2F13D7)
                    if (uint8_t* e = controlled(); e && *(float*)(e + 0x308) > 0) *(float*)(e + 0x308) = (float)atof(c.c_str() + 8);
                    LOG_INFO("engine: " + c.substr(1));
                    continue;
                }
                if (c.rfind("@detach ", 0) == 0) {  // diagnostics: "@detach <id hex>"
                    uint8_t* x = entity_by_id(strtoul(c.c_str() + 8, nullptr, 16));
                    if (x && detach(x)) LOG_INFO(std::string("engine: detach ") + entity_name(x + 0xA0));
                    continue;
                }
                if (c.rfind("@select ", 0) == 0) {
                    // "@select <id hex> <state hex>": apply an inventory state byte to the body (inventory vtbl+0x2F8 =
                    // RVA 0x25DB20: low 5 bits = slot to draw, 0x20 = gas mask; holsters the old slot's item, draws
                    // the new one and notifies the weapon controller)
                    unsigned id = 0, st = 0;
                    sscanf(c.c_str() + 8, "%x %x", &id, &st);
                    uint8_t* x = entity_by_id(id);
                    uint8_t* inv = x ? *(uint8_t**)(x + 0xB70) : nullptr;
                    if (!inv) { LOG_WARN("engine: select: no inventory"); continue; }
                    uint8_t b8 = (uint8_t)st, was = inv[8];
                    using apply_t = void(__fastcall*)(void*, uint8_t*);
                    ((apply_t)(*(void***)inv)[0x2F8 / 8])(inv, &b8);
                    char b[96];
                    snprintf(b, sizeof(b), "engine: select %X state %X -> %X (apply %p)", id, was, inv[8], (*(void***)inv)[0x2F8 / 8]);
                    LOG_INFO(b);
                    continue;
                }
                if (c.rfind("@refs ", 0) == 0) {
                    // "@refs <id hex> [len hex]": diagnostics. Scan the entity's first len bytes for references to
                    // other entities: a pointer to e+0xA0 (uobject base) or to a handle block whose first qword is one.
                    // "[via hex]": scan the object at *(e+via) instead (inventory +0xB70, weapon controller +0x12A8)
                    unsigned id = 0, len = 0x2000, via = 0;
                    sscanf(c.c_str() + 6, "%x %x %x", &id, &len, &via);
                    uint8_t* self = entity_by_id(id);
                    uint8_t* e = self && via ? *(uint8_t**)(self + via) : self;
                    std::string out = "engine: refs " + std::to_string(id) + " via " + std::to_string(via) + ":";
                    auto as_entity = [](uint64_t p) -> uint8_t* {  // p == x+0xA0 of a real entity x?
                        uint32_t lo, hi, idw;
                        if (p < 0x10000 || p > 0x7FFFFFFFFFFF || (p & 7) || !safe_u32((void*)(p + 0x68), &idw)) return nullptr;
                        uint8_t* x = entity_by_id(idw & 0xFFFF);
                        (void)lo; (void)hi;
                        return x && x + 0xA0 == (uint8_t*)p ? x : nullptr;
                    };
                    for (unsigned o = 0; e && o + 8 <= len; o += 8) {
                        uint32_t lo, hi;
                        if (!safe_u32(e + o, &lo) || !safe_u32(e + o + 4, &hi)) break;
                        uint64_t p = ((uint64_t)hi << 32) | lo;
                        uint8_t* x = as_entity(p);
                        const char* how = "";
                        if (!x && p > 0x10000 && p < 0x7FFFFFFFFFFF && !(p & 7) && safe_u32((void*)p, &lo) && safe_u32((void*)(p + 4), &hi)) {
                            x = as_entity(((uint64_t)hi << 32) | lo);
                            how = "h";
                        }
                        if (!x || x == self) continue;
                        char b[80];
                        snprintf(b, sizeof(b), " +%X%s=%X'%s'", o, how, *(uint16_t*)(x + 0x108), entity_name(x + 0xA0));
                        out += b;
                    }
                    LOG_INFO(out);
                    continue;
                }
                if (c.rfind("@key_press ", 0) == 0) { key_run_remote(c.substr(11)); continue; }
                if (c.rfind("@act ", 0) == 0) { act_run_local(c.substr(5)); continue; }  // host's script action, forwarded
                if (c.rfind("@poke ", 0) == 0) {
                    // diagnostics: "@poke <id hex|ctl> <offset hex> <size 0|1|2|4> <value hex>": write an entity field
                    // (size 0 = write nothing), then log the entity's position (+0xF0)
                    unsigned id = 0, off = 0, size = 0, val = 0;
                    uint8_t* e = nullptr;
                    if (c.compare(6, 3, "ctl") == 0) { sscanf(c.c_str() + 9, "%x %u %x", &off, &size, &val); e = controlled(); }
                    else { sscanf(c.c_str() + 6, "%x %x %u %x", &id, &off, &size, &val); e = entity_by_id(id); }
                    if (!e) { LOG_WARN("engine: poke: no entity"); continue; }
                    if (size == 1) e[off] = (uint8_t)val;
                    else if (size == 2) *(uint16_t*)(e + off) = (uint16_t)val;
                    else if (size == 4) *(uint32_t*)(e + off) = val;
                    char b[128];
                    snprintf(b, sizeof(b), "engine: poke +%X=%X (%u) pos (%.2f,%.2f,%.2f)", off, val, size,
                             *(float*)(e + 0xF0), *(float*)(e + 0xF4), *(float*)(e + 0xF8));
                    LOG_INFO(b);
                    continue;
                }
                if (c.rfind("@hexdump ", 0) == 0) {  // diagnostics: "@hexdump <id hex> [len hex]" raw entity bytes
                    unsigned id = 0, len = 0x600;
                    uint8_t* e = nullptr;
                    if (c.compare(9, 3, "ctl") == 0) { sscanf(c.c_str() + 12, "%x", &len); if ((e = controlled())) id = *(uint16_t*)(e + 0x108); }
                    else { sscanf(c.c_str() + 9, "%x %x", &id, &len); e = entity_by_id(id); }
                    for (unsigned o = 0; e && o < len; o += 32) {
                        char b[160];
                        int n = snprintf(b, sizeof(b), "engine: hex %X +%03X:", id, o);
                        uint32_t v;
                        bool ok = true;
                        for (unsigned k = 0; k < 32 && (ok = safe_u32(e + o + k, &v)); k += 4) n += snprintf(b + n, sizeof(b) - n, " %08X", v);
                        if (!ok) break;
                        LOG_INFO(b);
                    }
                    continue;
                }
                if (c.rfind("@setflag ", 0) == 0) {  // diagnostics: "@setflag <id hex> <clear hex> <set hex>" on +0x10C
                    unsigned id = 0, clr = 0, set = 0;
                    sscanf(c.c_str() + 9, "%x %x %x", &id, &clr, &set);
                    if (uint8_t* e = entity_by_id(id)) {
                        uint32_t& f = *(uint32_t*)(e + 0x10C);
                        uint32_t was = f;
                        f = (f & ~clr) | set;
                        char b[96];
                        snprintf(b, sizeof(b), "engine: setflag %X f %X -> %X", id, was, f);
                        LOG_INFO(b);
                    } else LOG_WARN("engine: setflag: no entity " + std::to_string(id));
                    continue;
                }
                if (c.rfind("@slotdump", 0) == 0) {  // "@slotdump [slot]": hex of the 0x70-byte net_player
                    int slot = 1;
                    sscanf_s(c.c_str() + 9, "%d", &slot);
                    std::string h = "engine: slot " + std::to_string(slot) + ":";
                    if (g_players && slot >= 0 && slot < g_players->size) {
                        uint8_t* p = (uint8_t*)g_players->array + slot * 0x70;
                        char x[4];
                        for (int i = 0; i < 0x70; ++i) { snprintf(x, sizeof(x), "%s%02X", i % 8 ? "" : " ", p[i]); h += x; }
                    }
                    LOG_INFO(h);
                    continue;
                }
                if (c.rfind("@respawn", 0) == 0) {
                    // "@respawn [slot]" (host): spawn a new body onto the still-linked slot (link_actor in the spawn
                    // event re-links it). Not the engine's slot reset (RVA 0x6B8E30): that makes the client reload
                    // the level (change_map_cl) and the reload crashed in a heap free (FINDINGS 3.3).
                    int slot = 1;
                    sscanf_s(c.c_str() + 8, "%d", &slot);
                    g_spawn_force = true;  // engine_tick spawns (skipping the "slot has an actor" check) and fixes its ammo
                    g_spawn_at = GetTickCount64();
                    g_spawn_slot = slot;
                    continue;
                }
                if (c == "@tohost") { go_to_host(); continue; }  // client: next to the host, on its own footsteps
                if (c.rfind("@goto ", 0) == 0) {
                    // "@goto <id hex|s<slot>> <dist>": put the controlled entity <dist> m in front of entity <id>.
                    // Guess: matrix rows at +0xC0 right, +0xD0 up, +0xE0 forward, +0xF0 position.
                    // "s<slot>" instead of an id = that net slot's actor (+0x64)
                    unsigned id = 0xFFFF; float dist = 2; int slot = -1;
                    if (c[6] == 's') {
                        sscanf_s(c.c_str() + 7, "%d %f", &slot, &dist);
                        if (g_players && slot >= 0 && slot < g_players->size)
                            id = *(uint16_t*)((uint8_t*)g_players->array + slot * 0x70 + 0x64);
                    } else sscanf_s(c.c_str() + 6, "%x %f", &id, &dist);
                    uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA
                    uint8_t* e = lvl ? *(uint8_t**)(lvl + 0x38) : nullptr;
                    uint8_t* t = entity_by_id(id);
                    if (e && t) {
                        alignas(16) float m[16], tm[16];
                        memcpy(tm, t + 0xC0, sizeof(tm));
                        // same facing as the target: facing it made "forward" run into the host's body (16:40)
                        for (int i = 0; i < 12; ++i) m[i] = (i % 4 == 3) ? 0 : tm[i];
                        // horizontal forward only, same height as the target (the forward row can tilt)
                        float fl = sqrtf(tm[8] * tm[8] + tm[10] * tm[10]);
                        if (fl < 1e-3f) fl = 1;
                        m[12] = tm[12] + tm[8] / fl * dist; m[13] = tm[13]; m[14] = tm[14] + tm[10] / fl * dist;
                        m[15] = 1;
                        using set_xform_t = void(__fastcall*)(void*, float*, int);
                        (*(set_xform_t**)e)[0x190 / 8](e, m, 0);
                    }
                    char buf[128];
                    snprintf(buf, sizeof(buf), "engine: goto %X dist %.1f: %p -> %p", id, dist, t, e);
                    LOG_INFO(buf);
                    continue;
                }
                if (c.rfind("@teleport", 0) == 0) {
                    // "@teleport <dx> <dy> <dz>": move the controlled entity (*(g_level+0x38)) by an offset. Its 4x4
                    // transform is at entity+0xC0 (translation row at +0xF0); set_transform = entity vtbl+0x190(&m, 0),
                    // as the clone placement (RVA 0x694DA0) uses it. Clients own their body's position, so run it there.
                    // optional 4th arg: entity id (hex) instead of the controlled entity
                    float d[3] = {};
                    unsigned id = 0xFFFF;
                    sscanf_s(c.c_str() + 9, "%f %f %f %x", &d[0], &d[1], &d[2], &id);
                    uint8_t* level = g_level_signal ? *(uint8_t**)((uint8_t*)g_level_signal + 0x21 + *(int32_t*)((uint8_t*)g_level_signal + 0x1D)) : nullptr;
                    uint8_t* e = level ? *(uint8_t**)(level + 0x38) : nullptr;
                    if (id != 0xFFFF) e = entity_by_id(id);
                    if (e) {
                        alignas(16) float m[16];
                        memcpy(m, e + 0xC0, sizeof(m));
                        m[12] += d[0]; m[13] += d[1]; m[14] += d[2];
                        using set_xform_t = void(__fastcall*)(void*, float*, int);
                        (*(set_xform_t**)e)[0x190 / 8](e, m, 0);
                    }
                    char buf[128];
                    snprintf(buf, sizeof(buf), "engine: teleport %p by (%.1f,%.1f,%.1f)", e, d[0], d[1], d[2]);
                    LOG_INFO(buf);
                    continue;
                }
                // a pause pushed before we were injected is never popped and keeps the game clock frozen
                if (c == "@unpause_all") { unpause(nullptr); continue; }
                if (c == "@hold 1" || c == "@hold 0") { hold(c[6] == '1'); continue; }

                if (c.rfind("@savectl ", 0) == 0) {  // diagnostics: the controlled player's first 0x2400 bytes into a file
                    uint8_t* e = controlled();
                    FILE* f = nullptr;
                    if (e && fopen_s(&f, (g_dump_dir + c.substr(9) + ".bin").c_str(), "wb") == 0) { fwrite(e, 1, 0x2400, f); fclose(f); }
                    continue;
                }
                if (c.rfind("@tracks", 0) == 0) { tracks_dump(c.size() > 7); continue; }
                if (c == "@loaded") {
                    auto* exe = (uint8_t*)GetModuleHandleA(nullptr);
                    if (memcmp(exe + 0x6BA5E0, "\x48\x89\x4C\x24\x08\x48\x83\xEC\x38\x0F\xB7\x05", 12) == 0) ((void(__fastcall*)(void*))(exe + 0x6BA5E0))(exe + 0xFD5020);
                    LOG_INFO("engine: level loaded reported late, slot state " + std::to_string(slot_state(local_slot())));
                    continue;
                }
                if (c == "@nowait") { g_hold_off = true; g_lobby_until = 0; hold(want_hold()); continue; }
                if (c.rfind("@lobby", 0) == 0) {
                    // "@lobby [s]", before a level is loaded to host it: the level stands still at its start until the partner
                    // is in, at most <s> seconds (none = no limit, 0 = off). "@nowait" ends it.
                    int sec = c.size() > 7 ? atoi(c.c_str() + 7) : -1;
                    g_lobby_until = sec < 0 ? UINT64_MAX : sec ? GetTickCount64() + sec * 1000ull : 0;
                    continue;
                }
                if (c.rfind("@blocks ", 0) == 0) { blocks_dump(c.substr(8)); continue; }
                if (c.rfind("@track ", 0) == 0) { g_track_id = strtol(c.c_str() + 7, nullptr, 16); continue; }
                if (c == "@finish_load") {
                    LOG_INFO("engine: finish_load");
                    if (g_loader_finish) g_loader_finish(g_loader);
                    continue;
                }
                if (c.rfind("@connect ", 0) == 0) {  // "@connect <ip>[:<port>]"
                    const size_t colon = c.find(':');
                    if (colon != std::string::npos) set_connect_port((uint16_t)atoi(c.c_str() + colon + 1));
                    c = "connect " + c.substr(9, colon == std::string::npos ? colon : colon - 9);
                }
                void* console = g_get_console();
                LOG_INFO("engine: exec '" + c + "' (main thread)");
                (*(exec_t**)console)[0x40 / 8](console, c.c_str());
                g_connect_port = 0;
            }
        }
    }
    return g_peek_orig(m, h, a, b, r);
}

// net start (RVA 0x6B7EA0) fills two ENetAddress {ip, port=1000}: [rsp+1C0] = local bind (passed to
// enet_host_create), [rsp+1B0] = remote for "connect <ip>". A client on the same PC as the server can't bind 1000
// too; enet_host_create returns NULL and the game crashes at RVA 0x6B8032. Patching the shared `mov ecx,1000` would
// also move the remote port, so we hook enet_host_create (RVA 0x93AB20) and change only the bind address.
static uint16_t g_bind_port = 0;
using host_create_t = void*(__fastcall*)(uint32_t*, size_t, size_t, uint32_t, uint32_t);
static host_create_t g_host_create_orig = nullptr;

static void* __fastcall host_create_hook(uint32_t* addr, size_t peers, size_t channels, uint32_t in_bw, uint32_t out_bw) {
    if (addr && g_bind_port) ((uint16_t*)addr)[2] = g_bind_port;  // ENetAddress { u32 host; u16 port; }
    const bool steam = steam_in_lobby();
    if (steam) steam_drop_packets();
    if (addr && steam) addr[0] = 0x0100007F;  // 127.0.0.1: nothing comes from outside, so Windows Firewall has nothing to ask
    void* host = g_host_create_orig(addr, peers, channels, in_bw, out_bw);
    if (host && steam) {  // largest packet (engine: 1264), so that Steam sends each in one piece; the peers have copied it already
        ((uint32_t*)host)[7] = 1200;
        for (uint64_t i = 0; i < ((uint64_t*)host)[6]; ++i)  // peerCount; the engine's call leaves our "peers" argument unset
            *(uint32_t*)(((uint8_t**)host)[5] + i * 0x1C0 + 0xC0) = 1200;
    }
    return host;
}

// "connect <ip>" always goes to UDP port 1000. "@connect <ip>:<port>" sets another one in enet_host_connect(host,
// ENetAddress*) (RVA 0x93AF10), only while that command runs: the engine's peer mesh uses the same function.
using host_connect_t = void*(__fastcall*)(void*, uint32_t*, uint64_t, uint64_t);
static host_connect_t g_host_connect_orig = nullptr;
static void* __fastcall host_connect_hook(void* host, uint32_t* addr, uint64_t a, uint64_t b) {
    if (g_connect_port) ((uint16_t*)addr)[2] = g_connect_port;
    return g_host_connect_orig(host, addr, a, b);
}
static void set_connect_port(uint16_t port) {
    uint8_t* fn = (uint8_t*)GetModuleHandleA(nullptr) + 0x93AF10;
    if (!g_host_connect_orig && (MH_CreateHook(fn, (LPVOID)&host_connect_hook, (LPVOID*)&g_host_connect_orig) != MH_OK || MH_EnableHook(fn) != MH_OK))
        LOG_ERROR("engine: enet_host_connect hook failed");
    g_connect_port = port;
}

// Port of MetroDeveloper's multiplayer_fix to the Next-Gen exe. net_core is a global (RVA 0xFD5020); its players
// vector is at +0x18: { net_player* array; u16 capacity; u16 size; }, net_player = 0x70 bytes. When a peer connects,
// the server (net update RVA 0x6B32F0, "[net] incoming connection") looks for a free slot and, if there is none,
// uses index == size without growing the vector, then send_props_pack(pid) (RVA 0x4CA00) and touches the
// unconstructed entry -> crash at RVA 0x6B8E7C. We grow the vector with the engine's own resize (RVA 0x4E8B0,
// constructs entries) right before that call.
using spp_t = uint64_t(__fastcall*)(uint32_t, void*);
static spp_t g_spp_orig = nullptr;

static bool gun_slot(uint8_t s) { return s == 1 || s == 2 || s == 16; }
// The guns a body carries, as {entity, item interface}. Only they use the slots 1, 2 and 16 (item+0xAA).
static std::vector<std::pair<uint8_t*, uint8_t*>> guns_of(uint8_t* body) {
    std::vector<std::pair<uint8_t*, uint8_t*>> out;
    for (int k = 0; body && k < *(uint16_t*)(body + 0x15A); ++k) {
        uint8_t* t = **(uint8_t***)(*(uint8_t**)(body + 0x150) + k * 8);
        uint8_t* e = t ? t - 0xA0 : nullptr;
        uint8_t* item = e ? ((uint8_t*(__fastcall*)(void*))(*(void***)e)[0x6F0 / 8])(e) : nullptr;
        if (item && gun_slot(item[0xAA])) out.push_back({e, item});
    }
    return out;
}

// The guns of a new body come with the slot of their type, so two rifles share one and a key finds only the first of them.
// The gun in hand (inventory vtbl+0x68) keeps its slot, the others get a free one.
static void deal_slots(uint8_t* body) {
    auto guns = guns_of(body);
    auto users = [&](uint8_t slot) { int n = 0; for (auto& g : guns) n += g.second[0xAA] == slot; return n; };
    uint8_t* inv = *(uint8_t**)(body + 0xB70);
    if (!inv) return;
    uint8_t* hand = ((uint8_t*(__fastcall*)(void*, uint64_t, uint64_t, uint64_t))(*(void***)inv)[0x68 / 8])(inv, 0, 0, 0);
    for (auto& [e, item] : guns)
        for (uint8_t slot : {1, 2, 16})
            if (item != hand && users(item[0xAA]) > 1 && !users(slot)) item[0xAA] = slot;
}

// Which gun is in which slot, and which one is dropped for a new one, is decided in the game of the player who carries them.
// The engine tells the other game only what is taken, and then the number of the slot that is in hand. The rest is MSG_GUNS:
// {u16 body; {u16 gun; u8 slot} each}, sent when it changes. A gun that was on the last list and is not on this one was dropped.
static void guns_sync() {
    static std::vector<uint8_t> sent, have;
    uint8_t* me = controlled();
    const bool together = engine_hosting() ? g_partner_here.load() : engine_client_in_session();
    if (!me || !together || !g_level_running) have.clear();
    if (!me || !together || !g_level_running || g_partner != RUNNING) { sent.clear(); return; }
    std::vector<uint8_t> now(me + 0x108, me + 0x10A);
    if (sent.empty() || memcmp(&sent[0], &now[0], 2)) deal_slots(me);  // first look at this body
    for (auto [e, item] : guns_of(me)) now.insert(now.end(), {e[0x108], e[0x109], item[0xAA]});
    if (now != sent && engine_msg_send(10 /* MSG_GUNS */, now.data(), now.size())) sent = now;

    std::vector<std::vector<uint8_t>> in;
    guns_received(in);
    auto id = [](const std::vector<uint8_t>& v, size_t i) { return *(const uint16_t*)&v[i]; };
    for (auto& v : in) {
        for (size_t i = 2; have.size() && id(have, 0) == id(v, 0) && i < have.size(); i += 3) {
            bool kept = false;
            for (size_t j = 2; j < v.size(); j += 3) kept |= id(v, j) == id(have, i);
            uint8_t* e = kept ? nullptr : entity_by_id(id(have, i));
            if (e && parent_of(e) && parent_of(e) != me && parent_of(e) == entity_by_id(id(v, 0))) {
                LOG_INFO("engine: the partner dropped '" + std::string(entity_name(e + 0xA0)) + "'");
                ((void(__fastcall*)(void*))((uint8_t*)GetModuleHandleA(nullptr) + 0x6D3790))(e + 0xA0);  // detach with the next update
            }
        }
        have = v;
    }
    uint8_t* body = have.empty() ? nullptr : entity_by_id(id(have, 0));
    if (!is_player(body) || body == me) return;
    for (auto [e, item] : guns_of(body))
        for (size_t i = 2; i < have.size(); i += 3)
            if (id(have, i) == *(uint16_t*)(e + 0x108) && gun_slot(have[i + 2])) item[0xAA] = have[i + 2];
}

// A new (cloned) client body starts with two weapons drawn: its current one plus another (l19: AK + revolver, both play
// the idle inspect) until the first weapon switch (FINDINGS 3.2). A stray is a gun
// that is not the inventory's current item (inv vtbl+0x68, as the select path RVA 0x4EB9F7 asks) but
// still holds the drawn marker at entity+0x5B8 (null on holstered weapons). mode 0 logs; mode 2 does what switching
// away does to the old weapon: item vtbl+0xE8 (holster, select 0x4EBB85), then +0x240 (hide, 0x4EBA0F).
static int holster_stray(uint8_t* e, int mode) {
    uint8_t* inv = e ? *(uint8_t**)(e + 0xB70) : nullptr;
    if (!inv) return -1;
    using vf_t = uint8_t*(__fastcall*)(void*);
    using cur_t = uint8_t*(__fastcall*)(uint8_t*, uint64_t, uint64_t, uint64_t);
    uint8_t* cur = ((cur_t)(*(void***)inv)[0x68 / 8])(inv, 0, 0, 0);
    std::string out = "engine: holster_stray " + std::to_string(*(uint16_t*)(e + 0x108)) + " mode " + std::to_string(mode) + ":";
    int n = 0;
    for (auto [it_e, item] : guns_of(e)) {
        bool stray = item != cur && *(void**)(it_e + 0x5B8);
        char b[128];
        snprintf(b, sizeof(b), " %X'%s's%u%s 5B8=%p 5D4=%08X%s", *(uint16_t*)(it_e + 0x108), entity_name(it_e + 0xA0), item[0xAA],
                 item == cur ? "(current)" : "", *(void**)(it_e + 0x5B8), *(uint32_t*)(it_e + 0x5D4), stray ? " STRAY" : "");
        out += b;
        if (stray && mode >= 2) {
            ((vf_t)(*(void***)item)[0xE8 / 8])(item);
            ((vf_t)(*(void***)item)[0x240 / 8])(item);
            ++n;
        }
    }
    LOG_INFO(out);
    return n;
}

void engine_tick() {  // the mod's own thread
    if (engine_client_in_session()) act_pending_run();
    if (!g_minimal) install_save_hook();  // once the save manager exists (both host and client write checkpoints)
    // Tell the other game what we are doing (on change, and every second for a new peer), and hold while either side
    // loads or is paused.
    if (g_partner_here && g_partner == RUNNING) g_lobby_until = 0;
    if (engine_hosting() || in_lobby() || (g_mp_flag && *g_mp_flag && g_players)) {
        uint8_t st = !g_level_running || g_level_follow || !has_body() ? LOADING : paused_by_player() ? PAUSED : RUNNING;
        static uint8_t sent = 0xFF;
        static uint64_t sent_at = 0, held_since = 0;
        if (st != sent || GetTickCount64() - sent_at > 1000) {
            engine_msg_send(5 /* MSG_STATE */, &st, 1);
            sent = st; sent_at = GetTickCount64();
        }
        bool want = want_hold();
        if (want != g_held && g_level_running) engine_exec(want ? "@hold 1" : "@hold 0");
        if (!g_held || g_partner == PAUSED || in_lobby() || g_host_gone) held_since = GetTickCount64();
        else if (GetTickCount64() - held_since > kLoadLimitMs) {
            coop_notice("The other player is taking too long. Going on.");
            engine_exec("@nowait");
        }
    } else if (g_held) engine_exec("@hold 0");
    // Client: the end of a level load (RVA 0x69E4C0) tells the host "level loaded" (engine message 12), but only if our slot
    // is in state 3 by then. When that comes later, the host never gives us a body: report it with the engine's own
    // function for this, RVA 0x6BA5E0.
    if (g_report_loaded && slot_state(local_slot()) >= 3) {
        g_report_loaded = false;
        if (slot_state(local_slot()) == 3) engine_exec("@loaded");
    }
    // Host: the client's "level loaded" (engine message 12) puts its slot into state 4 = waiting for an actor. A new server
    // has an empty slot 1 in that state for a moment, without a connection (+0x30 = its ENet peer).
    static uint64_t spawned_at[8] = {};
    for (int i = 1; engine_hosting() && g_level_running && i < g_players->size && i < 8; ++i) {
        uint8_t* p = (uint8_t*)g_players->array + i * 0x70;
        if (slot_state(i) != 4 || *(uint16_t*)(p + 0x64) != 0xFFFF || !*(void**)(p + 0x30)) continue;
        if (GetTickCount64() - spawned_at[i] < 5000) continue;
        spawned_at[i] = GetTickCount64();
        g_spawn_at = 0;
        g_spawn_slot = i;
    }
    // shortcut: one pending spawn at a time
    int slot = g_spawn_slot;
    if (slot >= 0 && GetTickCount64() >= g_spawn_at && g_spawn_slot.compare_exchange_strong(slot, -1))
        engine_exec("@spawn_player " + std::to_string(slot) + (g_spawn_force.exchange(false) ? " force" : ""));
}

// Client: a new body starts with the gas mask off, also where the host wears one (levels that begin on the surface, a death out
// there). Then it puts the mask on with what the mask key calls. It stops once the mask was on: from there the player decides.
static void wear_mask_like_host(uint8_t* me, bool new_body) {
    static uint64_t next = 0, until = 0;
    const uint64_t now = GetTickCount64();
    if (new_body) next = now + 1000, until = now + 60000;  // a scene can refuse the key for a while
    if (now < next || now > until || g_held) return;
    next = now + 4000;  // longer than putting it on takes: the key takes it off again
    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
    uint8_t* host = host_body();
    if (!host || memcmp(exe + 0x1E4BB0, "\x48\x83\xEC\x28\x48\x8B\x89\x70\x0B\x00\x00", 11) || memcmp(exe + 0x272C50, "\x48\x8B\x89\x70\x0B\x00\x00", 7)) return;
    auto wears = (uint64_t(__fastcall*)(uint8_t*))(exe + 0x1E4BB0);
    if ((uint32_t)wears(me)) until = 0;
    else if ((uint32_t)wears(host)) {
        LOG_INFO("engine: the host wears a gas mask, putting ours on");
        ((void(__fastcall*)(uint8_t*))(exe + 0x272C50))(me);
    }
}

static void game_tick() {  // every frame on the game thread: what walks or changes game objects
    guns_sync();
    if (g_bodies_at && GetTickCount64() >= g_bodies_at) {
        for (auto& b : g_bodies) if (!b.second) b.second = entity_by_id(b.first);
        g_bodies_at = 0;
    }
    // Client: a new body, the first one or after a death, appears on the host's spot.
    static uint8_t* last_ctl = nullptr;
    uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA
    uint8_t* ctl = lvl ? *(uint8_t**)(lvl + 0x38) : nullptr;
    int local = *(int32_t*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFD5028);  // net_core local slot index
    // Client: holster the stray drawn weapons of a new body (see holster_stray), 0.3, 3 and 6 s after it arrives.
    static uint64_t wpn_fix_at = 0;
    static int wpn_fix_left = 0;
    const bool new_body = ctl && ctl != last_ctl && local > 0 && engine_client_in_session();
    if (ctl && local > 0 && engine_client_in_session()) wear_mask_like_host(ctl, new_body);
    if (new_body) {
        engine_exec("@tohost");
        wpn_fix_at = GetTickCount64() + 300; wpn_fix_left = 3;
    }
    if (wpn_fix_left > 0 && GetTickCount64() >= wpn_fix_at) {
        holster_stray(ctl, 2);
        wpn_fix_at = GetTickCount64() + 3000; --wpn_fix_left;
    }
    if (ctl) last_ctl = ctl;
    // Client: left far behind (a door or lift that only moved on the host's side, a scripted teleport of the host, a
    // cutscene): join the host again. The host's script drives the story, so staying behind helps nobody.
    // shortcut: fixed 60 m for 6 s; make it a config key if a level needs players further apart.
    static uint64_t far_since = 0;
    if (uint8_t* h = ctl && engine_client_in_session() ? host_body() : nullptr) {
        float d2 = 0;
        for (int i = 0; i < 3; ++i) { float d = *(float*)(h + 0xF0 + 4 * i) - *(float*)(ctl + 0xF0 + 4 * i); d2 += d * d; }
        if (d2 < 3600 || *(float*)(ctl + 0x308) <= 0) far_since = 0;
        else if (!far_since) far_since = GetTickCount64();
        else if (GetTickCount64() - far_since > 6000) {
            far_since = 0;
            LOG_INFO("engine: far behind the host, joining it");
            engine_exec("@tohost");
        }
    } else far_since = 0;
    // Host: respawn a joiner whose body died (health float entity+0x308 <= 0), 5 s after death.
    // shortcut: fixed 5 s, respawns on the host's spot; upgrade with a respawn point / delay setting.
    static uint64_t dead_since[8] = {};
    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
    bool server = g_players && g_mp_flag && *g_mp_flag && *(int32_t*)(exe + 0xFD5028) == 0;  // net_core local idx 0
    for (int s = 1; server && s < g_players->size && s < 8; ++s) {
        uint16_t& id = *(uint16_t*)((uint8_t*)g_players->array + s * 0x70 + 0x64);
        uint8_t* e = id != 0xFFFF ? entity_by_id(id) : nullptr;
        if (e && slot_state(s) == 6 && *(uint32_t*)(exe + 0x6A9710) == 0x245C8948) {  // that player left: so does its body
            LOG_INFO("engine: slot " + std::to_string(s) + " left, removing body " + std::to_string(id));
            using remove_t = void(__fastcall*)(void*, void*, int);  // (server, handle*, 0), as game code removes an entity
            ((remove_t)(exe + 0x6A9710))(*(void**)(exe + 0xFBD850), e + 0xA0, 0);
            id = 0xFFFF;
            continue;
        }
        if (g_partner_died.exchange(false) && e) *(float*)(e + 0x308) = -1;  // shortcut: two players, so it is this one
        if (!e || *(float*)(e + 0x308) > 0) { dead_since[s] = 0; continue; }
        if (!dead_since[s]) dead_since[s] = GetTickCount64();
        else if (GetTickCount64() - dead_since[s] > 5000) {
            dead_since[s] = 0;
            LOG_INFO("engine: slot " + std::to_string(s) + " body " + std::to_string(id) + " is dead, respawning");
            engine_exec("@respawn " + std::to_string(s));
        }
    }
}

static uint64_t __fastcall spp_hook(uint32_t pid, void* props) {
    // only the incoming-connection call site: return address bytes = imul r12d, r15d, 70h
    if (*(uint32_t*)_ReturnAddress() == 0x70E76B45) {
        if (pid >= g_players->size) {
            LOG_INFO("engine: new player slot " + std::to_string(pid) + " (players " + std::to_string(g_players->size) + ")");
            g_resize(g_players, pid + 1);
        }
    }
    return g_spp_orig(pid, props);
}

// RVA 0x20D3A0 (int f(obj, id, _, use_player, flag)): with use_player != 0 it scales a value by a property of the
// controlled entity *(g_level+0x38). It tests that entity for null but then dereferences it anyway, so it crashes at
// RVA 0x20D44C while there is no controlled entity: the joining client during the qsave load of l19_defence
// (verified 13:59), and MP-mode loads of l02 in session 3. Without an entity, call it with use_player = 0.
using noplayer_t = int(__fastcall*)(void*, int, void*, int, char);
static noplayer_t g_noplayer_orig = nullptr;
static int __fastcall noplayer_hook(void* obj, int id, void* a3, int use_player, char flag) {
    uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA
    if (use_player && (!lvl || !*(void**)(lvl + 0x38))) use_player = 0;
    return g_noplayer_orig(obj, id, a3, use_player, flag);
}

// RVA 0x4307C0 (entity* f(block, mp)): "the player" for 49 script blocks. With the MP flag on it takes the player from
// the block's own owner entity (vtbl+0xD20), which a single-player level's script doesn't have, and the blocks use the
// null result unchecked (l00_intro's end of the opening scene killed the host at RVA 0x411CE2). Fall back to what it
// does in single player: the player this instance controls.
using block_player_t = void*(__fastcall*)(void*, int);
static block_player_t g_block_player_orig = nullptr;
static void* __fastcall block_player_hook(void* block, int mp) {
    void* p = g_block_player_orig(block, mp);
    return p || !mp ? p : g_block_player_orig(block, 0);
}

// Triggers "use", "on use", "hit" and "die" ask RVA 0x40EDF0 / 0x732BC0 (bool f(trigger, handle* who)) whether this one
// sets them off. A script that wants "the player" means the host's, so on the host another player's body passes for it:
// doors and levers then work for the client too (its use key already arrives here, FINDINGS 7.6).
using who_t = bool(__fastcall*)(void*, void**);
static who_t g_use_who_orig = nullptr, g_who_orig = nullptr;
static void** who_player(void** who, void** self) {
    if (!who || !*who || !engine_hosting()) return who;
    uint8_t *t = *(uint8_t**)*who, *me = controlled();  // a handle points to entity + 0xA0
    for (int i = 1; t && me && i < (int)g_players->size; ++i)
        if (slot_state(i) == 5 && *(uint16_t*)((uint8_t*)g_players->array + i * 0x70 + 0x64) == *(uint16_t*)(t + 0x68)) {
            *self = *(void**)(me + 0xA0);
            return *self ? self : who;
        }
    return who;
}
static bool host_only_script(uint8_t* graph);
static bool __fastcall use_who_hook(void* trigger, void** who) {
    void* self;
    void** as = who_player(who, &self);
    if (as != who && host_only_script(*(uint8_t**)((uint8_t*)trigger + 0x10))) as = who;  // the partner may not move the host
    return g_use_who_orig(trigger, as);
}
static bool __fastcall who_hook(void* trigger, void** who) { void* self; return g_who_orig(trigger, who_player(who, &self)); }

// RVA 0x360FD0: per-frame update of an entity that tracks the player (in l19_defence) reads *(g_level+0x38)+0xF0
// without a null check (crash RVA 0x361292): on the host between net start and the slot-0 link, on the client until
// its body spawns (verified 13:53 and 14:03). Skip the update while there is no controlled entity.
using track_t = void(__fastcall*)(void*);
static track_t g_track_orig = nullptr;
static void __fastcall track_hook(void* e) {
    uint8_t* lvl = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820);  // shortcut: fixed RVA
    if (lvl && *(void**)(lvl + 0x38)) g_track_orig(e);
}

// RVA 0x526AA0 binds the weapon HUD's slots (array at hud+0x108, 0xB8 bytes each, count u16 at +0x112) to ammo items.
// When the inventory has no ammo item it logs "!No ammo item. Save level, bleat !!!" and leaves the slot's ammo-type
// index (+0xA8) unset. The HUD draw (RVA 0x525F60) then indexes the weapon-type record's ammo table (record =
// *(g_level+0x2A500) + type * 0x178, table at +0x98; type 23 of 26 seen) with it and crashed at RVA 0x5260D5 when the
// client's cloned body fired in l19_defence (verified 14:05). Reset the index to 0 first so a failed bind stays safe.
using ammo_bind_t = void(__fastcall*)(uint8_t*, void*, void*);
static ammo_bind_t g_ammo_bind_orig = nullptr;
static void __fastcall ammo_bind_hook(uint8_t* hud, void* a2, void* a3) {
    for (unsigned i = 0; i < *(uint16_t*)(hud + 0x112); ++i)
        *(int32_t*)(*(uint8_t**)(hud + 0x108) + i * 0xB8 + 0xA8) = 0;
    g_ammo_bind_orig(hud, a2, a3);
}

// RVA 0x2AEAF0 (weapon ammo count, -1 = no weapon) looks the ammo item up with inventory vtbl+0xD0 and dereferences
// it without a check. A cloned body has no ammo items (same root cause as the HUD guard above), and the client crashed
// there at RVA 0x2AEBF7 right after a respawned body arrived (verified 15:53).
// shortcut: SEH around the whole call returns -1 on any fault inside; upgrade by giving cloned bodies ammo items.
using ammo_count_t = int(__fastcall*)(void*);
static ammo_count_t g_ammo_count_orig = nullptr;
static int __fastcall ammo_count_hook(void* w) {
    __try { return g_ammo_count_orig(w); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// RVA 0x74C570: timed "remove this entity" callback (runs again later while game time < entity+0x204, then destroys
// it with RVA 0x6A9030 or the net destroy RVA 0x6BA440). After a respawn the client crashed in it at RVA 0x74C6CB on a
// freed corpse (verified 16:03): the corpse was already gone while its timer was still queued. Run it only for
// entities still in g_server's table (pointer compare only, so a freed one is never read).
using remove_cb_t = void(__fastcall*)(uint8_t*);
static remove_cb_t g_remove_cb_orig = nullptr;
static void __fastcall remove_cb_hook(uint8_t* e) {
    uint8_t* server = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD850);  // shortcut: fixed RVA
    for (int i = 0; server && i < *(uint16_t*)(server + 0x1A); ++i)
        if (*(uint8_t**)(*(uint8_t**)(server + 0x10) + i * 16 + 8) == e) { g_remove_cb_orig(e); return; }
    LOG_INFO("engine: skipped removal timer of a freed entity");
}

// RVA 0x2F7A10 / 0x2F7A40 (slots +0x378 / +0x388 of an NPC's mind): tell its current task (+0x8D8) to drop its path. On the
// joining client an NPC has no task before its first update, and the host's 'actions/npc[Q]/play cover path' can come
// earlier than that: crash at RVA 0x2F7A21 in l28_driving after a level change (verified). No task, nothing to drop.
using drop_path_t = uint64_t(__fastcall*)(uint8_t*, uint64_t, uint64_t, uint64_t);
static drop_path_t g_drop_path_orig[2] = {};
template <int i> static uint64_t __fastcall drop_path_hook(uint8_t* mind, uint64_t x, uint64_t y, uint64_t z) {
    return *(void**)(mind + 0x8D8) ? g_drop_path_orig[i](mind, x, y, z) : 0;
}

using lookup_t = void*(__fastcall*)(void*, void***);
static lookup_t g_lookup_orig = nullptr;
static void* __fastcall lookup_hook(void* net_core, void*** handle) {
    uint8_t* slot = (uint8_t*)g_lookup_orig(net_core, handle);
    // Only while networked (net_core.host is a real ENet host, not null / 1 = local-only marker): plain SP code relies
    // on slot 0 coming back for the player (guarding it crashed SP save loads at RVA 0x3175A). Not keyed on the MP
    // flag: the joining client crashed while its flag was 0 (SP branch returns slot 0, which has no actor).
    uintptr_t host = *(uintptr_t*)net_core;
    if (!slot || !g_actor_of || host <= 1) return slot;
    void** h = *g_actor_of(slot, 1);
    if (h && *h) return slot;
    static int logged = 0;
    if (logged++ < 5) {
        char b[160];
        snprintf(b, sizeof(b), "engine: lookup guard: slot %d id 0x%X has no actor (entity id 0x%X)",
                 (int)((slot - (uint8_t*)g_players->array) / 0x70), *(uint16_t*)(slot + 0x64),
                 handle && *handle && **handle ? *(uint16_t*)((uint8_t*)**handle + 0x68) : 0xFFFFu);
        LOG_WARN(b);
    }
    return nullptr;
}

// Actor aim update (RVA 0x399DD0, only caller RVA 0x399A30): runs per frame on an actor that has a weapon (+0xB70).
// Used to find the single-player actor, since *(g_level+0x38) is null in SP gameplay (verified 08:40).
using aim_t = uint64_t(__fastcall*)(uint8_t*);
static aim_t g_aim_orig = nullptr;
static uint64_t __fastcall aim_hook(uint8_t* actor) {
    for (auto& a : g_seen_actors) {
        if (a == actor) break;
        if (!a) {
            a = actor;
            char b[96];
            snprintf(b, sizeof(b), "engine: aim actor %p id 0x%X '%s'", actor, *(uint16_t*)(actor + 0xA0 + 0x68), entity_name(actor));
            LOG_INFO(b);
            break;
        }
    }
    return g_aim_orig(actor);
}

static bool install_player_slot_fix() {
    auto spp = find("48 89 5C 24 18 48 89 6C 24 20 56 57 41 55 41 56 41 57 48 83 EC 60 48 8B F2 44 8B F1 E8");
    auto rs = find("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 0F B7 41 08 8B F2");
    auto nc = find("80 3D ? ? ? ? 00 74 07 C6 05 ? ? ? ? 00 48 8D 0D ? ? ? ? E8");  // lea rcx,[net_core] at +16
    if (!spp || !rs || !nc) { LOG_ERROR("engine: player-slot fix patterns not found"); return false; }
    g_players = (PlayersVec*)(*nc + 23 + *(int32_t*)(*nc + 19) + 0x18);
    g_resize = (resize_t)*rs;
    if (MH_CreateHook((LPVOID)*spp, (LPVOID)&spp_hook, (LPVOID*)&g_spp_orig) != MH_OK || MH_EnableHook((LPVOID)*spp) != MH_OK) {
        LOG_ERROR("engine: send_props_pack hook failed");
        return false;
    }
    LOG_INFO("engine: player-slot fix installed");

    // net_core player lookup by entity (RVA 0x6B78F0): in MP mode it returns the slot whose actor id (+0x64) equals
    // the entity's id (+0x68). Slots without an actor hold 0xFFFF, so any entity without an id (0xFFFF) matched them
    // and callers dereferenced a null actor (client crash at RVA 0x39A2FD, aim-target code). An id-0xFFFF guard alone
    // didn't stop it, so: return "no player" whenever the found slot's actor doesn't resolve (callers handle null).
    if (auto ao = find("40 53 48 83 EC 20 48 8B D9 85 D2 0F 84 ? ? ? ? 44 0F B7 41 64 B8 FF FF 00 00 66 41 3B C0"))
        g_actor_of = (actor_of_t)*ao;
    if (auto lk = find("80 3D ? ? ? ? 00 4C 8B D2 4C 8B C9 74 4D 48 8B 02 48 85 C0 0F 84"); lk && g_actor_of) {
        if (MH_CreateHook((LPVOID)*lk, (LPVOID)&lookup_hook, (LPVOID*)&g_lookup_orig) == MH_OK && MH_EnableHook((LPVOID)*lk) == MH_OK)
            LOG_INFO("engine: player lookup guard installed");
    } else LOG_ERROR("engine: player lookup pattern not found");
    auto np = find("40 55 41 56 41 57 48 83 EC 30 45 33 F6 0F 29 74 24 20 F3 0F 10 35 ? ? ? ? 8B EA 4C 8B F9 45 85 C9");
    if (np && MH_CreateHook((LPVOID)*np, (LPVOID)&noplayer_hook, (LPVOID*)&g_noplayer_orig) == MH_OK &&
        MH_EnableHook((LPVOID)*np) == MH_OK)
        LOG_INFO("engine: no-player guard installed");
    else LOG_ERROR("engine: no-player guard pattern not found");
    AddVectoredExceptionHandler(0, av_veh);  // diagnostics only, see av_veh
    auto ac = find("40 53 56 57 48 83 EC 20 48 8B B9 88 00 00 00 48 8B F1 48 85 FF 0F 84 ? ? ? ? 48 81 C1 80 01");
    if (ac && MH_CreateHook((LPVOID)*ac, (LPVOID)&ammo_count_hook, (LPVOID*)&g_ammo_count_orig) == MH_OK &&
        MH_EnableHook((LPVOID)*ac) == MH_OK)
        LOG_INFO("engine: ammo count guard installed");
    else LOG_ERROR("engine: ammo count guard pattern not found");
    auto dp = find("C7 81 E0 09 00 00 00 00 00 00 48 8B 89 D8 08 00 00 48 8B 01 48 FF A0 A0 00 00 00"),
         dp2 = find("C7 81 E0 09 00 00 00 00 00 00 48 8B 89 D8 08 00 00 48 8B 01 48 FF A0 C8 00 00 00");
    if (!dp || !dp2 || MH_CreateHook((LPVOID)*dp, (LPVOID)&drop_path_hook<0>, (LPVOID*)&g_drop_path_orig[0]) != MH_OK || MH_EnableHook((LPVOID)*dp) != MH_OK ||
        MH_CreateHook((LPVOID)*dp2, (LPVOID)&drop_path_hook<1>, (LPVOID*)&g_drop_path_orig[1]) != MH_OK || MH_EnableHook((LPVOID)*dp2) != MH_OK)
        LOG_ERROR("engine: path guard failed");
    auto rc = find("40 53 48 83 EC 30 8B 05 ? ? ? ? 48 8B D9 39 81 04 02 00 00 76 48 E8");
    if (rc && MH_CreateHook((LPVOID)*rc, (LPVOID)&remove_cb_hook, (LPVOID*)&g_remove_cb_orig) == MH_OK &&
        MH_EnableHook((LPVOID)*rc) == MH_OK)
        LOG_INFO("engine: removal timer guard installed");
    else LOG_ERROR("engine: removal timer guard pattern not found");
    auto tr = find("40 57 48 81 EC A0 00 00 00 83 B9 44 08 00 00 00 48 8B F9 0F 84 ? ? ? ? 48 8B 81 D0 04 00 00");
    if (tr && MH_CreateHook((LPVOID)*tr, (LPVOID)&track_hook, (LPVOID*)&g_track_orig) == MH_OK &&
        MH_EnableHook((LPVOID)*tr) == MH_OK)
        LOG_INFO("engine: player-tracker guard installed");
    else LOG_ERROR("engine: player-tracker guard pattern not found");
    auto bp = find("40 53 57 41 56 48 83 EC 20 33 DB 89 5C 24 48 48 85 C9 74 06 48 8B 79 58 EB 02 33 FF 85 D2");
    if (bp && MH_CreateHook((LPVOID)*bp, (LPVOID)&block_player_hook, (LPVOID*)&g_block_player_orig) == MH_OK &&
        MH_EnableHook((LPVOID)*bp) == MH_OK)
        LOG_INFO("engine: script-block player fallback installed");
    else LOG_ERROR("engine: script-block player pattern not found");
    auto ab = find("40 55 41 54 41 55 48 83 EC 40 0F B7 81 12 01 00 00 33 ED 48 89 51 10 4C 8B E9 4D 8B A0 70 0B 00 00");
    if (ab && MH_CreateHook((LPVOID)*ab, (LPVOID)&ammo_bind_hook, (LPVOID*)&g_ammo_bind_orig) == MH_OK &&
        MH_EnableHook((LPVOID)*ab) == MH_OK)
        LOG_INFO("engine: ammo HUD guard installed");
    else LOG_ERROR("engine: ammo HUD guard pattern not found");
    if (auto la = find("40 53 48 83 EC 20 48 8B D9 E8 ? ? ? ? 81 63 68 FF FF FD FF 81 4B 68 00 00 05 00"))
        g_link_actor = (link_actor_t)*la;
    LOG_INFO(std::string("engine: link_actor ") + (g_link_actor ? "found" : "NOT FOUND"));
    auto aim = find("40 55 57 48 8D AC 24 A8 FC FF FF 48 81 EC 58 04 00 00 48 8B F9 48 8B 0D ? ? ? ? 48 8B 01 FF 90 D8 01 00 00");
    if (!aim || MH_CreateHook((LPVOID)*aim, (LPVOID)&aim_hook, (LPVOID*)&g_aim_orig) != MH_OK || MH_EnableHook((LPVOID)*aim) != MH_OK)
        LOG_ERROR("engine: aim hook failed");
    return true;
}

bool engine_set_bind_port(uint16_t port) {
    auto at = find("44 89 4C 24 20 53 57 48 83 EC 58 48 8B F9 B9 E0 2A 00 00 FF 15");
    if (!at || MH_CreateHook((LPVOID)*at, (LPVOID)&host_create_hook, (LPVOID*)&g_host_create_orig) != MH_OK ||
        MH_EnableHook((LPVOID)*at) != MH_OK) {
        LOG_ERROR("engine: enet_host_create hook failed");
        return false;
    }
    g_bind_port = port;
    if (port) LOG_INFO("engine: ENet bind port -> " + std::to_string(port));
    return true;
}

// Diagnostics: count net frames (RVA 0x6BB150, called by the main loop with &net_core).
static std::atomic<uint64_t> g_netframes{0};
using netframe_t = void(__fastcall*)(void*);
static netframe_t g_netframe_orig = nullptr;
static void __fastcall netframe_hook(void* nc) {
    ++g_netframes;
    // Network events (spawns) run 66 ms of game time after they were queued: net_core+0x108 { u16 seq; u32 time (+8);
    // void* data (+0x10) } x u16 count (+0x112), RVA 0x6B2490. A held game's clock stands still, so make them due now.
    for (int i = 0; g_held && g_net_time && i < *(uint16_t*)((uint8_t*)nc + 0x112); ++i) {
        uint32_t& t = *(uint32_t*)(*(uint8_t**)((uint8_t*)nc + 0x108) + i * 24 + 8);
        t = (std::min)(t, *g_net_time);
    }
    g_netframe_orig(nc);
}
// Diagnostics: log ENet events from enet_host_service (RVA 0x9410E0, called by RVA 0x6B5D00).
// ENetEvent { u32 type; ENetPeer* peer; u8 channel; u32 data; ENetPacket* packet; }
// ENetPacket { size_t refCount; u32 flags; u8* data; size_t dataLength; ... }
using service_t = int(__fastcall*)(void*, uint8_t*, uint32_t);
static service_t g_service_orig = nullptr;
static std::atomic<int> g_events_logged{0};
static std::atomic<uint64_t> g_service_calls{0};
// Client: the host's ENet disconnect (event type 2). The client keeps players=2 and its body after that (its level
// runs on alone), so this is the only sign that the host left. The process restarts afterwards, so never reset.
// Diagnostics: enet_peer_send(peer, channel, packet) (RVA 0x93DB60, resolved from its call in RVA 0x6B1D60).
using peer_send_t = int(__fastcall*)(void*, uint8_t, uint8_t*);
static peer_send_t g_peer_send_orig = nullptr;
static std::atomic<int> g_sends_logged{0};
static std::atomic<uint64_t> g_sends{0};

// Our own message channel on the engine's ENet connection (hybrid netcode, FINDINGS 1.4). The engine only uses
// channel 0 and queues every received packet without looking at the channel (RVA 0x6B5D00), so our packets go on
// channel 0 with a magic prefix and service_hook removes them before the engine sees them.
// Packet = kMsgMagic (4 bytes) + u8 type + payload. Reliable. Peers = the ones the engine itself sends to.
// shortcut: no message before the engine's first send to a peer; fine, the engine sends every net frame.
static const uint8_t kMsgMagic[4] = {0xFE, 'M', 'C', '1'};
enum : uint8_t { MSG_PING = 1, MSG_PONG = 2, MSG_ACT = 3, MSG_LEVEL = 4, MSG_STATE = 5, MSG_DIED = 6, MSG_REPLAY = 7, MSG_BYE = 8, MSG_KEY = 9, MSG_GUNS = 10 };
static std::mutex g_msg_mtx;
static std::vector<std::vector<uint8_t>> g_msg_out;  // queued by engine_msg_send, sent from peer_send_hook
static void* g_msg_peers[4] = {};                    // only touched on the net thread (send/service hooks)
static std::atomic<uint64_t> g_msg_tx{0}, g_msg_rx{0};
static std::atomic<uint64_t> g_engine_send_ms{0};  // last engine enet_peer_send (GetTickCount64)
struct ActLogged { uint32_t at, keep_ms; uint8_t body[13]; };  // at = game clock
static std::vector<ActLogged> g_act_log;             // host: each script block's last action in this level (g_msg_mtx)
static void act_log_clear() { std::lock_guard<std::mutex> lk(g_msg_mtx); g_act_log.clear(); }  // a level loads
static uint32_t game_clock() { return *(uint32_t*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFC1124); }  // ms, stands still in a pause
static std::vector<uint8_t> g_replay;                // host: MSG_REPLAY for the joining client (g_msg_mtx)
static std::vector<std::string> g_act_pending;       // client: received "@act ..." commands not run yet (g_msg_mtx)
static std::vector<std::vector<uint8_t>> g_guns_in;  // MSG_GUNS received, not applied yet (g_msg_mtx)
// ENet allocator callbacks the engine's ENet uses (enet_malloc/enet_free, set at RVA 0xFE6D20/0xFE6D28).
// shortcut: fixed RVAs of this exe build, like g_level; upgrade to a pattern if another build must work.
using enet_malloc_t = void*(__cdecl*)(size_t);
using enet_free_t = void(__cdecl*)(void*);
static enet_malloc_t enet_malloc_fn() { return *(enet_malloc_t*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFE6D20); }
static enet_free_t enet_free_fn() { return *(enet_free_t*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFE6D28); }

// enet_packet_destroy, as the engine does it after copying a packet (RVA 0x6B5D00):
// ENetPacket { size_t refCount; u32 flags; u8* data; size_t dataLength; void(*freeCallback)(ENetPacket*); void* userData; }
static void msg_packet_destroy(uint8_t* pkt) {
    if (auto cb = *(void(__cdecl**)(uint8_t*))(pkt + 32)) cb(pkt);
    if (!(*(uint32_t*)(pkt + 8) & 4)) enet_free_fn()(*(void**)(pkt + 16));  // 4 = ENET_PACKET_FLAG_NO_ALLOCATE
    enet_free_fn()(pkt);
}

static void guns_received(std::vector<std::vector<uint8_t>>& out) { std::lock_guard<std::mutex> lk(g_msg_mtx); out.swap(g_guns_in); }

// enet_packet_create + enet_peer_send on channel 0. Reliable (flag 1): ENet sends reliable data first and then drops every
// unreliable packet of the same channel that was queued before it, so each of our messages costs the engine one of its own
// world updates. Fine for single events; a 60 Hz stream froze the client's world (send one unsequenced, flag 2).
static bool msg_send_raw(void* peer, const std::vector<uint8_t>& m) {
    auto* pkt = (uint8_t*)enet_malloc_fn()(48);
    if (!pkt) return false;
    memset(pkt, 0, 48);
    auto* data = (uint8_t*)enet_malloc_fn()(m.size());
    if (!data) { enet_free_fn()(pkt); return false; }
    memcpy(data, m.data(), m.size());
    *(uint32_t*)(pkt + 8) = 1;
    *(uint8_t**)(pkt + 16) = data;
    *(size_t*)(pkt + 24) = m.size();
    if (g_peer_send_orig(peer, 0, pkt) < 0) { msg_packet_destroy(pkt); return false; }  // refCount 0: still ours
    ++g_msg_tx;
    return true;
}

// ENetPeer { ENetListNode dispatchList; ENetHost* host; ... }: a peer of an ENet host that was destroyed (local
// "disconnect") must not be used. net_core+0 = the current ENetHost*.
static bool msg_peer_live(void* p) {
    void* host = g_players ? *(void**)((uint8_t*)g_players - 0x18) : nullptr;
    return p && host && (uintptr_t)host != 1 && *(void**)((uint8_t*)p + 16) == host;
}
static void msg_send_all(const std::vector<uint8_t>& m) {
    for (void*& p : g_msg_peers) {
        if (p && !msg_peer_live(p)) { LOG_INFO("coopmsg: dropping a peer of an old ENet host"); p = nullptr; }
        if (p) msg_send_raw(p, m);
    }
}
static void msg_forget_peers() { for (void*& p : g_msg_peers) p = nullptr; }

static std::vector<uint8_t> msg_make(uint8_t type, const void* data, size_t len) {
    std::vector<uint8_t> m(kMsgMagic, kMsgMagic + 4);
    m.push_back(type);
    m.insert(m.end(), (const uint8_t*)data, (const uint8_t*)data + len);
    return m;
}

static void msg_handle(void* peer, const uint8_t* p, size_t len) {
    ++g_msg_rx;
    uint8_t type = p[4];
    const uint8_t* body = p + 5;
    size_t n = len - 5;
    static int logged = 0;
    if (type == MSG_PING && n >= 4) {
        uint32_t seq = *(const uint32_t*)body;
        if (logged++ < 20) LOG_INFO("coopmsg ping seq=" + std::to_string(seq) + " -> pong");
        engine_msg_send(MSG_PONG, &seq, 4);  // sent from the engine's send path, see msg_flush
    } else if (type == MSG_PONG && n >= 4) {
        g_ping_ms = (int)(GetTickCount64() - g_ping_at);
        if (logged++ < 20) LOG_INFO("coopmsg pong seq=" + std::to_string(*(const uint32_t*)body));
    } else if (type == MSG_BYE) {
        coop_notice("The host ended the session.");
        coop_run("@leave");
    } else if (type == MSG_DIED) {  // from the client
        LOG_INFO("coopmsg partner died");
        g_partner_died = true;
    } else if (type == MSG_STATE && n >= 1) {
        if (g_partner.exchange(body[0]) != body[0]) LOG_INFO("coopmsg partner state " + std::to_string(body[0]));
    } else if (type == MSG_LEVEL) {  // host: its new level is up and hosted
        LOG_INFO(std::string("coopmsg level ready") + (g_level_follow ? "" : " (not following, ignored)"));
        if (g_level_follow) g_level_ready = true;
    } else if (type == MSG_GUNS && n >= 2 && n % 3 == 2) {
        std::lock_guard<std::mutex> lk(g_msg_mtx);
        if (g_guns_in.size() < 64) g_guns_in.emplace_back(body, body + n);
    } else if ((type == MSG_ACT || type == MSG_KEY) && g_level_follow) {
        // following a level change: these belong to the host's new level; the rejoin replays them
    } else if (type == MSG_KEY && n >= 14) {  // {ActKey; u8 action; u8 1 = pressed, 2 = released}
        char b[80];
        snprintf(b, sizeof(b), "@key_press %X %u %u %X %X %u", *(const uint16_t*)body, *(const uint16_t*)(body + 2), *(const uint16_t*)(body + 4),
                 *(const uint32_t*)(body + 8), body[12], body[13]);
        if (engine_hosting()) { engine_exec(b); return; }
        std::lock_guard<std::mutex> lk(g_msg_mtx);  // in order with the actions that follow it
        if (g_act_pending.size() < 4096) g_act_pending.push_back(b);
    } else if (type == MSG_ACT || type == MSG_REPLAY) {  // {u8 slot code; ActKey} each, in a replay + u32 age in ms; only the host sends these
        // They arrive while our level still loads: engine_tick runs them once we are in session.
        std::lock_guard<std::mutex> lk(g_msg_mtx);
        const size_t each = type == MSG_ACT ? 13 : 17;
        if (type == MSG_REPLAY) {
            LOG_INFO("coopmsg replay of " + std::to_string(n / each) + " actions, " + std::to_string(g_act_pending.size()) + " older ones dropped");
            g_act_pending.clear();
        }
        for (; n >= each; n -= each, body += each) {
            char b[80];
            snprintf(b, sizeof(b), "@act %u %X %u %u %X %u", body[0], *(const uint16_t*)(body + 1), *(const uint16_t*)(body + 3),
                     *(const uint16_t*)(body + 5), *(const uint32_t*)(body + 9), type == MSG_REPLAY ? *(const uint32_t*)(body + 13) : 0);
            if (g_act_pending.size() < 4096) g_act_pending.push_back(b);
        }
    } else if (logged++ < 20) {
        LOG_INFO("coopmsg unknown type=" + std::to_string(type) + " len=" + std::to_string(len));
    }
}

// Called after the engine's own enet_peer_send, so we only touch ENet in the context where the engine sends (the
// send job may run on another thread than enet_host_service). Sends queued messages, plus a ping every 5 s.
static void msg_flush() {
    // Nobody to send to. A partner that is connecting gets it all later: its replay is made before the engine's first send.
    if (std::none_of(std::begin(g_msg_peers), std::end(g_msg_peers), msg_peer_live)) {
        std::lock_guard<std::mutex> lk(g_msg_mtx);
        if (!g_partner_here) g_msg_out.clear();
        return;
    }
    std::vector<std::vector<uint8_t>> out;
    std::vector<uint8_t> replay;
    { std::lock_guard<std::mutex> lk(g_msg_mtx); out.swap(g_msg_out); replay.swap(g_replay); }
    if (!replay.empty()) msg_send_all(replay);
    for (auto& m : out) msg_send_all(m);
    static uint64_t next_ping = 0;
    static uint32_t seq = 0;
    uint64_t now = GetTickCount64();
    if (now >= next_ping) { next_ping = now + 5000; ++seq; g_ping_at = now; msg_send_all(msg_make(MSG_PING, &seq, 4)); }
}

// Host, right before the quick save for a joining client is written: that world holds what the scripts did so far, so older
// actions must not reach the client. What it lacks comes with the replay, see act_replay_ms.
static void act_replay_make() {
    std::lock_guard<std::mutex> lk(g_msg_mtx);
    g_msg_out.erase(std::remove_if(g_msg_out.begin(), g_msg_out.end(), [](auto& m) { return m[4] == MSG_ACT; }), g_msg_out.end());
    g_replay = msg_make(MSG_REPLAY, nullptr, 0);
    for (auto& a : g_act_log) {
        uint32_t age = game_clock() - a.at;
        if (age > a.keep_ms) continue;
        g_replay.insert(g_replay.end(), a.body, a.body + sizeof(a.body));
        g_replay.insert(g_replay.end(), (uint8_t*)&age, (uint8_t*)&age + 4);
    }
}

bool engine_msg_send(uint8_t type, const void* data, size_t len) {
    std::lock_guard<std::mutex> lk(g_msg_mtx);
    if (g_msg_out.size() > 4096) return false;  // nobody takes them: drop instead of growing
    // Actions come in bursts, and every reliable message costs a world update (msg_send_raw): put them into one.
    if (type == MSG_ACT && !g_msg_out.empty() && g_msg_out.back()[4] == MSG_ACT && g_msg_out.back().size() < 1000)
        g_msg_out.back().insert(g_msg_out.back().end(), (const uint8_t*)data, (const uint8_t*)data + len);
    else g_msg_out.push_back(msg_make(type, data, len));
    return true;
}

// ENet drops a peer that has not acknowledged a packet for 5 s, at the latest 20 s (constants in RVA 0x93E8xx). A game does
// not answer while it loads a level, so give it two minutes then. Not always: a crashed partner's body should go soon.
static void peer_timeouts(uint32_t fast, uint32_t slow) {
    auto* exe = (uint8_t*)GetModuleHandleA(nullptr);
    auto *max = (uint32_t*)(exe + 0x93E949), *min = (uint32_t*)(exe + 0x93E96E);
    static const bool ok = [&] {
        DWORD old;
        return *max == 20000 && *min == 5000 && VirtualProtect(max, 0x30, PAGE_EXECUTE_READWRITE, &old);
    }();
    if (ok && *min != fast) { *min = fast; *max = slow; }
}

static int __fastcall service_hook(void* host, uint8_t* ev, uint32_t timeout) {
    ++g_service_calls;
    if (g_partner == LOADING || !g_level_running) peer_timeouts(kLoadLimitMs, kLoadLimitMs); else peer_timeouts(10000, 20000);
    static int states[4] = {};
    for (int i = 0; i < 4; ++i)
        if (int st = slot_state(i); st != states[i]) {
            LOG_INFO("net: slot " + std::to_string(i) + " state " + std::to_string(states[i]) + " -> " + std::to_string(st));
            states[i] = st;
        }
    // The engine stops sending to a peer it has no player slot for (host after re-hosting a level: "players 2 -> 1"),
    // and then nothing would carry our messages. Flush here too, but only while the engine's send path is idle.
    if (GetTickCount64() - g_engine_send_ms > 200) msg_flush();
    for (;;) {
        int r = g_service_orig(host, ev, timeout);
        if (r <= 0 || !ev) return r;
        uint32_t type = *(uint32_t*)ev;
        void* peer = *(void**)(ev + 8);
        static void* partner_peer = nullptr;
        if (type == 1) {
            // 4A starts a connection with a round trip of 50 ms (ENet itself with 500), so a slower line looks congested from the
            // first packet on. The throttle fell to 0: at 120 ms the world (440 KB) took 25 s, one packet per round trip, and 31 of
            // 32 unreliable packets were thrown away. Start open and never step down.
            *(uint32_t*)((uint8_t*)peer + 0x8C) = 32;  // packetThrottle
            *(uint32_t*)((uint8_t*)peer + 0xA0) = 0;   // packetThrottleDeceleration
        }
        if (type == 1 && local_slot() == 0) {
            static uint32_t partner_ip = 0;
            const uint32_t ip = *(uint32_t*)((uint8_t*)peer + 0x24);  // ENetPeer::address
            if (g_partner_here && ip != partner_ip) {  // from the same address it is the partner again, after a crash
                LOG_INFO("net: a third player is turned away");
                ((void(__fastcall*)(void*, uint32_t))((uint8_t*)GetModuleHandleA(nullptr) + 0x93D380))(peer, kFull);  // enet_peer_disconnect_now
                continue;
            }
            partner_ip = ip;
            partner_peer = peer;
            g_partner = LOADING, g_partner_here = true;
        }
        if (type == 2) {
            if (*(uint32_t*)(ev + 20) == kFull) g_refused = true;
            // the partner's crashed game can time out after its new one has joined
            if (local_slot() != 0 || peer == partner_peer) g_partner_here = false;
            if (local_slot() >= 1) {
                g_host_gone = true;
                hold(true);  // before the engine takes the event and the next frame runs, see want_hold
            }
            for (void*& p : g_msg_peers) if (p == peer) p = nullptr;
        }
        uint8_t* pkt = *(uint8_t**)(ev + 24);
        size_t len = (type == 3 && pkt) ? *(size_t*)(pkt + 24) : 0;
        uint8_t* data = len ? *(uint8_t**)(pkt + 16) : nullptr;
        if (data && len >= 5 && memcmp(data, kMsgMagic, 4) == 0) {  // ours: handle, free, service again
            msg_handle(peer, data, len);
            msg_packet_destroy(pkt);
            continue;
        }
        if (type == 3 && g_level_follow) { msg_packet_destroy(pkt); continue; }  // host's next level: not for us
        uint8_t first = data ? *data : 0;
        if (type != 3 || len > 4096 || g_events_logged++ < 150)
            LOG_INFO("enet event type=" + std::to_string(type) + " ch=" + std::to_string(ev[16]) +
                     " len=" + std::to_string(len) + " msg=" + std::to_string(first));
        return r;
    }
}

static int __fastcall peer_send_hook(void* peer, uint8_t ch, uint8_t* pkt) {
    ++g_sends;
    bool known = false;
    for (void* p : g_msg_peers) known |= p == peer;
    for (void*& p : g_msg_peers) if (!known && !p) { p = peer; known = true; }
    size_t len = pkt ? *(size_t*)(pkt + 24) : 0;
    uint8_t first = (len && *(uint8_t**)(pkt + 16)) ? **(uint8_t**)(pkt + 16) : 0;
    if (len > 4096 || g_sends_logged++ < 60)
        LOG_INFO("enet send ch=" + std::to_string(ch) + " len=" + std::to_string(len) + " msg=" + std::to_string(first));
    g_engine_send_ms = GetTickCount64();
    int r = 0;
    if (g_level_follow && local_slot() >= 1) msg_packet_destroy(pkt);  // our old level's state: keep it from the host
    else r = g_peer_send_orig(peer, ch, pkt);
    msg_flush();
    return r;
}

// Diagnostics: net send job (RVA 0x6B4D00, queued every net frame). Gate: time global RVA 0xFC1124 >= [net_core+0xC].
using send_job_t = void(__fastcall*)(uint8_t*);
static send_job_t g_send_job_orig = nullptr;
static std::atomic<uint64_t> g_send_jobs{0};
static std::atomic<uint32_t> g_last_next_send{0};
static void __fastcall send_job_hook(uint8_t* nc) {
    ++g_send_jobs;
    // paused: the game clock stands still and would never reach the next send time, but the joining client needs data
    static uint64_t next = 0;
    if (g_held && GetTickCount64() >= next) { next = GetTickCount64() + 50; *(uint32_t*)(nc + 0xC) = 0; }
    g_last_next_send = *(uint32_t*)(nc + 0xC);
    g_send_job_orig(nc);
}

// Bot input: fake XInput pad 0 (metro.exe imports XInputGetState = xinput1_3 ordinal 2; keyboard/mouse are DirectInput8,
// which needs focus). After the first "@pad" the pad stays "connected" (idle) so the game doesn't see it come and go.
struct FakePad { uint32_t packet; uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; };
static std::mutex g_pad_mutex;
static FakePad g_pad{};
static bool g_pad_on = false;
static uint64_t g_pad_until = 0;
using xgs_t = DWORD(WINAPI*)(DWORD, void*);
static xgs_t g_xgs_orig = nullptr;
// "@aim <id hex> <ms>": look at entity <id> with the right stick. Error = angle between the camera's direction and the
// direction from the camera to the target, sideways and up/down; stick right makes the sideways one shrink.
static unsigned g_aim_id = 0xFFFF;
static float g_aim_err = 0;
static void aim_step() {
    uint8_t* t = entity_by_id(g_aim_id);
    if (!controlled() || !t) { g_pad.rx = g_pad.ry = 0; return; }
    const float* cam = (const float*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFC1170);  // position, direction
    const float fx = cam[4], fz = cam[6], *p = (const float*)(t + 0xF0);
    const float dx = p[0] - cam[0], dy = p[1] + (is_player(t) ? 1.3f : 0) - cam[1], dz = p[2] - cam[2];  // a player: the chest
    const float err = atan2f(fx * dz - fz * dx, fx * dx + fz * dz);
    const float up = atan2f(dy, hypotf(dx, dz)) - asinf((std::max)(-1.f, (std::min)(1.f, cam[5])));
    g_aim_err = (std::max)(fabsf(err), fabsf(up));
    auto stick = [](float e) { return (int16_t)(fabsf(e) < 0.02f ? 0 : (e > 0 ? 1 : -1) * (std::min)(32000.f, 13000 + fabsf(e) * 40000)); };
    g_pad.rx = stick(-err);
    g_pad.ry = stick(up);
}

static DWORD WINAPI xgs_hook(DWORD user, void* state) {
    if (user == 0 && g_pad_on && state) {
        std::lock_guard<std::mutex> lock(g_pad_mutex);
        if (GetTickCount64() >= g_pad_until) {
            if (g_aim_id != 0xFFFF) {
                char b[96];
                snprintf(b, sizeof(b), "engine: aim %X done, error %.2f rad", g_aim_id, g_aim_err);
                LOG_INFO(b);
                g_aim_id = 0xFFFF;
            }
            g_pad.buttons = 0; g_pad.lx = g_pad.ly = g_pad.rx = g_pad.ry = 0; g_pad.lt = g_pad.rt = 0;
        } else if (g_aim_id != 0xFFFF) aim_step();
        ++g_pad.packet;
        memcpy(state, &g_pad, sizeof(g_pad));
        return ERROR_SUCCESS;
    }
    return g_xgs_orig(user, state);
}
static void aim_command(unsigned id, unsigned ms) {
    pad_command("0 0 0 " + std::to_string(ms));  // hooks XInput if needed; idle pad for <ms>
    std::lock_guard<std::mutex> lock(g_pad_mutex);
    g_aim_id = id;
}
static void pad_command(const std::string& args) {  // "<buttons hex> <lx> <ly> <ms> [rx ry lt rt]" (sticks -32768..32767)
    if (!g_xgs_orig) {
        HMODULE x = LoadLibraryA("xinput1_3.dll");
        LPVOID f = x ? (LPVOID)GetProcAddress(x, (LPCSTR)2) : nullptr;
        if (!f || MH_CreateHook(f, (LPVOID)&xgs_hook, (LPVOID*)&g_xgs_orig) != MH_OK || MH_EnableHook(f) != MH_OK) {
            LOG_ERROR("engine: XInputGetState hook failed");
            return;
        }
    }
    unsigned b = 0; int lx = 0, ly = 0, ms = 0, rx = 0, ry = 0, lt = 0, rt = 0;  // optional: right stick, triggers 0..255
    sscanf_s(args.c_str(), "%x %d %d %d %d %d %d %d", &b, &lx, &ly, &ms, &rx, &ry, &lt, &rt);
    std::lock_guard<std::mutex> lock(g_pad_mutex);
    g_pad.buttons = (uint16_t)b; g_pad.lx = (int16_t)lx; g_pad.ly = (int16_t)ly; g_pad.rx = (int16_t)rx; g_pad.ry = (int16_t)ry;
    g_pad.lt = (uint8_t)lt; g_pad.rt = (uint8_t)rt;
    g_pad_until = GetTickCount64() + ms;
    g_pad_on = true;
    LOG_INFO("engine: pad buttons=0x" + args);
}

// Diagnostics: hardware write-watchpoint (DR0) on one address in every thread; logs the first writers' RVAs.
static uintptr_t g_watch_addr = 0;
static std::atomic<int> g_watch_hits{0};
static void av_unwind(char* b, size_t cap, CONTEXT w, uintptr_t base);
static LONG CALLBACK watch_veh(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !(e->ContextRecord->Dr6 & 1))
        return EXCEPTION_CONTINUE_SEARCH;
    if (g_watch_hits++ < 8) {
        uintptr_t base = (uintptr_t)GetModuleHandleA(nullptr);
        char buf[700];
        sprintf_s(buf, "watch: write to %p by rip RVA 0x%llX (value now %u) tid %lu", (void*)g_watch_addr,
                  (unsigned long long)(e->ContextRecord->Rip - base), *(uint32_t*)g_watch_addr, GetCurrentThreadId());
        LOG_INFO(buf);
        av_unwind(buf, sizeof(buf), *e->ContextRecord, base);
        LOG_INFO(buf);
    }
    e->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
// Crash diagnostics: log the first access violations (first chance, so handled ones show up too) with registers and the
// unwound call stack as metro.exe RVAs.
// (own function: MSVC allows no __try next to C++ objects)
static void av_unwind(char* b, size_t cap, CONTEXT w, uintptr_t base) {
    int len = snprintf(b, cap, "engine: stack (rvas, m = not metro.exe):");
    __try {
        for (int i = 0; i < 28 && w.Rip && len < 660; ++i) {
            uintptr_t r = w.Rip - base;
            len += snprintf(b + len, cap - len, r < 0x1600000 ? " %llX" : " m%llX", (unsigned long long)(r < 0x1600000 ? r : w.Rip));
            DWORD64 img = 0, frame = 0;
            void* hd = nullptr;
            auto* f = RtlLookupFunctionEntry(w.Rip, &img, nullptr);
            if (f) RtlVirtualUnwind(UNW_FLAG_NHANDLER, img, w.Rip, f, &w, &hd, &frame, nullptr);
            else { w.Rip = *(DWORD64*)w.Rsp; w.Rsp += 8; }  // leaf, or a call to a garbage address
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static LONG CALLBACK av_veh(EXCEPTION_POINTERS* e) {
    static std::atomic<int> n{0};
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || n++ >= 40) return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t base = (uintptr_t)GetModuleHandleA(nullptr);
    auto* c = e->ContextRecord;
    char b[700];
    snprintf(b, sizeof(b), "engine: AV rva %llX addr %llX rcx=%llX rdx=%llX rbx=%llX rdi=%llX rsi=%llX", (unsigned long long)(c->Rip - base),
             (unsigned long long)e->ExceptionRecord->ExceptionInformation[1], (unsigned long long)c->Rcx, (unsigned long long)c->Rdx,
             (unsigned long long)c->Rbx, (unsigned long long)c->Rdi, (unsigned long long)c->Rsi);
    LOG_INFO(b);
    av_unwind(b, sizeof(b), *c, base);
    LOG_INFO(b);
    return EXCEPTION_CONTINUE_SEARCH;
}

void engine_watch_write(uintptr_t addr) {
    g_watch_addr = addr;
    AddVectoredExceptionHandler(1, watch_veh);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te{sizeof(te)};
    int n = 0;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, te.th32ThreadID);
        if (!t) continue;
        SuspendThread(t);
        CONTEXT c{}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        if (GetThreadContext(t, &c)) {
            c.Dr0 = addr;
            c.Dr7 = (c.Dr7 & ~0xF0003ull) | 1 | (1ull << 16) | (3ull << 18);  // L0, RW0=write, LEN0=4 bytes
            if (SetThreadContext(t, &c)) ++n;
        }
        ResumeThread(t);
        CloseHandle(t);
    }
    CloseHandle(snap);
    LOG_INFO("watch: DR0 set on " + std::to_string(n) + " threads");
}

static void engine_watch_net_time() { if (g_net_time) engine_watch_write((uintptr_t)g_net_time); }

// Script actions (FINDINGS 7.1). An entity's script is one or more graphs (vtable RVA 0xE2EA28): +8 blocks[],
// +0x12 count (u16), +0x58 owner entity; block+0x10 = its graph. The factory RVA 0x752D50(graph, stream, version) creates a
// block: it reads a u32 clsid, finds the class in the sorted registry (RVA 0x6C8BF0: {u32 clsid; pad; factory*} x count u16
// @+10) and calls factory->vtbl[0]. Factory: +8 clsid, +0x10 interned name ("actions/player/hide subj"). Graphs are also
// cloned from loaded templates without the factory. For "actions/" classes we patch vtable slots +0x170 (activate; RVA
// 0x6D040 for actor actions, which runs vtbl+0x198 on each target) and +0x178 (deactivate) with one detour.
// A block is the same one on both machines if the owner's entity id, the graph's size, the block's index in it and its
// class match. The order in which blocks are created is not: a client creates them from the host's quick save.
using graph_fn_t = void(__fastcall*)(uint8_t*);
static graph_fn_t g_graph_start_orig = nullptr, g_graph_free_orig = nullptr;
using act_slot_t = uint64_t(__fastcall*)(uint8_t*, uint64_t, uint64_t, uint64_t);
struct ActKey { uint16_t owner, count, index, pad; uint32_t cls; };  // cls = vtable RVA
static std::mutex g_act_mtx;
static std::unordered_set<uint8_t*> g_graphs;                 // live graphs: started, not destroyed yet
static std::unordered_map<uint8_t*, std::string> g_act_name;  // class (vtable) -> registered name
static std::unordered_map<uintptr_t, act_slot_t> g_act_orig;  // &vtable slot -> original function
static std::atomic<int> g_act_logged{0};

static bool act_key(uint8_t* a, ActKey* k) {
    __try {
        uint8_t* g = *(uint8_t**)(a + 0x10);
        uint8_t* o = g ? *(uint8_t**)(g + 0x58) : nullptr;
        if (!o) return false;
        k->count = *(uint16_t*)(g + 0x12);
        k->index = 0;
        while (k->index < k->count && (*(uint8_t***)(g + 8))[k->index] != a) ++k->index;
        k->owner = *(uint16_t*)(o + 0x108);
        k->pad = 0;
        k->cls = (uint32_t)(*(uintptr_t*)a - (uintptr_t)GetModuleHandleA(nullptr));
        return k->index < k->count;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static uint8_t* act_find_in(uint8_t* g, const ActKey& k) {
    __try {
        uint8_t* o = *(uint8_t**)(g + 0x58);
        if (!o || *(uint16_t*)(g + 0x12) != k.count || *(uint16_t*)(o + 0x108) != k.owner) return nullptr;
        uint8_t* a = (*(uint8_t***)(g + 8))[k.index];
        return a && *(uintptr_t*)a - (uintptr_t)GetModuleHandleA(nullptr) == k.cls ? a : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static bool is_player(uint8_t* e) { return e && *(uint8_t**)e == (uint8_t*)GetModuleHandleA(nullptr) + 0xA81F08; }
static bool carried_by_player(uint8_t* e) {  // the player itself, or what hangs on it
    for (int i = 0; e && i < 8; ++i) {
        if (is_player(e)) return true;
        uint8_t* h = *(uint8_t**)(e + 0x118);  // parent
        e = h && *(uint8_t**)h ? *(uint8_t**)h - 0xA0 : nullptr;
    }
    return false;
}
// Script triggers about "the player" (has target, gas mask, ammo, ...) wait in lists on the player's body and enter them
// when they start. A client's scripts start before it has a body, and the new body after a death has empty lists: no prompt
// at a case and no way to open it. "input" and "ladder" wait in lists of the level instead and must not enter them twice.
static std::unordered_set<uint8_t*> g_player_triggers;  // their vtables (g_act_mtx)
static void player_triggers_follow() {  // client, every frame, game thread
    static uint8_t* last = nullptr;  // only compared, except when it still is an entity
    static uint16_t last_id = 0xFFFF;
    uint8_t* me = g_client_world && local_slot() >= 1 && has_body() ? controlled() : nullptr;
    if (!me || (me == last && *(uint16_t*)(me + 0x108) == last_id)) return;
    std::vector<uint8_t*> blocks;
    {
        std::lock_guard<std::mutex> lk(g_act_mtx);
        for (uint8_t* g : g_graphs) {
            if (is_player(*(uint8_t**)(g + 0x58))) continue;  // their own scripts have started with them
            for (int i = 0; i < *(uint16_t*)(g + 0x12); ++i)
                if (uint8_t* b = (*(uint8_t***)(g + 8))[i]; b && g_player_triggers.count(*(uint8_t**)b) && b[0x60] == 1) blocks.push_back(b);
        }
    }
    auto call = [](uint8_t* b, int slot) { ((void(__fastcall*)(uint8_t*))(*(void***)b)[slot / 8])(b); };
    uint8_t** ctl = (uint8_t**)(*(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD820) + 0x38);
    if (last && entity_by_id(last_id) == last) {
        *ctl = last;
        for (uint8_t* b : blocks) call(b, 0x38);
        *ctl = me;
    }
    // The first +0x30 can make the engine notice that "the player" exists now, and then it enters the trigger by itself as
    // well. +0x38 takes out all of its entries, so in the end it is in the list once.
    for (uint8_t* b : blocks) { call(b, 0x30); call(b, 0x38); call(b, 0x30); }
    LOG_INFO("engine: " + std::to_string(blocks.size()) + " script triggers wait for our player now");
    last = me;
    last_id = *(uint16_t*)(me + 0x108);
}
static void act_patch_all();
static void __fastcall graph_start_hook(uint8_t* g) {  // RVA 0x752C20: a loaded or cloned graph links and starts its blocks
    static bool once = (act_patch_all(), true);
    (void)once;
    { std::lock_guard<std::mutex> lk(g_act_mtx); g_graphs.insert(g); }
    g_graph_start_orig(g);
}
static void __fastcall graph_free_hook(uint8_t* g) {  // RVA 0x5A8A0: destructor
    { std::lock_guard<std::mutex> lk(g_act_mtx); g_graphs.erase(g); }
    g_graph_free_orig(g);
}
static std::string act_str(const std::string& name, const ActKey& k) {
    char b[64];
    uint8_t* me = controlled();
    snprintf(b, sizeof(b), me && *(uint16_t*)(me + 0x108) == k.owner ? "' of me %u/%u" : "' of %X %u/%u",
             me && *(uint16_t*)(me + 0x108) == k.owner ? k.index : k.owner,
             me && *(uint16_t*)(me + 0x108) == k.owner ? k.count : k.index, k.count);
    return "'" + name + b;
}

static std::string interned_text(uint8_t* o) { return o ? (const char*)o + 0x14 : ""; }  // hash u32 at +0x10, text at +0x14

// The host runs the story, the client runs the host's actions and not its own: its copy of the scripts lags behind,
// stops at signals that only the host's NPCs give, and rolls its own dice. These stay with the host altogether:
static bool act_host_only(const std::string& n) {
    for (const char* p : {"actions/engine/quick", "actions/engine/pause", "actions/engine/show ", "actions/engine/disable save",
                          "actions/engine/console", "actions/engine/achievement", "actions/engine/check achievement", "actions/net"})
        if (n.rfind(p, 0) == 0) return true;
    return false;
}
// What a player's own scripts do to that player's screen, sound, menus and saves only.
static bool act_own_screen(const std::string& n) {
    for (const char* p : {"actions/player/", "actions/hud/", "actions/ui/", "actions/music/", "actions/engine/show ", "actions/engine/disable save",
                          "actions/engine/set background music", "actions/engine/play hud", "actions/engine/wipe hud", "actions/engine/move2camera"})
        if (n.rfind(p, 0) == 0) return true;
    return false;
}
// For how long (ms of game time) a joining client still has to be told about an action. The quick save it loads holds the
// world, but no running animations, effects and sounds, and nothing that was done to its own body, a fresh copy of ours.
static uint32_t act_replay_ms(const std::string& n, bool mine) {
    auto is = [&](std::initializer_list<const char*> l) { for (const char* p : l) if (n.rfind(p, 0) == 0) return true; return false; };
    // in the save already, and wrong if done twice
    if (is({"actions/engine/signal", "actions/toggle", "actions/activate", "actions/entity/hit", "actions/entity/explode",
            "actions/player/data", "actions/player/points", "actions/player/purge", "actions/player/savepos"})) return 0;
    if (is({"actions/entity/play[P]/motion", "actions/entity/attach", "actions/entity/detach", "actions/npc[Q]/play cover path"})) return 120000;
    if (is({"actions/entity/play[P]/", "actions/engine/play", "actions/hud/", "actions/ui/", "actions/player/play hud"})) return 3000;
    return mine || is({"actions/player/"}) ? UINT32_MAX : 3000;
}
// Slots with an action's code: +0x170 activate, +0x178 deactivate. The block's inputs call +0x188 / +0x190, which mostly
// just queue a call of the first two, but in a few classes run the action right there. Sent as an index into this list.
static const int kActSlots[] = {0x178, 0x170, 0x188, 0x190};
static const char* const kActSlotName[] = {"off ", "on ", "on* ", "off* "};
static uint8_t* g_act_from_host = nullptr;  // game thread: the block act_run_local runs; blocks it starts in turn are not it
static uint32_t g_act_age_ms = 0;           // ... and how long ago the host ran it (replay for a late joiner)
static std::unordered_map<uint8_t*, std::pair<uint64_t, int>> g_act_last;      // client: block -> {when, slot} (g_act_mtx)
// Client: our player's scripts run here, on the host's copy of our body and on the host's own player, and each of them
// gives us the same action at nearly the same time. True for the first one only.
static bool act_first(uint8_t* a, int slot) {
    std::lock_guard<std::mutex> lk(g_act_mtx);
    auto& l = g_act_last[a];
    uint64_t now = GetTickCount64();
    if (l.second == slot && now - l.first < 400) return false;
    l = {now, slot};
    return true;
}

// An action that an animation event fires (a mug put down, a step sound). Each game's animation system finds its own
// frame to change into the next motion, so an NPC on the client runs 0.1 to 1.7 s behind or ahead of the host's: the mug
// was let go in mid-air. The client does these when its own copy of the animation gets there. The host's message only
// makes sure that they happen: kAnimWaitMs of game time later, if the animation has not done it by then.
static const uint32_t kAnimWaitMs = 3000;
struct AnimAct { ActKey k; unsigned code; uint32_t at; std::string host_args; };  // host_args empty = our animation did it
static std::vector<AnimAct> g_anim_acts;  // client (g_act_mtx)
static bool anim_tied(uint8_t* a, const std::string& name) {
    if (name.rfind("actions/entity/", 0) != 0) return false;
    __try {
        uint8_t* g = *(uint8_t**)(a + 0x10);
        for (int i = 0; i < *(uint16_t*)(g + 0x12); ++i) {
            uint8_t* t = (*(uint8_t***)(g + 8))[i];
            if (!t || *(uint8_t**)t != (uint8_t*)GetModuleHandleA(nullptr) + 0xE41F18) continue;  // triggers/event/anim, fixed RVA
            uint8_t*** links = *(uint8_t****)(t + 0x30);  // what it fires: link+0 = the block; count u16 at +0x3A
            for (int j = 0; j < *(uint16_t*)(t + 0x3A); ++j)
                if (links[j][0] == a) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
// One side has reached this action: the host (its message, host_args) or our animation (null). True = the other one hadn't.
static bool anim_act(const ActKey& k, unsigned code, const std::string* host_args) {
    std::lock_guard<std::mutex> lk(g_act_mtx);
    uint32_t now = game_clock();
    for (size_t i = 0; i < g_anim_acts.size(); ++i) {
        AnimAct& w = g_anim_acts[i];
        if (w.host_args.empty() && now - w.at > kAnimWaitMs) { g_anim_acts.erase(g_anim_acts.begin() + i--); continue; }
        if (w.code != code || memcmp(&w.k, &k, sizeof(k)) != 0) continue;
        if (w.host_args.empty() == !host_args) { w.at = now; return true; }  // the same side again
        g_anim_acts.erase(g_anim_acts.begin() + i);
        return false;
    }
    g_anim_acts.push_back({k, code, now, host_args ? *host_args : ""});
    return true;
}

// Diagnostics: ids of the entities an actor action works on (target links at block+0x68), " -> 80B F206".
static int act_target_id(uint8_t* a, uint32_t i) {  // -1 = no more
    using target_t = void*(__fastcall*)(uint8_t**, uint8_t*, uint32_t, uint32_t, uint32_t);
    __try {
        uint8_t* h = nullptr;  // handle: +0 entity+0xA0, +8 reference count
        ((target_t)((uint8_t*)GetModuleHandleA(nullptr) + 0x735B30))(&h, a + 0x68, i, 0, 0);
        if (!h) return -1;
        int id = *(uint8_t**)h ? *(uint16_t*)(*(uint8_t**)h + 0x68) : 0xFFFE;
        _InterlockedDecrement((long*)(h + 8));  // the reference we got; the entity holds its own
        return id;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static std::string act_targets(uint8_t* a, act_slot_t f) {
    std::string out;
    for (int rva : {0x6D040, 0x6D090, 0x708CD0, 0x405600, 0x7017F0, 0x7017A0}) {  // the functions that use these links
        if ((uint8_t*)f != (uint8_t*)GetModuleHandleA(nullptr) + rva) continue;
        for (int i = 0, id; i < 6 && (id = act_target_id(a, i)) >= 0; ++i) {
            char b[16];
            snprintf(b, sizeof(b), i ? " %X" : " -> %X", id);
            out += b;
        }
    }
    return out;
}
static bool partner_body(uint16_t id) {  // host: the entity a connected player controls
    for (int i = 1; g_players && i < (int)g_players->size; ++i)
        if (*(uint16_t*)((uint8_t*)g_players->array + i * 0x70 + 0x64) == id) return id != 0xFFFF;
    return false;
}
static uint64_t act_slot_call(uint8_t code, uint8_t* a, uint64_t x, uint64_t y, uint64_t z) {
    const int slot = kActSlots[code];
    act_slot_t orig = nullptr;
    std::string name;
    {
        std::lock_guard<std::mutex> lk(g_act_mtx);
        auto it = g_act_orig.find((uintptr_t)*(void**)a + slot);
        if (it != g_act_orig.end()) orig = it->second;
        auto n = g_act_name.find(*(uint8_t**)a);
        if (n != g_act_name.end()) name = n->second;
    }
    const char* what = "";
    ActKey k = {};
    bool known = act_key(a, &k);
    uint8_t* me = controlled();
    bool mine = me && *(uint16_t*)(me + 0x108) == k.owner;
    // Host: the partner's body is a copy of ours, scripts included, and to them "the player" is still ours: every effect came
    // twice. The partner's game runs them for its own player.
    if (known && !mine && engine_hosting() && partner_body(k.owner) && act_own_screen(name))
        what = " (partner's script, not run)";
    else if (known && local_slot() < 1) {
        if (!act_host_only(name)) {
            uint8_t body[1 + sizeof(k)] = {code};
            memcpy(body + 1, &k, sizeof(k));
            engine_msg_send(MSG_ACT, body, sizeof(body));
            if (uint32_t keep = act_replay_ms(name, mine)) {
                std::lock_guard<std::mutex> lk(g_msg_mtx);
                g_act_log.erase(std::remove_if(g_act_log.begin(), g_act_log.end(), [&](auto& l) { return !memcmp(l.body + 1, body + 1, 12); }), g_act_log.end());
                g_act_log.push_back({game_clock(), keep});
                memcpy(g_act_log.back().body, body, sizeof(body));
            }
        }
    } else if (known && a != g_act_from_host && g_client_world && !g_host_gone) {
        // Out of air and other deaths by our own player's script leave the health alone. The host can't know: only we have
        // the mask. A dead body on both sides gets a new one like after a shot.
        if (mine && code == 1 && name == "actions/engine/show death menu" && *(float*)(me + 0x308) > 0) {
            *(float*)(me + 0x308) = -1;
            engine_msg_send(MSG_DIED, "", 0);
        }
        if (!mine && anim_tied(a, name)) anim_act(k, code, nullptr);
        else if (act_host_only(name) || !mine) what = " (own script, not run)";
        else if (!act_first(a, slot)) what = " (repeated, not run)";
    }
    if (g_act_logged++ < 20000) LOG_INFO(std::string("act ") + kActSlotName[code] + act_str(name, k) + (*what ? what : act_targets(a, orig)));
    if (!orig || *what) return 0;
    uint64_t r = orig(a, x, y, z);
    // Client: what frees our player from a seat frees our copy of the host's body too. Its parent came with the save, and a
    // body with a parent does not follow the host's movement.
    if (code == 1 && name == "actions/entity/detach")
        for (int i = 0, id; me && (id = act_target_id(a, i)) >= 0; ++i)
            if (uint8_t* h = id == *(uint16_t*)(me + 0x108) ? host_body() : nullptr) detach(h);
    return r;
}
template <uint8_t code>
static uint64_t __fastcall act_detour(uint8_t* a, uint64_t x, uint64_t y, uint64_t z) { return act_slot_call(code, a, x, y, z); }

// "@blocks <text>": the script blocks of the running level whose class name contains <text>, with their addresses. Block +8
// = its entity or graph owner; the ids are those of the "act" log lines. "@blocks #<id hex>": all blocks of this entity.
static void blocks_dump(const std::string& text) {
    std::lock_guard<std::mutex> lk(g_act_mtx);
    const int only = text[0] == '#' ? (int)strtoul(text.c_str() + 1, nullptr, 16) : -1;
    static std::unordered_map<uint8_t*, std::string> names;  // as g_act_name, but every class
    if (names.empty()) {
        uint8_t* reg = ((uint8_t*(__fastcall*)())((uint8_t*)GetModuleHandleA(nullptr) + 0x6C8BF0))();
        for (int i = 0; i < *(uint16_t*)(reg + 10); ++i)
            if (uint8_t* fac = *(uint8_t**)(*(uint8_t**)reg + i * 16 + 8))
                if (uint8_t* obj = (*(uint8_t*(__fastcall***)(void*))fac)[0](fac)) names[*(uint8_t**)obj] = interned_text(*(uint8_t**)(fac + 0x10));
        for (auto& [vt, name] : names) {
            char l[128];
            snprintf(l, sizeof(l), "engine: class '%s' vtable RVA 0x%llX", name.c_str(), (unsigned long long)(vt - (uint8_t*)GetModuleHandleA(nullptr)));
            LOG_INFO(l);
        }
    }
    int n = 0;
    for (uint8_t* g : g_graphs) {
        uint8_t* owner = *(uint8_t**)(g + 0x58);
        const int id = owner ? *(uint16_t*)(owner + 0x108) : 0xFFFF;
        for (int i = 0; i < *(uint16_t*)(g + 0x12); ++i) {
            uint8_t* b = (*(uint8_t***)(g + 8))[i];
            auto it = b ? names.find(*(uint8_t**)b) : names.end();
            if (only >= 0 ? id != only || !b : it == names.end() || it->second.find(text) == std::string::npos) continue;
            if (++n > 200) continue;
            char l[256];
            snprintf(l, sizeof(l), "engine: block '%s' of %X '%s' %d/%d at %p", it == names.end() ? "?" : it->second.c_str(), id,
                     entity_name(owner), i, *(uint16_t*)(g + 0x12), b);
            LOG_INFO(l);
        }
    }
    LOG_INFO("engine: " + std::to_string(n) + " blocks '" + text + "' in " + std::to_string(g_graphs.size()) + " graphs");
}

static void act_patch_slot(uint8_t* vt, int slot, void* detour) {  // caller holds g_act_mtx
    auto** p = (void**)(vt + slot);
    if (*p == detour || g_act_orig.count((uintptr_t)p)) return;
    DWORD old;
    if (!VirtualProtect(p, 8, PAGE_READWRITE, &old)) return;
    g_act_orig[(uintptr_t)p] = (act_slot_t)*p;
    *p = detour;
    VirtualProtect(p, 8, old, &old);
}

// Length of the vtable at vt. The code takes the address of every table with a "lea reg, [rip+x]", so it ends where the
// next such address begins. A slot behind the end belongs to another table: the "+0x178" of actions/logic/graph path (0x170
// bytes) is an interface function that the save code calls.
static size_t vtable_len(uint8_t* vt) {
    static const std::vector<uint8_t*> starts = [] {
        std::vector<uint8_t*> v;
        uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
        for (uint8_t* p = exe + 0x1000; p < exe + 0xA20800; ++p) {
            if ((p[0] & 0xFB) != 0x48 || p[1] != 0x8D || (p[2] & 0xC7) != 5) continue;
            uint8_t* t = p + 7 + *(int32_t*)(p + 3);
            if (t >= exe + 0xA21000 && t < exe + 0xF2D000) v.push_back(t);  // .rdata
        }
        std::sort(v.begin(), v.end());
        return v;
    }();
    auto it = std::upper_bound(starts.begin(), starts.end(), vt);
    return it == starts.end() ? 0 : *it - vt;
}
// Hooks every "actions/" class once, before the first script runs: one throwaway block per class shows its vtable
// (about 300 small objects, never freed). Hooking classes as their blocks get created missed the ones whose templates the
// game loads before this DLL is in.
static void act_patch_all() {
    uint8_t* exe = (uint8_t*)GetModuleHandleA(nullptr);
    uint8_t* reg = ((uint8_t*(__fastcall*)())(exe + 0x6C8BF0))();
    int hooked = 0;
    std::string skipped;
    std::lock_guard<std::mutex> lk(g_act_mtx);
    for (int i = 0; i < *(uint16_t*)(reg + 10); ++i) {
        uint8_t* fac = *(uint8_t**)(*(uint8_t**)reg + i * 16 + 8);
        std::string name = fac ? interned_text(*(uint8_t**)(fac + 0x10)) : std::string();
        if (name.rfind("triggers/player/", 0) == 0 && name != "triggers/player/input" && name != "triggers/player/ladder")
            if (uint8_t* obj = (*(uint8_t*(__fastcall***)(void*))fac)[0](fac)) g_player_triggers.insert(*(uint8_t**)obj);
        if (name.rfind("actions/", 0) != 0) continue;
        uint8_t* obj = (*(uint8_t*(__fastcall***)(void*))fac)[0](fac);
        if (!obj) continue;
        uint8_t* vt = *(uint8_t**)obj;
        size_t len = vtable_len(vt);
        void* on = len >= 0x178 ? *(void**)(vt + 0x170) : nullptr;
        // Getters that write through rdx: engine/clone (does something on the server only) and net/respawn*.
        if (!on || on == exe + 0x6F56E0 || on == exe + 0x5D530) { skipped += name.substr(8) + ", "; continue; }
        g_act_name[vt] = name;
        act_patch_slot(vt, 0x170, (void*)&act_detour<1>);
        if (len >= 0x180) act_patch_slot(vt, 0x178, (void*)&act_detour<0>);
        if (len >= 0x198) {  // sounds, motions, camera tracks, ai/lead + follow, videos: started by the input itself
            for (int f : {0x708CD0, 0x405600, 0x7017F0, 0x6D040, 0x6FD060})
                if (*(uint8_t**)(vt + 0x188) == exe + f) act_patch_slot(vt, 0x188, (void*)&act_detour<2>);
            if (*(uint8_t**)(vt + 0x190) == exe + 0x7017A0) act_patch_slot(vt, 0x190, (void*)&act_detour<3>);
        }
        ++hooked;
    }
    LOG_INFO("engine: " + std::to_string(hooked) + " script action classes hooked, not: " + skipped);
}

// RVA 0x40A7F0 (block, action, 1 = pressed / 2 = released): a key that a world script waits for ("triggers/player/input" at
// cases, lockers, safes, ...). The press runs one game's script only, so for "use" the other game runs the same block.
using key_press_t = uint64_t(__fastcall*)(uint8_t*, uint64_t, uint32_t);
static key_press_t g_key_press_orig = nullptr;
static bool g_key_remote = false;  // game thread: the other player's press runs
static bool host_only_script(uint8_t* graph) {  // it moves "the player" (a wheel, a seat, a fight) or shows the player a page: the host
    std::lock_guard<std::mutex> lk(g_act_mtx);
    for (int i = 0; i < *(uint16_t*)(graph + 0x12); ++i) {
        uint8_t* b = (*(uint8_t***)(graph + 8))[i];
        auto it = b ? g_act_name.find(*(uint8_t**)b) : g_act_name.end();
        if (it != g_act_name.end() && (it->second == "actions/player/attach camera" || it->second == "actions/player/civil mode" ||
                                       it->second == "actions/ui/show_diary")) return true;
    }
    return false;
}
static uint64_t __fastcall key_press_hook(uint8_t* b, uint64_t action, uint32_t flags) {
    uint8_t msg[14] = {};
    auto* k = (ActKey*)msg;
    uint8_t* graph = *(uint8_t**)(b + 0x10);
    if ((uint8_t)action == 0x23 && !g_key_remote && (engine_hosting() ? g_partner_here.load() : engine_client_in_session()) &&
        act_key(b, k) && !carried_by_player(*(uint8_t**)(graph + 0x58))) {
        if (!engine_hosting() && host_only_script(graph)) {
            if (flags == 1) coop_notice("Only the host can do this.");
            return 0;
        }
        msg[12] = (uint8_t)action;
        msg[13] = (uint8_t)flags;
        engine_msg_send(MSG_KEY, msg, sizeof(msg));
        LOG_INFO("key " + std::to_string(flags) + act_str(" for ", *k));
    }
    return g_key_press_orig(b, action, flags);
}
static void key_run_remote(const std::string& args) {
    unsigned v[6] = {};
    if (sscanf_s(args.c_str(), "%x %u %u %x %x %u", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return;
    ActKey k = {(uint16_t)v[0], (uint16_t)v[1], (uint16_t)v[2], 0, v[3]};
    uint8_t* b = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_act_mtx);
        for (uint8_t* g : g_graphs) if (!b) b = act_find_in(g, k);
    }
    LOG_INFO("partner's key " + std::to_string(v[5]) + act_str(" for ", k) + (b ? "" : " (no such block here)"));
    if (!b) return;
    g_key_remote = true;
    g_key_press_orig(b, v[4], v[5]);
    g_key_remote = false;
}

// Client: queue the host's forwarded script actions on the game thread (exec queue).
static void act_pending_run() {
    std::vector<std::string> acts;
    { std::lock_guard<std::mutex> lk(g_msg_mtx); acts.swap(g_act_pending); }
    for (auto& a : acts) engine_exec(a);
    std::lock_guard<std::mutex> lk(g_act_mtx);
    for (size_t i = 0; i < g_anim_acts.size(); ++i) {
        AnimAct& w = g_anim_acts[i];
        if (w.host_args.empty() || game_clock() - w.at <= kAnimWaitMs) continue;
        engine_exec("@act " + w.host_args + " 1");
        g_anim_acts.erase(g_anim_acts.begin() + i--);
    }
}

// RVA 0x6D27E0 starts an animation on an entity and returns its state ("blend"): +8 time, +0xC length (both seconds), +0x1C
// speed, +0x67 flags (2 = loops). A replayed action must not start its animation from the beginning: act_run_local moves
// what it started forward to where the host's is.
using blend_t = uint8_t*(__fastcall*)(uint8_t*, uint16_t, uint16_t, float, uint16_t, uint8_t, void*, uint32_t);
static blend_t g_blend_orig = nullptr;
static std::vector<uint8_t*> g_act_blends;  // started by the action that act_run_local is running; game thread only
static uint8_t* __fastcall blend_hook(uint8_t* e, uint16_t motion, uint16_t part, float power, uint16_t from, uint8_t loop, void* par, uint32_t mix) {
    uint8_t* b = g_blend_orig(e, motion, part, power, from, loop, par, mix);
    if (b && g_act_age_ms && g_act_from_host) g_act_blends.push_back(b);
    return b;
}
// "@track <id hex>": log this entity's position 20 times a second with the game clock, to compare both games
static void track_entity() {  // every frame, game thread
    static uint64_t next = 0;
    if (g_track_id < 0 || GetTickCount64() < next) return;
    next = GetTickCount64() + 50;
    uint8_t* e = entity_by_id(g_track_id);
    if (!e) return;
    char b[128];
    snprintf(b, sizeof(b), "track %X (%.3f,%.3f,%.3f) clock %u", g_track_id, *(float*)(e + 0xF0), *(float*)(e + 0xF4), *(float*)(e + 0xF8), game_clock());
    LOG_INFO(b);
}
static void blends_forward(float s) {
    for (uint8_t* b : g_act_blends) {
        float len = *(float*)(b + 0xC), t = *(float*)(b + 8) + s * *(float*)(b + 0x1C);
        if (len > 0) *(float*)(b + 8) = b[0x67] & 2 ? fmodf(t, len) : (std::min)(t, len);
    }
    g_act_blends.clear();
}

// The host's action meets our copy of the world, which can lack something it takes for granted. Better without the action
// than without the game.
static bool act_call(act_slot_t f, uint8_t* block) {
    __try { f(block, 0, 0, 0); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Client, game thread: run the host's action on our copy of the block. What the host's own player script does, we do to
// our player, plus to our copy of the host's player if it shows (actions/player/ always means the local player).
static void act_run_local(const std::string& args) {
    unsigned code = 0, v[4] = {}, age = 0, waited = 0;
    if (sscanf_s(args.c_str(), "%u %x %u %u %x %u %u", &code, &v[0], &v[1], &v[2], &v[3], &age, &waited) < 5 || code > 3) return;
    ActKey k = {(uint16_t)v[0], (uint16_t)v[1], (uint16_t)v[2], 0, v[3]};
    uint8_t* me = controlled();
    std::string name;
    uint8_t* obj[2] = {};
    bool host_player = me && g_players && g_players->size > 0 && k.owner == *(uint16_t*)((uint8_t*)g_players->array + 0x64);
    ActKey mine = k;
    if (host_player) mine.owner = *(uint16_t*)(me + 0x108);
    {
        std::lock_guard<std::mutex> lk(g_act_mtx);
        auto n = g_act_name.find((uint8_t*)GetModuleHandleA(nullptr) + k.cls);
        if (n != g_act_name.end()) name = n->second;
        bool both = host_player && name.rfind("actions/player/", 0) != 0;
        // breath and mask sounds of the host's player are its own business
        if (host_player && (name.rfind("actions/entity/play[P]/", 0) == 0 || name.rfind("actions/player/gasmask", 0) == 0)) mine.owner = k.owner;
        for (uint8_t* g : g_graphs) {
            if (!obj[0]) obj[0] = act_find_in(g, mine);
            if (!obj[1] && both) obj[1] = act_find_in(g, k);
        }
    }
    if (obj[1] == obj[0]) obj[1] = nullptr;
    if (obj[0] && !host_player && !age && !waited && anim_tied(obj[0], name)) {
        bool first = anim_act(k, code, &args);
        LOG_INFO(std::string("act host ") + kActSlotName[code] + act_str(name, k) + (first ? " (waits for the animation)" : " (done by the animation)"));
        return;
    }
    const int slot = kActSlots[code];
    bool first = !obj[0] || !(host_player || mine.owner == (me ? *(uint16_t*)(me + 0x108) : 0xFFFF)) || act_first(obj[0], slot);
    static int logged = 0;
    if (logged++ < 20000) LOG_INFO(std::string("act host ") + kActSlotName[code] + act_str(name, mine) + (!obj[0] ? " (no such block here)" : first ? "" : " (repeated, not run)"));
    if (!first) obj[0] = nullptr;
    for (uint8_t* o : obj) {
        if (!o) continue;
        act_slot_t f = nullptr;
        { std::lock_guard<std::mutex> lk(g_act_mtx); if (g_act_orig.count(*(uintptr_t*)o + slot)) f = (act_slot_t)(*(void***)o)[slot / 8]; }
        if (!f) continue;  // the host has only patched slots to send, so this is another build
        g_act_from_host = o;
        g_act_age_ms = age;
        if (!act_call(f, o)) LOG_ERROR(std::string("act host ") + kActSlotName[code] + act_str(name, mine) + " failed");
        blends_forward(age / 1000.0f);
        g_act_from_host = nullptr;
        g_act_age_ms = 0;
    }
}

using cam_update_t = uint64_t(__fastcall*)(uint8_t*);
static cam_update_t g_cam_update_orig = nullptr;  // RVA 0x6C3930(camera manager): every frame, after the player's camera is set
// The player's camera set: *(player+0x640) { +0x38 cameras[6]; +0x68 active index; +0x95 exclusive }. Index 5 = attached to
// an entity's bone by a script (RVA 0x140392FD0).
static int player_cam(bool* exclusive) {
    __try {
        uint8_t* e = controlled();
        uint8_t* c = e ? *(uint8_t**)(e + 0x640) : nullptr;
        if (!c) return -1;
        *exclusive = c[0x95] != 0;
        return *(int*)(c + 0x68);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// The other player's body stands in the picture while a scene runs, because the scene knows only one Artyom. A scene =
// our camera is not at our own body, or a script has attached it (camera 5). It is hidden too when it stands where our
// camera is. Hidden = the engine's question "may this entity be drawn" (RVA 0x6D7F10, asked
// when an entity's entry in the spatial index is refreshed) is answered with no for the body and all it carries. The
// update list (0x66FC50 on 0xFBDFD0) makes the engine ask again.
static std::mutex g_hide_mtx;                               // the refresh may run on worker threads
static std::unordered_map<uint16_t, uint8_t*> g_hidden;     // entity id -> entity
typedef int(__fastcall* drawable_t)(uint8_t*);
static drawable_t g_drawable_orig = nullptr;
static int __fastcall drawable_hook(uint8_t* e) {
    {
        std::lock_guard<std::mutex> lk(g_hide_mtx);
        for (auto& h : g_hidden) if (h.second == e) return 0;
    }
    return g_drawable_orig(e);
}
static uint8_t* entity_child(uint8_t* e, int i) {  // handles at +0x150, count u16 +0x15A
    __try {
        uint8_t** h = i < *(uint16_t*)(e + 0x15A) ? (*(uint8_t****)(e + 0x150))[i] : nullptr;
        return h && *h ? *h - 0xA0 : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static void with_children(uint8_t* e, std::unordered_map<uint16_t, uint8_t*>& out, int depth = 0) {
    out[*(uint16_t*)(e + 0x108)] = e;
    uint8_t* c;
    for (int i = 0; depth < 4 && (c = entity_child(e, i)); ++i) with_children(c, out, depth + 1);
}
static void partner_hide_update() {
    static uint64_t next = 0;
    if (GetTickCount64() < next) return;
    next = GetTickCount64() + 50;
    const float* cam = (float*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFC1170);
    auto off2 = [&](uint8_t* e) { float x = *(float*)(e + 0xF0) - cam[0], z = *(float*)(e + 0xF8) - cam[2]; return x * x + z * z; };
    uint8_t* me = controlled();
    bool excl;
    bool scene = me && (off2(me) > 0.9f * 0.9f || player_cam(&excl) == 5);
    std::unordered_map<uint16_t, uint8_t*> want;
    for (int i = 0; me && g_players && i < (int)g_players->size; ++i) {
        uint8_t* pl = (uint8_t*)g_players->array + i * 0x70;
        if (i == local_slot() || slot_state(i) != 5) continue;
        uint8_t* e = entity_by_id(*(uint16_t*)(pl + 0x64));
        if (e && e != me && (scene || off2(e) < 0.4f * 0.4f)) with_children(e, want);
    }
    if (want == g_hidden) return;
    if (want.empty() != g_hidden.empty()) LOG_INFO(want.empty() ? "other player's body: shown" : scene ? "other player's body: hidden (scene)" : "other player's body: hidden (in our camera)");
    {
        std::lock_guard<std::mutex> lk(g_hide_mtx);
        g_hidden.swap(want);
    }
    auto* exe = (uint8_t*)GetModuleHandleA(nullptr);
    for (auto* m : { &want, &g_hidden })
        for (auto& h : *m)
            if (entity_by_id(h.first) == h.second && *(void**)(h.second + 0xA0))
                ((void(__fastcall*)(void*, void*))(exe + 0x66FC50))(exe + 0xFBDFD0, h.second + 0xA0);
}
static uint64_t __fastcall cam_update_hook(uint8_t* mgr) {
    uint64_t r = g_cam_update_orig(mgr);
    partner_hide_update();
    track_entity();
    player_triggers_follow();
    bool excl = false;
    int cam = player_cam(&excl);
    static int last = -2, logged = 0;
    if (cam != last && logged++ < 300) LOG_INFO("camera " + std::to_string(last) + " -> " + std::to_string(cam) + (excl ? " exclusive" : ""));
    last = cam;
    return r;
}

// Camera tracks (FINDINGS 7.4). Manager = *(0xFBD7A8 + 0x10): +0x18 track*[], +0x22 count (u16). Track: +8 definition
// (flags u16 at +8: 0x40 = HUD off, 0x10 = hands off: a scene, not a small effect such as a step), +0x10 name (chars at
// +0x14).
using track_create_t = uint8_t*(__fastcall*)(uint8_t*, void*, uint8_t, float, void*, uint32_t, float);
static track_create_t g_track_create_orig = nullptr;
static const char* track_name(uint8_t* t) {
    __try { uint8_t* n = *(uint8_t**)(t + 0x10); return n ? (const char*)n + 0x14 : "?"; } __except (EXCEPTION_EXECUTE_HANDLER) { return "?"; }
}
static bool track_scene(uint8_t* t) { return *(uint16_t*)(*(uint8_t**)(t + 8) + 8) & 0x50; }
static uint8_t* __fastcall track_create_hook(uint8_t* mgr, void* name, uint8_t single, float x, void* cb, uint32_t flags, float w) {
    void* ret = _ReturnAddress();
    uint8_t* t = g_track_create_orig(mgr, name, single, x, cb, flags, w);
    if (t && g_act_age_ms) {  // we joined in the middle of this scene: go to where the host's track is
        uint8_t* def = *(uint8_t**)(t + 8);
        float from = *(float*)(def + 0x10), len = *(float*)(def + 0x14) - from, age = g_act_age_ms / 1000.0f;
        if (len > 0) from += *(uint16_t*)(def + 8) & 4 ? fmodf(age, len) : (std::min)(age, len);
        // RVA 0x755F20: set time (track, time, time, even if unchanged)
        ((void(__fastcall*)(uint8_t*, float, float, uint8_t))((uint8_t*)GetModuleHandleA(nullptr) + 0x755F20))(t, from, from, 1);
    }
    if (t && track_scene(t)) {
        char b[256];
        snprintf(b, sizeof(b), "track create '%s' t=%p def flags=%X single=%u at %.2f of %.2f s flags=%X w=%.2f from %llX", track_name(t), t,
                 *(uint16_t*)(*(uint8_t**)(t + 8) + 8), single, *(float*)(t + 0xC0), *(float*)(*(uint8_t**)(t + 8) + 0x14), flags, w,
                 (uint8_t*)ret - (uint8_t*)GetModuleHandleA(nullptr));
        LOG_INFO(b);
    }
    return t;
}
static void tracks_dump(bool raw) {
    uint8_t* pm = *(uint8_t**)((uint8_t*)GetModuleHandleA(nullptr) + 0xFBD7A8);
    uint8_t* mgr = pm ? *(uint8_t**)(pm + 0x10) : nullptr;
    for (int i = 0; mgr && i < *(uint16_t*)(mgr + 0x22); ++i) {
        uint8_t* t = (*(uint8_t***)(mgr + 0x18))[i];
        char b[200];
        snprintf(b, sizeof(b), "track %d '%s' at %.2f def flags=%X bits=%X", i, track_name(t), *(float*)(t + 0xC0), *(uint16_t*)(*(uint8_t**)(t + 8) + 8), *(uint32_t*)(t + 0x18));
        LOG_INFO(b);
        if (!raw || !track_scene(t)) continue;
        std::string l;
        for (int o = 0; o < 0x158; o += 4) {
            snprintf(b, sizeof(b), "%s+%03X %08X %.4g", o % 32 ? " | " : "\n    ", o, *(uint32_t*)(t + o), *(float*)(t + o));
            l += b;
        }
        LOG_INFO("track raw" + l);
    }
}

// RVA 0x79C810 (move*, collision flags*, capsule): only with the MP flag on, the engine sweeps our own capsule against every
// other body and shortens the move, to nothing once we stand inside one. Both players leave a shared seat (the bar in
// l04_riga) on the same spot, and the client could not take a step. Single player never runs it: the filter of the
// capsules decides there (player vtbl+0x600), and that one lets players of one team pass through each other.
static void __fastcall mp_block_hook(void*, void*, void*) {}

// RVA 0x2496A0 (view, int) creates a weapon's HUD view if it has none. The create call (vtbl+0xA0) can fail while the view
// of the old body still exists, and the next call uses the result unchecked (client crash at RVA 0x249390 right after
// a respawn). Without a view the engine tries again at the next use (RVA 0x24BD50).
using make_view_t = void(__fastcall*)(void**, uint32_t);
static make_view_t g_make_view_orig = nullptr;
static void __fastcall make_view_hook(void** view, uint32_t a) {
    __try { g_make_view_orig(view, a); }
    __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION && !view[1] ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
}

// RVA 0x6748E0 loads a save into the level that is there. For a joining client that is the host's world, on the loader thread
// right after its map. A "disconnect" that was queued while the map loaded runs in between and takes the level (RVA 0xFBD820)
// away: crash at RVA 0x674ECA. Without a level say "failed" (RVA 0xFE4960 = 0) and the engine ends the load by itself.
using load_save_t = uint64_t(__fastcall*)(void*, void*, void*, uint32_t);
static load_save_t g_load_save_orig = nullptr;
static uint64_t __fastcall load_save_hook(void* engine, void* name, void* stream, uint32_t flags) {
    auto* exe = (uint8_t*)GetModuleHandleA(nullptr);
    if (*(void**)(exe + 0xFBD820)) return g_load_save_orig(engine, name, stream, flags);
    LOG_INFO("engine: save not loaded, its level is gone");
    *(uint32_t*)(exe + 0xFE4960) = 0;
    return 0;
}

static void install_netframe_counter() {
    auto* exe = (uint8_t*)GetModuleHandleA(nullptr);
    if (memcmp(exe + 0x6748E0, "\x48\x89\x5C\x24\x08\x48\x89\x74\x24\x10\x48\x89\x7C\x24\x20\x55", 16) != 0 ||
        MH_CreateHook(exe + 0x6748E0, (LPVOID)&load_save_hook, (LPVOID*)&g_load_save_orig) != MH_OK || MH_EnableHook(exe + 0x6748E0) != MH_OK)
        LOG_ERROR("engine: save load hook failed: leaving while a level loads can crash");
    if (memcmp(exe + 0x79C810, "\x48\x8B\xC4\x55\x53\x41\x56\x41\x57", 9) != 0 ||
        MH_CreateHook(exe + 0x79C810, (LPVOID)&mp_block_hook, nullptr) != MH_OK || MH_EnableHook(exe + 0x79C810) != MH_OK)
        LOG_ERROR("engine: player collision hook failed: players can block each other");
    if (memcmp(exe + 0x2496A0, "\x40\x55\x56\x57\x48\x83\xEC\x40\x48\x83\x79\x08\x00", 13) != 0 ||
        MH_CreateHook(exe + 0x2496A0, (LPVOID)&make_view_hook, (LPVOID*)&g_make_view_orig) != MH_OK || MH_EnableHook(exe + 0x2496A0) != MH_OK)
        LOG_ERROR("engine: weapon view hook failed");
    if (memcmp(exe + 0x6C3930, "\x48\x8B\xC4\x48\x89\x48\x08", 7) != 0 ||
        MH_CreateHook(exe + 0x6C3930, (LPVOID)&cam_update_hook, (LPVOID*)&g_cam_update_orig) != MH_OK || MH_EnableHook(exe + 0x6C3930) != MH_OK)
        LOG_ERROR("engine: camera hook failed");
    if (memcmp(exe + 0x732BC0, "\x40\x56\x48\x83\xEC\x40\x80\x79\x60\x01", 10) != 0 ||
        MH_CreateHook(exe + 0x40EDF0, (LPVOID)&use_who_hook, (LPVOID*)&g_use_who_orig) != MH_OK || MH_EnableHook(exe + 0x40EDF0) != MH_OK ||
        MH_CreateHook(exe + 0x732BC0, (LPVOID)&who_hook, (LPVOID*)&g_who_orig) != MH_OK || MH_EnableHook(exe + 0x732BC0) != MH_OK)
        LOG_ERROR("engine: trigger user hooks failed");
    if (memcmp(exe + 0x6D7F10, "\x40\x53\x48\x83\xEC\x20\xB8\xFF\xFF\x00\x00", 11) != 0 ||
        MH_CreateHook(exe + 0x6D7F10, (LPVOID)&drawable_hook, (LPVOID*)&g_drawable_orig) != MH_OK || MH_EnableHook(exe + 0x6D7F10) != MH_OK)
        LOG_WARN("drawable test not hooked: the other player's body stays visible in scenes");
    if (memcmp(exe + 0x6D27E0, "\x40\x53\x56\x57\x41\x54\x41\x57", 8) != 0 ||
        MH_CreateHook(exe + 0x6D27E0, (LPVOID)&blend_hook, (LPVOID*)&g_blend_orig) != MH_OK || MH_EnableHook(exe + 0x6D27E0) != MH_OK)
        LOG_ERROR("engine: animation hook failed");
    if (memcmp(exe + 0x6C5060, "\x48\x89\x5C\x24\x08\x48\x89\x6C\x24\x18", 10) != 0 ||
        MH_CreateHook(exe + 0x6C5060, (LPVOID)&track_create_hook, (LPVOID*)&g_track_create_orig) != MH_OK || MH_EnableHook(exe + 0x6C5060) != MH_OK)
        LOG_ERROR("engine: camera track hook failed");
    if (memcmp(exe + 0x752C20, "\x40\x53\x48\x83\xEC\x20\x80\x79\x30\x00", 10) != 0 ||
        MH_CreateHook(exe + 0x752C20, (LPVOID)&graph_start_hook, (LPVOID*)&g_graph_start_orig) != MH_OK || MH_EnableHook(exe + 0x752C20) != MH_OK ||
        MH_CreateHook(exe + 0x5A8A0, (LPVOID)&graph_free_hook, (LPVOID*)&g_graph_free_orig) != MH_OK || MH_EnableHook(exe + 0x5A8A0) != MH_OK)
        LOG_ERROR("engine: script graph hooks failed");
    if (memcmp(exe + 0x40A7F0, "\x48\x83\xEC\x38\x80\xB9\xD6\x00\x00\x00", 10) != 0 ||
        MH_CreateHook(exe + 0x40A7F0, (LPVOID)&key_press_hook, (LPVOID*)&g_key_press_orig) != MH_OK || MH_EnableHook(exe + 0x40A7F0) != MH_OK)
        LOG_ERROR("engine: key trigger hook failed: a case opens in one game only");
    if (auto sj = find("40 55 56 41 54 41 55 41 56 48 8D 6C 24 C9 48 81 EC D0 00 00 00 4C 8D B1 88 01 00 00 4C"))
        if (MH_CreateHook((LPVOID)*sj, (LPVOID)&send_job_hook, (LPVOID*)&g_send_job_orig) == MH_OK) {
            MH_EnableHook((LPVOID)*sj);
            g_net_time = (uint32_t*)(*sj + 0x55 + *(int32_t*)(*sj + 0x51));  // mov rax,[rip+disp] at +0x4E
        }
    if (auto cs = find("0F B6 54 24 78 4C 8B C7 49 8B CE E8")) {
        LPVOID ps = (LPVOID)(*cs + 16 + *(int32_t*)(*cs + 12));
        if (MH_CreateHook(ps, (LPVOID)&peer_send_hook, (LPVOID*)&g_peer_send_orig) == MH_OK) MH_EnableHook(ps);
    }
    auto at = find("40 53 48 83 EC 30 80 3D ? ? ? ? 00 48 8B D9 75");
    if (at && MH_CreateHook((LPVOID)*at, (LPVOID)&netframe_hook, (LPVOID*)&g_netframe_orig) == MH_OK)
        MH_EnableHook((LPVOID)*at);
    auto sv = find("48 89 5C 24 08 44 89 44 24 18 55 56 57 41 54 41 55 41 56 41 57 48 81 EC A0 04 00 00 45 33 ED");
    if (sv && MH_CreateHook((LPVOID)*sv, (LPVOID)&service_hook, (LPVOID*)&g_service_orig) == MH_OK)
        MH_EnableHook((LPVOID)*sv);
    LOG_INFO(std::string("engine: enet event log ") + (sv ? "on" : "NOT FOUND"));
}

// *(g_level+0x38) = the entity this instance controls (a client's send job only sends while it is set, RVA
// 0x6B4D00). Id at +0x108 (+0xA0+0x68); position guessed as the transform translation at +0xA0+0x50.
static void ctl_str(char* b, size_t n) {
    uint8_t* level = g_level_signal ? *(uint8_t**)((uint8_t*)g_level_signal + 0x21 + *(int32_t*)((uint8_t*)g_level_signal + 0x1D)) : nullptr;
    __try {
        uint8_t* e = level ? *(uint8_t**)(level + 0x38) : nullptr;
        if (e) snprintf(b, n, " ctl=%X@(%.1f,%.1f,%.1f) p=%X h=%.2f", *(uint16_t*)(e + 0x108), *(float*)(e + 0xF0),
                        *(float*)(e + 0xF4), *(float*)(e + 0xF8),
                        parent_of(e) ? *(uint16_t*)(parent_of(e) + 0x108) : 0xFFFF, *(float*)(e + 0x308));  // p = parent id
        else snprintf(b, n, " ctl=none");
        // host's networked entities (send candidates, FUN_140747630): net_core+0x168 {u16 id; pad; handle} x count(+0x172)
        if (g_players) {
            uint8_t* nc = (uint8_t*)g_players - 0x18;
            int cnt = *(uint16_t*)(nc + 0x172);
            size_t used = strlen(b);
            used += snprintf(b + used, n - used, " net=%d", cnt);
            for (int i = 0; i < cnt && i < 6 && used < n; ++i)
                used += snprintf(b + used, n - used, "%c%X", i ? ',' : ':', *(uint16_t*)(*(uint8_t**)(nc + 0x168) + i * 16));
        }
        for (uint8_t* a : g_seen_actors) {  // actors the aim hook saw, same layout
            size_t used = strlen(b);
            if (a && used < n) snprintf(b + used, n - used, " a%X@(%.1f,%.1f)", *(uint16_t*)(a + 0x108),
                                        *(float*)(a + 0xF0), *(float*)(a + 0xF8));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { snprintf(b, n, " ctl=?"); }
}

// per net player: actor id (+0x64), state bits (+0x68 >> 16 & 7; 4 = waiting for actor, 5 = linked), net pos (+0x48)
static std::string slots_str() {
    std::string s;
    for (int i = 0; g_players && i < g_players->size && i < 4; ++i) {
        uint8_t* p = (uint8_t*)g_players->array + i * 0x70;
        char b[96];
        snprintf(b, sizeof(b), " s%d=%X/%u/(%.1f,%.1f,%.1f)", i, *(uint16_t*)(p + 0x64), (*(uint32_t*)(p + 0x68) >> 16) & 7,
                 *(float*)(p + 0x48), *(float*)(p + 0x4C), *(float*)(p + 0x50));
        s += b;
    }
    char b[256];
    const float* cam = (const float*)((uint8_t*)GetModuleHandleA(nullptr) + 0xFC1170);  // device camera: position, direction
    snprintf(b, sizeof(b), " cam=(%.2f,%.2f,%.2f)>(%.2f,%.2f,%.2f)", cam[0], cam[1], cam[2], cam[4], cam[5], cam[6]);
    s += b;
    ctl_str(b, sizeof(b));
    return s + b;
}

std::string engine_stats() {
    return "engine_mp=" + std::to_string(g_mp_flag ? *g_mp_flag : -1) +
           " netframes=" + std::to_string(g_netframes.load()) +
           " players=" + std::to_string(g_players ? g_players->size : -1) +
           " service_calls=" + std::to_string(g_service_calls.load()) + " sends=" + std::to_string(g_sends.load()) +
           " msg_tx=" + std::to_string(g_msg_tx.load()) + " msg_rx=" + std::to_string(g_msg_rx.load()) +
           " send_jobs=" + std::to_string(g_send_jobs.load()) + " next_send=" + std::to_string(g_last_next_send.load()) +
           " net_time=" + std::to_string(g_net_time ? *g_net_time : 0) +
           (g_loader ? " paused=" + std::to_string(((uint8_t*)g_loader)[0x3244]) + "/" + std::to_string(((uint8_t*)g_loader)[0x3245]) +
                       " pstack=" + std::to_string(*(uint16_t*)((uint8_t*)g_loader + 0x16fe0 + 8)) + "/" + std::to_string(*(uint16_t*)((uint8_t*)g_loader + 0x16fe0 + 10)) : std::string()) +
           " local_idx=" + std::to_string(g_players ? *(int32_t*)((uint8_t*)g_players - 0x18 + 8) : -2) + slots_str();
}

bool engine_host_dead() {
    uint8_t* e = controlled();
    return g_mp_flag && *g_mp_flag && local_slot() == 0 && e && (*(float*)(e + 0x308) <= 0 || death_menu());
}
bool engine_client_in_session() {
    return !g_host_gone && g_mp_flag && *g_mp_flag && local_slot() >= 1 && g_players->size >= 2 && controlled();
}
bool engine_checkpoint_saved() { return g_checkpoint_saved; }
bool engine_level_following() { return g_level_follow; }
bool engine_level_ready() { return g_level_ready.exchange(false); }
bool engine_hosting() {  // net_core.host is a real ENet host (1 = local-only marker) and we are slot 0
    return g_players && *(uintptr_t*)((uint8_t*)g_players - 0x18) > 1 && local_slot() == 0;
}

CoopStatus coop_status() {
    CoopStatus st;
    {
        std::lock_guard<std::mutex> lk(g_status_mtx);
        st.level = g_level_name;
    }
    st.host = engine_hosting();
    // Not the engine's player list: it keeps the slots of players who left. A client has the host as long as it has a slot.
    st.players = g_partner_here || (local_slot() >= 1 && !g_host_gone) ? 2 : 1;
    st.ping_ms = g_ping_ms;
    if (g_level_follow || (!g_level_running && !st.level.empty())) st.phase = CoopPhase::Loading;
    else if (g_held && !g_host_gone) st.phase = CoopPhase::Waiting, st.partner_paused = g_partner == PAUSED;
    else if (st.host) st.phase = st.players > 1 ? CoopPhase::Playing : CoopPhase::Hosting;
    else if (engine_client_in_session()) st.phase = CoopPhase::Playing;
    else if (g_mp_flag && *g_mp_flag) st.phase = CoopPhase::Connecting;
    else st.phase = st.level.empty() ? CoopPhase::Menu : CoopPhase::Level;
    return st;
}
void coop_notice(const std::string& text) {
    LOG_INFO("notice: " + text);
    std::lock_guard<std::mutex> lk(g_status_mtx);
    if (g_notices.size() < 16) g_notices.push_back(text);
}
std::vector<std::string> coop_take_notices() {
    std::lock_guard<std::mutex> lk(g_status_mtx);
    return std::exchange(g_notices, {});
}

bool engine_exec(const std::string& cmd) {
    if (!g_get_console || !g_peek_orig) return false;
    std::lock_guard<std::mutex> lock(g_cmd_mutex);
    g_cmd_queue.push_back(cmd);
    g_cmd_pending = true;
    return true;
}

} // namespace metro_coop
