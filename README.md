# Metro 2033 Redux co-op

Play the story of **Metro 2033 Redux** (Steam, PC) with a friend. 4A Games left a network mode inside `metro.exe`; this mod
wakes it up and makes it run the story levels for two players. The mod is one DLL. It changes no game file, and this repo
contains none.

## Status (2026-12-27)

An early build. Everything below was tested with two copies of the game on one PC, with a stand-in for Steam that follows
Steam's documentation. Two people on two PCs have played it once, for a few minutes: invite, join and loading over Steam worked, and
what they saw wrong (loot, people's movements, the other player's hands, the mouse after Alt-Tab) is fixed since. Back up your saves
first.

What works:

- **Lobby in the game's own look** (F7, or BACK + START): create a Steam lobby, invite a friend, both see who is ready, the
  host picks the level and starts. A friend can also join from Steam's friend list. The connection goes through Steam, so
  nobody has to open a port. Without Steam's help: a list of games on the local network, or the host's address.
- **Loading in step**: both games stand still until both have loaded the level, then start within about 0.3 s of each other. The
  same happens when one player pauses.
- **One story for both**: the host's game runs the scripts. Scenes, camera moves, sounds, effects, objects in the hands and
  what happens to the player are sent to the partner. Both hear the same lines and tunes. Who joins late gets the scene that is
  running and the world as the host has it, down to the lamps that are switched off.
- **Both can act**: doors, levers, wheels, switches, cases, lockers, shops, barmen, diaries and the crane work for both players, and
  so does picking things up and searching the dead. Whoever uses something that takes over the hands and the view plays that scene;
  the other one stays free and sees the hands turn the wheel, throw the switch or change the filter. A scene that moves both waits
  until both are there. People speak to whoever looks at them.
- **Loot for both**: each takes their own. What you pick up, from the ground, a box or a dead man, disappears for you only; your friend
  still finds it there. What a player drops exists once, so you can hand things over.
- **The surroundings react to both**: tin cans, glass, insects, bats, lianas, rope traps, falling floors and pits. Both can burn webs
  with the lighter.
- **Fights**: enemies see and attack both. A monster or a trap grabs the player it catches, who then has to fight free. Both can
  take an enemy from behind, to kill or to knock out. The players cannot hurt each other, and their shots pass through each other.
- **Enemies and people look the same in both games**: where they are, what they do, how they aim, shoot, take cover, fall and lie. The
  same goes for things that are pushed, thrown or shot to pieces.
- **Each player has their own things**: three slots for guns, rounds, medkits, grenades, money. They swap, drop, buy and pick up by the
  story's rules, and keep it all over deaths, level changes and checkpoints. What the story hands out, both get. What one player
  leaves behind lies there for the other.
- **Air and light**: each player has a mask and filters of their own, and they run out as in the story. Each sees the other one wear
  the mask, with the same cracks, and it can break. Both have their own torch, lighter and night vision goggles.
- **Vehicles**: handcar, railcar, trolley, trains and lifts move in step in both games. Either player can take a mounted gun, and the
  other one sees them hold it, where it points and what it fires.
- **Level changes**: the partner follows into the next level without doing anything. The video at the end of the story plays for both.
- **Death**: when either player dies, both go back to the last checkpoint, as in single player. Both read who it was, and play
  again after about 15 seconds. The host can choose REVIVE instead: whoever is shot goes down, and the other one has 30 seconds to
  help them up.
- **Saves**: the host's checkpoints go to a save of their own. The partner's game writes none.
- **Friends see what you play**, with nothing to set up: Discord shows the level, co-op or single player, and how many of two are
  in. Steam shows the same under "View game info" and puts the two players into one group in the friends list. F7, SETTINGS switches
  each of the two off.

Known limits:

- Two players. More has not been tried.
- The story follows the host: a scene that begins when somebody walks into a place waits for the host.
- No slow motion. The other player's night vision goggles, map and lighter are not drawn.
- All 27 story levels start for both players. A script that steers two test players has played all of them, up to 9 minutes each and six
  to their end; nobody has played the whole story yet. Expect scripts in the middle of a level that treat the partner badly.
- In a checkpoint that v0.2.0 or older has written, doors, switches or guns that the partner had used may no longer work. The next checkpoint
  does not repair them, the next level does.

