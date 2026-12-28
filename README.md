<p align="center">
  <img src="docs/img/banner.jpg" width="100%" alt="Metro 2033 Redux co-op: the other player in a tunnel, seen over your own rifle">
</p>

<p align="center">
  <code>early build</code> <code>2 players</code> <code>Windows x64</code> <code>Steam, Next-Gen update</code> <a href="LICENSE"><code>GPL-3.0</code></a>
</p>

<h3 align="center">The story of Metro 2033 Redux, from the prologue to the tower, for two players.</h3>

<p align="center">
  4A Games left a network mode inside <code>metro.exe</code>. This mod wakes it up and makes it run the story levels.<br>
  It is one DLL. It changes no game file, and you don't have to open a port.
</p>

<p align="center">
  <b><a href="https://github.com/realblastex/metro2033redux-coop/releases/latest">Download</a></b> &middot;
  <a href="#install">Install</a> &middot;
  <a href="docs/PLAYING.md">How to play</a> &middot;
  <a href="#known-limits">Known limits</a> &middot;
  <a href="https://github.com/realblastex/metro2033redux-coop/issues">Report a bug</a> &middot;
  <a href="#for-developers">For developers</a>
</p>

> [!NOTE]
> **An early build.** All 27 story levels start for both players, and a script with two test players has played in every one of them. Two
> people have not played the whole story together yet. Expect bugs, back up your saves, and report what breaks.

<p align="center">
  <img src="docs/img/scene.jpg" width="100%" alt="Bourbon at the table in Riga, the same scene in both games"><br>
  <sub>One scene, two games: Bourbon's table in Riga, as the host (left) and the partner (right) see it in the same moment.</sub>
</p>

| ![The lobby: level, what happens if one dies, both players](docs/img/lobby.jpg) | ![The partner lies on the rails: player 2 is down, hold X to help](docs/img/down.jpg) |
|:---:|:---:|
| The lobby, in the game's own look, on F7 | Down, not dead: the host can switch REVIVE on |

## What works

**Getting together**

- **Lobby in the game** (F7, or BACK + START on a gamepad): create a Steam lobby, invite a friend, pick the level, start. A friend can
  also join from Steam's friend list. The connection goes through Steam. Without Steam's help there is a list of games on the local
  network, and the host's address.
- **Loading in step**: both games stand still until both have loaded the level, then start within about 0.3 s of each other. When one
  of you pauses, both games stand still.
- **Joining late**: who comes later gets the scene that is running and the world as the host has it, down to the lamps that are switched off.
- **Friends see what you play**, with nothing to set up: Discord and Steam show the level and how many of two are in. F7, SETTINGS
  switches each of the two off.

**One story, two players in it**

- **The same scenes for both**: the host's game runs the story. Scenes, camera moves, voices, music, effects and what happens to the
  player reach the partner.
- **Both can act**: doors, levers, wheels, switches, cases, lockers, shops, barmen and diaries work for either of you. Whoever starts
  something that takes the hands and the view plays that scene; the other one stays free and sees the hands do it. A scene that moves
  both waits until both are there. People speak to whoever looks at them.
- **Loot for both**: what you pick up disappears for you only, and your friend still finds it there. What the story hands out, both get.
  What a player drops exists once, so you can hand things over.
- **Your own things**: guns, rounds, medkits, grenades, money, mask, filters, torch, lighter and night vision goggles are each player's
  own, and stay over deaths, checkpoints and level changes.
- **You see each other**: where the other one looks and aims, what they carry, the hands at work, the mask with its cracks, the torch.

**Fights and rides**

- **Enemies go for both of you**, and look the same in both games: where they are, how they aim, take cover, fall and lie. A monster or a
  trap grabs the player it catches, who then has to fight free. Either of you can take an enemy from behind, to kill or to knock out.
- **You cannot shoot each other**: bullets pass through the other player.
- **Mounted guns** are for either of you. The other one sees who sits there, where the gun points and what it fires.
- **Handcar, railcar, trolley, trains and lifts** move in step, with both of you on them.
- **The surroundings react to both**: tin cans, glass, insects, bats, lianas, rope traps, falling floors and webs that want a lighter.

## When one of you dies

The host chooses, in the lobby or while you play: **IF ONE DIES**.

| | CHECKPOINT (as in the story) | REVIVE |
|---|---|---|
| A deadly hit | Both go back to the last checkpoint, and play again after about 15 seconds. | That player goes down, but can still look around, shoot and reload. |
| The other player | Reads who it was. | Has 30 seconds to get there, and holds the use key for 4 seconds to help them up. |
| Nobody comes, or both are down | | Both go back to the last checkpoint. |
| Bad air, deep water, pits, scenes of the story | They kill, as always. | They kill, as always. |

## The story, level by level

What is different when two of you play it. All of this was tried with two copies of the game.

| Chapter | Levels | For two |
|---|---|---|
| Prologue | Prologue, 8 Days Earlier | Either of you turns the wheel, throws the switches and pushes the doors open. Hunter's box has something for both. |
| 1 Let the Journey Begin | Let the Journey Begin, Chase | The armory hands out two kits. You ride the handcar together, and the dream takes you both. |
| 2 Bourbon | Bourbon, Lost Tunnels, Market, Dead City | Both sit at Bourbon's table. Each buys from their own purse, and a prize is for both. In the Dead City each breathes through their own filters. |
| 3 Khan | Khan, Ghosts, Cursed, Armory | Either lighter burns the webs. Either of you sets the bomb at the airlock. |
| 4 War | War, Trolley Combat, Depot, Defense, Outpost, Black Station | One takes the mounted gun, the other one covers. Soldiers hunt both of you. |
| 5 Hope | Hope, Alley, Depository, Archives, Driving to Sparta | Demons and librarians go for whoever comes too close. Falling rocks hit whoever stands under them. |
| 6 D6 | D6, Dungeon, D6 | Two flamethrowers. Either torch keeps the arachnids away. Either of you drives the crane. |
| 7 Tower | Tower | The visions take both, either of you can fire the last shots, and the video of the ending plays for both. |

