# Findings: the multiplayer left in the Metro 2033 Redux engine

Everything here is about the unpacked Next-Gen `metro.exe`, SHA-256
`097df1a2be592e652e5f082bb7ecbcf4043d159034f65d2ec6ed34b7efb96f31`. Addresses are RVAs (add `0x140000000` for a VA).

Labels: **verified** = seen in a running game, **derived** = read from the code and not exercised on its own,
**unknown** = not found. A section's label covers everything in it that has no label of its own. The dated diary this
document replaces is in the git history (`git show f528773:docs/FINDINGS.md`).

| global | RVA | content |
|---|---|---|
| g_level | 0xFBD820 | +0x38 entity this game controls, +0x130 level name |
| g_server | 0xFBD850 | +0x10 entity table (16-byte entries, entity at +8), +0x1A count |
| net_core | 0xFD5020 | see 1.3 |
| MP flag | 0xFBDF2A | byte, 1 = networked |
| Steam | 0xFBD768 | see 1.5 |
| g_loader | 0xFBDEA0 | +0x16FE0 pause stack `{handles, u16 cap, u16 size}` |
| loader state | 0xFBDFC0 | 1 loading, 2 loaded and waiting, 8 running |
| persistent object | 0xFBD7A8 | save manager (virtual functions), +8 HUD, +0x10 camera manager |
| input | 0xFBD7B0 | see 8.3 |
| game clock | 0xFC1124 | ms, stands still in a pause |
| string container | 0xFBD588 | interned strings: hash u32 at +0x10, text at +0x14 |

## 1. The network core

### 1.1 Starting (verified)
- A second game exits because of the named mutex `METRO2033-AEEF602F-…-<user>` (RVA 0x655C20). The launcher starts the
  game suspended and flips the `jne` after `cmp edi, 0B7h`. Nothing on disk changes.
- `slog` RVA 0x65C0C0 writes the engine log; the hook copies every line to `engine.log`. Console commands run with
  `GetConsole` (RVA 0x667E40) and `vtbl[8](console, "command")`, on the window's thread only.
- `server` and `connect` both call net start, RVA 0x6B7EA0. With an address it sets the MP flag and connects. Without
  one it becomes a server if the MP flag is already 1, else a local-only game. Loading a map clears the flag.
- `@net_host` sets the flag and calls net start on a level that is already running, so a single-player level goes on as
  a server. A level loaded in MP mode has no player at all.
- Steam's own `metro.exe` (SHA-256 `7c35095f27beab83b31914029eca0da07991bba8630ec12ba97eec43ffc60c38`) has the same sections at
  the same addresses. On disk only `.text` differs (encrypted), and the entry point is in the extra section `.bind`. Once
  Steam's DRM has decrypted the code in memory, everything here holds for it too (derived from comparing the files; not run).
- Both import one function, `DirectInput8Create`, from `DINPUT8.dll`. Windows does not reserve that name, so it loads a
  `dinput8.dll` from the game folder: that is how the mod gets in without a launcher. Its code runs before the DRM's, so it
  waits until the bytes at the real entry point (RVA 0x615F28) are readable.
- The port is UDP 1000. A second game on the same PC needs another local port (`engine_bind_port`, hook on
  `enet_host_create` RVA 0x93AB20).
- The engine writes a new player's slot past the end of the player vector (crash RVA 0x6B8E7C); a hook on RVA 0x4CA00
  grows it first.

### 1.2 Frame and send (verified)
- The net frame RVA 0x6BB150 runs only while the MP flag is set. In a pause it still receives, but the engine's send job
  (RVA 0x6B4D00) stops, because it is driven by the game clock.
- The engine sends only on ENet channel 0. Every received packet goes into one queue, whatever its channel
  (RVA 0x6B5D00).
- ENet sends reliable data first and then drops every unreliable packet of the same channel that was queued before it.
  Each reliable message of ours costs the engine one of its own world updates. Fine for events; a 60 Hz stream froze the
  client's world.