[docs/FINDINGS.md](docs/FINDINGS.md) has the engine facts behind this, with what is verified and what is not.

## Game version

| | |
|---|---|
| Game | Metro 2033 Redux, Steam app 286690, Next-Gen update, Windows x64 |
| `metro.exe` as Steam installs it | SHA-256 `7c35095f27beab83b31914029eca0da07991bba8630ec12ba97eec43ffc60c38` |
| the same without Steam's DRM (used by the tests) | SHA-256 `097df1a2be592e652e5f082bb7ecbcf4043d159034f65d2ec6ed34b7efb96f31` |

The mod uses fixed addresses of this build. With any other `metro.exe` it says so and stays off. It leaves Steam's DRM alone:
the game starts from Steam as always, and the mod begins once the game is running.

## Install and play

1. Download the zip from the [latest release](https://github.com/realblastex/metro2033redux-coop/releases/latest).
2. Extract it into the game folder. (In Steam: right-click the game, Manage, Browse local files.) `dinput8.dll` has to lie next to
   `metro.exe`. The game loads a file of that name from Windows; ours passes everything on.
3. Start the game from Steam and press **F7**. One player picks CREATE LOBBY and INVITE FRIENDS, the other one accepts.

Both players need the same version of the mod. [docs/PLAYING.md](docs/PLAYING.md) is the guide for players; it is also in the zip.
To uninstall, delete `dinput8.dll` and the folder `metro_coop`, which holds the settings and logs.

Something went wrong? Open an [issue](https://github.com/realblastex/metro2033redux-coop/issues): the level, who hosted, what
happened, and the logs from the folder `metro_coop` of both players. Look through the logs first: they hold folder names of your PC
and your partner's Steam name.

## Build

Visual Studio 2022 (MSVC, x64) and CMake 3.20 or newer.

```
cmake -S . -B build
cmake --build build --config Release
```

The mod is `build\Release\metro_coop.dll`; in the game folder it has to be called `dinput8.dll`. `scripts\package.ps1` builds it and
makes the zip for players.

Self-checks: `cmake --build build --config Release --target lan_test steam_mock steam_test presence_test limbs_test`, then run
`build\Release\lan_test.exe`, `steam_test.exe`, `presence_test.exe` and `limbs_test.exe` there.

## Test with two copies on one PC

1. Make two copies of the game folder (hard links are fine), each with a `metro.exe` without Steam's DRM and with a Steam
   emulator, which keeps the test saves away from the real ones. Never use your real install or your real saves.
2. Set `METRO_HOST_DIR` and `METRO_CLIENT_DIR` to the two folders.
3. Make the save the test starts from, once: start a new game with one copy, play the intro of `l01_hunter`, and enter the
   console command `gamesave coop_start` (or put it into `metro_coop\cmd.txt`, see below).
4. Run the smoke test. It starts both copies, plays, and checks 11 facts from the logs, 15 with `-Death`, 17 with `-Revive`:

   ```
   scripts\smoke_test.ps1 -Steam                              # mod as dinput8.dll, lobby, invite, packets over the stand-in
   scripts\smoke_test.ps1                                     # join by address
   scripts\smoke_test.ps1 -Save <save> -Death                 # a save with a gun: the host shoots at the partner, then the partner dies
   scripts\smoke_test.ps1 -Revive                             # the partner goes down: helped up once, left alone once
   ```

The scripts use `MetroCoopLauncher.exe`, which starts a second copy next to the first (the game allows one) and loads
`metro_coop.dll` if the mod is not installed as `dinput8.dll`. `run_test.ps1` starts the two copies without checking anything.

Logs are in `<game folder>\metro_coop\`: `metro_coop.log` (the mod) and `engine.log` (the engine). The mod writes a line like
this every 10 seconds: `sN=<body id>/<slot state>/(<position>)` for each player, `ctl=<id>@(<position>)` for the body this game
controls, `p` its parent, `h` its health.

## Settings: `metro_coop\metro_coop.ini`

| key | default | meaning |
|---|---|---|
| `player_name` | empty | your name in the list of games on the local network; empty = your Steam name |
| `menu_key` | F7 | F1 to F12, not F10 (the game uses it) |
| `discord_status`, `steam_status` | true | whether Discord and Steam show friends what you play; the same as F7, SETTINGS |
| `revive` | false | the host's rule: who is shot goes down and can be helped up; the same as IF ONE DIES in the menu |
| `keep_active` | true | a co-op session goes on while the window is in the background |
| `fps_limit` | 0 | frames per second at most, 0 = no limit |
| `join_address` | empty | the address joined last |
| `engine_bind_port` | 0 | UDP port of the game, 0 = 1000; a second copy on the same PC needs another one |
| `exec_on_start`, `exec_delay_s`, `mode` | empty, 5, empty | tests: commands to run after the start, and what the launcher asks for |

## Commands

For tests, in `exec_on_start` or live: write them into a file and rename it to `metro_coop\cmd.txt`. They are separated by `;`.
Whatever does not start with `@` goes to the game's console: `map 2033\l01_hunter`, `gameload <save>`, `gamesave <save>`,
`disconnect`.

| command | what it does |
|---|---|
| `@host` | host the level that is running |
| `@join <ip>[:port]` | join a host |
| `@leave` / `@reload` | end the session / host: load the last checkpoint for both |
| `@lobby [s]` | before a level load: stand still at the start of the level until the partner is in, at most `s` seconds |
| `@nowait` | stop waiting for the partner |
| `@tohost` | partner: go to the host (F8) |
| `@steam create`, `join`, `ready`, `invite` | the Steam lobby without the menu; `join` and `invite` take the first friend |
| `@pass_title` | past the intro video and the title screen |
| `@finish_load`, `@unpause_all` | after a level load: "press any key", and end every pause |
| `@wait <s>`, `@wait_log <text> [s]` | wait, or wait until the engine logs a text |
| `@pad <buttons hex> <lx> <ly> <ms> [rx ry lt rt]` | gamepad input: A 1000, B 2000, X 4000, Y 8000, START 10, BACK 20; `rt` 255 fires. `@pad off`: the real one again |
| `@key <code hex> <ms>`, `@mouse <x> <y>` | a key for the co-op menu, and where its mouse points |
| `@hb` | log the state line now |
| `@respawn [slot]` | host: a new body for the partner |
| `@teleport <dx> <dy> <dz>`, `@goto <id>`, `@aim <id> [ms]`, `@use <id>`, `@health <v>` | move, turn, use, hurt our own player |
| `@revive 0\|1`, `@down 0\|1 [s]` | host: the rule for deadly hits; the host's (0) or the partner's player (1) goes down |
| `@enemy <creature id> <id>` | host: the creature hunts that player |
| `@dump [name]`, `@ids <from> <to>`, `@blocks <text>`, `@tracks`, `@inv <id>`, `@links <id>`, `@slotdump` | log entities, script actions, camera tracks, inventories, player slots |
| `@hexdump`, `@poke`, `@setflag`, `@watch`, `@track` | look at and change memory; described at the code in `src/engine.cpp` |

## Layout

| path | what |
|---|---|
| `src/dllmain.cpp` | start, settings, command queue, what brings a session back after a death or a lost host |
| `src/engine.cpp` | engine hooks and commands, with the addresses they rely on |
| `src/limbs.h` | puts the arms of the other player's body where that player's hands are |
| `src/steam.cpp` | Steam lobbies, invites, and the engine's packets over Steam |
| `src/lan.cpp` | games on the local network (UDP 2033) |
| `src/presence.cpp` | what friends see in Discord and Steam |
| `src/ui.cpp` | the co-op menu, and the game's own menus during a session |
| `src/status.h` | what engine code and menu share |
| `tests/` | self-checks, and the stand-in for Steam (`steam_mock.cpp`) |
| `injector/` | the launcher for tests |
| `scripts/` | package, test runner, smoke test, screenshots |
| `docs/` | findings, guide for players |

The repo holds only source that the build uses: no game files, saves, logs or personal data. A claim is written down as
verified only after a test run.

## Credits and license

- [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (BSD-2-Clause), copy from MetroDeveloper.
- [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut and contributors (MIT).
- [MetroDeveloper](https://github.com/tsnest/MetroDeveloper): its notes and its `multiplayer_fix` pointed at the engine's
  leftover multiplayer.

MIT, see [LICENSE](LICENSE). Third-party code keeps its own license (`third_party/minhook/LICENSE.txt`,
`third_party/imgui/LICENSE.txt`). Game files are not covered and not part of this repo.