## Install

You both need Metro 2033 Redux on Steam (the Next-Gen update, on Windows) and **the same version of the mod**. Back up your saves first.

1. Download the zip from the [latest release](https://github.com/realblastex/metro2033redux-coop/releases/latest).
2. Extract it into the game folder. (In Steam: right-click the game, Manage, Browse local files.) `dinput8.dll` has to lie next to
   `metro.exe`. The game loads a file of that name from Windows; ours passes everything on.
3. Start the game from Steam and press **F7**. One of you picks CREATE LOBBY and INVITE FRIENDS, the other one accepts.

[How to play](docs/PLAYING.md) has the rest: the lobby, playing without Steam's lobby, saves, settings, and what to do when something breaks.
It is also in the zip.

**Remove the mod**: delete `dinput8.dll` and the folder `metro_coop`, which holds the settings and logs. **Your saves**: the host's checkpoints
go to a save of their own, and the partner's game writes none. In v0.2.1 each new level you reach together still replaces the host's
single-player save. The next version leaves that one alone.

<details>
<summary><b>Which game version?</b></summary>
<br>

| | |
|---|---|
| Game | Metro 2033 Redux, Steam app 286690, Next-Gen update, Windows x64 |
| `metro.exe` as Steam installs it | SHA-256 `7c35095f27beab83b31914029eca0da07991bba8630ec12ba97eec43ffc60c38` |
| the same without Steam's DRM (used by the tests) | SHA-256 `097df1a2be592e652e5f082bb7ecbcf4043d159034f65d2ec6ed34b7efb96f31` |

The mod uses fixed addresses of this build. With any other `metro.exe` it says so and stays off. It leaves Steam's DRM alone:
the game starts from Steam as always, and the mod begins once the game is running.

</details>

## Known limits

- Two players. More has not been tried.
- In v0.2.1 the story follows the host: a scene that begins when somebody walks into a place waits for the host. The next version changes that, see below.
- No slow motion. The other player's night vision goggles, map and lighter are not drawn.
- The test script has played every level for up to 9 minutes and six of them to their end. Expect scripts in the middle of a level that treat
  the partner badly.
- In v0.2.1 the difficulty of a co-op game stays behind in your options. Look at it before you go on alone. The next version leaves it as it was.
- v0.2.1 does not play together with older versions.
- In a checkpoint that v0.2.0 or older has written, doors, switches or guns that the partner had used may no longer work. The next checkpoint
  does not repair them, the next level does.

## Next version

Built and on `main`, not in a release yet. It does not play together with v0.2.1.

- **NEW GAME for two**, in the lobby, with play style and difficulty as in the game's own menu. They hold for both of you.
- **Co-op has saves of its own.** Your single-player game stays where it is, and keeps its difficulty.
- **Either of you leads.** People speak, enemies wake up, scenes begin and checkpoints are written for whoever gets there first. Whoever is more than 60 m behind is brought along,
  the host too. **F8** takes either player to the other one.
- **The way out of a level, lifts and trains wait for both**, 20 seconds at most, and tell you so.
- **A way that closes behind you** closes for each player when that one has come through.
- **The dangers of the story are for both of you.** Lightning, ghosts, closing gates, falling rocks and burning places hit whoever is there, not the host alone.
- **What only one of you should see or feel** stays with that one: the light and colours of a place, drops on the mask, slow steps on a climb, the gun put away.
- **REVIVE**: a scene of the story gets up whoever lies on the ground.
- Fixed: the partner's game crashed when it left and came back while the host sat in the pause menu.

## How it is tested

With two copies of the game on one PC and a stand-in for Steam that follows Steam's documentation. Scripts start both copies, steer both
players and compare the two games: who stands where, what everybody does, carries and hears. Two people on two PCs have played it once,
for a few minutes: invite, join and loading over Steam worked, and what they saw wrong is fixed since.

v0.2.1 went through the whole round, all 27 levels included.

**Something went wrong?** Open an [issue](https://github.com/realblastex/metro2033redux-coop/issues/new/choose): the level, who hosted, what
happened, and the logs of both players from the folder `metro_coop`. Look through the logs first: they hold folder names of your PC and your
partner's Steam name.

## For developers

Visual Studio 2022 (MSVC, x64) and CMake 3.20 or newer:

```
cmake -S . -B build
cmake --build build --config Release
```

- [docs/DEVELOPING.md](docs/DEVELOPING.md): self-checks, tests with two copies on one PC, settings, commands, what is in which file.
- [docs/FINDINGS.md](docs/FINDINGS.md): how the multiplayer code in the engine works, with addresses, and what of it is verified.

The repo holds only the source that the build uses and the pictures of this page: no game files, saves, logs or personal data.

## Credits and license

- [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (BSD-2-Clause).
- [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut and contributors (MIT).
- [MetroDeveloper](https://github.com/tsnest/MetroDeveloper): its notes and its `multiplayer_fix` pointed at the engine's leftover multiplayer.

GPL-3.0 or later, see [LICENSE](LICENSE) and [NOTICE](NOTICE): you may use, change and share the mod, and whoever shares a changed version shares its source
under the same terms. Versions up to v0.2.0 stay under the MIT License. Third-party code keeps its own license.

A fan project, not affiliated with 4A Games, Deep Silver or Valve. You need your own copy of the game. Metro 2033 Redux and its name belong to their owners.