- 4A starts every connection with a round trip of 50 ms (peer+0xA8; ENet's own value is 500). On a slower line every answer
  looks like congestion, and the packet throttle (peer+0x8C, 32 = open) steps down to 0 within 0.2 s. From then on one
  packet is under way per round trip, for 15 s and longer, and 31 of 32 unreliable packets are thrown away (read in RVA
  0x93EA90: the counter at peer+0x94 goes up by 7 modulo 32 and has to stay at or below the throttle). At the connect event
  the mod opens the throttle and sets its step (peer+0xA0) to 0, on both sides. Verified over the stand-in for Steam: the
  world (440 KB) took 21 to 25 s at a round trip of 120 ms and 2 % loss, now 2 s, and 5.6 s at 240 ms and 5 %. The window for
  reliable data is 32 KB per round trip (peer+0xC4).
- ENet drops a peer that has not answered for 5 to 20 s (constants at RVA 0x93E96E and 0x93E949), and a game that loads a
  level does not answer. `peer_timeouts` raises both limits.
- The client gives up a `connect` without an answer after 6.4 s and says nothing.
- Derived: `enet_host_create` (RVA 0x93AB20) ignores the wanted peer count and always makes 32 (count at host+0x30, 0x1C0 bytes
  each). `enet_peer_disconnect_now` is RVA 0x93D380 `(peer, u32 data)`, and the other side gets `data` in its disconnect event
  (event+0x14): the host turns a third player away with it.

### 1.3 net_core and its players (verified)
net_core: +0 ENet host (1 = local only), +8 this game's player number (0 = server), +0x18 players `{array, u16 cap, u16
size}`, +0x168 networked entities. A player is 0x70 bytes:

| offset | content |
|---|---|
| +0x30 | ENet peer |
| +0x48 | position (3 floats) |
| +0x58 | cached handle of the body |
| +0x64 | id of the body, 0xFFFF = none |
| +0x68 | `(x >> 16) & 7`: 1 host starting, 2 connected, 3 has the host's level, 4 waiting for a body, 5 has one, 6 left |

- `link_actor(player*, u16 id)` RVA 0x6B89F0 gives a slot its body. Only the server's own spawner calls it, so for the
  host's single-player body `@link_actor` does.
- The client's end of a level load (RVA 0x69E4C0, 0x6BA5E0) reports "level loaded" only if its own slot is in state 3 by
  then. If the state comes later, the host waits forever; the mod then sends the report itself (`@loaded`).
- Looking up the player of an entity (RVA 0x6B78F0) can return a slot without a body, which the aim code then uses
  (crash RVA 0x39A2FD). The hook returns null instead, but only while networked.

### 1.4 Our own messages (verified)
Packets with the prefix `FE 'M' 'C' '1'` and a type byte travel on the engine's connection, reliable, channel 0. The hook
on `enet_host_service` (RVA 0x9410E0) takes them out before the engine sees them; sending happens after the engine's own
`enet_peer_send` (RVA 0x93DB60).

| type | content |
|---|---|
| 1, 2 | ping, pong |
| 3 | a script action the host ran (7.2) |
| 4 | the host's new level is ready (5) |
| 5 | what this game is doing: running, loading, paused (4.1) |
| 6 | a script killed the client's player (3.3) |
| 7 | script actions for a client that joins late, with their age (7.2) |
| 8 | goodbye: the player leaves on purpose |
| 9 | a key that a script waited for (7.7) |
| 10 | the guns a player carries, with their slots (9.3) |

### 1.5 Steam (verified with a stand-in for Steam, not with real accounts)
- The game loads `steam_api64.dll` itself and takes its functions by name. Its object at RVA 0xFBD768 holds them: +8 type
  (1 = Steam), +0x70 RunCallbacks, +0x80 RegisterCallback. The byte at RVA 0xFBDFAF says that Steam works.
- RVA 0x66B730 calls `SteamAPI_RunCallbacks` every frame, from the main loop (0x662C50) and from the loader (0x69CBB0,
  0x69CEC0, 0x69D760), so also while a level loads. The mod does all its Steam calls in a hook on that function.
- The DLL that ships with the game has all the mod needs: lobbies (SteamMatchmaking009), friends (SteamFriends018) and
  packets to Steam accounts (SteamNetworkingMessages002).
- All of ENet's packets leave through `WSASendTo` (RVA 0x93C700, inlined in 0x93DE50) and arrive through `WSARecvFrom`
  (0x93C640, inlined in 0x93EFC0 and 0x9410E0), and both calls go through the exe's import table. The mod replaces these two
  entries: what goes to 240.0.0.<n> becomes a Steam message to player n of the lobby, and messages from there arrive as
  packets from that address. The engine's connection, its order and its repeats stay as they are.
- ENet's largest packet is at host+0x1C: 1264. In a lobby the mod sets 1200, so that one packet fits into one Steam packet.
- A callback object is `{vtable, flags u8 at +8, id i32 at +0xC}` with the virtual functions Run(data, failed, call),
  Run(data) and size, in that order (the game's own: vtable RVA 0xE24BD0).
- What [Steam's documentation](https://partner.steamgames.com/doc/features/multiplayer/matchmaking) says and the code relies
  on: a game that is not running is started with `+connect_lobby <id>`, a running one gets callback 333; the answers to
  `CreateLobby` and `JoinLobby` are call results; `GetLobbyMemberData` is null for a player who just left.

## 2. Entities

### 2.1 Layout (verified)
An entity handle is `{entity + 0xA0, reference count}`. Offsets from the entity:

| offset | content |
|---|---|
| +0xA0 | its handle object |
| +0xC0 | 4×4 matrix, translation at +0xF0; set with vtbl+0x190(entity, matrix, 0) |
| +0x100, +0x110 | visual, name |
| +0x108, +0x10C | id (u16), flags (u32) |
| +0x118, +0x120 | parent handle, parent bone (0xFFFF = none) |
| +0x150, +0x15A | children, count |
| +0x308, +0x321 | health (float), team (byte) |
| +0x4C8, +0x4F8 | animation system, movement component |
| +0x640 | cameras; active one at +0x68 (0 first person, 5 = attached to a bone by a script) |
| +0xB70 | inventory |

- The player class has its vtable at RVA 0xA81F08.
- Flags: 0x1 active, 0x2 visible, 0x4 can be networked, 0x8 networked, 0x100 in use by the other player, 0x200 hidden,
  0x10000 a copy made at run time.
- An entity is drawn only if `(flags & 0x202) == 2`; RVA 0x6D7F10 is that question, and the hook on it hides the
  partner's body. Hiding the bones does not hide the model.

### 2.2 Parents (verified)
- Attach is RVA 0x6DD360 `(entity, &out, &parent handle, &flags)`. A null parent detaches at once.
- A body with a parent ignores the network position. The client's copy of the host's body gets its parent from the
  host's quick save, so it has to be detached when the host stands up (7.5).

### 2.3 Removing (verified)
RVA 0x6A9710 `(g_server, handle*, 0)` removes an entity with its children on both sides. The host uses it for the body of a
player who left. The engine removes corpses itself with a timed callback (RVA 0x74C570) that also runs for an entity that
is already gone (crash RVA 0x74C6CB); a hook checks the table first.

### 2.4 What the engine replicates (verified unless marked)
- net_core+0x168 lists the networked entities: `{u16 id, …, handle at +8}`, count at +0x172, at most 256. An entity
  gets in when it becomes active (RVA 0x747F60) and out when it goes inactive.
- That is players and active NPCs. Doors, vehicles, items and effects are not in it.
- Each frame the entities get a priority from distance and view direction, and the top ones go into packets of about 128
  bytes. An NPC 140 m away got no update within 15 s.
- Damage between players arrives on both sides. The host sees the client's shots, and the other way round.
- The client's message 0, about 15 times a second, has its movement and a byte for its hands: the low 5 bits are the slot of
  the weapon, 0x20 is the gas mask. The host applies it to the partner's body with RVA 0x25DB20, so it sees the right weapon
  (checked with rifle and revolver in `l19_defence`).

### 2.5 Enemies and the partner
- Verified: enemies see the partner, choose the partner as their target and kill it (`l16_frontline`).
- Verified: friend or foe depends only on the team byte: vtbl+0x318 (RVA 0x220CF0) enemy, vtbl+0x320 (0x220D50) friend. 0 is
  nobody's enemy, 5 everybody's, otherwise a different number is an enemy. Players are team 2, most enemies 1.
- Verified: a creature's brain is `*(unit+0xA38)`, its target's handle at brain+0xA60 (the one before at +0xA58), written by
  RVA 0x3B2340 and chosen in 0x3AFAD0.
- Derived: what it sees is in `*(brain+0x50)`: in view now +0x1F0 (count +0x1FA, 0x70 bytes each), being noticed +0x80 (count
  +0x8A, 16 bytes: handle, strength), remembered `*(+0xA0)`. How well a target is seen depends on its light value, vtbl+0x420
  (RVA 0x1E6F10), and that works for the partner's body too.

### 2.6 Creating (derived)
- RVA 0x6A7A00 reads an entity from a stream, 0x6A50F0 creates one with a given id, 0x6A62A0 creates a level's entities
  from records. New ids come from 0x4BAC0 (0x100 and up), which goes round 254 groups of 256 ids, so an id can be used again
  after about 254 new entities.
- Copying: RVA 0x6A9A80 builds a list of `{source id, new id, parent}` for an entity and its children, 0x6BA940 sends it as
  a spawn event, 0x6B2490 executes it on both sides, 0x6A85C0 writes the source to a stream and reads it back under the
  new id.

## 3. The joiner's body

### 3.1 Spawning (verified)
- When a client's slot reaches state 4, the host copies its own player (`@spawn_player`: RVA 0x6A9A80, then 0x6BA940 with
  is_player = 1 and the slot number). The client's `*(g_level+0x38)` is then the new body, and its movement is its own:
  the host takes the client's position as it is.
- The copy stands exactly on the host's spot. `go_to_host` moves it to one of the host's last footsteps, which is free
  floor; if the host has not walked yet, or sits or rides, it stays on the spot.
- The partner's body is not drawn when it is closer than 0.9 m or while a script holds the camera.

### 3.2 What the copy lacks (verified)
- The two games use different inventory classes. The controlled body has the single-player one (vtable RVA 0xB2D218), the
  copy of the other player's body the network one (0xB2CF10), which draws and holsters by a state byte and has no list of
  items: it walks the body's children. A joiner's own new body starts with the network class too, takes in its equipment
  that way and only then changes to the other one. Code that reads a list at inv+0xF0 must know which class it has: a
  leftover log line of the mod did not and crashed the client after a respawn.
- The network class draws every gun it takes in, so a new body holds all of them at once: the "two weapons" picture.
  `holster_stray` puts them away 0.3 s after the body has come (an item that is not the current one but has entity+0x5B8 set
  gets vtbl+0xE8 and +0x240).
- Its guns have the slot of their type, not the one they had on the host: two rifles share slot 2, and a key finds only the
  first. The mod deals the slots anew (9.3).
- A player reaches hands, knife, torch and timer through links with an entity id (+0x1740, +0x1750, +0x1760, +0x1780). The
  opening scenes of `l01_hunter` and `l30_darkstar` take hands, knife and timer away from the host, so a body copied then has
  none, and its links lead to the host's. In `l30` the partner still had a gun with arms on the screen. When the script of
  `l01` gives the hands back to "the player", each game gives the same object to its own player; both walk freely then.

### 3.3 Death and respawn (verified)
- A dead client stays dead in the engine. The host gives the slot a new body 5 s later (`@respawn`); the client's game
  switches to it by itself.
- The dead body stays where it is, on both sides.
- Verified: breathing bad air kills through a script in every player's own prefab (`actions/engine/show death menu`), with
  the health still at 1.00. The client tells the host (message 6), and only then the host replaces the body.
- Verified on `l09_dead_city_1`: a mask that is put on late saves host and partner. The filter's time runs down (mask+0x44C
  left, +0x454 full; RVA 0x3290C0), but in MP mode an empty filter chokes nobody: the time stops just above 0. Each game
  counts down only its own player's mask, the host's copy of the partner's keeps its time. The partner can take a loose
  filter and change it (T); without a spare one T does nothing.
- A new body starts with the mask off, while the host comes into a surface level wearing one. The client now puts its mask on
  when the host's is on: RVA 0x1E4BB0 tells whether a player wears it (mask+0x658 = 3), 0x272C50 is the mask key. Verified in
  `l27_archives` after joining and after a respawn; it takes 5 to 7 s, because the key is refused while the weapon comes up.
- The engine's own slot reset (RVA 0x6B8E30) makes the client reload the level and crashed. Not used.
- Right after a respawn the weapon's HUD view can be created twice (RVA 0x2496A0 returns none, used at 0x249390). Seen
  once; the guard's branch has not been seen running.

### 3.4 "The player" in scripts (verified)
Script blocks ask RVA 0x4307C0 for the player. In MP mode it can return the slot of this game's number, which has no body
for a while; the hook falls back to the single-player answer.

## 4. Loading in step (verified)

### 4.1 The hold
- Both games stand still until both have loaded. It is a pause with our own reason ("coop") on the engine's pause stack
  (push RVA 0x664480, pop 0x664380). The client takes it before the level's first frame, in a hook on RVA 0x69E4C0, the host
  200 ms of game time later: the level's scripts set the scene in the first frames, and something that never moved has no
  position yet. Held from the first frame, `l33_d6` attached both players to a railcar at (0, 0, 0). Once the car had its real
  place they stood 130 m beside it, fell and died, after every change from `l32_cave`.
- Each side sends its state (message 5) on every change and once a second. A game holds while the other one loads or is
  paused, so one player's pause menu stops both.
- The clocks of both games start within about 0.3 s of each other. After 120 s nobody waits any more (`@nowait`).
- When the host's connection ends (it died, left or crashed) the client's world stands still too, until it has joined again.
  Left to itself it ran the level's scripts and creatures without the host, and they killed the player.
- Verified with the host's process killed: ENet reports it after 12 to 18 s. The client asks for the host every 8 s, came back
  by itself once the host's game ran and hosted again, and without a host went to the main menu after 3 minutes.
- `@lobby <s>` makes a host wait at the start of the level for a player who has not connected yet.

### 4.2 Joining late
The client gets the host's quick save, which has the world but no running animations, sounds and effects. The host sends
the actions of the last seconds with their age (7.2), and the client starts them at that point.
- The quick save has a different layout for the host's own body than the client expects for somebody else's. A player's own
  inventory (vtable RVA 0xB2D218, save 0x4E1FE0, load 0x4E1E50) ends with one byte more, `_fsm_update_mode`, than the one of
  another player's body (vtable RVA 0xB2CF10, save 0x25B680, load 0x25B410). The client then reads the rest of the host's
  body shifted by one byte. It mostly gets back in step by luck, because the next string swallows the top byte of the
  crosshair spread. With a spread of 0 and named danger activities it does not, and the client crashes at a random address
  (value type table at RVA 0x23EDD8). The host now leaves that byte out of a joiner's save.

## 5. Level changes (verified)
- A level's end runs `save_player <level>` and `change_map <level>` (handler RVA 0x54130, worker 0x540C0). The host keeps
  its connection through the load and hosts the new level (`@host`).
- The client gets `change_map_cl`, whose worker would load the level without the network. The hook skips it, keeps only our
  own messages alive, waits for message 4 and then joins again in the same process (`disconnect; @join`).
- Every level's end also runs `save_player <next level>` (RVA 0x2082F0), NEW GAME does it for the prologue (0x6843A0), and the
  game's list of chapters is made from these files (0x678C40).
- A level's end first sets level+0x140. With it, `save_player` (0x3C9DB0) gives the player back what a scene has taken away
  (hands, knife, torch, timer: 0x1D80F0). The console command `nextlevel` goes the same way, to the level named at level+0xE0;
  `save_player` typed by hand does not. Verified from `l28_driving` to `l33_d6`: both players keep everything.
- `<level>.player` holds the player's belongings. RVA 0x3CA400 puts them on the new level's player, with ids below 0x100.
  A client that loads such a world crashes, so while hosting three patches in RVA 0x6A5B90 give them normal ids. Without a
  controlled entity the whole function is skipped (client).
- A `.player` file without hands, as `save_player` typed by hand in the middle of a scene writes it (seen with Riga's bar),
  crashes the next start of its level (RVA 0x1DE083 or 0x6A5F86), in single player too.
- A level's end leads to where the story goes on with the right belongings. Starting a surface level directly without a gas
  mask in its `.player` file kills both players after about 14 s.

## 6. Saves and the host's death (verified)
- `gamesave [name]` and the checkpoints call vtbl+0x110 of the save manager, which only queues the save (RVA 0x672130).
  RVA 0x6756D0 writes it in a later frame, once the network's event queue is empty (net_core+0x112). The file reaches the disk
  5 s of game time after the log line `total : gamesave` (timed call 0x675660), and never if the player is dead by then. While
  a save waits for that, the next one is refused. State at save manager+0x1D90: 1 make, 2 pack, 3 wait, 4 write, 5 to 7 load.
- When a level's end leads into the next level, the game writes `auto_save` as a copy of that level's `.player` file (it begins
  with "artm", a full save with "DEZP"). `gameload` starts the level anew from it, without the log line `load save bin`.
- A save written with the MP flag set cannot be loaded (crash RVA 0x3174B or 0x3175A), nor one with a joiner's body in
  it. The hook clears the flag while the save is written, and a jump at RVA 0x3CD59C leaves the joiner's bodies out.
- RVA 0x7531B0 (entity id, name, index, silent) finds the script block a save refers to. For a missing entity it stops the
  game ("invalid entity in deserialize_vs_block", crash RVA 0x93A50B) unless `silent` is set. A checkpoint of `l11_dry` with a
  partner in the level held a timed script call for the partner's body, which saves leave out, and could not be loaded. With
  `silent` always set the same file loads, and a partner can join.
- Checkpoints go to `coop_auto_save` while hosting, so the player's own `auto_save` stays as it is. A client writes none.
- A host's death reloads the last checkpoint for both. `gameload` twice in one process crashes unless the main menu was
  loaded in between (10.4).

## 7. Story scripts

### 7.1 Graphs and blocks (derived, used by everything below)
- A script is one or more graphs per entity: vtable RVA 0xE2EA28, +8 blocks, +0x12 count, +0x58 owner. Start RVA
  0x752C20, destructor 0x5A8A0. Block classes are in a registry (RVA 0x6C8BF0) with names such as
  `actions/player/hide subj`.
- An action block's vtable: +0x170 on, +0x178 off, +0x188 and +0x190 the inputs, which usually queue the first two but run
  the action themselves in a few classes. Actions on entities call +0x198 (on) or +0x1A0 (off) for each target of the list
  at block+0x68.
- Some vtables are shorter than that. The next slot belongs to another table, so patch a slot only if it lies inside.
- Verified: a block is the same one on both sides if owner id, graph size, index and class match. The order of creation
  differs.

### 7.2 The host runs the story (verified)
- The client's copy of the scripts lags behind, waits for signals only the host's NPCs give, and rolls its own dice. So
  283 of the 302 action classes are hooked: the host sends each action it runs (message 3), the client runs it on its
  copy of the block and ignores its own scripts' actions.
- What the host's script does to its player, the client does to its own.
- Not sent: quick saves, pause, console, achievements, `actions/net*`. Actions on the partner's body from its copied
  scripts are not run on the host (`actions/player|hud|ui`), or every effect comes twice.
- For a late joiner the host keeps the last action of each block: motions and attachments for 120 s, effects and sounds
  3 s, everything about the player until the level ends. Signals and toggles are in the quick save and are not repeated.
- A replayed animation starts at the host's position (RVA 0x6D27E0 returns its state: +8 time, +0xC length).

### 7.3 Animations (verified, inner workings derived)
- NPC motions go through an animation system (entity+0x4C8, tick RVA 0x7C2590) that waits for a good frame to change
  into the next motion. Each game finds its own, so the same motion starts 0.1 to 1.7 s apart.
- An action fired by an animation event (`triggers/event/anim`, vtable RVA 0xE41F18, links at +0x30, count +0x3A) has to
  follow the client's own animation, or a mug is let go in mid-air. The host's message only makes sure it happens, 3 s
  later at the latest.

### 7.4 Camera tracks (verified)
Class vtable RVA 0xA249F0, start RVA 0x6C5060 (start point as a fraction), set time 0x755F20. The camera manager's list is
at +0x18, count +0x22. A track that starts late is moved to the host's time.

### 7.5 Seats and vehicles (verified)
- A script seats the player with `actions/entity/attach` (vtable RVA 0xB9EAD8). In a seated scene both players play the one
  Artyom: each camera sits in its own body on the same seat, and the partner's body is hidden.
- `actions/entity/detach` (vtable RVA 0xB9ED00) frees the client's own body. The client's copy of the host's body has to
  be freed with it, or it stays in the seat for the rest of the level.
- `l03_chase`'s handcar is not networked; each game moves its own. `ride_follow` keeps the client's body on it.

### 7.6 Doors and levers (verified on l01_hunter)
The client's use key reaches the host by itself (RVA 0x6B0F90). There the triggers ask whether the user is "the player"
(RVA 0x40EDF0, 0x732BC0) and refused. The hook lets a partner's body pass, the host's script runs, and its actions come
back to both.

### 7.7 Cases, lockers and other scripts about "the player" (verified on l05_lost_tunnel unless marked)
- A case has a graph of its own: `triggers/player/has target` (the player looks at it) switches on `triggers/entity/use` (the
  hand on the screen) and `triggers/player/input` (the use key), and that one opens the lid.
- Trigger block: +0x60 on/off, outputs at +0x30 (count +0x3A). vtbl+0x30 starts waiting, +0x38 stops, +0x170 (RVA 0x74610)
  runs the outputs, +0x178 and +0x180 switch it on and off.
- Most `triggers/player/*` classes wait in lists on the body of the controlled player: `has target` at +0x14F8 (count
  +0x1502), the others between +0x1358 and +0x1528. A client's scripts start before it has a body, so none of them was in
  any list: no hand and no way to open a case. The mod starts them again once the client has a body, and after every new body.
  The player's own scripts lack `gasmask`, `player die`, `medkit` and gold triggers for the same reason; only the death menu,
  music and achievements depend on them.
- `input` and `ladder` wait in lists of the level (g_level+0x2A570, +0x152B0) and are not affected.
- A key press runs `triggers/player/input` in one game only: RVA 0x40A7F0 (block, action, 1 pressed / 2 released). Message 9
  makes the other game run the same block, so a case opens for both.
- Only the use key is sent this way, and never for a script that belongs to a player's own body.
- Scripts that move the player's camera or take the weapon away for a scene (`actions/player/attach camera`,
  `actions/player/civil mode`, `actions/ui/show_diary`) know one player. Started by the partner they would hold the host. So
  the partner gets a notice instead. Seen in the scripts, not played: a door each in `l00_intro` (2602), `l02_exhibition`
  (2408), `l08_market` (250A) and `l11_dry` (2700), two in `l09_dead_city_1` (6602, 2801), the wheel in `l00_intro` (6E00), the
  barman in `l08_market` (B300) and the bomb in `l14_cursed` (2200).
- The door 290E in `l09_dead_city_1` has the same actions, but its `triggers/entity/use` takes anyone. Whoever opens it, both
  players are led through and are free afterwards.
- Taking an item works for both without help: it moves to the right body in both games.

## 8. Movement, collision and input

### 8.1 Walking (derived, checked against memory)
RVA 0x1E1850 per frame: wanted directions at +0x134C, filtered by 0x276C10 into +0x1348 (an item in the hands can forbid
walking), then the displacement (0x276F00) and the capsule's move (0x79FAB0). Speed factors on the player: walk +0x16CC, run
+0x16D0, sprint +0x16D4, crouch +0x16D8, jump +0x16DC; a script can set them to 0 for a scene.

### 8.2 The capsule
- Capsule = `*(*(entity+0x4F8)+8)`: flags +0x98, PhysX controller +0xC8, centre +0xE0, height +0x11C.
- Verified: with the MP flag set, RVA 0x79C810 sweeps our own capsule against every other body. Inside another one every
  step is blocked, and two players who leave a shared seat stand on the same spot. The mod makes it an empty function.
- Derived: the normal filter (RVA 0x7A2B40, then the player's vtbl+0x600 and +0x318) lets bodies of the same team pass and
  treats NPCs as in single player. Both players are team 2.

### 8.3 Input (verified)
- The object at RVA 0xFBD7B0 has one byte per key at +0x4AC and a stack of receivers at +0x5D0 (count +0x5DA). The top
  one gets everything.
- `@pad` fakes pad 0 through `XInputGetState`. Mouse and keyboard are DirectInput and need the focus.
- The game pauses without the focus. `keep_active` answers `GetForegroundWindow` for calls from `metro.exe` only; other
  modules in the process (DirectInput, the graphics driver) must get the true answer.

## 9. Weapons, inventory and damage

### 9.1 Items and slots (verified)
- The inventory is `*(entity+0xB70)`. The items hang on `*(*(inv+0x28)+8)`, the body, as children; the item interface of an
  entity is vtbl+0x6F0 (entity+0x430), its slot is the byte at item+0xAA.
- Slots 1, 2 and 16 hold guns, 22 holds all ammo. The type gives a revolver slot 1 and every other gun slot 2; RVA 0x25CAB0
  picks the slot of a new item. An item with item+0xB0 other than 0 keeps the slot it has. A save keeps the slots.
- The single-player class (vtable RVA 0xB2D218) lists its items at inv+0xF0 (count +0xFA), filled by RVA 0x4EBFD0, and keeps
  a stack of up to three weapon states, 0x1E0 bytes each, at inv+0x100 (count +0x6A0). A state's first u16 is the weapon index;
  RVA 0x4EBE00 maps it to a slot: 0 to slot 1, 1 to 2, 2 to 16, 3 to 6, anything else to 22 = empty hands. RVA 0x4EB890 is
  the game's own select path, 0x4E95F0 takes an item.
- Item vtbl+0xD0 draws, +0xE8 holsters, +0x240 hides. An item that is holstered but not hidden stays in the view, lit like a
  world object. The item in hand is inventory vtbl+0x68, the ammo of a type vtbl+0xD0.
- In the game: tapping E on a loose gun takes its ammo, holding E for 1.5 s takes the gun, into a free slot or in place of
  the one in hand.
- The rounds in the magazine are the u32 at entity+0x448. The other game's copy of the gun counts on its own and drifts; the
  damage does not depend on it (a copy with an empty magazine still hurt).
- Judge held weapons from full-size, brightened frames. In small thumbnails of dark scenes a held revolver looks like empty
  hands.

### 9.2 Deathmatch rules (verified unless marked)
With the MP flag on the engine plays deathmatch; 187 functions read the flag. The mod lets single checks read a byte that is
always 0 (`story_rules` has the list), so that these follow the story again:
- A player's own inventory gave each type of gun a fixed slot, threw out what was in it, and could not draw a third gun.
- The network class (take = RVA 0x25C410) throws out an item when another one comes with the same slot (0x25C571). The
  partner's body kept one gun and one of 12 kinds of ammo.
- What a player drops was deleted after 10 s (RVA 0x748B60).
- What a hit does to a player (RVA 0x1E3110, bullets that miss 0x1E3860). The difficulty (byte at RVA 0xFD51EB) picks a
  record of 0x34 bytes from `*(*(type+0xC68))`; its numbers are u16 / 128:

  | offset | meaning | difficulty 0 | difficulty 1 |
  |---|---|---|---|
  | +0x10 | damage by people | 0.40 | 0.50 |
  | +0x14 | damage by creatures | 0.30 | 0.50 |
  | +0x16 | chance that a bullet misses; 0 from difficulty 2 on (derived, misses were not counted in a game) | 0.59 | 0.20 |
  | +0x2A | how fast the full damage is back after a hit, x 1000 per ms; at least 0.8 of it, for some body parts 0.1 | 100 | 150 |

  The first two count in both modes, the others did not count in co-op. The last one is about the pellets of one shot. It
  still has no effect: the host only queues a hit and applies it with the next network frame, so the time of the last hit
  (`*(player+0xA38)`+0x1174) comes too late for the next pellet. Set at once, the pellets after the first did 0.8 of their
  damage, which was not worth a hook.
- Derived: the gas mask cracked with every hit, in the story by chance (RVA 0x1E3C10).

Left as they are, all derived: the filter's time stops above 0 (3.3); the slots in the weapon HUD (0x528DA0, 0x528EA0), the
closing of gaps between slots (0x4F7ED0) and the visible rounds on some guns (0x2AAEF0, 0x2D04B0) are not updated; creatures
get other states (0xD3, 0xD4) where the story has 1, 7 or 0x10 (0x587450, 0x5876F0, 0x587BF0, 0x587DC0). What the states do is
unknown.

### 9.3 The guns in both games (verified)
The engine tells the other game which items a player takes, and the slot number in hand. It does not tell which slot a gun
has, or that one was dropped for another. Each game sends the list of its own player's guns with their slots when it
changes (message 10). The other game sets the slots on its copy of the body, and a gun that is no longer on the list is let go
(queued detach, RVA 0x6D3790).

## 10. The in-game menu

Used by `src/ui.cpp` and `src/dllmain.cpp`.

### 10.1 Drawing (verified)
- The game presents through D3D11. Renderer object RVA 0xFD6D30 (pointer at RVA 0xFBD748): swap chain +0x330, device
  +0x338, immediate context +0x340. Its present function is RVA 0x825910. `int` at RVA 0xFBD89C > 0: no frames are shown.
  The CRITICAL_SECTION at RVA 0xFD7D70 guards the immediate context.
- The back buffer is 1024x768 during the intro video and changes to the window size after it. A render target view that is
  released every frame does not get in the way of that resize.
- Without a loaded level (pointer at RVA 0xFBD820 is null) the game shows its developer console, except while a level
  loads (`int` at RVA 0xFBDFC0 is 1 then, 2 = loaded and waiting, 8 = running). That is what a player would see while a
  `connect` waits for its answer.

### 10.2 Input (verified unless marked)
- Input object, pointer at RVA 0xFBD7B0: one byte per key at +0x4AC (0x120 keys: DirectInput codes, mouse buttons from
  0xF0, gamepad from 0x101), receiver stack at +0x5D0, +0x5E6 = 1 when the last input came from a gamepad.
- The receiver on top of the stack gets all keys, mouse moves and sticks. Vtable +0x40 pushes one (receiver, priority),
  +0x48 removes it. A receiver has eight virtual functions and no destructor. With our own on top the game reacts to
  nothing, on any device: checked with keys and stick in `l19_defence`.
- Gamepad buttons are polled in RVA 0x948F20, and START is reported before BACK.
- RVA 0x948CB0 polls the devices once per frame, 0x94B1E0 (input, key, 0 or 0x80, extra) is one key change, 0x94AAD0 gives
  a pressed key to the top receiver (Alt+F4 becomes the command `quit` there).
- Derived: the keyboard hook RVA 0x6629A0 swallows keys in fullscreen, so `GetAsyncKeyState` may miss them there. F7 and F8
  are taken from RVA 0x94B1E0 instead.

### 10.3 Title screen (verified)
- The first key at the title screen loads the player's profile (`^config_load user.cfg`: key bindings, settings, saves).
  Before that `gameload` is echoed and dropped, and a level runs without the player's key bindings.
- Only "use" (E, or pad A) skips the intro video; Esc and Enter just bring up "PRESS E TO SKIP".
- After 2 minutes without input the main menu plays a video, and a level that loads behind it shows nothing. The console
  command `skip_video` ends it (handler RVA 0x53D40, does nothing without a video).

### 10.4 Leaving, loading and joining again in one process (verified)
- `disconnect;server;map 2033\000` brings the main menu back from a session, from a level and from a failed `connect`; then
  `@finish_load;@unpause_all` passes "press start". A bare `disconnect` leaves the console, and `change_map 2033\000` after a
  failed `connect` crashes (RVA 0x6B8032).
- After that way through the main menu a second `gameload` and a second `connect` work, also after hosting with a client.
  The crashes in 6 belong to a `gameload` without it. Tested in `l04_riga`: seven host deaths in a row, each time both
  players were back with a body, in the same two processes.
- `disconnect` while the loader's thread works (`int` at RVA 0xFBDFC0: 1 = a map, 4 = a save) crashes the heap (RVA
  0x65856A), and at 2 ("press any key") the next map never loads. The mod lets a `disconnect` wait until the level runs.
- RVA 0x6748E0 loads the host's save into the level that is there. If the level is gone, because the player left meanwhile, it
  crashes (RVA 0x674ECA); the hook answers "failed" instead (byte at RVA 0xFE4960 = 0), which the engine handles.
- Our own `disconnect` gives no ENet event, so what belongs to the old session has to be cleared by hand (`@follow_done`).
- The loader (RVA 0x69E610) does not wait for a key when the byte +0x1DB0 of the object at RVA 0xFBD7A8 is set, and the game's
  own "Quit to main menu" sets it. The log then has `mapstate_running` and never `mapstate_loaded_and_waiting`.
- `continue` after a hosted session loads two levels, first that of the auto save the engine keeps in memory, then the one in
  the file. Each load pushes the pause `loader`, and RVA 0x3DF3A0 (called by `loader_finish`) takes only one off, so the game
  stayed paused. `loader_finish_hook` takes the rest off.

### 10.5 The game's own menus in a session (verified)
- The pause menu command is `mainmenu`, in a session `mainmenu default_mp` (string RVA 0xB236F0, used by RVA 0x1FD850 and
  0x3D3470): a placeholder menu with "Suicide" and "Invite" whose "Quit to main menu" does nothing. The normal menu works in
  a session too; unlike the old one it pauses this side.
- What players pick there ends in console commands with the signature (command object, arguments): `change_map` RVA 0x54130,
  `gameload` RVA 0x53DA0, `quit` RVA 0x51C10. `quit` also covers Alt+F4 and closing the window.

## 11. Crashes the mod guards against

All of them are game code that relies on one player who always exists. Every one was seen (**verified**) unless marked.

| crash RVA | when | guard |
|---|---|---|
| 0x6B8E7C | a player connects | the player vector is grown first |
| 0x39A2FD | client without a body | player lookup returns null |
| 0x361292 | update of an entity that follows the player | skipped without a controlled entity |
| 0x20D44C | client loads the host's save | called without the player |
| 0x5260D5 | weapon HUD of a copied body | ammo index cleared before the bind |
| 0x2AEBF7 | weapon ammo count of a copied body | exception handler, "no weapon" |
| 0x74C6CB | timed removal of an entity that is gone | runs only for entities in the table |
| 0x3CA468 | level change on the client | belongings skipped without a player |
| 0x249390 | weapon view right after a respawn | exception handler; seen running once, the game went on |
| random | joining while the host's crosshair spread is 0 | one byte left out of the host's save (4.2) |
| 0x7534B5 | host saves for a joiner; a timed call belongs to a deleted script | such calls are removed before the save; not seen running |
| 0x65856A | leaving while a level loads | `disconnect` waits for the level (10.4) |
| 0x674ECA | the host's save arrives after leaving, or after a bare `disconnect` | the load fails cleanly (10.4) |
| 0x2F7A21 | the host's `play cover path` reaches an NPC that had no update yet on the client (its task, brain+0x8D8, is null); seen after the change to `l28_driving` | RVA 0x2F7A10 and 0x2F7A40 skipped without a task |
| any | an action of the host's scripts that fails on the client | exception handler, the action is logged and left out; not seen running |

## 12. Test levels and saves

Saves are made with the console command `gamesave <name>` in single player and loaded with `gameload <name>`. `gameload` does
nothing until a profile is signed in (pad A, START, A at the title). After it, wait for the log line
`mapstate_loaded_and_waiting` and a second more before `@finish_load`.

| save | where |
|---|---|
| `coop_start` | `l01_hunter`, right after the intro |
| `coop_l19` | `l19_defence`, armed, 8 s in |
| `coop_ch3` | `l03_chase`, on the handcar, before the vision |
| `coop_cx1` | `l03_chase`, after the vision; a nosalis attacks after 16 s |

- Any level: `disconnect;server;map 2033\<level>`, then `@wait_log mapstate_loaded_and_waiting 90;@finish_load;@unpause_all`.
- `@pad` buttons are hexadecimal XInput bits, `lx` comes before `ly`.
- Case for tests: `l05_lost_tunnel`, entity 191A at (475, 1, -58) with the medkit 1D00 in it; `@goto 191A 1.2`, then
  `@aim 1D00`.
- Bad air: the same level around entity 3401 (177, -6, -2). Nobody has a mask there, so both players suffocate after 35 to 45 s.
- Mask for tests: `l09_dead_city_1`, entity 4501, 20 m from the start; the bad air begins 10 m from the start. The mask lies
  there without a filter: set +0x44C and +0x454 to 150 with `@poke`.
- `@blocks <text>` lists the running level's script blocks whose class name contains the text, `@blocks #<id>` those of one
  entity; the first use also logs all class names with their vtables.
- To the story's next level: `nextlevel`, then the same wait. Not `save_player` and `change_map` typed by hand: that can leave
  the player without hands (5), and then loading a save can crash too (RVA 0x512E6).
- A crash in a test can come from the test. Repeat it in single player before looking for a cause in the mod. A dead player whose
  health was set above 0 crashed both games at RVA 0x2F13D7, so `@health` leaves the dead alone.

## 13. Dead ends

- A level loaded in MP mode has no player.
- Letting the client run `change_map_cl` loads the level without network and without a player.
- `time_mul 0.001` does not slow the world, and hosting while the game waits for a key freezes the network time. A pause with
  our own reason works (4.1).
- Holstering the client's weapon by pushing an empty state, or with vtbl+0xE8 alone: the game draws it again after 1.7 s.
- Attaching the client's body to the handcar sets the parent but does not carry the body.
- Streaming the host's camera to the client during scenes: 60 reliable messages a second push the engine's own packets out
  (1.2). Each game's own camera is right once the scripts are in step.

## 14. Open

- What happens when a monster grabs the partner. The scripts of `nosalis_*` (`l01`, `l03`, `l12`, `l14`) and of the
  `watch_mother` in `l09` hold the camera and wait for the use key, and "the player" in them is the host's.
- NPCs far from both players are not updated, and an NPC's walk can differ by a step between the games (7.3).
- Vehicles are moved by each game on its own; the client's handcar was up to 22 m behind.
- Not tested: real Steam accounts, LAN, Internet, more than two players.

## 15. Tools

- [zword](https://github.com/sai2fast/zword) decompiles single functions, lists callers and searches constants, strings
  and instructions.
- `tools/re/*.py` (Python 3, capstone): `disx.py` disassembly with names, `strs.py` strings, `xref.py` references to
  strings, `callers.py` direct callers, `memwrite.py` functions that write `[reg+disp]`.
- In the running game: `@dump`, `@blocks`, `@tracks`, `@hexdump`, `@watch` and more, listed in the README. Commands go into
  `metro_coop/cmd.txt` while the game runs.
