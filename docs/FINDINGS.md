# Findings: the multiplayer left in the Metro 2033 Redux engine

Everything here is about the unpacked Next-Gen `metro.exe`, SHA-256
`097df1a2be592e652e5f082bb7ecbcf4043d159034f65d2ec6ed34b7efb96f31`. Addresses are RVAs (add `0x140000000` for a VA). Last Light Redux runs on the same file (16.1).

Labels: **verified** = seen in a running game, **derived** = read from the code and not exercised on its own,
**unknown** = not found. A section's label covers everything in it that has no label of its own. The dated diary this
document replaces is in the git history (`git show f528773:docs/FINDINGS.md`).

| global | RVA | content |
|---|---|---|
| g_level | 0xFBD820 | +0x38 entity this game controls, +0x130 level name |
| g_server | 0xFBD850 | +0x10 entity table (16-byte entries: id, entity at +8), +0x1A count, sorted by id |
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
  Steam's DRM has decrypted the code in memory, everything here holds for it too (verified in an install from Steam: every hook goes
  in, a level runs as the host's).
- The Epic Games Store's `metro.exe` (SHA-256 `506e96bef28d0f8f64e682ae0a7d64d8c7164e367154fc5ad4c8cc02871b8cf7`) is the same program without Steam's DRM: each of its sections,
  `.text` included, equals the unpacked exe byte for byte. Only `.bind` is missing, so the image is 0x156F000 long instead of 0x15A9000. Every address here holds for it. `content.vfx`,
  all `.vfs*` files and the folder `2033` are the same as Steam's, too (all compared byte by byte on 2026-12-30). The mod plays with it as host and as guest, together with a copy of
  Steam's version (verified with Epic's exe in a copy of the game: menu, LAST CHECKPOINT, level change, deaths, names). Started by Epic's own launcher with a real login it works too (verified on 2026-12-30: menu, a new game as host, quit).
- One program serves three stores (derived): at its start it tries `steam_api64.dll`, then `EOSSDK-Win64-Shipping.dll`, then `Galaxy64.dll` (RVA 0x665EC0), and keeps which one it was at +8 of the object
  at 0xFBD768: 1 Steam, 2 Epic, 3 GOG. The network code does not ask that object.
- GOG's `metro.exe` is the same file as Epic's, byte for byte (verified on 2026-12-31, build 60154966554793633), and `Galaxy64.dll` lies beside it instead of Epic's library. The mod plays with it as host and as
  guest, together with a copy of Steam's version (verified in a copy of the game with a stand-in for `Galaxy64.dll`: a new game, saves, LAST CHECKPOINT, level change, deaths). Not tried: GOG's own library with a login.
  The other 43 files that both versions have, 19.2 GB with all archives, are equal as well.
- What the game does with GOG's services (read in the code): RVA 0x6C9680 fetches eleven functions of `galaxy::api` into the object of 0xFBD768: +0x10 Init, +0x18 Shutdown, +0x20 ProcessData, +0x28 ListenerRegistrar,
  +0x30 GetError, +0x38 Apps, +0x40 User, +0x48 Utils, +0x50 Stats, +0x58 Storage, +0x60 Friends. RVA 0x6BF7E0 starts it and asks for `SignInGalaxy` with 15 s of patience, and the game goes on without a login. Whether
  somebody is signed in: RVA 0x6BF6B0. The player's name is `Friends()->GetPersonaName()`, the sixth virtual function (GOG's documentation), empty without a login.
- Only with Steam are the saves in a cloud storage. With the other two they are plain files in `Documents\4A Games\Metro 2033\` (the folder is the wide string at RVA 0xF41DC0, RVA 0x2EFB0
  puts the name behind it): the same names and contents as in Steam's storage, and behind the contents 4 bytes with their CRC-32 (verified, a save from Steam's version loads that way; the
  check is in RVA 0x65E5F0). The game opens a file for writing without sharing it (RVA 0x2ED70), so nobody may have it open just then. `USERPROFILE` decides where `Documents` is.
- What the game does with Epic's services (read in the code): achievements, stats, a question who owns it. It fetches 46 functions by name into a table at the object of 0xFBD768, none for presence, friends, lobbies or
  peer to peer, though the DLL has them. `EOS_Platform_Create` (called in RVA 0x6BDDE0) gets the flags 0x70: the overlay is on, nothing is switched off. `EOS_Auth_Login` (in RVA 0x6BD370) asks for the rights 7: profile, list of friends,
  presence. The object at 0xFBD868 has the state at +0 (4 = logged in), the platform at +8 and the Epic account id at +0x10 (before the login the one from `-epicuserid=`). So a mod can show friends a text there with the game's own login:
  `EOS_PresenceModification_SetRawRichText`, fewer than 255 bytes, which Epic's overlay shows [as it is](https://dev.epicgames.com/docs/epic-online-services/accounts-and-social/social-overlay/sdk-integration).
  Epic's servers let 4A's product do it: with a real login `EOS_Presence_SetPresence` answers `EOS_Success`, and a friend sees the text behind the game's name: `Metro2033 - Prologue, Co-op (1 of 2)` (verified on 2026-12-30). A Join button there needs a lobby, a session or a text that says how to join, and with an address in it every friend would see the host's.
- Without a login the Epic version plays as well: the log says `PROS: can't login: doesn't have auth tickets`, and saves and network work (verified). `-epicusername=` on the command line is the
  player's name in the store, Epic's launcher hands it over (derived). `-devauth -devhost=<address> -devcred=<name>` makes it ask a tool on that address for a login, never Epic's page (verified, for tests).
- Epic's overlay (`EOSOVH-Win64-Shipping.dll`, in the game about 4 s after its start when Epic's launcher is installed) replaces `GetProcAddress` for everybody. For `DirectInput8Create` of a
  `dinput8.dll` it gives out a function of its own, which calls the one the game has imported. That is ours, and ours asked `GetProcAddress` for Windows' function: the two called each other
  until the stack was full, 5 s after the start (verified from the dump). `export_of` looks into the export table instead.
- Steam installs only the C++ runtimes of 2010 and 2012 for this game (depots 228983 and 228984 in its manifest). A DLL built with
  today's compiler needs an `MSVCP140.dll` that is
  [at least as new](https://learn.microsoft.com/en-us/cpp/porting/binary-compat-2015-2017), and with an older one `std::mutex` can crash
  (derived, not seen), so the mod has the runtime linked in.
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
- A connection has four ENet channels (host+0x38, peer+0x48). The engine sends everything on channel 0 but one thing: what it tells the other clients about a new one (type 6, 2.6 KB, RVA 0x4CA00) goes on
  channel 1. So with two players channel 1 is empty. Every received packet goes into one queue, whatever its channel (RVA 0x6B5D00).
- One run of the send job sends the queued engine messages (list at net_core+0x150, count +0x15A), then what each player did
  (type 1), then the state of the world (type 0), and has ENet send it all (RVA 0x93DE50, derived). Everything goes through RVA 0x6B1D60 (net,
  peer, type, data, size, channel) with the ENet flags of the table at RVA 0xC04050: type 0 unreliable, 1 to 13 reliable, 14 unsequenced.
- Within a channel ENet keeps the order. An unreliable packet waits for the reliable ones sent before it, and is thrown away if a reliable one
  that was queued after it goes out first. So a script message of ours queued after the state of the world cost that update; a 60 Hz stream
  froze the client's world. In `l36_ostankino`, where a script fires 100 signals a second, 12 of the host's 30 updates per second arrived, with
  gaps up to 219 ms. With our messages sent just before the state of the world it was 27, with gaps up to 66 ms.
- On a line that loses packets the world still stood until a lost message had been repeated. It now has channel 1 for itself (every
  packet without the flags 1 and 2). Measured over the stand-in for Steam in the fight of `l19_defence`, 60 ms each way and 2 % loss, three
  runs before and three after: the newest state that the partner had was older than 150 ms for 1.7 to 3.1 % of the time, now 0.0 to 0.1 %; 99 % of
  the time it was younger than 193 to 222 ms, now 121 ms.
- With three players the type 6 of the engine was on channel 1 as well, and the world could stand still for one guest for a whole level. The exe holds ENet 1.3.2 to 1.3.4 (derived: function by function it
  does what the source of 1.3.4 does). There a packet that isn't reliable carries the number of the last reliable one before it, and RVA 0x93D000 (`enet_peer_dispatch_incoming_unreliable_commands`)
  hands out nothing behind a packet whose number isn't the channel's present one (+0x26). When the first of two reliable packets is lost and repeated, the channel counts both at once, and an update
  from between them heads the list (channel+0x40) with a number that is over. Only the next reliable packet frees the list, and there is none after the start of a level. ENet 1.3.5 (July 2012) drops
  such an update. Verified by reading a guest's list while it happened: 40 ms each way, at 1 % loss 2 of 26 level changes, at 8 % 3 of 9. Now all that is reliable goes on channel 0.
- A world update may come out of order: each entry names its entity and type, and one that doesn't fit is skipped by its length (RVA 0x6B1990).
- World updates (type 0) and events (type 1, 2.6) carry a number of the level, 3 bits: the upper ones of the byte after an update's position, bits 5 to 7 of an event's first word. The host sets it at random when its net starts
  (RVA 0x6B7EA0) and counts it up modulo 7 at the start of a map (0x6BA710). A client takes it from the first byte of the world (type 4, RVA 0x6B3742) to net_core+0x1CA and drops what has another (derived).
- 4A starts every connection with a round trip of 50 ms (peer+0xA8; ENet's own value is 500). On a slower line every answer
  looks like congestion, and the packet throttle (peer+0x8C, 32 = open) steps down to 0 within 0.2 s. From then on one
  packet is under way per round trip, for 15 s and longer, and 31 of 32 unreliable packets are thrown away (read in RVA
  0x93EA90: the counter at peer+0x94 goes up by 7 modulo 32 and has to stay at or below the throttle). At the connect event
  the mod opens the throttle and sets its step (peer+0xA0) to 0, on both sides. Verified over the stand-in for Steam: the
  world (440 KB) took 21 to 25 s at a round trip of 120 ms and 2 % loss, now 2 s, and 5.6 s at 240 ms and 5 %. The window for
  reliable data is 32 KB per round trip (peer+0xC4). It counts in one place only: throttle * window >> 5 at RVA 0x93E657.
  ENet has had 64 KB since 1.3.10, and with that 5 changed to a 4 the mod has it, too. It only helps with a line that is fast enough, and Steam's client is not, unless it is told to be (1.5).
  Worlds of 540 to 580 KB over the stand-in for Steam, 1 % loss, seconds from sending to having it all, with 32 and with 64 KB: round trip 50 ms: 2.2 and 2.8 at Steam's 256 KB per second, 1.4 and 0.8 at 1 MB, 1.4 and 1.0 at 625 KB (an upload of 5 Mbit/s); 120 ms: 2.5 and 1.4 at 1 MB; 80 ms: 4.5 and 5.7 at 125 KB (1 Mbit/s).
  With the throttle open the window is all that slows ENet down, and it takes the time in a queue for loss: on a slow upload a fourth of the packets goes out twice.
- ENet drops a peer that has not answered for 5 to 20 s (constants at RVA 0x93E96E and 0x93E949), and a game that loads a
  level does not answer. `peer_timeouts` raises both limits.
- The client gives up a `connect` without an answer after 6.4 s and says nothing.
- Derived: `enet_host_create` (RVA 0x93AB20) ignores the wanted peer count and always makes 32 (count at host+0x30, 0x1C0 bytes
  each). `enet_peer_disconnect_now` is RVA 0x93D380 `(peer, u32 data)`, and the other side gets `data` in its disconnect event
  (event+0x14): the host turns a third player away with it.

### 1.3 net_core and its players (verified)
net_core: +0 ENet host (1 = local only), +8 this game's player number (0 = server), +0x18 players `{array, u16 cap, u16
size}`, +0x168 networked entities, +0x1CB difficulty, +0x1CC play style (9.9), +0x1D8 round trip in ms, +0x1DC and
+0x1E0 bytes per second in and out (filled by RVA 0x6AA930, which empties ENet's own totals). A player is 0x70 bytes:

| offset | content |
|---|---|
| +0x30 | ENet peer |
| +0x48 | position (3 floats) |
| +0x58 | cached handle of the body |
| +0x64 | id of the body, 0xFFFF = none |
| +0x68 | `(x >> 16) & 7`: 1 host starting, 2 connected, 3 has the host's level, 4 waiting for a body, 5 has one, 6 left |

- `link_actor(player*, u16 id)` RVA 0x6B89F0 gives a slot its body. Only the server's own spawner calls it, so for the
  host's single-player body `@link_actor` does.
- `@net_host` cuts the list back to the host's own entry. Run a second time while a partner was coming in, it threw them out, and they
  waited for their body for good. `@host` now does nothing in a level that is hosted already, and a partner without a body for 30 s asks
  again (verified: back after 34 s).
- The client's end of a level load (RVA 0x69E4C0, 0x6BA5E0) reports "level loaded" only if its own slot is in state 3 by
  then. If the state comes later, the host waits forever; the mod then sends the report itself (`@loaded`).
- The engine's own messages (the first byte is the type, 0x6B32F0 handles them). In all logs a host got five kinds from its guests: 0 the state of the world (channel 1), 1 events, 10 the hello `{u8, a text that ends with 0, u32 slot}`,
  11 settings `{u8, u32 count, count x 8 bytes}`, 12 level loaded `{u8, u8: slot in the lowest 5 bits, flags above}`. The handler asks neither who sends a message nor whether its numbers fit: 4 loads a world, 5 connects anywhere or throws
  players out, 11 copies as much as it says (the code is read, none of it tried). Since v0.6.1 the mod's host takes only these five from a guest, with the right slot and length (`src/guest.h`), and notes what it drops in the log.
- The host's difficulty reaches the client with its slot (RVA 0x4C6F0, 0x6B32F0): a client set to 4 and Survival played with the host's 1
  and Spartan as soon as it had joined. More in 9.9.
- Looking up the player of an entity (RVA 0x6B78F0) can return a slot without a body, which the aim code then uses
  (crash RVA 0x39A2FD). The hook returns null instead, but only while networked.

### 1.4 Our own messages (verified)
Packets with the prefix `FE 'M' 'C' '1'` and a type byte travel on the engine's connection, channel 0. All are reliable
except types 15 to 18, 20, 25, 26, 28 and 30 (unsequenced), which come again and again. The hook on `enet_host_service` (RVA 0x9410E0) takes them out before the
engine sees them. The hook on `enet_peer_send` (RVA 0x93DB60) sends them before the engine's state of the world (1.2), so they come
after the events they may refer to.

| type | content |
|---|---|
| 1, 2 | ping with the sender's game clock, `kCoopProtocol` and the round trip it has measured itself (below), pong. Another protocol number, or none, ends the session with a message: a typed address can lead to any version |
| 3 | a script action the host ran (7.2); from either side, what a player's own script does to somebody else (3.5) |
| 4 | the host's new level is ready (5) |
| 5 | what this game is doing: running, loading, paused (4.1) |
| 6 | from the client: its player died in its own game, with the id of the body; from the host: who died, 1 its own player or 2 the partner, before it goes back to the checkpoint (3.3); empty = nobody, its player chose that in the menu. A 0 there would be a death for versions before v0.6.0, an empty one they skip |
| 7 | script actions for a client that joins late, with their age (7.2) |
| 8 | goodbye: the player leaves on purpose |
| 9 | a key that a script waited for (7.7) |
| 10 | the guns a player carries, with their slots and parts (9.3), and how tense its body may look (7.3) |
| 11 | which player a script belongs to now (7.8) |
| 12 | a link between two blocks of such a script that the other game has to run (7.8) |
| 13 | a line for the other player's screen, by its number: a scene that moves both waits for the other one (7.8), the way out waits, a way has closed; or: come to the host, the story went on there (7.15) |
| 14 | the client's player bought, sold or traded something in: the host makes or removes it (9.4) |
| 15 | one bullet of a mounted gun: where and which way in the axes of what the gun stands on, its spread and the rounds left (7.5) |
| 16 | once a second: which script motion people and monsters near the players play, and its second (7.3) |
| 17 | people and monsters: the state of the body and the inputs of its animation graph; 10 times a second near the partner, less often further away (7.3) |
| 18 | where things are that fall or get pushed, and bodies on the ground (2.8) |
| 19 | how many rounds, medkits, minutes of air and so on a carried thing holds (9.1); for the guns of a new body also the slot (3.2) |
| 20 | what this player rides, whether they sit on it, and their place there; at a mounted gun also which way it points (7.5) |
| 21 | which death motion the host has chosen (2.7) |
| 22 | a web that this player's lighter has set on fire (7.12) |
| 23 | where this player left a thing that it took another one for (9.3) |
| 24 | the story handed this thing to a player: hang it there too, and does the other player get one as well, as a copy or because it melts (9.7) |
| 25 | which second of their motion things are at that a script moves: vehicles, trains, lifts, all that swings, and who works a lever that goes up and down (7.5) |
| 26 | where this player's hands are and what they hold on to, 30 times a second while its own game shows a gesture (7.14) |
| 27 | which things of the level are for which player only (9.8) |
| 28 | the ladder this player is on, 10 times a second (8.4) |
| 29 | how the people stand whom the story has switched off, once for each joining partner (7.3) |
| 30 | from the host: who lies on the ground, how much time and help is left, the rule the host chose, difficulty and play style; from the client: it helps the host's player up (3.7) |
| 31 | this player's name, with every ping: UTF-8, at most 31 bytes. A name with a control character in it is not taken (10.1) |
| 32 | a line of the chat: UTF-8, at most 360 bytes, checked like the name. The log gets its length, never the text |
| 33 | from the host: the level that it begins to load, so that the partner loads it at the same time (5.1) |
| 34 | from the host with three players: what another guest told, with that guest's number (1.7) |
| 35 | from the host with three players: another guest's own things, for the copy of their next body (1.7) |

The time from ping to pong is no measure of the line: both wait for the next send and the next frame of either game. Two games on one PC had 31 to 63 ms,
47 in the middle (verified in the logs of nine pings). So F7 shows Steam's own number (`GetSessionConnectionInfo`), or how long the host's answer on UDP 2033 takes
(10.1), which comes from a thread that does not wait for the game: under 1 ms on one PC. The host gets that number with the partner's pings. Where the port does not answer, F7 falls
back to the time from ping to pong.

### 1.5 Steam (verified with a stand-in for Steam; the last two points with real accounts)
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
- One real account, 2026-12-26: a lobby is there 0.25 s after CREATE LOBBY, the friends are listed, Steam's overlay works, and a level
  runs as the host's. The host's ENet listens on 127.0.0.1 only, so Windows Firewall asks nothing. Up to v0.6.0 also in a lobby with room for three: nobody on another PC gets into such a game by address, though three copies on one PC did
  with 127.0.0.1 (verified on 2026-12-31 with the PC's own network address, which is how such a test has to be made). Since v0.6.1 the host of a lobby with room for three listens on all addresses.
- Two real accounts on two PCs over the Internet, the same day: the partner was in the friend's lobby 0.2 s after joining, `l00_intro` began for both, and in 3 minutes the
  connection was never lost. The host's first messages came 83 ms after the partner's connect event. They only go out once the host has the partner's acknowledgement, so a round trip was shorter than that.
- Steam's client sends one player at most 256 KB per second and lets the rest wait (up to 512 KB), unless the game sets `SendRateMin` (10) and `SendRateMax` (11), both alike. Verified in the client of December 2026: these
  defaults, and 1 KB to 256 MB per second are allowed; Valve's open-source library has the same, their documentation says "no limit". It was the brake in that session (derived): the world of 323,488 bytes leaves together with
  the host's first messages and was there 1.32 s after them; 256 KB per second need 1.27 s for it, ENet's window alone at most 0.82 s. The mod now sets both to 1 MB per second when it enters a lobby.
- Two real accounts again, 2026-12-30, 21 minutes from `l00_intro` to `l02_exhibition` with v0.5.5: no error and no lost connection, round trip 16 ms in the middle. The worlds of 364,316 and 531,805 bytes were there after 0.78 and
  0.84 s, so the higher rate counts for the real client: 256 KB per second would need 1.4 and 2.0 s (verified). Unknown: whether Valve's relays have a limit of their own.

### 1.6 What friends see
- Discord's app takes JSON on the pipe `\\.\pipe\discord-ipc-0` (up to 9). A frame is the kind (u32: 0 hello, 1 message, 2 goodbye,
  3 ping, 4 pong), the length (u32) and the text. The hello names an application of
  [Discord's developer portal](https://discord.com/developers/applications); its public id is in `src/presence.cpp`, and its name and
  icon there are what Discord shows. Then `SET_ACTIVITY` ([description](https://github.com/discord/discord-rpc/blob/master/documentation/hard-mode.md)).
  Verified with the real app: it answers with the activity as it shows it.
- Steam: `status` is the text under "View game info", `steam_player_group` puts players together in the friends list
  ([documentation](https://partner.steamgames.com/doc/api/ISteamFriends#SetRichPresence); not seen from a friend's side yet). A line in
  the friends list itself needs `steam_display` and a text that the game's publisher has uploaded. There is none for this game (verified:
  `ICommunityService/GetAppRichPresenceLocalization` for app 286690 has no tokens), so a mod cannot have one. Two players who looked for it on
  2026-12-30 saw only the game's name. The client's own code says the same (read in `steamui`, December 2026): without texts for the app the line is
  empty whatever `steam_display` says, and `status` is used in the window "View game info" only.
- Loading a checkpoint goes through the menu for less than a second. What Discord gets has to be the same twice, a second apart.
- Switched off in the co-op menu: the mod closes the pipe, and Discord drops the activity with it. Steam forgets a key that is set to "".

### 1.7 More than two players (derived from the exe, unless marked)
In the mod since v0.6.0, for three; ini key `max_players`.

- Verified with three games on one PC, in every mix: all by address, all in one Steam lobby (stand-in), and a host with one guest from the lobby and one with Epic's exe by address. Each keeps their number,
  sees the two others walk, shoot, die, leave and come back, and all go on to the next level together.
- Verified: every game makes a new body from its own things (2.6). A guest who is in already has none of the loose things of another guest's next body (3.1): they saw it without guns after each
  level change. The host sends them the same things under the same ids first (`MSG_KIT`), and they go again after 5 s.
  They have to be made at the spawn event at the latest, even when the guest has no player yet: two guests who arrive together get their bodies in the same second. With a check for the own
  player there, all 23 things of the other guest were missing on that level (`l04_riga`, its body 24 ms before the own one).
- Verified: a guest who comes back gets their old number, by address and port, or by the address alone once that place is free. A household has one address for all, so the address of a
  guest who is in, with another port, is somebody else as long as there is a free place. In a full game they are turned away, unless nothing came from the one who is in for 7 s (while the
  host's game is paused, a guest is heard every 5 s only): then it is the same player after a crash, and the old connection is told that its place is taken.

- The limit of two is the mod's own. ENet has room for 32 peers (1.2), and a player's number has 5 bits in the messages: the spawn event (RVA 0x6BA940, bits 8 to 12 of its
  word 4), the state of the world (type 0, the low 5 bits of the byte after the position) and "level loaded" (type 12).
- RVA 0x6B5D00 queues what ENet delivers: lock at net_core+0x128, entries of 40 bytes at +0x130 (type, peer +8, address +0x10, port +0x14, packet +0x20), count at +0x13A. When a
  peer disconnects it first drops that peer's queued entries. RVA 0x6B32F0 handles them.
- A new connection gets the first free slot from 1 on (state 0, or 6 without a body), else the number after the last one (RVA 0x6B4866 to 0x6B48CD). Then RVA 0x4CA00 tells all others
  the slot and its name (type 6), 0x6B8E30 resets the slot and 0x4C6F0 tells the guest its number. The end of a connection that has no slot is ignored, and on a client only the loss
  of slot 0 counts.
- On the host the list of players never grows by itself: the only call that adds an entry (0x4E780) is at the start of the net, and all that change its size (0x4E8B0) belong to what a
  client does with messages. The mod's hook on 0x4CA00 makes the room.
- The world for a joiner is written while their slot is in state 2 (RVA 0x6B8BF0); state 3 follows once it is sent. One save per frame serves every slot in state 2. Behind the world,
  type 4 has a record of each player (RVA 0x6B9040: position, name, id of the body, state), so a third player knows whose body is whose.
- Type 5 (slot, address, port) makes the guests connect to each other. Over that line only type 10 travels, a player's own settings; movement and events of a guest go to slot 0 alone
  (RVA 0x6B4D00). The mod drops type 5, so every connection of a guest is the host's, and what guests tell about themselves the host passes on (`MSG_FROM`).
- The state of the world has the bodies of all other players, and the record of one player per packet, in turns.

## 2. Entities

### 2.1 Layout (verified)
An entity handle is `{entity + 0xA0, reference count}`. A freed one has the count 0xBFFFFFFD, and its first field is the next
free handle (list at RVA 0xF41C68, release 0x324E0). A crash at the address BFFFFFFD means that somebody released a handle once
too often. Offsets from the entity:

| offset | content |
|---|---|
| +0x34, +0x40 | middle of the ball around it (3 floats) and that ball's radius; the ball of a zone can be metres away from the zone's own place |
| +0xA0 | its handle object |
| +0xC0 | 4×4 matrix, translation at +0xF0; set with vtbl+0x190(entity, matrix, 0) |
| +0x100, +0x110 | visual, name |
| +0x108, +0x10C | id (u16), flags (u32) |
| +0x10A | the id in the level file, 0xFFFF for what was made during the game; a copy takes over the one of its source |
| +0x118, +0x120 | parent handle, parent bone (0xFFFF = none) |
| +0x150, +0x15A | children, count |
| +0x308, +0x321 | health (float), team (byte) |
| +0x4F8 | movement component |
| +0x640 | cameras; active one at +0x68 (0 first person, 5 = attached to a bone by a script) |
| +0xB70 | inventory |

- A level has up to 8,000 entities. The engine finds one by halving the table (RVA 0x6A2F60). The mod once walked it from the start: in the fight of
  `l19_defence` that cost the host 1.4 ms in every frame, with peaks of 17 ms. Now 0.12 ms, peaks 1.5 ms.
- The player class has its vtable at RVA 0xA81F08.
- Flags: 0x1 can be hit (needs a shape at +0x110; set by RVA 0x6D8BF0), 0x2 visible, 0x4 can be networked, 0x8 networked, 0x100 in
  use by the other player, 0x200 hidden, 0x400 scenery, 0x10000 a copy made at run time.
- After loading a save many trigger zones and carried things have 0x1 that lack it in a level started afresh. A joiner loads a
  save, so the two games differ in up to 1500 entities. After a checkpoint reload they are equal, so it is harmless.
- Players, humans and monsters have RVA 0x235750 at vtbl+0xD40 (verified in `l09_dead_city_1` and `l33_d6`); items, weapons,
  lamps and traps don't. The friend-or-foe function at vtbl+0x318 (2.5) does not tell them apart, those have it too.
- An entity is drawn only if `(flags & 0x202) == 2`; RVA 0x6D7F10 is that question, and the hook on it hides the
  partner's body. Hiding the bones does not hide the model. +0x30 bit 0 = in the drawing list.
- An entity that is drawn draws what hangs on it as well, without that question (RVA 0x6D73B0). At the table of `l04_riga` both players
  hang on a prop of the scene, and the host's sleeve was in the partner's picture until that function got the hook too.

### 2.2 Parents (verified)
- Attach is RVA 0x6DD360 `(entity, &out, &parent handle, &flags)`. A null parent detaches at once.
- A body with a parent ignores the network position. The client's copy of the host's body gets its parent from the
  host's quick save, so it has to be detached when the host stands up or steps off a platform (7.5).
- Derived: to a bone goes RVA 0x6D4690 (entity, parent, bone, offset of 3x4 floats). The bone is at entity+0x120, the offset at
  +0x160. 0x6DDA60 (&child handle, &parent handle, &bone name, offset or null = stay in place) queues it for the end of the frame
  (list at server+0xE0, plain ones +0xA8, carried out by 0x6A3D90), 0x6D3790 (&handle) queues a detach. 0x6D3720 queues "detach, hide, delete";
  on the host the deletion goes to the other game too, on the client nothing is deleted.
- Verified: a thing follows the bone in +0x120 with the offset in +0x160 and nothing else. The visible bits are 1 and 2 of +0x10C.
- Derived: attaching and detaching tell the thing through its vtable: +0xA20 before and +0xA30 after an attach, +0xA28 and +0xA38 for a detach. If a bone is
  set (+0x120 other than 0xFFFF) it is +0xA40, +0xA48, +0xA50 and +0xA58 instead. The parent hears +0xA10 (came) and +0xA18 (left). Items only handle the four
  without a bone, so a thing that hangs on a bone when it is detached stays in the list of its inventory.
- Verified: what has a parent and no bone is inside it: in a box, or in a pocket. Rounds, medkits and the like that come into the pockets of a dead man melt into
  what he has of that sort (one thing, twice the number). A thing on a bone never gets into the inventory (0x2618B0) and stays by itself.
- Verified: vtbl+0xA20 (items: 0x21E530) hides a thing and takes its physical part away, +0xA38 shows it again. Hidden when a save is written means hidden after loading.

### 2.3 Removing (verified)
RVA 0x6A9710 `(g_server, handle*, 0)` removes an entity with its children on both sides. The host uses it for the body of a
player who left, and for the partner's old body 2 s after the new one has come: a dead body kept about 34 children and all its
scripts. The engine removes corpses itself with a timed callback (RVA 0x74C570) that also runs for an entity that
is already gone (crash RVA 0x74C6CB); a hook checks the table first.

That removal is an event with the game clock's time, and events wait while the host's game is paused (RVA 0x6B2490 compares with 0xFC1124). When somebody joins, the
host writes the world for them first, then runs whatever waits, and the newcomer never hears of it. So a partner who left and came back while the host sat in the pause menu
got its own old body with the world. The host gave the ids of that body's 33 things away again, the new body got one of them, and the partner's game took that thing for its
own player and crashed. It also landed in slot 2: the engine uses a slot in state 6 again only when the old body is gone. With nobody connected the mod now passes 1 as the third
argument: gone in the same frame, also in a pause (RVA 0x6A9030 puts it on the list at g_server+0x28).

With a third player there is somebody to tell, so the order has to stay an event, and the hole was open again: for a guest who leaves and comes back during the host's pause, and
for one who comes back before its old connection has timed out (both orders fall into one frame, and the host's game is held for the newcomer from then on). RVA 0x6A9710 marks
what it is about to remove with 0x200 in the flags at entity+0x10C; the engine only ever sets that bit, and reads it as "on its way out" (verified: 28 places). The world that a
newcomer gets now leaves out whatever has that mark, or hangs on something that has it (`save_decide`).

### 2.4 What the engine replicates (verified unless marked)
- net_core+0x168 lists the networked entities: `{u16 id, …, handle at +8}`, count at +0x172, at most 256. An entity
  gets in when it becomes active (RVA 0x747F60, engine log `* relevant: <name>`) and out when it goes inactive.
- It gets in only with the flag 0x4, and not while hidden (0x200) or dead. The level data leaves 0x4 out for a few creatures:
  in `l09_dead_city_1` `watch_mother`, her three young and `dark_0000`. The partner saw the mother stay in her nest while she
  killed the host 8 m away. The mod sets the flag for every creature before it starts the server, and the joiner's copies
  get it with the save. Creatures with 0x400 are scenery (flying bats, bugs) and are left alone.
- That is players and active NPCs. Doors, vehicles, items and effects are not in it.
- RVA 0x6B4D00 sends the world, unreliably, every 66 ms (step at RVA 0x6B4D64). For each client RVA 0x747630 sorts the networked
  entities by a priority (weight vtbl+0x170, distance, view direction) that adds up until they are sent. The packet takes them
  in this order (id, vtbl+0x168, length, data from vtbl+0x180) until it has 128 bytes (RVA 0x6B592C), which is about seven
  creatures.
- In the fight of `l19_defence` with 41 networked creatures the partner saw running monsters 1.7 m, at worst 14 m, away from where
  the host had them. The mod sends every 33 ms and up to 1024 bytes: 0.5 m, at worst 1.9 m, 160 ms behind.
- Every 24 ms instead (measured, not taken): both players are shown 5 to 12 ms sooner, with fewer steps that do not fit at 75 frames a second (26 to 45 a minute against 90 to 162), but more at 40 (274 to 384 against 130 to 274).
- The host then sends 20 kB per second, 40 in the worst second, the client 1.2 to 1.9. In that fight the monsters of the partner's game
  are 150 to 210 ms behind and 0.3 to 0.7 m off on average, 3.0 m at worst; over the stand-in for Steam with 60 ms each way and 2 %
  loss 160 to 360 ms and 0.5 to 1.2 m, 7.2 m at worst. A fight in `l21_nazi_outpost` over that line: 45 creatures, 155 ms behind, 0.17 m
  off on average, 0.7 m at worst, another body state for at most 1 % of the time, all guns and rounds the same afterwards.
- Two PCs of different speed: with the host held at 25 frames a second and the partner at 60, or the other way round, the smoke tests pass and both games stay as close as at 60 and 60 (`l03_chase`, `l12_ghosts`, `l18_depot`,
  `l21_nazi_outpost`: copies 140 to 162 ms behind, 1.5 m off at worst, the same motion 96 to 98 % of the time instead of 99.9 %).
- A game keeps the received states of an entity in a vector (object+0x290, 0x40 bytes each, time at +0x30, count +0x29A). It has room for ten
  and moves to the heap when more come in while the game's clock stands.
- A game shows what comes from the network 50 ms in the past (0x32, e.g. in RVA 0x1C9A00 for players and 0x1C9F1C), so that a late
  packet does not stop it. The states of one entity are at entity+0x1C0 (up to 10, a new one drops those older than 110 ms), slot 0
  of that object interpolates between them and keeps its answer (time +0x310, places +0x2A0 and +0x2E0). When the newest state is older than what it wants to show (RVA 0x1C7E10), the body
  stands on it for 25 ms and then runs on in a straight line, up to 500 ms; a second after the last news it stands on the last known place again.
- **The time of a state** is the time it came at: RVA 0x6B1990 reads each body of a packet with an age, half the round trip plus the time since the packet arrived (0x6B32F0), and all readers (vtbl+0x188) store it at "our
  clock - age" (0x1BA128 and its likes). So every packet that came unevenly made an uneven step, and with a round trip above about 34 ms there was, between two packets, no state yet for the time to show: bodies ran on by
  guess all the time. The mod adds the sender's game clock to the end of each packet, written like one more body with the id FFFF, which older versions and the engine skip. A state gets that time, moved
  into our clock by as much as nearly all of the last 64 packets need to be there in time (`src/steady.h`).
- **A long frame**: the engine counts at most 200 ms of a frame (RVA 0x694590, 5 s with the flag 0xFBD71C), so our game clock falls behind the other game's by the rest, and what waited meanwhile looks like a slow line: the other player was shown late by the length
  of that frame for more than two seconds. The mod counts what the clock loses (real time less game time of every frame), moves the times by that at once, and learns nothing about the line from the next 250 ms: the waiting packets are not all read in one frame. A long frame in a pause does not count, and when both games have one at once
  the packets come as late as ever, which ends the correction.
  Verified in `l09_dead_city_1`, how late the other player is shown, normally 110 to 130 ms: 0.2, 0.5, 1 and 2 s after a frame of 0.9 s 880, 880, 880 and 890 ms before and 670, 440, 140 and 120 now, after one of 0.45 s 470, 465, 450 and 440 before and 180, 130, 130 and 130 now.
- **What that gives** (verified, both players walking to and fro in `l09_dead_city_1`, every step of the copy against the same step of the real body, each way recorded twice from both sides; "wrong" = off by more than 2 cm):

  | line | engine's own times, ease 10 | steady times, ease 10 | steady times, ease 20 |
  |---|---|---|---|
  | none (one PC) | 145 to 150 ms behind, 3 cm off, 57 to 131 wrong steps a minute | 165 to 175 ms, 3 cm, 79 to 97 | 120 to 125 ms, 1 to 2 cm, 32 to 105 |
  | 24 ms round trip, 4 ms jitter, 0.5 % loss | 150 to 155 ms, 3 cm, 105 to 206 | 180 to 185 ms, 3 cm, 119 to 135 | 130 to 145 ms, 1 cm, 16 to 41 |
  | 70 ms round trip, 25 ms jitter, 2 % loss | 135 to 145 ms, 4 to 7 cm, 528 to 949 | 215 to 230 ms, 3 cm, 80 to 168 | 170 to 180 ms, 1 cm, 48 to 89 |

  Creatures in a fight (`l19_defence`, one PC): 150 to 155 ms behind and 4 to 8 cm off before, 125 ms and 2 to 4 cm now.
- On top of that the copies of players (RVA 0x1F61F0) and creatures (0x19DEDC) ease towards the interpolated place at 10 per second and turn at 30 per second, which is another 100 ms late. With even places 20 per second is as smooth, so the mod points both `mulss` (0x1F63D2, 0x19E0B9) at the 20.0 of RVA 0xE69380 instead of the 10.0 of 0xE6934C. A player's legs move by the speed over its last 8 places (RVA 0x2406A0).
- The received places are kept newest first. A jump (brought to the other player, moved by the story) was walked as well: the copy slid through walls and zones, 10 m a picture, and set off what lay
  between. In `l33_d6` an anomaly 30 m beside the lift killed the partner that way. More than 5 m to the newest place now counts as a jump and takes one picture (verified, 93 m in both directions).
- A creature's copy is placed by RVA 0x19DEDC (players 0x1F61F0). It does not go by the network while it hangs on something (2.2), is dead or in a
  script's hands (waiting triggers +0x70A, bit 4 of +0x314), or while its own motion moves it (bit 2 of +0x314). Otherwise it is pushed to the
  interpolated place with its capsule, so a wall can hold it back (RVA 0x79FA10).
- A state is 0x30 bytes: place, angle in radians at +0x10, tilt at +0x14; its time follows at +0x30. A creature's copy was not told of cuts either: when a script put somebody elsewhere or let them come out of hiding there, it slid and turned
  there within 0.2 s, in plain view (Pavel in `l17_trolley_combat`, 13 m; Ulman in `l28_driving`, 7 m, where the host's own game slides him for 0.1 s). Two states that lie further apart than anything runs or turns now count as a cut
  (`is_cut` in `src/steady.h`: 40 m/s or 30 radians a second; a librarian's leap reaches 30 m/s, a script's jump starts at 60), and so does more than 1 m to the first state after half a second without one. What follows within 0.2 s of the first one
  belongs to the cut, because the host may have sent a picture from the middle of it. The older states are overwritten, and a second call with 0.1 s puts the body there at once (verified: the same two steps and turns in both games, 30 ms apart).
- What is active but not in the list in `l19` are sleeping templates that scripts clone, and scenery.
- Hits travel both ways: the host sees the client's shots, and the other way round (2.7).
- A creature's state message is written by RVA 0x3B6C20 (people: then 0x513850) and read by 0x3B6E50, which sets the enemy
  (0x3B7530) and calls 0x3B7060 (brain, message) for the rest. First dword: bits 0 to 4 the planner, 13 to 20 command, 21 to 25 its
  number (brain+0xA39); a new number starts the command. Second dword: bits 0 and 1 kind (2 = jump), 2 to 6 the jump's number
  (brain+0xA3A), 7 loops, for people "reloads" (brain+0x2291), 8 aims, bit 9 = the upper half is the enemy's id (sent every
  150 ms), otherwise the number of a jump, a motion or a body state (7.3), 10 and 11 mood, 12 to 14 how many shots so far (2.5).
- Commands: 0x43 and 0x59 play a motion, 0x4B and 0x58 take a body state, 0x49 a sound, 0x4A a gesture. In a melee they
  arrive after 76 to 127 ms (median), 90 % within 0.56 s, at worst after 1.6 s.
- Rats, bats, manta bats and bugs are not networked. Each game runs its own, and no save holds their motion. Manta bats and bugs
  only get it from a script at the start of the level on the host, so a joiner saw them stand still. The host now tells a
  joiner the last motion a script gave them.
- The client's message 0, as often as the host's, has its movement and a byte for its hands: the low 5 bits are the slot of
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

- Verified: brain+0x890 is the creature's group (members at `*(+0x20)`+0x10, 64 bytes each, count +0x810). Both players share
  one.
- Verified: brains think on worker threads, each creature every 0.15 to 0.5 s; scripts run on the game thread. A handle, {entity+0xA0 or null, u32
  reference count}, stays readable when its entity goes, so a brain can hold on to one.
- Verified: a brain runs schedules, lists of steps with a name. The table at RVA 0xF5F448 (count u16 +0x0A, 16 bytes each: number, schedule) has 250; a schedule has
  its name at `*(+8)`+0x14 and its steps at +0x10 (count u16 +0x1A, 0x90 bytes each, first byte = what to do, names in the table at 0xF33280). The planner that is on is
  `*(brain+0x8D8)`: +0x18 schedule, +0x20 step, +0x50 number. The mood of the creature is the byte brain+0x879.
- Derived: with the MP flag on, monsters without a prey got `scr_monster_walkaround` (0xD3) and soldiers `scr_human_walkaround` (0xD4) where the story has 1, 6, 7, 9 or
  0x10 (0x587450, 0x5876F0, 0x587BF0, 0x587DC0). In three fights of `l19_defence` since then only schedules of the story were seen.
- Verified: a script can lock a creature onto an enemy. The enemy manager is `*(brain+0x68)` (vtable RVA 0xB5EDC0): +0x38 creature, +0x40 memory object
  (brain+0x40), +0x68 handle of the locked enemy, +0x70 the chosen one. RVA 0x56CAA0 (manager) chooses, and takes the locked one as long as it lives.
  0x56C750 (manager, handle*, reason*) sets the lock. 0x39DB80 (memory, place, whom, threat, lock, range) tells a creature of an enemy, and with
  lock = 1 locks it.
- Verified: `actions/npc[Q]/set enemy` (vtable RVA 0xBA3F90, enemies +0xD8, threat +0xE8, lock +0xE9) calls it with return address 0x3EE28B. In 193 scripts of
  18 levels the enemy is `entities/player`, the host's own player. So these monsters hunted the host for life and passed the partner by. The mod now moves
  the lock to the nearer player at each choice; one that the monster sees (RVA 0x95BF20 on `*(brain+0x50)`) counts as three times nearer, the other one has to be
  1.5 times nearer than that, and a monster whose attack holds a player keeps them. Checked in `l32_cave`: with one player 40 m off and the other in the
  arena every arachnid went for the near one, in both directions, for 98 to 100 % of the time (before: the host, 84 to 88 %).
- Verified: `triggers/player/object is close` waits in a list of the player's body: +0x408, 24 bytes each {trigger+0x88, object, last distance, radius, both
  squared}, count u16 +0x412. RVA 0x40DCC4 puts it there, 0x40DD6C takes it out, 0x21E250 looks at it every frame and calls 0x473E4C (listener, last distance, new
  distance). At the first look the last distance is -1: then it fires "in" or "out" at once, later only when the border is crossed. The body it waits at can be the
  monster's own; then the player is its "object". In the script of a hostile creature that never holds the player it now waits at both players' bodies, or for
  both. Scripts that do hold a player are left out: a partner beside `demon_start` in `l09_dead_city_1` would else have set off the host's death scene.
  Its input "check" (RVA 0x40DE10, asks 0x4A3BEC with return address 0x40DE44) measures to the player the creature is after.
- Verified: 252 scripts of monsters, rats and soldiers wait for a player in a zone (`triggers/zone/player`, vtable RVA 0xBBB090) and so woke for the host only.
  A zone (vtbl+0x670 of the entity, null for anything else) tells its listeners (+0x268, count u16 +0x272) after it has changed the list of who is in it (+0x278,
  16 bytes each, count u16 +0x282): RVA 0x49C1EC entered, 0x49C724 left, both through 0x407874 "is it the player". A trigger that is switched on gets an "entered"
  for each one already inside. For the plain script of an enemy or an animal the first player in counts as "entered" and the last one out as "left"; "check"
  (RVA 0x732310, asks 0x4A3BEC with return address 0x407935) finds either. Scripts of zones and spawners still mean the host: the story follows them.
- Verified: `triggers/player/is fire` (vtable RVA 0xBC1DA0, 82 blocks in 13 levels: bats take wing, guards and monsters hear a shot) waits in the list +0x7A8 (count u16
  +0x7B2) of the host's body. A shot or throw calls vtbl+0xE58 of whoever fires (players: RVA 0x2704D0), which walks that list (RVA 0x22A0D0). The partner's shots
  walk the host's list too, once each (until 2026-12-28 two hooks did that, and every shot of the partner counted twice).
- Verified: `entities/player` keeps the entity it once found (list at block+0x30, looked up again by RVA 0x7351A0). In a hostile creature's own script it now
  means the player who came close less than 3 s ago, else the one that the creature is after, else the nearer one: scripted blows, pushes and chases. Blows on the
  screen (camera effects, blood) show only there. Checked in `l24_alley` with demons that strike in passing: the one they passed lost health, also while they
  hunted the other one, for host and partner. In `l27_archives` a sleeping librarian now wakes when the partner comes close, and goes for the partner.
- Verified: arachnids (vtable RVA 0xA93440) shun a lit torch. The brain's vision step (RVA 0x3AFAD0) asks only the level's own player, through vtbl+0x1070 = RVA 0x1E63C0
  (player, creature, nearest, farthest, reach, half*); 1 = in the light, `*half` = nearly. The mod asks for the partner too. In `l32_cave` arachnids lit by the partner's
  torch backed off, with the host 35 to 53 m away. Not seen: one burned to death by the partner's torch alone.

- Derived: 349 functions read the level's own player, `*(*(0xFBD820)+0x38)`. Most belong to the screen, the camera or the hands and are right in each game. Three
  made the host special to enemies, and now mean either player:
  - RVA 0x2FF500 (monster, handle** shooter, bone, _; vtbl+0xDC8 of ten monster classes): a hit on a weak bone (names at kind+0x500) during one of the attacks at
    kind+0x4F0 counts kind+0x510 times. Of the creatures in `l19` and `l21` only demons have such an attack.
  - RVA 0x3B2730 (brain, handle** target, ...): the weight of a target, times 1.2 for everybody but the player. Monsters slightly preferred the host.
  - RVA 0x3C5F8A, in the step of a bullet (0x3C52B0): only the player's bullets tell the people they pass ("bullet flyby sound", event 0x26).
  Checked in `l19_defence`: the partner's weight is now the host's (2.41, before 2.89), and 120 near misses of each player told the people near them.
- Left alone: RVA 0x50DF2E, in 0x50DEA0, lets a soldier ram (`assault_taran_probability`, kind+0x45C) only the host. It never happens: `taran_allowed`, byte
  +0x36 of the 24 weapon records of 0x38 bytes at `*(0xFBD7A8)`+0x2790, is 0 in all of them.
- Derived: explosions (0x3E4D60, 0x3E4140) search for bodies and need nothing. 0x2212E0 "was it the player" only feeds the statistics.

**Soldiers' guns** (verified in `l16_frontline`, `l17_trolley_combat` and `l21_nazi_outpost`)
- A soldier shoots in both games. The message has a shot counter of three bits (creature+0xE20; vtbl +0x11F8 set, +0x1200 get, +0x1208 how far
  behind). RVA 0x513930 (brain, _, message, _) takes the reload bit and the counter, and 0x2966B0 (gun, how far behind) pulls the trigger for
  1 to 4 and lets go for 0 and 5 to 7. The partner's game showed 39 to 74 % of the shots, for five reasons:
  1. A gun has bursts of its own: gun+0xBD0 length, +0xBD4 fired, +0xBD8 to +0xBDC how long, +0xBE0 to +0xBE4 pause in ms, +0xBE8 time of the next
     shot. The copy waited 2 to 5 s after each burst, whatever the host told. The mod sets the burst to what is missing, with no pause before it.
  2. Only 4 of the 18 planners of people (4, 6, 12, 13) call 0x513930 when a message arrives. The mod calls it after 0x2F14E0 (brain, ms, message),
     the "think" of every brain, if the planner has not.
  3. The last shot before a reload arrives together with the reload bit, and the reload took over the counter. Now the copy fires first.
  4. A reload ends with an event of its animation, and only the host has a timer (3.3 s, brain+0x2294) for one that is cut short. Such a copy stayed
     empty and clicked. It now gets a full magazine when the host's soldier fires.
  5. A copy has no enemy (brain+0xA60), only the one the host names, for its looks (+0x1130). A shot goes from the eyes to the enemy (RVA 0x261700),
     without one along the gun, 15 to 40 degrees off. The copy now borrows the named one for the shot.
- A soldier's shots scatter less the longer he sees his enemy (creature+0x628, RVA 0x266430, while bit 0x400 of brain+0x9F4 is set). The copy gets that bit
  while the host names an enemy.
- Now every shot is there: 483 of 483 in one fight, 15 of 15 soldiers equal in the next, 1 to 4 degrees apart (median), damage only once.
- Who counts: RVA 0x6D4F10 takes a player's shot in that player's game only, but everybody else's in both, and the client sent the host what its copies had hit:
  a tenth more damage for both players. The client now drops those of networked creatures. Rats and bats bite in their own game only.
- Accepted: `triggers/entity/hit` of a networked creature fires on the host only. A gate that it closes stays open in the partner's copy of a script; the
  actions behind it come from the host anyway.

### 2.6 Creating (derived)
- Verified: only the server makes and removes entities. On a client RVA 0x6951C0 (gives somebody a copy of an entity),
  0x6A9A80, 0x6BA940 and 0x6BA440 (remove) return at once.
- RVA 0x6A7A00 reads an entity from a stream, 0x6A50F0 creates one with a given id, 0x6A62A0 creates a level's entities
  from records. New ids come from 0x4BAC0 (0x100 and up), which goes round 254 groups of 256 ids, so an id can be used again
  after about 254 new entities.
- Copying: RVA 0x6A9A80 builds a list of `{source id, new id, parent}` for an entity and its children, 0x6BA940 sends it as
  a spawn event, 0x6B2490 executes it on both sides, 0x6A85C0 writes the source to a stream and reads it back under the
  new id.
- Verified: the list ends with the entity itself, its children come before it. 0x6BA940 copies the list and empties it. Each game
  makes the things from the end of the list and stops at the first source it does not have. The sources may come from different
  bodies or lie loose, which is how a new body gets its own things (3.1).
- Verified: 0x6A85C0 (server, &source, &parent, &made, _, _, u8, u16 id, u8 no_bone) copies one thing. The topmost one of a copy loses the bone it hung on (0x6A7D70
  passes no_bone = 1), so the copy of a thing in a box lay unseen in the middle of that box. The mod leaves the bone when the copy goes where its source is.
- Verified: what makes, uses and hits things waits in one queue (net_core+0x108, 24 bytes each: u16 number, u32 type, u32 time, pointer; count +0x112; type 4 makes
  things, 7 uses one). 0x6B2490 works through it strictly in order in both games: a copy that was queued before a use is there when the use comes.
- A stream is an archive of 0xB8 bytes (constructor RVA 0x50C30, vtable 0xE28D20) on a buffer from 0x3C900, joined by 0x6BB3A0
  (&archive, &buffer, 1 = write, flags, dictionary); without a dictionary and with flag 0x10 it holds names as text and fits into
  a file. 0x6A6760 writes an entity with its header, 0x6A8A10 makes one from it.

### 2.7 Hits and death (derived, what they do verified)
- vtbl+0x1B0 (entity, hit) hits something. Creatures end in RVA 0x224360, players in 0x1E3110. The hit: +0 handle of who did
  it, +0x14 damage, +0x18 impulse, +0x32 type, +0x36 flags: 4 by a script, 8 came through the network, 0x10 deadly, 0x20 does
  nothing here.
- In MP mode every hit goes into the network's event queue first (RVA 0x6D4F10, 0x6B10D0), also on the host, and is carried out
  from there on both sides (0x6B2490). The packed form keeps only three of the flags. A client's scripted hits do nothing.
- Verified: single player neither hurts anybody nor tells the scripts for a hit under 0.05 (RVA 0x224360, 0x13E490, 0x2413B0), but what comes out of the queue (8) always counts. What a bullet leaves goes on to
  what the thing hangs on (RVA 0x220DB0: a copy of the hit, at least 0.01), and the copy kept the 8. One bullet on the armour of the trolley in `l17_trolley_combat` counted for the plate, the stand and the
  trolley: with nobody shooting back the trolley was in pieces after 6.7 s, in single player after 10 to 12 s. The copy now goes without the 8, so the limit holds again, and with a flag of the mod's own (0x1000,
  which the exe never asks for) that keeps it out of the queue. With that 9.6 and 18 s, and both games count the same.
- Verified: the queue (RVA 0x6AFA00) takes a hit only if the thing, or what it hangs on, is a creature (vtbl+0x708), or if physics moves the thing by itself (vtbl+0x628, RVA 0x221AD0: the shell's flags +0x18
  with 0x200000 and without 0x1000). Hits on everything else were lost, deaths too: 98 rounds at the engine of the first pursuers' vehicle in `l17_trolley_combat` (206F, moved by an animation) take the count of
  its script (800, block 10) from 64 to 14 in single player, in co-op 53 rounds took it from 65 to 60, for its loose parts only. The function now says yes to everything: from 64 to 25 with the host's 104 rounds, to 0 with 105 of the partner's.
- Verified: the queue also drops hits without damage, and those of type 2 (knocks) on everything but players. Knocks between things carry none (all 25 of 30 s on that ride), but the trigger `entity/collision`
  listens to them (list at entity+0x380, count +0x38A). Two scripts have one, the pot over the campfire in `l16_frontline` (6FF) and `l22_black` (3E0): the fire goes out when the player bumps into it. The host's
  game now tells its scripts by itself. The partner's body does not knock against things in the host's game, so the partner has to use the pot or shoot it.
- Verified: a hard knock of the player's body counts as a hit for the scripts, in single player as well. The generator of `l16_frontline` (FE7B) is broken after five: alone one run into it was enough (5 to 0 at once),
  the host in co-op needs several (7 counts in 4 runs, 1 in 6), and the partner's knocks do not count.
- A knock also pushes: who plays alone moves a loose thing by walking into it (RVA 0x224360, from an impulse of 20 on). In a session the queue lost these knocks, and the mod takes the push out of what it hands to the
  scripts: each game would push the thing by itself. So nobody's steps move loose things in co-op, shots and explosions do. Derived from the code, not measured.
- Verified: the queue also packs the damage into 16 bits (RVA 0x4CCF0: steps of 100/65535, rounded to the nearest). A scripted blow of 1.0 arrived as 0.9995, so
  the watchman behind the door in `l09_dead_city_1` (6602 `ambush_door`) kept 0.0005 of its health and the scene did not go on, for a host alone too. The mod
  rounds up before it is packed.
- `actions/entity/death protection` sets a lowest health (entity+0x418), and only a scripted hit gets below it (0x21EB60). The
  queue loses that flag, so nobody could be killed from behind in MP mode, not even by a host alone. The host now carries out a
  scripted hit on a protected creature at once.
- The falling beams of `l14_cursed` (7603) and `l24_alley` (7708) put a protection on, hit and take it off again within 12 ms, and the queued hit came after
  that: the partner died of a blow that leaves a fifth of the health in the story. The host now cuts off what the protection spares before a hit goes into the
  queue. Bit 0 of the byte entity+0x420 = the protection holds against scripted hits too, bit 1 = not against hits of type 2 (falls, knocks). Checked with
  both beams.
- Verified: each player's own script gives a last chance that way (lowest health 0.001 for 3 s after a hit), and in the story a scripted blow goes through it. The
  queue forgot that the blow was scripted: ten stones of `l24_alley` hit the partner, who lived on with 0.001. For a deadly scripted blow the host now takes the
  protection off first.
- Verified: a hit that nobody did (falls, knocks by things) is dropped in MP mode (RVA 0x6D4F10 sets 0x20), so no fall ever hurt. With the flag 0x100 the function lets
  through what hits the level's own player, with 4 on the host everything. The mod sets them for such hits: each game tells what hurt its own player, the host the
  rest. A fall of 4 m takes 0.35 from either player, once, and both games show the same health.
- At health 0 the death travels as an event of its own, and both sides run it: RVA 0x241BF0 for creatures, 0x27D230 for
  players. It calls the triggers that wait for it (`entity/die`, list at entity+0x3A0, count +0x3AA).
- The death motion is chosen by RVA 0x242860 (creature, hit; vtbl+0xED0) from the bone that was hit and the creature's speed, and started by 0x2250A0
  (entity+0x438, name*, 0); its name is then at entity+0x468. While it runs, bit 2 of entity+0x314 is set; then the creature goes limp (0x390710 calls
  0x391930).
- Each game chose for itself, and the speeds differ: 2 of 4 soldiers in `l21_nazi_outpost` fell another way in the partner's game. The host now names its
  choice (MSG_DIE), and the copy takes that motion.
- A client did not move a creature with bit 2 (RVA 0x19DEDC): the copy died on the spot while the host's took up to 3 m more, and went limp at another
  moment, once never. The network now moves a dying copy too, and it goes limp when the host's does.
- Measured from the bones: before, limp 0.61 s apart (median of 11 deaths in `l19_defence`) and jumps of 53 cm more than the host's. Now 0.09 to 0.16 s, no
  greater jumps than the host's on a good line, and 44 of 46 deaths by the same motion, 15 of them over a line with 60 ms delay and 2 % loss.
- One name still means several clips: see "dice" in 7.3.
- `triggers/npc/zombie` waits in a list of the creature (entity+0x700, count +0x70A; in with RVA 0x3E90C0, out with
  0x3E9120). A creature that dies while one waits there does not fall (entity+0x314 & 4) and stays in the script's hands
  until it leaves. The host tells the partner's game when a script takes hold and lets go: a nosalis shot in the middle of its leap finishes the leap in
  both games.
- No friendly fire: RVA 0x1E3110 is skipped for a hit by the other player. Own grenades still hurt. Checked with guns, knife
  and dynamite in both directions.
- A bullet (made by RVA 0x278F40, moved on by 0x3C52B0) asks a filter `(who shot, _, entity)` what it may hit: 0x3C7C90 and 0x3C7BF0 with a shooter, 0x3C7B50 and
  0x3C7B80 without one. They leave out the shooter and what hangs on the shooter. The other player's body stopped bullets though they did nothing to it, and scenes
  put both players on one spot: at the end of `l36_ostankino` all shots of the partner stopped in the host. Players' bullets now pass through the other player.
  Checked both ways with the other player 2 m in front of the muzzle: a soldier in `l21_nazi_outpost` (host) and a barrel in `l19_defence` (partner) behind it were hit.

### 2.8 Things that fall and bodies on the ground (verified unless marked)
- The engine sends neither. Each game let them fall on its own, and a pushed barrel or a body ended up to several metres apart. The
  host now tells where what moves near the players is, and the partner's copy goes there.
- The physical part is the shell at entity+0x318: vtable RVA 0xE4A1B8 for things, 0xE48F50 for bodies (16 parts, 15 joints). A living
  person's is at +0x4D8 and moves to +0x318 at death. Only read +0x318 of creatures and of classes with RVA 0x21F140 at vtbl+0xDC0;
  in others it is something else.
- Shell: flags +0x18, parts +0x40 (count +0x4A), joints +0x50 (count +0x5A); vtbl+0x40 speed, +0x58 turn, +0x68 fix, +0x110 part 0
  to the entity's matrix, +0x118 all parts to the skeleton, +0x120 push. Part (vtable RVA 0xE48738): flags +0x18 (0x40000 free, 8
  fixed), bone +0x1E, PhysX actor +0x40, place +0x60. PhysX is 3.3.1; its scene must be locked for reading (vtbl+0x308) and
  writing (+0x318).
- Moving an entity with vtbl+0x190 moves its physical part too.
- Many things sleep a few centimetres above the ground, and waking them moves them. Only what moves is corrected.
- Knives, arrows and sticky bombs stay in what they hit: RVA 0x24F000 (flying part, contact, bone) hangs them on it if the byte `*(flight+0x110)`+0x50 is set.
  Checked with a knife in a guard of `l16_frontline`: it stays in the body in both games, and either player can pull it out. A player's own body can't be hit
  in its own game, so a knife that met the other player hung there in the thrower's game only. Now that byte is 0 while a thing hits a player (RVA 0x24E3D0:
  flying part, contact with index +0x58 into records of 0x30 bytes at `*(+0x50)`+0x300), so it drops off. The engine throws it back with 0.3 of its speed, which
  took a knife 16 m past its thrower; the mod leaves a tenth of that. Checked in `l16_frontline` both ways: it lies 1 to 4 m from the player it met, at the same
  place in both games.
- A resting body's own point (+0xF0) can differ by 2 m between the games. Nobody sees it: what is drawn hangs on the parts.
- Checked: bodies after a fight 0 to 7 cm apart, pushed barrels 0, all 1321 loose things of `l21_nazi_outpost` equal, breakables
  and all 171 lamps there equally damaged, also after the partner shot some. Whether they shine: 2.9, 4.2.

### 2.9 Lamps, sounds and effects of a thing (verified)
- Lamp (vtable RVA 0xA6D940): vtbl+0xE60 = 0x31EFA0 (lamp, on, 0) switches it, bit 1 of +0x4D9 is what was asked for, bit 6 of the u32 at +0x20 of the
  light (+0x480) says whether it shines, +0x460 is how the level has it. Broken: +0x308 is 0 or less. The state (vtbl+0x160 = 0x31E240) has "turned_on".
  The script block `actions/entity/turn light` calls vtbl+0xC10 = 0x321590 with 0 off, 1 on, 2 the other way.
- The state holds "shines at this moment", and reading it (0x31E160) takes that for "was asked to shine". A lamp that is on but hidden right then, for example on a
  bone that the animation hides (CE03 in `l21_nazi_outpost`), stayed dark for a partner who came later. The mod writes what was asked (13 bytes at 0x31E26B).
- A lamp can have a master (handle at +0x450). In its first frame (0x31E2E0) it takes over the master's state, after a load in single player too: a searchlight
  of `l16_frontline` (D706) that a script had put out is lit again for a partner who comes later. Left as it is.
- A player's head lamp: `player_torch` (vtable RVA 0xA6E848, link player+0x1760) on the head bone, with a plain lamp `torch_podsvet` for what is near. Update
  0x3226D0, switch vtbl+0xE60 = 0x322FF0. Its light (+0x480): place +0x24, direction +0x30, up +0x3C. Only the level's own player's shines from the camera
  (0x1F4DE0), the other one's from the head. Compared side by side, the partner's lamp lights the same wall in the host's game.
- Its battery is the float +0x480 of the charger. Holding F and pressing fire pumps it up (0x272B90), but not while it is full (0x1BB220). A lamp empties it in 16 minutes, 1 % in 10 s.
- A game drains the battery of every player's body, the copies too: 0x1E96F0 (each frame, from 0x1E1850) calls 0x331730 (charger, use, factor, player) for lamp and goggles, that sets the lamp's brightness, and when the battery falls below
  its border it gives the sign that asks for pumping (player vtbl+0x1150 = 0x1E3840) without asking whose body it is. Only a player's own game sees them pump. So up to v0.6.0 the other player's lamp got darker and stayed so until their body
  was made anew, and the red battery sign came up on the wrong screen (verified: 0.02 written into the copy's battery). Since v0.6.1 a game leaves out the copies at 0x331730, so the other player's lamp stays as bright as
  a full one; what it is like in their own game nobody is told.
- Sounds: classes with 0x74B220 at vtbl+0xBA0 keep what they play at +0x258 (0x38 bytes each, count u16 +0x262), what waits at +0x248 (count +0x252).
- Effects: classes with 0x74BFB0 at vtbl+0xD88 have one of their own: name +0x2A8, what plays +0x2A0 (byte +0x154 plays, +0x155 is about to end). All
  others are the level's: two rings of 512 records of 0x70 bytes at level+0x2E0 and +0xE2F0 (first index, -, count, then the records from +0x10: matrix,
  +0x40 name, +0x58 what plays). The second is for long effects (bit 2 of +0x24 of the effect's description) and is in every save as "long_particles".

## 3. The joiner's body

### 3.1 Spawning (verified)
- When a client's slot reaches state 4, the host copies its own player (`@spawn_player`: RVA 0x6A9A80, then 0x6BA940 with
  is_player = 1 and the slot number). The client's `*(g_level+0x38)` is then the new body, and its movement is its own:
  the host takes the client's position as it is.
- Afterwards the partner has its own things. Before a level change, a respawn, or when the partner leaves or a checkpoint is written
  the host packs what the partner's body carries (2.6). A new body is made of the host's body and these things: they are
  first made loose, 50 m below the host, because the other game needs the sources too, and removed after 5 s. Only a partner
  who joins for the first time gets copies of the host's things. How much is in each (rounds, medkits, air) goes separately (9.1).
- Next to the log there is a file `<save>.kit` for each save of a hosted game, with the partner's things at that moment. The save
  itself leaves out what the partner carries then. What it took from the world is therefore gone from there after a load, and what
  it dropped lies there. Checked in `l21_nazi_outpost`: the partner swapped its shotgun for a rifle from the ground, checkpoint,
  the host died twice in a row, and each of the 64 guns was there once, in the same hands or at the same place.
- If the host has a gas mask and the partner has none, the partner gets one: whole levels can't be survived without.
- The copy stands exactly on the host's spot. `go_to_host` moves it to one of the host's last footsteps, which is free
  floor; if the host has not walked yet, or sits or rides, it stays on the spot.
- It stood upright even where the host crouches. At the checkpoint in the low tunnel of `l19_defence` the partner's head was in the ceiling, and they could not move. A new body now gets
  the host's crouch (bit 0x10 of +0x1348 or +0x134C, 8.1).
- The partner's body is not drawn when it is closer than 0.4 m to our camera or 0.3 m to our own body, or while a script holds the
  camera (2.1).

- RVA 0x6A7D70 makes the copies of the spawn event from the end of the list, and it stops at the first source that is not there.
  Everything after that was missing too, and links between the new things (hand to gun) kept pointing at the old ones. In
  `l22_black`, where a scene holds the host's hands, the partner's second body came without torch, lighter, timer and map. The
  mod takes a missing source and what hangs on it out of the list, in both games.
- Each game copies from its own entities. In the partner's game the host's mask hangs on the host's head by a bone (9.5), and a copy that hangs on a bone never
  gets into the inventory (0x2618B0): a partner who came back with a copy of the host's mask could not put it on. The mask now leaves the bone before the copy.
- Things of the level can hang on a body: the voice in the player's ear, a child on its back, the host's hands after a scene gave
  them to "the player". They would be removed with the partner's old body. Flag 0x10000 in entity+0x10C tells them apart: every copy from
  a spawn event has it, things of the level and of a save don't. The client moves them to the new body or back to the
  host's before the old one goes. Checked after two deaths in a row in `l19`, `l22` and `l33`.

### 3.2 What the copy lacks (verified)
- The two games use different inventory classes. The controlled body has the single-player one (vtable RVA 0xB2D218), the
  copy of the other player's body the network one (0xB2CF10), which draws and holsters by a state byte and has no list of
  items: it walks the body's children. A joiner's own new body starts with the network class too, takes in its equipment
  that way and only then changes to the other one. Code that reads a list at inv+0xF0 must know which class it has: a
  leftover log line of the mod did not and crashed the client after a respawn.
- The network class (RVA 0x25C410) draws a gun it takes in (item vtbl+0xD0) unless its last argument says "quiet"; which it is comes from the byte +0xC4B of the
  player (0x2618B0). A joiner's own new body drew guns that way before it had hands. One frame later the engine made the view of whatever is marked
  as drawn (0x28CCEF), and the inventory that takes over knew nothing of it: up to three guns were drawn until the first switch, and the guard at 0x249390 (11) caught eight
  access violations per body. Now a joiner's own body always takes in quietly, and only the gun that was in hand is drawn (below). Verified in `l19_defence`
  with each of the three guns in hand, for bodies after joining, a respawn, a checkpoint and a second join: one gun drawn, no access violation.
- The state byte (inv+8): bits 0 to 4 the slot in hand (22 = none, 7 = medkit, 11 = knife, 12 = charger, 16 = the third gun), 0x20 mask on, 0x40 seen on the
  partner's copy, unknown. Taken over from the network by RVA 0x25DB20, vtbl+0x2F8 of the network class. A value set by hand is gone with the next update.
- Its guns have the slot of their type, not the one they had on the host: two rifles share slot 2, and a key finds only the
  first. The mod deals the slots anew (9.3). After a death, a checkpoint or a level change the partner's guns had changed keys that way. The host now tells the slot each
  gun had on the old body and which one was in hand (message 19: bits 0 to 9 rounds, 10 to 14 slot, +8 = in hand). The new body's game sets the slots, the number of the slot
  in the present and the wanted state of the hands (9.1), and draws with inv vtbl+0x40 (slot, 0, 0), as scripts do (RVA 0x3F3BC1). Checked after all three.
- Up to `v0.5.0` the host read that number for bombs as well: sticky bombs have slot 9 and timed grenades 10, the same bits as guns 1 and 2 in hand. On its copy
  they became guns 1 and 2, the search for the gun to draw (RVA 0x25C740, the first child with that slot) found the bomb, and nothing set `player_weapon` (9.1). So a partner
  who carried such bombs and got a new body with the revolver in hand held it like a rifle, for the host only. The slot is now told and read for guns alone.
- The same happens without bombs, depending on the order in which the things of a new body arrive (3 of 11 second joins in `l19_defence`). On the copy the take-in draws each gun and notes its slot in the
  state byte, but leaves `player_weapon` as it was. When the gun in hand came last, the state from the network is no change, and nothing sets it. Setting it at the take-in is not enough: a rifle and
  the revolver can both arrive with slot 2, and the slots are settled later (messages 10 and 19). So `guns_sync` looks every frame whether the body holds its gun by the kind (item vtbl+0x260: 0 rifle,
  1 revolver, 2 the rest) and calls RVA 0x27DFC0 (body, slot, item) if not. That is the part of 0x27DD80 (state changed) that sets it; nothing in the exe calls it on its own.
- When a slot gets another gun, the network class goes on showing the old one. The mod lets it put that one away first (state byte with slot 22) and draw again.
- Only the game's own player has a model of the first-person hands (list at `*(player+0x12A8)`+8). Code that starts something there crashes for the
  other player (thrown knives, 9.1).
- A player reaches hands, knife, torch and timer through links with an entity id (+0x1740, +0x1750, +0x1760, +0x1780). The
  opening scenes of `l01_hunter` and `l30_darkstar` take hands, knife and timer away from the host, so a body copied then has
  none, and its links lead to the host's. In `l30` the partner still had a gun with arms on the screen. When the script of
  `l01` gives the hands back to "the player", each game gives the same object to its own player; both walk freely then.

- RVA 0x25E5F0, which makes the single-player inventory in MP mode, leaves out fields that the story's loading function
  (0x4E1AA0) sets. inv+0x8B0 means "the hands are taken". It held whatever was in that memory before, and after some respawns
  a player could not take an enemy from behind any more. The mod sets these fields.

### 3.3 Death (verified)
- When either player dies, both go back to the last checkpoint. The host tells the other game who died (message 6), shows the game's own view of the dead for
  4 s and loads the checkpoint (6). The partner's connection ends with that, and it joins again.
- `connect` goes on knocking for 6.4 s after the host has answered nothing. The partner asks 5 s sooner when it knows that the host only loads. From the death until
  both play in `l19_defence`: 13 s, 4 s of it the view of the dead.
- A checkpoint can kill the partner at once, and both would go round for ever. Who dies twice in a row within 15 s of play gets a new body beside the host 5 s
  later instead (`@respawn`; until 2026-12-27 that was the rule for every death of the partner). Checked with four deaths in a row: checkpoint, checkpoint, new
  body, and after 17 s of play the checkpoint again. Not at the turret of `l17_trolley_combat`: only a checkpoint gives the partner a seat there, and a new body stood
  beside it until the next death (40 s). There every death loads the checkpoint (two in a row: 11 and 12 s).
- A dead client stays dead in the engine. With `@respawn` the host gives the slot a new body, and the client's game switches to it by itself.
- The dead body stays where it is until the host removes it (2.3).
- Ids come again when a level or checkpoint is loaded: in `l36_ostankino` the partner's body is 0x106 after every reload. The mod remembered
  the last dead body over a reload, took the next one for it and removed it before its things were copied. The partner's game then
  crashed in its HUD (RVA 0x52546C). It now forgets with the level. Verified: partner, host and partner again die within 20 s, four times in a row.
- The HUD (`*(*(0xFBD7A8)+8)`) has a counter at +0x128 (`_hud_disabled` in saves): while it is not 0, the game draws neither the HUD nor the player's own gun and hands. Verified in both games of a session.
- The weapon HUD (`*(*(0xFBD7A8)+8)`, its weapon part at +0x190) keeps its player as a bare pointer at +0x6D8, and after a
  respawn that was still the old body. RVA 0x528A70 (weapon part, player, 1) resets it; the mod calls it for every new body.
- Verified: breathing bad air kills through a script in every player's own prefab (`actions/engine/show death menu`), with
  the health still at 1.00. The client tells the host (message 6), and only then the host knows of it.
- Whoever keeps players alive in a test by writing their health does not save them from that. The engine has switches for it at RVA 0xF2E0F0 (u32, 0x40 in the file). Bit 0 is
  god mode for players, bit 1 for every creature; scripts ask for both with `triggers/player/is god mode` (0x1E3360). Verified for bit 0 in the bad air of `l09_dead_city_1`
  without a mask: dead after 45 s, with the bit alive after 93 s, 43 s after it was cleared dead. Derived: bit 3 endless rounds, bit 7 the time of a mask stands still.
- Verified on `l09_dead_city_1`: a mask that is put on late saves host and partner. The filter's time runs down (mask+0x44C
  left, +0x454 full; RVA 0x3290C0). In MP mode it stopped just above 0; now an empty filter chokes as in the story (9.2).
  Each game counts down only its own player's mask and tells the other one the time left. The partner can take a
  loose filter and change it (T); without a spare one T does nothing.
- As in the story, a mask without air and without a spare filter can't be put on, and bad air kills after about 30 s with an
  empty mask, 12 s without one. Checked for each player alone in `l09_dead_city_1`: the other one is not harmed.
- A new body starts with the mask off, while the host comes into a surface level wearing one. The client now puts its mask on
  when the host's is on: RVA 0x1E4BB0 tells whether a player wears it (mask+0x658 = 3), 0x272C50 is the mask key. Verified in
  `l27_archives` after joining and after a respawn; it takes 5 to 7 s, because the key is refused while the weapon comes up.
- The engine's own slot reset (RVA 0x6B8E30) makes the client reload the level and crashed. Not used.
- The network can't bring a dead player back: a player's own update takes the host's value for its health (RVA 0x1E21AA to 0x1E21CF)
  only while its own health (+0x308) is above 0. So a client whose player died in its own game only would lie there for ever; after 2 s it
  tells the host (message 6), and the partner counts as dead there too. Verified six times in a row (`owndeath.sh`).
- A test tool that writes health into a player who has just died does bring it back, and the game then crashes at RVA 0x2F13D7 (called from
  0x2F14E0; brain+0x890 is null by then). Seen twice, both times while such a tool ran. The same with a monster or a soldier: RVA 0x95BEC1, the parts of
  the brain at +0x50 to +0x78 are gone. `@poke` leaves the health of the dead alone now.
- Derived: a deadly hit (RVA 0x2243C6) leaves 0.01 health and queues the death. That event takes the damage off again and dies in any case:
  RVA 0x21ECB0 sets the health to -1, whatever is left.
- Right after a respawn the weapon's HUD view could be created twice (RVA 0x2496A0 returns none, used at 0x249390): the second drawn gun of 3.2. The guard is still there and
  has had nothing to do since.

### 3.4 "The player" in scripts (verified)
Script blocks ask RVA 0x4307C0 for the player. In MP mode it can return the slot of this game's number, which has no body
for a while; the hook falls back to the single-player answer.

### 3.5 A player's own scripts (verified)
- Every player body carries the same 18 graphs in all levels: deaths and their scenes (66 blocks), taking enemies from behind
  (1240, see 7.10), water (193), gas, mask and filters (67), fire (32), radiation (37), rain and fog on the mask (25), hints
  (232), the next level (11), music and hit sounds (123), and smaller ones for achievements, karma, keys, tasks and the like.
- Both games have both bodies, so a private scene used to run for both players: when the host fell into the water, the partner
  drowned too. Now they run only in the game that controls the body. The music is left alone, it is the level's mood.
- What such a script does to somebody else has to happen in the other game as well. Actions with a creature as their target,
  and the partner's own hits and protections, are sent with the target's id (message 3) and run on the same block of the
  copy. The host accepts only the partner itself and creatures within 10 m of it.
- "The one in front of the player" is an entity list of its own (vtable RVA 0xBCA860, 0x421CA8), read from the body's `has
  target` triggers. In a copy it answers with the target sent last.
- Some begin with `triggers/game/start` (vtable RVA 0xE41568). Such a block enters itself in a list of the level (level+0x170, count +0x17A), and
  RVA 0x698960 runs the whole list once, when a level starts that was not loaded from a save (byte level+0x228 = 0). The partner's body always
  comes later, so its own scripts missed what they do then: the protection from dying in one burst on easy and normal, the limits of
  its filters, hints. The mod now runs these 21 blocks for every new body.
- That protection holds a player at 0.001 of its health for about 3 s before it can die (66-block script, difficulties 0 and 1 only). Checked in
  `l30_darkstar` with two nosalises: host and partner both die that way.
- Scripts ask for the difficulty with `triggers/game/survival mode check` (vtable RVA 0xE33238; bytes 0xFD51EB and 0xFD51EC). A joiner gets the host's.
  Several block classes share that vtable: with input 0x730080 it is the question in which of eight directions something looks (from +0x40, to +0x60).
- A story player brings the states of its own scripts along from the level before (RVA 0x3CA400), or gets them from the level's file. The partner starts
  fresh. One of these states says whether bad air counts (triggers "mask on" and "mask off", 67-block script, switched by the signals `gas_on` and
  `gas_off`): in `l09_dead_city_1` the host breathed freely at the start and the partner choked to death beside it. A new body now takes that
  over from the host's. Checked at the start, after a new connection and after `gas_on`.
- A trigger's state is the byte +0x60: 0 off, 1 waits, 2 and 3 on their way there. Slot 0x178 (RVA 0x733040) switches it on, 0x180 (0x732F70) off.
- `triggers/player/out of filters` (vtable RVA 0xBC25F8) answers its input "check" (0x49BE10) from the field +0x7C whatever its state is, and the engine sets
  that field only with the first news of the player's air. Where the memory was 0 by chance, the partner choked at once. The mod sets it to -1.
- Verified: good and bad deeds. The list is in the player (player+0x1818, 16 bytes each: points, name; count u16 +0x1822). World scripts send `karma_...`
  signals; 234 `points/add` in each player's own script hear them. Both games' own players get the points, whoever did the deed (`l02_exhibition`: the partner's
  alms gave 4 to both, and both still had them after a death and in the next level). `points/check` (RVA 0x1ECBD0: sum >= limit) is asked in `l36_ostankino` only. The host's answer counts in both games: with 15 points
  at the partner and none at the host, both got the "evil" branch (signals of 1706 and 2B01).
- The light and the sound of a deed come right after the points, in the same script (479 blocks: 306 plays the camera effect "good", 307 "bad"), so both players see them. Verified in the logs of two people who played together: both games
  ran 306 and 312 for their own player in the same moment. Read from the files: the script waits for 238 deeds, 84 of them exist in the 27 levels, the others belong to Last Light. 85 blocks send them, all in scripts of the world, which hear
  either player: places, things to use, people to listen to, shots, blows, deaths.
- The graphs of an NPC are listed at entity+0x3B0 (24 bytes each, graph at +16, sometimes one pointer deeper), count +0x3BA; for players that list is empty.

### 3.6 What level scripts leave on a player (verified unless marked)
A new body of the partner is a copy of the host's spawn data and the partner's own things (3.1), without any running state
(derived: 0x6A85C0 writes it through vtbl+0x150). Its scripts start fresh, and everything a level had set on the player before is
missing. That happens after a respawn and after every load, because the host's save has no partner in it. In `l08_market` the
new body could draw its guns, had no tasks on its map and no way point.

| what | where |
|---|---|
| "civil mode" (no guns, no torch) | list at inventory+0x6B8, count +0x6C2, 32 bytes each: script block at +0x10, 22-bit mask at +0x18 |
| movement limits | player+0x16CC now, +0x16EC wanted (7 floats each), +0x1708 on, +0x170C speed; set by RVA 0x271BD0 |
| way point | handle at player+0x1090, set by 0x2721C0 |
| friend mode, no "use" | bytes player+0x1351 and +0x10B6 |
| tasks | map item+0x668, count +0x672, 0xD0 bytes each; add 0x33B940, remove 0x33BAF0, +0x678 = draw again |
| looping camera tracks | camera manager, not the body (7.4); a save keeps them for the player it was written for |

- Civil mode is switched by RVA 0x272750 and 0x4E20A0. "On" from a block that is in the list already does nothing, and "off"
  ends the last entry, whoever made it. Only the inventory of a game's own player has this list (3.2).
- Some level signals change a player's own scripts until the next one: `civil_station_on` and `_off`, `always_emerge` and
  `no_way_back` (water), `fire_zone_*`, `player_rain_*`, `heavy_player_rain_*`, `no_electro_anom`, `gas_on` and `gas_off`.
- The mod tells a new body all this again. The client copies tasks, way point and friend mode from its copy of the host's body.
  Both sides remember the lasting actions in their order; the client runs them again with only its own body's scripts
  listening, so that nothing in the level happens twice. A joiner gets the host's list with the replay (7.2).
- Verified by comparing both players after a respawn, a new connection and a reload: `l08_market` (civil mode, station, tasks,
  way point, movement limits), `l09_dead_city_1`; after a respawn and a new connection `l24_alley`; the fire signals in
  `l19_defence`, the rain in `l16_frontline`.
- In a station the player's own script sets movement limits too and looks from 20 cm higher, half a second after the signal `civil_station_on`. At a
  change of level that signal comes in the first frames, before the partner has a body, and the host's script answers it only after the games have
  waited for each other. So the client watches the script on the host's copy for the first 15 s of game time and starts its own when that one
  is in a station. Verified in `l08_market` and `l23_polis` after the story's change of level, a death and a new connection.
  What the level said about both comes after it. After loading a save nobody knows which block set the host's limits: the mod
  looks for the block of a level script with the same seven numbers (block+0x98).
- A scene that holds the camera sends `camera_attach_scene_start` and `_end`, and the station's script listens to them. The last of
  the two is told to a new body as well.
- In a station the script also puts the body at ease (7.3), in the game that controls it only. Where the station ends, the signal gives both players their
  guns back (`gate_out` in `l08_market`).
- Camera tracks that loop (flag 4 of the track's definition) shake a ride, blur a dream, or raise the view: in `l19_defence`
  the track `up_camera_20` lifts the story player's eyes from 1.80 m to 2.00 m for a whole scene. The save gave it back to the
  host only, so the partner saw the world from 20 cm lower. A track is started and stopped by name (find RVA 0x6C2F10, start
  0x271230, stop 0x271640) and only for the player its game controls. The host now names a joiner the blocks of the loops that
  run; the client starts them again with a new body. Loops that one of the host's own scripts may be playing are left out
  (of 98 in level scripts six are used there too: station, death, water, radiation, fire, takedown). Verified in
  `l19_defence` after joining into a save, a respawn and a checkpoint reload.
- Death protection from an own script (vtbl+0xE40) must end when the partner's body goes while the script runs, or the guard it was
  taking from behind can never be killed again.

### 3.7 Down instead of dead (verified unless marked)
The host can choose in the menu that a deadly hit does not kill (`revive` in the ini). Whom it would kill lies on the ground, and the other player gets them up by holding the
use key beside them for 4 s. After 30 s without help, or when the second one is shot too, both go back to the checkpoint as in 3.3.
- RVA 0x224360 decides a death: health at or below 0 becomes 0.01, then 0x6D4F10 (entity, hit, died = 1) queues it, on the host only. The mod answers 0 there instead. Only
  the host's game has that moment, for either player, so the host keeps the state and tells it in message 30, ten times a second while somebody is down. A client asks for help the same way.
- Deaths without a hit stay deaths: bad air, water, pits and scenes go through `player_dead_by_*` and `show death menu`.
- While a script or a creature holds the player's camera (a demon carries them, a lurker pulls them into its hole, a scene drags them), nobody goes down: the script would go on for one who lies elsewhere. What counts is the camera
  itself: number 5 is active, or it hangs on something (its link +0xF0) since a script of that player did `attach camera`. The script's word alone is not enough: in every level some scripts never switch the camera off, because the engine
  or the next scene takes it back (the last door of `l19_defence`, 2716). The partner's game tells the host in message 5. A blow weaker than 1, all
  of a healthy player's health, then takes all but 0.01, and the player stands there again when the script lets go. A stronger one kills as in single player. Blows of scripts have their strength at block+0xCC. In the 27 levels 98 scripts
  take the view and strike: 0.1 to 0.7 is damage, 1 to 1000 is meant to kill (but for the falling floors, which protect the player from their own blow), and no fight that the player loses ends with a weak blow (derived from the scripts).
  Checked in `l21_nazi_outpost` with either player at 0.1 when the demon lets go for 0.2: alive, on their feet, nobody down. At 0.1 before the grab the demon has a deadly scene of its own, and that one kills as in single player.
  The same with the nosalises of `l12_ghosts`: whoever fights them off stands again, whoever does not dies.
- Each game keeps its own player's health at 0.01, the copy follows. Who gets up has 0.35 and cannot be hurt for 3 s.
- Enemies let go of a player whose team (entity+0x321) is 0, that is nobody's enemy. The host sets that byte, as the minds run there only; the two of its players are team 2.
- Keys go through 0x273CA0 (8.3). Who is down can look around, use the gun, reload, change guns, filter, mask and lamp, and open the menus. Walking is asked for by 0x276C10
  (player, wanted, ...); with nothing but 0x10 the player stays on the spot and crouches, and still falls when the ground is missing.
- The view: RVA 0x6C3200 (camera manager, place, direction, up, near, far) gets the player's view every frame, made anew, before the camera tracks. The mod lowers the place by 0.75 m and turns "up" by
  0.2; the gun moves along.
- The other player's copy plays `m_crt_to_wnd_lie_01` (falls), then `m_wnd_lie_idle_0` (lies on the back, the gun raised), see "Motions for a player's body" in 7.3.
- A checkpoint, the next level and a scene that takes hold of the player get them up first: a save would hold a player whom nobody attacks. A camera scene of the story (`attach camera`) does so at the
  moment it begins. Whoever goes down later, as on the trolley of `l17_trolley_combat` where such a camera is on for the whole ride, stays down.
- At a mounted gun the player gets off by the use event the key would send, on a ladder by the ladder's own switch (8.4). In a seat that cannot be left they stay in it, and help reaches 5 m instead of 2.
- Checked in `l16_frontline` and `l19_defence`: either player down and helped; the partner down, nobody comes, both back 16 s later; both shot within 5 s by soldiers; the partner down at gun 213
  gets off it, lies behind it, is helped up, takes the gun again and leaves it with the use key; either player hanging on ladder 303 drops to the floor and is helped up; a checkpoint while the partner lies there. The partner lies there and: a camera scene
  begins (`l14_cursed` 5601, `l30_darkstar` 7200), the level changes, it leaves and joins again. The host lies there and the partner leaves: back to the checkpoint, where the partner joins again. On the trolley of
  `l17_trolley_combat` nobody helps: both back after 30 s. On the moving railcar of `l03_chase` and in the jeep of `l28_driving` the partner goes down in the seat, the host helps from the
  own seat, the ride goes on; the second time nobody helps, and both sit in it again.

## 4. Loading in step (verified)

### 4.1 The hold
- Both games stand still until both have loaded. It is a pause with our own reason ("coop") on the engine's pause stack
  (push RVA 0x664480, pop 0x664380). The client takes it before the level's first frame, in a hook on RVA 0x69E4C0, the host
  200 ms of game time later: the level's scripts set the scene in the first frames, and something that never moved has no
  position yet. Held from the first frame, `l33_d6` attached both players to a railcar at (0, 0, 0). Once the car had its real
  place they stood 130 m beside it, fell and died, after every change from `l32_cave`.
- Each side sends its state (message 5) on every change and once a second. A game holds while the other one loads or is
  paused, so one player's pause menu stops both. A second byte says whether the player is about to choke (bit 0, see 6), whether a script has locked their camera (bit 1) and whether it hangs on something (bit 2, see 3.7).
- After a respawn the id of the new body reaches the partner's game a frame or two before the body. That does not count as "loading"
  (300 ms are allowed), otherwise both games stood still for 20 to 50 ms at most respawns.
- The clocks of both games start within about 0.3 s of each other. After 120 s the host stops waiting (`@nowait`). The client waits as
  long as the host loads, also while it stands at "press any key": without the host its world would run on alone. Verified with a host that
  stood there for 164 s.
- With three, the host tells each guest the slowest state of the other two, and they wait for it. Since v0.6.1 that ends with the host's own waiting: before, the second player stood still for as long as the third
  one's game hung (54 s and more, a guest's game stopped during its load).
- Our own waits for a level (`@wait_log`, 60 and 90 s) go on beyond that time since v0.6.1 while the loader works (0xFBDFC0 is 1 or 4). Before, `@finish_load` came in the middle of a load that took longer
  (seen with a build whose waits were 1 s).
- When the host's connection ends (it died, left or crashed) the client's world stands still too, until it has joined again.
  Left to itself it ran the level's scripts and creatures without the host, and they killed the player.
- Verified with the host's process killed: ENet reports it after 12 to 18 s. The client asks for the host every 8 s, came back
  by itself once the host's game ran and hosted again, and without a host went to the main menu after 3 minutes.
- `@lobby <s>` makes a host wait at the start of the level for a player who has not connected yet.

### 4.2 Joining late
The client gets the host's quick save, which has the world with the running motions of people and things (7.3), what things play and the
level's long effects, but no short sounds and effects. The host sends the actions of the last seconds with their age (7.2), and the client starts them at that point.
- The quick save has a different layout for the host's own body than the client expects for somebody else's. A player's own
  inventory (vtable RVA 0xB2D218, save 0x4E1FE0, load 0x4E1E50) ends with one byte more, `_fsm_update_mode`, than the one of
  another player's body (vtable RVA 0xB2CF10, save 0x25B680, load 0x25B410). The client then reads the rest of the host's
  body shifted by one byte. It mostly gets back in step by luck, because the next string swallows the top byte of the
  crosshair spread. With a spread of 0 and named danger activities it does not, and the client crashes at a random address
  (value type table at RVA 0x23EDD8). The host now leaves that byte out of a joiner's save.
- No save holds scenery (6), so a partner who came later saw every lamp that a script or a hand had switched as the level has it (`l08_market`: the
  searchlight C079 of the gun at the gate, lamps 3010, 5A0C, 5A0F, 9509), and no dust or smoke that a script had started (46A). The host now writes scenery
  into the joiner's save whole if it differs from the level's start (hook at RVA 0x3CD59C). To compare, it writes both parts of the thing once more
  (0x6A6760, vtbl+0x160, archive with the flags 0x30). A first part always differs in four bytes that the engine never sets. In `l08_market` that takes
  11 ms for 1935 things, and the save grows from 446 to 531 KB.
- Checked by comparing the memory of all things at the start, before the partner leaves and after it is back, in `l05`, `l08`, `l16`, `l19`, `l22`, `l26`,
  `l32` and `l33`: about 4500 lamps, effects and running sounds the same as the host's, in `l19` also with lamps broken or put out before. One exception, a
  lamp that has a master (2.9).

## 5. Level changes (verified)
- A level's end runs `save_player <level>` and `change_map <level>` (handler RVA 0x54130, worker 0x540C0). The host keeps
  its connection through the load and hosts the new level (`@host`).
- The client gets `change_map_cl`, whose worker would load the level without the network. The hook skips it, keeps only our
  own messages alive, waits for message 4 and then joins again in the same process (`disconnect; @join`).
- When the packet with `change_map_cl` is lost, or a reliable one shortly before it, the host repeats it only after its load, because the net stands still while a level loads. Then it comes along with message 4,
  which the mod reads at once and the engine's own a frame later. Up to v0.5.1 the client dropped message 4 in that case and waited 4 minutes for one that had come already. At 8 % loss 7 of 23 changes went that
  way, with two players and with three. So a message 4 that is less than a second old counts when the change arrives: 4 of 9 changes needed it, and the client was back at once.
- Every level's end also runs `save_player <next level>` (RVA 0x2082F0), NEW GAME does it for the prologue (0x6843A0), and the
  game's list of chapters is made from these files (0x678C40).
- A level's end first sets level+0x140. With it, `save_player` (0x3C9DB0) gives the player back what a scene has taken away
  (hands, knife, torch, timer: 0x1D80F0). The console command `nextlevel` goes the same way, to the level named at level+0xE0;
  `save_player` typed by hand does not. Verified from `l28_driving` to `l33_d6`: both players keep everything.
- `<level>.player` holds the player's belongings. RVA 0x3CA400 puts them on the new level's player, with ids below 0x100. It names its level near the beginning (`2033\l19_defence`):
  copied to another level's name it is read and not used, and the player begins with what the level itself gives.
  A client that loads such a world crashes, so while hosting three patches in RVA 0x6A5B90 give them normal ids. Without a
  controlled entity the whole function is skipped (client).
- A `.player` file without hands, as `save_player` typed by hand in the middle of a scene writes it (seen with Riga's bar),
  crashes the next start of its level (RVA 0x1DE083 or 0x6A5F86), in single player too.
- A level's end leads to where the story goes on with the right belongings. Starting a surface level directly without a gas
  mask in its `.player` file kills both players after about 14 s.
- After the last level the story shows a video with the console command `r_video <name>` (RVA 0x8290E0), which returns at once while the MP flag is set: the story
  ended in the main menu without it. The mod keeps the name and plays the video on the way out (`@leave`). It has to come after the menu's level is loaded: without
  a level nothing moves the sound on, and the sound's position is the video's clock. The word `async` after the name makes the video's own thread do that, but then
  the picture stays black. A key press shows "press E to skip", a second one within 5 s skips. Checked with both endings of `l36_ostankino`: the video runs in both
  games, then both are in a working main menu.

### 5.1 Loading together (verified with two games on one PC)
- `change_map` only queues its commands: the loader is not at 1 right after it. "Level ready" (message 4) that comes together with the news of the level, after a held-up line or frame, must not start a join before the own load has begun, so within one second the
  partner does not load along and joins the usual way.
- The host waits for its partner after a level's start for up to two minutes, and stops as soon as they are in. Up to v0.5.6 that wish stayed: when the partner left within these two minutes, the host's world stood still until they were over (reproduced with the build before the change, gone with it).
- What takes the time in a level load is reading its meshes, textures and sounds. They stay in memory: a level that this process has loaded once before is there again after about 1.7 s. So the partner loads the
  next level by itself while the host loads it, and throws that world away again when the usual join brings the host's own.
- The engine tells the client about a level change only when its own load is over: the news (type 3, `change_map_cl`, RVA 0x6B8D10) is queued by RVA 0x6B1F80 and handed over by the send job, which waits for the game clock. Our
  own messages go out in the hook on the receive side, and the loader's loop calls that every 16 ms. So the host sends message 33 before its load begins, and it is there after a fraction of a second.
- `change_map` (worker RVA 0x540C0) is `disconnect 1`, then `server 1` on a client, then `map`. `disconnect 1` (0x6BAC10) takes the level away and keeps the ENet host, the players and our own number, and `server 1` with a host
  that exists does nothing. So the worker loads the level on a client with its connection kept.
- That world has no network and must not run: it is held (4.1), the loading screen stays whatever key is pressed (`loader_finish_hook`), and it writes no save.
- A `disconnect` while the loader (state at RVA 0xFBDFC0) loads a map (1) or a save (4) destroys a list that the loader's thread uses, and at 2, "press any key", the next map would never load. So the join waits until the own
  copy is in.
- In a Steam lobby the host writes the level's name into the lobby's data (`level`) while it loads, for a partner who is not connected yet. Only for a level that waits for a partner (`@lobby`): a host may also play alone while
  a friend waits in the open lobby, and that friend's game has to be left alone.
- That world has no player: level+0x38 holds some other thing, and calling it like a player crashed (RVA 0x21F35C), and the players' list still has the entity numbers of the last level. So our lookups of the own body and the host's
  answer "none" while it is in.
- The loading screen is drawn by RVA 0x3DDB10, with "press any key" once its byte +0x21F7 is set (by RVA 0x3DD080, at loader state 2). For a waiting partner the mod takes that away.
- Times on one PC with everything in Windows' file cache: from the host's key until both play 1.7 s (`l01_hunter`) and 1.8 s (`l02_exhibition`), with v0.5.6 2.4 and 2.5 s. In a session of two PCs with v0.5.5 the partner's own load took
  12.3 s and 4.6 s after the host's. Now it runs during the host's; how much of it is left there is not measured on two PCs yet.
- While a level loads (state 1) the engine's loop calls the network service (RVA 0x6B5D00) and the send job (0x6B4D00). At "press any key" (state 2) the service is only called by the frame's network job (RVA 0x6BA6D0), and that needs the multiplayer flag,
  which a host does not have there: it answered nobody (its count of service calls stood still), and the partner's ENet gave up. Our hook on the network frame calls the service then. Tried with a host who took four minutes: the partner stayed.
- ENet looks at its time limit only when it sends a lost packet again, and doubles that interval each time. So a limit of 120 s, which a loading game gets, ends a dead connection after 120 to 240 s: 192 s when the host's game was killed in its
  load. The partner can leave before that, their menu works at the loading screen.
- A partner who disconnects before the host has said that its level is ready (message 4) has left. One who does after it joins again: only then the host waits.
- Who connects while the host's next level still loads is turned away with a reason (disconnect data 0x44414F4C; 0x4C4C5546 means that the game is full). The level's start counts everybody who is in as gone, because a partner from the
  last level joins again. Somebody who had come during the load was in then, but the host's game went on waiting for them. A menu that joins says why, a game that wants to come back by itself asks again after 8 s.
- In a Steam lobby the partner's game goes past the title screen when they press READY, because it has to be in the main menu to load a level.
- Also tried: the partner leaves at the loading screen, presses keys there, has a far slower PC (one core, lowest priority), a new game through a lobby with 40 ms each way, and LAST CHECKPOINT.

## 6. Saves and checkpoints (verified)
- `gamesave [name]` and the checkpoints call vtbl+0x110 of the save manager, which only queues the save (RVA 0x672130).
  RVA 0x6756D0 writes it in a later frame, once the network's event queue is empty (net_core+0x112). The file reaches the disk
  5 s of game time after the log line `total : gamesave` (timed call 0x675660), and never if the player is dead by then. While
  a save waits for that, the next one is refused. State at save manager+0x1D90: 1 make, 2 pack, 3 wait, 4 write (RVA 0x6753F0, name
  at +0x1D98 with `2033_` in front), 5 to 7 load. The engine also refuses while the player chokes ("'player' rejects the save"): the player's vtbl+0x280 (RVA 0x1E74D0) says no
  when it stands in gas and its filter lasts less than the limit at RVA 0xF2E178. That asks the host's player
  only. A checkpoint written while the partner chokes would bring them back to where they die (derived). So the partner's game tells the host whether its player chokes, and the host's game refuses the save for
  either (checked in `l09_dead_city_1`: saved, refused while the partner has no air, saved again). A checkpoint that is refused helps nobody up.
- When a level's end leads into the next level, the game writes `auto_save` as a copy of that level's `.player` file (it begins
  with "artm", a full save with "DEZP"). `gameload` starts the level anew from it, without the log line `load save bin`. The start script of a level can do the same
  (`l00_intro`, 0.1 s after the start).
- Co-op has saves of its own. Up to v0.2.1 only the checkpoints did (`coop_auto_save`): each level's end and each new co-op game still wrote `auto_save` and
  `<level>.player` of the single-player game. Two places decide the names: RVA 0x679CF0 writes a save, and one without a name is a level's end (0x6792D0 makes the full
  name); RVA 0x672260 names the `.player` file for all who write, read or list it. From the start of a co-op game (`@own_saves`, `@net_host`) until the main menu is back they are
  `2033_coop_auto_save` and `2033_coop_<level>.player`. A level that only the single-player game has reached is read from that game's file. Verified with new games, level changes,
  deaths and LAST CHECKPOINT: the single-player files keep their contents.
- A save written with the MP flag set cannot be loaded (crash RVA 0x3174B or 0x3175A), nor one with a joiner's body in
  it. The hook clears the flag while the save is written, and a jump at RVA 0x3CD59C leaves the joiner's bodies out, with what
  hangs on them (3.1). An entity that a save does not list is gone after loading.
- RVA 0x7531B0 (entity id, name, index, silent) finds the script block a save refers to. For a missing entity it stops the
  game ("invalid entity in deserialize_vs_block", crash RVA 0x93A50B) unless `silent` is set. A checkpoint of `l11_dry` with a
  partner in the level held a timed script call for the partner's body, which saves leave out, and could not be loaded. With
  `silent` always set the same file loads, and a partner can join.
- The list of timed calls (RVA 0xFC10B8: +8 entries of 24 bytes {time, target with the kind of call in its lowest two bits, function}, u16 count +0x12) is saved
  too (0x6938E0, read by 0x693AA0). A call of an entity (kind 2, written by 0x6E5860, read by 0x6E5650) is kept as the entity's id, and the reader does not check
  whether that entity is there: AV 0x6E577E. Sounds that wait on an entity (0x749CD0) are such calls. A checkpoint of `l16_frontline` that was written while one waited
  on the partner's body crashed the host at every load. The engine writes an empty call for what it never saves (vtbl+0xB80), and now for what a checkpoint leaves
  out as well. Verified with such a call put there by hand: the same checkpoint crashed the build before, and loads with this one.
- Derived: an entity writes spawn data with vtbl+0x150 and reads it with +0x148, its running state with +0x160 and +0x158. The
  running state has every script's (graph vtbl+0x70 save, +0x68 load; each block's +0x10 and +8).
- RVA 0x3CD210 writes a level's entities. One without a state of its own (vtbl+0xB88 returns 0) that does not hang on a creature gets
  only a record {u16 id in the level file, u32 0x80000000 or 0xC0000000, u16 id}, and the loader (0x3CBD70) looks that id up in the
  level's table (RVA 0xF5F3C0, count 0xF5F3CA, 0x28 bytes each). Things made during the game are not in the table and are gone
  after a load, in single player too. That hit magazines, butts and silencers (class 0xAFF750) of guns lying on the ground, and the
  joiner's game then stopped making a new body at the first missing part (2.6). The mod has them written in full.
- Scenery (`(flags & 0x10400) == 0x400`) gets such a record as well. RVA 0x3CABE0 fills the table when a level has begun: id, first part (+8, length +0x10),
  state (+0x18, length +0x20). Verified in single player: a scenery lamp that was switched off shines again after loading (3010, 9509, 5A0C, 5A0F in
  `l08_market`), other lamps stay off.
- vtbl+0xB80 not 0 = never saved.
- What the host carries comes over a level change (`.player` file, written by RVA 0x3C9DB0, read by 0x3CA400), except from `l00` to
  `l01`. The partner's things: 3.1.
- Lockers (`logic/locker`) save only their count, not whether they are locked. After any load they are back at their default,
  in single player too.
- A save keeps the pins between the blocks of every script. While a script belongs to the partner, the mod's own pins are in their place (7.8), and the engine
  leaves those out. A checkpoint of `l16_frontline`, written after the partner had used gun 213, came back without 50 pins of that script: nobody could use the gun any more. Until
  v0.2.0 that happened to everything the partner had used before a checkpoint, and to monsters that were after the partner. The mod now puts the engine's pins back while a save is written.
- What the partner uses at that moment (a gun, a shop) has its triggers, counters and and/or blocks from before the use in the save. Else its `use` trigger stays off after
  loading, as nobody is there to let go. The hands on a gun (7.5) are taken off after loading if no player sits there. If the host sits there, it does so again, as in single player.
- A client writes no saves.
- A script that starts a loop at `triggers/game/loaded` starts one more with every load of a save in which it is running already. In
  `l36_ostankino` script 1D57 (blocks 473, 472, 475) then sends one signal more, 9 times a second. In single player that takes a save after each load. The mod
  wrote its own save after every checkpoint reload, and seven deaths of the host made seven loops. It now saves only when a level starts.
- A death reloads the last checkpoint for both (3.3). `gameload` twice in one process crashes unless the main menu was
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
  293 of the 302 action classes are hooked: the host sends each action it runs (message 3), the client runs it on its
  copy of the block and ignores its own scripts' actions.
- What a level's script does to the host's player, the client does to its own. The scripts of a player's own body run in that
  player's game only (3.5).
- Not sent: quick saves, pause, console, achievements, `actions/net*`.
- An action that its own "finish" starts again (2026 of them, nearly all in moving webs) goes round by itself in each game and is not sent. Beside the webs of
  `l12_ghosts` that had been 150 messages a second, now 1 to 7.
- For a late joiner the host keeps the last action of each block: motions and attachments for 120 s, effects and sounds
  3 s, everything about the player until the level ends. Also until the level ends: `actions/entity/show bone` and `actions/engine/swap model`. Scripts run them
  again from `triggers/game/loaded`, which is a sign that no save holds them. Without the first the body of the crane driver in `l33_d6` hung in scraps around a
  joiner's camera. Turning the head in a scene (`attach camera`, "rot on" and "rot off") is
  kept beside the "on" of the same block; when it replaced it, a joiner stood next to the table of `l04_riga` instead of sitting at
  it. Signals and toggles are in the quick save and are not repeated,
  except the ones that change a player's own scripts (3.6). Actions of the host's own scripts are left out.
- `attach` and `detach` do nothing at once. They put a request into a queue of the net core, +0xE0 (0x60 bytes each: offset, bone's name, +0x38 handle of the thing, +0x50 id of
  the parent; count u16 +0xEA, lock +0xD8) or +0x108 (16 bytes each, count +0x112, lock +0x100). Later in the frame RVA 0x6A3D90 works off the detaches, and right after it 0x6A4920 the
  attaches. A joiner got the host's attach and the detach of two seconds later in one frame, so the thing stayed attached: in `l36_ostankino` Miller (5C01) and the car's
  gun (190C) hung on the camera of the opening scene, 10 m from where the host had them. A detach that comes from the host now takes a waiting attach of the same thing out of the queue.
- A replayed animation starts at the host's position (RVA 0x6D27E0 returns its state: +8 time, +0xC length).
- Beside "on" and "off" the client is told of the inputs of `motion control` (7.5) and "toggle" of `actions/toggle[T]` (RVA 0x700340). A flickering lamp is a
  chain of random delays that ends in that input, so without it each game flickered on its own dice, and a switch the player works by hand (`l15_armory`
  7D00) worked for one player only. Now such lamps are the same 95 % of the time; the rest is the way of the message.
- The other inputs of all blocks in the 27 levels were gone through (derived). What is not told either runs in both games through each game's own copy
  (`clone`, crane camera, cast shadow, leaving a cover) or belongs to the host or to one player (achievements, save places).

### 7.3 Animations (verified unless marked)
The chain is entity+0x100 (visual), visual+0x100 (skeleton). In the skeleton: +0x50 the matrices of the bones (3x4 floats each),
+0x89 their number (byte), `*(+0x40)`+0x18 the motions, +0x8C the history of random variants, +0xA0 the animator, which comes in
two kinds.

**Simple objects** (doors, gates, lamps; vtable RVA 0xE4B420) have a list of states at +0xF8, count +0x178, each with type +0,
time +8, length +0xC, motion +0x10, part +0x12, speed +0x1C, flags +0x67 (2 = loops, 4 = ending). A quick save carries them:
after a late join 591 of 591 such objects of `l00_intro` stood at the same point.

**People and monsters** (vtable RVA 0xE4FF00, tick 0x7C2590, at most 1100 ms per tick) have a graph:
- Parameters: vector at animator+0x30 (data pointer +0x100), 0x20 bytes each, type at +0x18. Names at motions+0x9A8, 24 bytes each.
  The one called `default` is the motion a script or the network asks for: motion number u16, loop u16 (0 = as the motion itself
  says, 1 = yes, 2 = no), speed as a float at +8. Set by RVA 0x4C4090 and 0x4C4450. The graph takes a new `default` only when the
  number changes (0x7EC030).
- State memory: animator+0x218, size +0x220. The player of a motion (names as the engine saves them, RVA 0x7EE0A0): cur_time in
  ms at +8, as float +0x10, total_time +0x18, speed +0x30, flags +0x35 (1 = playing, 2 = loops), number of the motion +0x96, loop override
  +0x98. While one motion blends into the next there are two, the outgoing one first (up to 0.5 s and more), so look for the number. For
  people the main one is at +0x7A0. The quick save has all of this.
- How a motion ends (its tick, RVA 0x7EE920): without the loop flag +0x10 and +0x14 (the second at the tick before) stop at the length and flag 1 goes away. With the loop flag the second grows past
  the length, whoever reads it takes it modulo the length, and after four times round it is set back and flag 8 is set. The motion's marks are `*(+0x40)`+0x10, 24 bytes each with the second first, count
  +0x1A; the player has the number of the next one at +0x36 and its second at +0x38, FLT_MAX behind the last one of a motion that does not loop. Setting the loop flag by hand on such a motion
  hangs the game: RVA 0x7EF720 takes the length off that number for ever.
- Motion names: `t = *(motions+0x9B8)`, array +0x28, 16 bytes each, name at +8, count u16 +0x32.
- A script's `play/motion` ends in vtbl+0xAE8 (RVA 0x233C50), which puts commands into the brain's queue (entity+0x848, count
  +0x852, 0x90 bytes each). Command 0x59 = play this motion. The name of the script's motion is at entity+0x840.

How it travels:
- The state message (2.4) has a counter, the command and the number of the motion, but not where the motion is. Each game waits for
  a good frame to change over, so the same motion ran 0.1 to 1.7 s apart, and after a late join up to 21 s. Once a second the host
  now tells the second of every script motion (message 16). Up to 1 s off, the client's motion runs a sixth faster or slower until it is right (before that in
  steps of 0.1 s, which one could see), else it jumps. `l11_dry`: the same motion within 0.3 s for 96 % of the time.
- For 0.3 to 1 s after a change of motion the player of a motion has the number of the new one, but second and length of the old one, and stands still (flag 1 is
  clear) while the two blend. The host told that old second, and the client's people jumped 5 to 11 s ahead and a second later back again. And where the client had
  to go back to before the start of a loop it began at 0, once a second. Now only a motion that runs counts, and a loop goes on from its end. The same second of
  the same motion in both games: `l04_riga` 100 % of the time (31 people), `l19_defence` 99.6 % (32), `l00_intro` 99.9 % (14), and 97 % over a line with 35 +- 25 ms
  each way and 4 % loss. In a fight in `l21_nazi_outpost` one soldier filmed from the same spot in both games did the same in all pictures.
- Each order to a person (a script's motion, a body state) counts unit+0xA39 up (RVA 0x2F1060, five bits). The state message tells the host's count, and the client carries the told order out whenever that count is
  not its own (RVA 0x3B7060). But the script actions that the host passes on give orders in the client's game as well, four counts for one motion. The host's next message was then often still from before the order:
  the client had 17, was told 13 and the old motion, and began that at its first picture. One frame later it was told 19 and the new motion, which faded in from there. About every third change of
  motion in a scene jerked by 10 to 90 cm, and Melnik in `l00_intro` once stood 10 m below the floor for three frames, because his first motion begins there. The mod remembers the number that the host told last:
  a message that still tells it within a second after an order of our own is from before that order and is skipped, and so is the mod's own message with the body states. In 45 s of a scene the partner alone saw 8 jumps of 10 cm or more in `l03_chase` and 14 in `l04_riga`, and with this rule none in either; five starts of the prologue: 15 of 15 changes clean (verified, both games recorded).
- "Loops" is bit 7 of the message's second dword. For people RVA 0x513850 then uses the same bit for "is shooting" (read in
  0x513930), so on the client every looping motion of a person stopped at its end. The host now sends it in bit 15 as well, which
  is free.
- Many motions are groups of variants. RVA 0x5EAD0 (motions, out number, name, history) picks one with the engine's global random
  numbers (0xF41D4C), so each game picked its own. The mod picks by entity, name and time, on the host's clock.
- The graph throws dice of its own. A name such as `die` is a node with up to 25 children, and RVA 0x7D9BA0 (node, bits used, child out, matrix, place, who,
  now, context) picks one each time the node is entered: the weight times a random number, nearly nothing for a child used in the last 10 s, and only
  children that fit the place if the node asks for that. So two games that played `die` still showed two different falls. The node: children +0x10, count
  +0x1A, "must fit" +0x20, weights +0x30, times of last use +0x48, "throws dice" +0x59, rest time in ms +0x5A.
- The engine's random numbers can't be kept equal, 332 functions draw from them. The mod gives the function a copy of the node without dice, whose weights
  follow an order that both games work out for themselves: from the creature's id, the node's size and the host's clock (a new order every 8 s; for a
  dying creature always the same). Checked with an order every 4 s: 233 of 260 picks the same, before that about half; all picks of dying creatures the
  same. Of the others half fell on the change from one order to the next.
- An action fired by an animation event (`triggers/event/anim`, vtable RVA 0xE41F18, links at +0x30, count +0x3A) has to
  follow the client's own animation, or a mug is let go in mid-air. The host's message only makes sure it happens, 3 s
  later at the latest. What such an action sets off waits with it: in `l09_dead_city_1` "take the mask from Bourbon's hand" sets
  off "put it on Bourbon's head", and in the wrong order the mask lay on the ground for the rest of the level.
- That holds for the one input the event leads to, not for the whole block: 471 blocks in the 27 levels have other inputs as well. In
  `l30_darkstar` an event stops the railcar and a signal starts it; while the start waited for the event too, the partner's car left 3 s late.
  A link is `{block, function}`, and the function tells the input: RVA 0x6ED9C on, 0x6EE50 off, 0x6EE5C "activate", 0x46734 "deactivate",
  for motion control the six functions of 7.5 themselves.

**Body states.** What a person or monster does without a script is a state of its body, one of 302 names (table from RVA
0x382700, names from +8 on): 1 idle, 4 reset, 5 transition, 6 a script's motion plays, 57 move, 66 to 72 cover, 85 to 90 reload, 91 to 96
look out, 97 to 102 attack, 171 to 173 at a mounted gun, 174 to 182 and 216 wounded, 291 jump and so on.
- brain+0x858 = now, +0x860 = wanted; the graph's own at entity+0x468. Set with brain vtbl+0x4A8 (RVA 0x3BC4A0 people, 0x2F9030
  animals), requested from the graph with 0x39E3A0 and 0x2250A0, wanted states carried out by 0x2F9340.
- On a client the command 0x4B only sets the wanted state, and nobody carried it out: in `l11_dry` Bourbon held his hand up
  for 29 s. The client now does it. What follows by itself under one command (attack, idle, reload) is in no message of the engine, so
  the host sends the state itself (message 17).
- Creatures that are switched off show "reset" in one game and "idle" in the other. Nobody can see that.

**Switched off.** `actions/activate-deactivate` (vtable RVA 0xBCCA70) switches off whom the story does not need yet: creature vtbl+0xCD0 (RVA 0x232350; its second
argument is an object whose first function says on or off), then 0x758C80 (entity, on), which sets bit 0x20 of entity+0x10C. The memory of the graph is freed and
nothing works out the pose again, but the body is still drawn as it last stood. On a fresh level everybody lives for about 0.1 s before the level's script switches
some of them off, so these sit or lean as they should.
- A save does not hold the pose. After loading one the skeleton is in its default pose, arms stretched out, until the story switches the body on. Single player has
  that too: 31 of 81 people in `l02_exhibition` after loading. The partner's world always comes out of a save, so the partner saw it on every level (24 of 80 people
  at the start of `l02`), for example around the campfire.
- The host now reads the bones of everybody who is switched off when it writes a save (into `<save>.kit`) and for a joining partner (message 29). They are written into
  bodies that are switched off and in the default pose. Each bone's 0x90 bytes are three matrices: the bone, its skin, the skin one frame before. RVA 0x7CC840
  (skeleton, 1) then moves what hangs on the bones. In the default pose the skin matrix of 105 of 113 bones is 1, in any other pose of none.
- Checked in `l02_exhibition`, `l04_riga` and `l08_market`, at the start and after a checkpoint: nobody with stretched arms in either game, all bones of switched-off
  people within 1 mm, except for one to four who fell asleep at another moment in the two games (4 to 28 cm). A save from single player has no such list: there both
  games show the stretched arms, as the plain game does.

**At ease or tense.** brain+0x170A and +0x170B are the calmest and the tensest look a body may have (0xFF = any), +0x87A is the present one; it is the graph's
input `mental_state` (0 at ease: the arms hang and the gun is not seen, 2 armed). The block `actions/npc[Q]/anim state` sets the two with RVA 0x3BF330. The player's
own station script puts the body at ease, and so do four levels (`l01`, `l05`, `l11`, `l33`), all in one game only: the partner walked through a station with
raised hands, and stayed at ease in the fight that followed. Each player now tells the two bytes with its guns (message 10). Checked in `l08`, `l19` and `l21`.
- At ease there is no pose for crouching (verified): in the station of `l01_hunter` a player could crouch, and the other one saw them stand. The mod tells "armed" (3, 1) for as long as a player crouches there. A gun that is not in the hand
  would be missing between them then, so the arms rest on the thighs. Eyes of the body 1.75 to 1.78 m above the ground standing, 0.83 to 0.87 m crouched, either player.
- At ease the head bends by a third of what its player looks up or down, around 10 degrees down (measured: 38 up gives 2 down, level gives 10 down, 25 down gives 18, 47 down 24, 82 down 28). Armed it is 24 to 29 down with a level view,
  because the head looks along the gun. The mod turns the head at ease to where its player looks, up to 52 degrees down.
- Unknown: a friend's picture showed a partner at ease with the chin on the chest though the view was level. No input we tried does that. The log now has a line (`partner's head hangs`) with the inputs of the graph if it comes again.

**What a player's body does for others to see.** Five events of its graph: `player_shoot`, `player_reload`, `player_drop_heap`, `player_macheta_attack` and
`player_grenade_attack` (names in the table of RVA 0x382700 from +0x4F0 on, sent with 0x225360). The player's vtable has a function for each: +0x11A0, +0x11A8,
+0x1128, +0x1120 and +0x10C0. The knife and reloading travel as changing bits of the player's state (u16 at entity+0x18A0, bit 7 and bits 8 and 9, read by
0x27D380), a throw through its network event. Seen from the other game: shots, reloading, a cut with the knife, a throw of dynamite. The throwing knife called
none of them, so the body stood still; the mod calls +0x10C0 there too. A body without any gun holds its hands as if it had one, in both games.

The graph in memory (derived): root node at +0x208, a leaf (vtables 0xE4CFE8, 0xE4D260, 0xE4CA40) has its motion number at +0x18, a state machine (0xE4C7B8) its nodes
at +0x20 and its transitions at +0x50, a transition (0xE4EDE0) its target at +0x18 and the name of its event at +0x38.

**Inputs of the graph.** People have 87, harpies 14; the brain sets them, and it runs on the host only. The container is
`*(animator+0x30)`: slots at +0x100, count +0x10A, 0x20 bytes each, type byte at +0x18: 0 empty, 4 number, 6 text, 9 a cover, 0xC motion, 0xD
attach point. The host sends them with the state (message 17), except those each game works out from where it looks or
from a hit (`aim_*`, `hit_*`, `crit_*`, the clock) and attach points.
- The cover is a handle to a place of the AI map (array at `*(0xF46B30)`, count 0xF46B3A, 0x40 bytes each, place at +0x10). It is the same list
  in both games (1674 of 1674 in `l21_nazi_outpost`), so its number is sent. Without it a soldier who shot sitting stood upright in
  the partner's game.
- Checked in a melee in `l21`: of 43 people 9 differed for at most 2 % of the time, the longest for 0.6 s.

**Motions for a player's body.** People and both players share one graph. A player's body is put into its state `player` when it is made (asked for by 0x1E3080, 0x272210 and
0x2F5ED0), and from there the graph refuses every other state, even `idle`, while a soldier's takes them.
- 0x2250A0 (entity+0x438, name*, 1) asks for a state: 1 done, 0 no way leads there. The object of the graph is `**(entity+0x440)`: vtbl+0x88 begins (0x7CB2D0), +0x90 ends it (0x7CB230), +0x78
  both, +0x98 goes to a state (0x7C1930). Ended with +0x90, the body takes any state.
- A script's motion is the state `do_not_disturb` with the motion's number in the input `default`. The graph sees a new number by itself. Motion numbers differ from level to level, so the mod looks
  them up by name.
- Outside of `player` the body also takes `move` and `crouch_move`, which 0x27D380 asks for every frame (0x1EBCF0 chooses), and the motion was over after one frame. The mod answers "done" for
  the body that lies there. To get up: end the graph, ask for `player`.
- Setting the brain's state (vtbl+0x4A8, for example 181 `wounded_lie_idle`) changes the name but nothing one can see.

Compared bone by bone at the start of `l19_defence`, 28 of 31 animated people had the same motion in both games, most of them
within 3 mm once the delay of 60 to 100 ms is taken out.

**What jumps for the partner only** (verified with v0.6.0: two games on one PC, the first 45 s of each level recorded in both while nobody plays; counted when the head, a hand or the place of a body near the player jumps by 10 cm or more
in the partner's game and not in the host's). Nothing in `l00`, `l02`, `l03`, `l05`, `l12`, `l14`, `l16`, `l21` to `l24`, `l26` and `l27`, at most twice in `l04`, `l08`, `l09`, `l11`, `l17` and `l33`. The others:

| level | times | what |
|---|---|---|
| `l01_hunter` | 15 | the scene's own cuts, a few frames later than in the host's game |
| `l15_armory` | 7 | the player's own gear, which the scene puts in its place |
| `l18_depot` | 5 | an officer's hand at a change of motion, 23 cm for two frames |
| `l19_defence`, a fight | 3 | a new nosalis: its rest pose for a frame, then up to 0.3 s until it is in the leap that the host's has from its first frame on |
| `l28_driving` | 0 to 4 | bats, only at a long frame of the PC |
| `l30_darkstar` | 6 | the first frame of a body, before it has a pose |
| `l32_cave` | 7 | Boris at one change of motion 4.5 s after the start, and a rat |
| `l36_ostankino` | 60 | a running horde, whose steps each game runs by itself. The run itself has pops of 45 cm, for the host too |

### 7.4 Camera tracks (verified)
Class vtable RVA 0xA249F0, start RVA 0x6C5060 (start point as a fraction), set time 0x755F20. The camera manager's list is
at +0x18, count +0x22. A track that starts late is moved to the host's time. A track that is over is not started again for a
joiner.

### 7.5 Seats and vehicles (verified)
- A script seats the player with `actions/entity/attach` (vtable RVA 0xB9EAD8). In a seated scene both players play the one
  Artyom: each camera sits in its own body on the same seat, and the partner's body is hidden. The same goes for the handcar of `l03_chase` (2C8, bone 11
  `loc_3`). Up to `v0.5.0` the partner was taken off that seat and carried 0.9 m beside the host, where one of the men sits. In the jeep of `l28_driving` only the camera hangs on it.
- A new body, or one that joined during the ride, was seated by no script. `ride_follow` hangs it on what the host's body hangs on, as the script's attach does (RVA 0x6D4690):
  the same bone (+0x120) and offset (+0x160, 3 x 4 floats). It waits until the vehicle has moved 1 m: the seat at the bar of `l04_riga` only sways, and whoever was held there could
  not walk. A new body also needs the crouch of the script: `actions/player/crouch` sets bit 0x10 of +0x134C (RVA 0x1E5A50, off 0x1E5A70), without it the eyes were 0.5 m too high.
- Verified on the handcar: at the start of the level, after a second join, with a new body in mid ride, in the attack after the vision, up to the fall (script 280 frees both) and with
  REVIVE, both bodies on bone 11 and 0.00 to 0.07 m apart.
- `actions/entity/detach` (vtable RVA 0xB9ED00) frees the client's own body. The client's copy of the host's body has to
  be freed with it, or it stays in the seat for the rest of the level.
- Rail vehicles are a class of their own (`drezina`, vtable RVA 0xA73F58, user at +0x4C0) and are not networked. Each game
  moves its own through `station/drezina/*` blocks and `play/motion control` (vtable 0xE33C40). The inputs of motion control
  (forward, back, pause, stop, faster, slower: RVA 0x6D7E0 to 0x6D960) are mirrored. The two games were 76 ms apart in `l03`,
  42 to 108 ms in `l17`, 2 to 139 ms in `l18`.
- These inputs only queue a timed call (0x6D6E0, 0x6D760, 0x6D720, 0x6D7A0), which runs 0x758EB0 (play) or 0x759540 (pause) for each
  target. If the motion plays already, 0x758EB0 only sets its speed, so repeating one does no harm. The quick save has the running
  state. Who joins while the handcar of `l03_chase` moves is 81 ms behind, while it stands 0.
- Verified: each game winds a motion on by its own clock, and a long frame holds one of the clocks up. After a minute in `l18_depot` a hundred swinging things were
  0.2 s apart (median), up to 0.7 s, and the jeep of `l28_driving` up to 0.4 s. A railcar that `start drezina` has started has a speed of its own besides (car+0x6A0 the motion
  that is its way, +0x6C0 its second, +0x6C4 seconds of the motion per second; RVA 0x3569B0 every frame, 0x357DA0 on the way to a target): the trolleys of `l15_armory` drifted
  1 to 1.8 m apart. The host now tells the second of every motion longer than 3 s once a second and that of railcars five times (message 25), and the partner's follow:
  5 to 8 ms apart in `l18`, 3 to 9 in `l12_ghosts`, 4 to 18 over the whole ride of `l28`, the trolleys of `l15` 0.02 to 0.18 m, the vehicles of `l17_trolley_combat` 2 to 3 ms.
- What such a motion looks like: skeleton+0xA0 is the animator (vtable RVA 0xE4B420): its motions +0xF8, count u16 +0x178, +0xE8 game clock of the last tick (things out of
  sight get one every second or so). A motion: +8 the second, +0xC length, +0x10 number, +0x12 which bones, +0x1C speed, +0x67 flags (1 runs, 2 goes round, 4 fades out,
  0x40 backwards). RVA 0x7E126F winds it on. No event is lost when the second is moved: the motion keeps that of its next event (+0x60) and catches up on all until now.
- Verified: a short loop does not matter by itself, but it does when somebody works it. The lever of the handcar in `l03_chase` is such a loop of the car (2C8, `pamp_back_right_0`, 1.33 s), the man who
  pumps (200C) plays a script motion of the same length. In the host's game both are at the same second for the whole ride, in the partner's they were 0.25 to 0.38 s apart, another value at each start:
  his hands slipped 58 cm against the bar. So message 25 also tells such pairs: a loop of 3 s or less, and a person within 4 m whose script motion is as long and at the same second (record: which bones
  + 0x8000, and the person's id in place of the speed). The partner's game then gives the loop the second that its own copy of the person is at. Now 0.00 s apart, and the hands slip as little as in the host's game (2 to 8 cm).
- Verified: the armoured trolley of `l16_frontline` (541) never drove in the partner's game, up to 152 m apart. Zones for "the player" start it and choose its way through
  `station/drezina/start drezina` and `drezina goto target`, which only the host's zones run. All `station/...` blocks are told now, except the `... mode` ones, and
  it is 4 to 15 ms apart the whole way.
- Trains and lifts one walks about on are platforms (`l05`, `l18`, `l30`, `l32`, `l33`): the block `actions/player/platform_attach` (vtable
  RVA 0xB9F6D8) gives the body's movement controller (player+0x4F8, its physics part at +8) the platform (RVA 0x3910C0; handle at
  physics part+0x90) and hangs the body on it with its place kept; `platform_detach` (0xB9F8E0) is RVA 0x3914F0. The player then walks
  in the platform's axes. A save keeps it (`_platform`, `_connected2platform`).
- A body on a platform can't be placed freely: vtbl+0x190 (2.1) takes over x and z, but the height stays, and a fall begins anew from there. It also meets nothing but the platform, so whoever comes off a moving one falls for ever. Verified on
  the trolley C26 of `l18_depot` with jumps 3 m aside and 60 m down, and with F8 after them. So F8 does not bring back a player who has fallen off a platform (v0.5.0). Derived: the body has to be taken off it first (RVA 0x3914F0); the rule
  below then puts the partner on it again, the host needs the same. No player gets off that trolley by walking or jumping (tried to all four sides).
- Each game puts only its own body on the platform; the copy of the other one must not hang there, or it ignores the network (2.2). A new
  body, or one that joins during the ride, was put on by no script, so the mod does it when the host is on a platform within 5 m.
- A train of two wagons has a platform in each (`l32_cave` 616: 5CD and 5CE; `l33_d6` 521: 202 and 120, 4027: 5CD and 5CE), and the script puts its one player on that of the zone they
  come into. With a player in each wagon both zones fired, both players ended up on the platform that came last, and the one in the other wagon fell through its floor. So each game now
  goes by the zones its own player is in. Verified in `l32_cave` with the partner in the first wagon and the host in the second (5CD and 5CE, 0.09 m apart between the games during the ride), and
  in `l33_d6` with one player who goes to the other wagon and back while the other one stays: the partner, then the host. Whoever is in the other wagon is not fetched, and a wall that closes behind
  one of the wagons closes for both.
- Both games run the same train up to 100 ms apart, and the other player's copy is 150 ms late in the world's axes: on the trolley of `l18`
  (5.3 m/s) the host's copy hung 1.06 m behind (median), the partner's 0.51 m, and both ran on the spot. Message 20 tells the
  place in the axes of what the player rides, 30 times a second while it changes. Now the median is 0.01 m, also on the handcar of
  `l03`, and the legs take their speed in the same axes. Somebody who hangs on a thing stands still for its legs.
- Measured that way: `l30_darkstar` 73 m on the railcar, 0.01 m (0.30 m while walking on it), both got off at the stop in the same moment; the
  partner died on the way and stood on the car again after its respawn. `l33_d6` lift of 46 m, 0.00 m. `l32_cave`: the host alone stepped into the
  train at the end, the partner was brought along, and both rode it into `l33_d6`.
- The mod's hooks cover all `station/...` blocks, so the client's copies of a vehicle go where the host's zones and signals send it. The `... mode` blocks
  (they take whoever hangs on the thing) stay each game's own.

**Mounted guns** (`kulemet`, vtable RVA 0xA75EF8, verified on `l16_frontline` 213 and 352 unless marked)
- They are not networked. Stage +0x4A0, user's handle +0x4C0, soldier's handle +0x4D0, height and side in percent +0x6C8 and +0x6CC, rounds +0x718, +0x720 how many of the
  last rounds show on the belt (bones at +0x830), "fires" is +0x726 = 0, mode of a soldier +0x844 (1 idle, 0x10 locked on a target, 0x11 follows his enemy, 0x20
  pause), burst +0x848 to +0x85C.
- The script of a gun one can take (`kulemet mode` behind a use trigger) hangs "the player" on it, and each game did that with its own: both were seated. Such
  a script now belongs to who takes the gun (7.8). The other game sees where the gun points (message 20), its shots with fire and smoke, and the belt (message 15).
  What the script does for everybody (sounds, lamp) runs at once in the taker's game and does not come back from the host.
- A use is an event that the host judges with vtbl+0x220 "can be used by" (0x355010). For the partner's own gun the host's copy said no, and the partner could
  not get off.
- The pins "+ npc" and "- npc" (RVA 0x595CA0, 0x595D30) put a soldier on a gun and take him off. A soldier who is shot at leaves his gun by a hit trigger, which only
  the host has, so his copy stayed at it and nobody could take the gun. The host now tells both.
- A manned gun turns towards the same target in both games (0 to 0.1 % apart, also on the buggies of `l17_trolley_combat`), but bursts and pauses are random (RVA 0x360FD0
  aims, 0x3615E0 begins a burst, 0x3616C0 a pause, 0x3605E0 the first shot): 204 shots here, 235 there. The client's copy now only aims, and its shots come from the
  host: 176, 188 and 167 shots of three guns in one minute, the same in both games.
- All bullets come from RVA 0x278F40 (weapon part at gun+0x5F0, place, direction, spread state, spread, ...). A shot of the other game arrives 25 to 70 ms later.
- The hands of a player at a gun are not the pair of 7.14 (link player+0x1740): the gun's script takes one by the name `effect_hands` (class 0xB14808, 3C0A in `l16_frontline`) and
  hangs it on the bone `rotate_vertical`. The mod told the other game about the wrong pair, so the body kept its own motion for this, which grips a gun that points straight ahead:
  with the gun turned by 31 degrees its hands were 67 to 104 cm beside the grips. Now it sends the pair that hangs on the gun. Measured from the bones on 213, 455 and 20C with
  either player there: 0 to 3 cm at rest, up to 10 cm while the gun turns fast.
- "Lock on target" of a script (vtbl+0xEB8, RVA 0x35F430; "unlock" +0xEC0, 0x35F540) makes a manned gun fire at a point. The script of 455 repeats it for its soldier and stops when he sees
  a player, not when he dies, and the engine does not ask who sits there: a player who took the gun of a soldier shot from afar sat at a gun that fired by itself. Derived: single player
  does the same. The mod drops these orders while a player has the gun (+0x840 = 1).
- In all scripts of the 27 levels a player can take five guns: 213, 352, 455 and 20C of `l16_frontline`, three of them after their soldier is gone, and the turret 2D7 of
  `l17_trolley_combat`, where the story puts "the player": both of them. The use triggers of 218 in `l08_market` and of the flamethrowers EC04 (`l03_chase`, `l23_polis`) are only switched on by getting off, so
  nobody ever gets on (derived; 218 tried).
- **The turret 2D7 is two guns, one in each game**, and each player turns and fires their own. What a player does there comes out of the script: "kulemet mode" (vtable RVA 0xB98C78) calls its
  outputs `fire_start`, `fire_end`, `on_shot` and `empty_click`, behind them are the motions of hands and barrel, the shaking and the sound of the shot; two key triggers turn the stand under the gun
  (B900, vtable RVA 0xA76FB0: angle +0x5F0 in degrees, which way +0x608, every frame 0x35BB20) through "station stand mode" (vtable RVA 0xB98890, left 0x597BA0, right 0x597BF0), two more make it creak.
  All that ran on the host for either of them and was told to the other game, so both guns turned and fired whatever one player did. Now each game does it for its own player only, and no soldier's gun is
  touched by the rule: 2D7 is the only gun on a stand in the 27 levels. Of the other player's shot a game makes the bullets, so both can hit the same pursuers, and the sound. Verified in both directions:
  15 rounds fired, the other gun fired none, did not move and heard 15 shots. At the end of the ride the script takes both off,
  and both see the scene in which the player climbs down.
- Whose hits count there: a creature is hit in the game of the player who shoots (2.5). What the script of the ride listens to are parts of the buggies (`proxy_bike_...`, triggers "hit"), and those only the host
  hears. The host made the partner's bullets where the partner had fired them, in the world, and 150 well-aimed shots set off none of those triggers (what hit the vehicle itself was lost in the queue as well, 2.7). A shot arrives 25 to 70 ms later and the partner sees everything about 150 ms
  late, so the trolley and its pursuers were already two to three metres further. Now a shot travels in the axes of what the gun stands on (the last one up the chain of parents, +0x118). Verified: 86 of 170 shots hit the first buggy in the host's game too, and its driver was dead after 14.
- A player's own bullets keep their place in the axes of the gun (bullet +0xA7 = 1, made by RVA 0x3C23D0 with vtbl+0xC8 of the gun), everybody else's fly through the world (derived).
- The mark on the screen for a hit is a script's in `l08_market`, `l17_trolley_combat` and `l24_alley` ("show hitmark" behind triggers "hit" and "die"): both players saw the mark of either one's hit. It now goes to the
  one who hit last: the triggers ask RVA 0x732BC0 who it was. Verified in `l17_trolley_combat`: five hits of the partner, five marks in the partner's game and none in the host's; the host's own ones only in the host's.
- How long the trolley lasts there: a `logic/counter` (count +0x20, 0x80000001 = untouched, start value +0x24) for the hits of each gunner, 60 for the first, 65 for the second, 40 to 70 for the others. The
  gunners aim at the host's body, which swings round with the stand: facing forward the trolley loses 3 in 20 s, facing the pursuers without a shot all of it in 10 to 18 s. A trigger whose "Initiator" is dead
  counts everybody's hits, so whoever leaves the first pursuers alive has every count running at once. In co-op each hit on the armour counted three times until 0.5.0 (2.7).
- Taking a gun: +0x4A0 goes from 0x81 (the player's own weapon is put away) to 0x82 (the script brings up the hands) and 0x51 (ready; a gun fires only with bit 0x10), 3 is getting off; the script's "do next"
  (RVA 0x3544B0) ends 0x82 and 3. vtbl+0xE88 (RVA 0x35F1B0, common part 0x355140: gun, block, on) gives the gun to the first player among the things that hang on it (+0x150).
- The game saves as soon as the player sits at 2D7, so every death on that ride comes back to it. In the save the host's body hangs on the gun; the partner's body is new, no script puts it there, and it stood
  beside the gun without one. Now it is hung on it with the host's bone (+0x120) and offset (+0x160) through RVA 0x6D4690, and takes it with vtbl+0xE88. Verified by joining there and after a death.

### 7.6 Doors and levers (verified on l01_hunter)
The client's use key reaches the host by itself (RVA 0x6B0F90). There the triggers ask whether the user is "the player"
(RVA 0x40EDF0, 0x732BC0) and refused. The hook lets a partner's body pass, the host's script runs, and its actions come
back to both.
- Verified: 0x6B0F90 makes an event {+2 user, +4 target, +6 operation}. On the host RVA 0x6ACB70 (net core, event) takes its own and the partner's. The use
  triggers of the target (`triggers/entity/use`, `on use`, `use bomb`) fire some frames later, about 60 ms. A game shows the hand and sends the event only if one
  of them is on in its own copy of the script.
- Verified: the operation of the event is 0 to take a thing, 2 to take a gas mask, 3 to take one in place of the own mask. The host asks the target (vtbl+0x220)
  whether it takes the operation and tells both games, and then each game carries it out by itself: it must come out the same twice (9.1, 9.3).
- Verified: the use trigger has two outputs, "Begin" (+0x20) when the key goes down (0x40EA68) and "End" (+0x68) when it is let go (0x40EAA0). The pages of
  the diary react to the second.
- Verified: nearly all of the about 45 metal doors open from one side only. A zone on the wrong side (`restrictor_no_open_*`) swaps the trigger that opens the
  door for one that rattles at it. Two doors open from both sides (`l16` 2711, `l17` 2710), and two scenes can be used from one spot only (`l12` 6B2A, `l22` 4109).
  These zones now follow each game's own player. When the partner uses such a thing, the host puts the script on the partner's side for half a second and then
  back on its own. Checked with the use key from both sides, in both orders: `l16` 2711, `l05` 2842 and 2526, both scenes.
- Verified: a use trigger can be on in one game only. Shops, barmen and a radio arm theirs again behind something personal ("has left the shop"), so whoever was
  served last was the only one who could come back. Others wait for the end of an animation, and in the partner's game the host's next animation cuts that one off:
  the partner could not open the last door of `l00_intro` (3A0 `vs_door_scene`, trigger 4). Four times a second the host tells the partner which use triggers are
  on, in scripts that take the player's hands or camera also which key triggers. Not the ones that a zone, a look or being close switches (also through logic
  blocks): those go by each player's own place. Checked in the shop of `l04` (7D0C), with the barmen of `l08` (B300, one drink for everybody by the story) and
  `l23` (B206), at that door, and by comparing all of them in every level (2,132 use triggers on at the host in 27 levels, 0 of them off in the partner's game or the other way round).
- Verified: 12 things wait for a look instead of a zone: `triggers/player/has target` (vtable RVA 0xBC7CE0; seen +0x20, no more +0xB0) switches their use trigger.
  They are the dead stalkers of `l16` (7) and `l17` (4) and a rat in `l16` (730C). The host's own view kept the trigger off when the partner pressed the key, so only
  the host could search them. For the partner's press such a trigger now speaks of the partner, as the zones do. Checked with the partner: CB13 and the rat.
- Verified: presses of the partner that are under way while the host's script switches such a key off don't count. That door wants quick taps of the use key, and
  one tap too many shut it again.

### 7.7 Cases, lockers and other scripts about "the player" (verified on l05_lost_tunnel unless marked)
- A case has a graph of its own: `triggers/player/has target` (the player looks at it) switches on `triggers/entity/use` (the
  hand on the screen) and `triggers/player/input` (the use key), and that one opens the lid.
- Trigger block: +0x60 on/off, outputs at +0x30 (count +0x3A). vtbl+0x30 starts waiting, +0x38 stops, +0x170 (RVA 0x74610)
  runs the outputs, +0x178 and +0x180 switch it on and off.
- Most `triggers/player/*` classes wait in lists on the body of the controlled player: `has target` at +0x14F8 (count
  +0x1502), the others between +0x1358 and +0x1528. A client's scripts start before it has a body, so none of them was in
  any list: no hand and no way to open a case. The mod starts them again once the client has a body, and after every new body.
- `input` and `ladder` wait in lists of the level (g_level+0x2A570, +0x152B0) and are not affected.
- In the scripts of the world a look makes beggars beg, people greet and things fall: `has target` (vtable RVA 0xBC7CE0; seen 0x41F0CC, no more 0x41F13C) and
  `triggers/entity/look at` (0xBC3000; seen 0x411F84). Each game knows only where its own player looks, and only the host's scripts act, so nobody spoke to the
  partner. The mod had not started `look at` again for the partner's body either. Now the partner's game says what its player sees (message 3, codes 19 and 20), and
  the host's trigger fires for that too. Triggers that bring up the hand on the screen or a key stay each player's own, scenes and attacks the host's.
- People who answer a look turn to "the player" (`actions/npc[Q]/…`). In both games that is now whoever looked last. What a person looks at: brain+0xFA0 (set by
  RVA 0x4C84F0), list +0x50 (0x70 bytes each, count +0x5A), the one looked at now +0x70.
- `logic/select[]]/N` is a switch, not a roll of dice: its index (byte +0xB1 with two outputs) is set through the pins `sel-0`, `sel-1`, …, and output i is at +0x20 +
  0x20 * i. The beggars of `l04_riga` wait there for the signal `kid_1`.
- Checked in `l04_riga` with the partner alone and the host alone: beggar 178, guard 286 and woman 357 speak, and face who looked in both games.
- `triggers/player/is fire` (vtable RVA 0xBC1DA0; 76 of them in level scripts: bats, sleeping soldiers in `l18_depot`, gunners) puts block+0x68 into the list of the creature it
  listens to (+0x7A8, count u16 +0x7B2), "the player" if nothing is linked. Every creature that has fired or thrown something runs RVA 0x22A0D0 (creature, gun, thrown thing),
  which goes through its list. Only the host's shots woke anybody. When the partner's body has fired, the host now also asks the list of its own player, without the
  blocks of that player's own scripts. Checked with a bat of `l19_defence`: it flies off once, whoever shoots.
- `triggers/entity/velocity` (vtable RVA 0xBC3210) puts block+0x88 into the list +0x3D0 (count u16 +0x3DA) of the creature it watches, by RVA 0x412268 (out again 0x412300). RVA 0x223390 (creature) tells each
  one how fast that creature is (vtbl+0xE08 = 0x222DF0, m/s), and RVA 0x4A3C6C (block+0x88, speed) compares that with the limit at +0x58: "greater" is block+0xC0, "less" block+0xA0, the last answer +0x5C (1 or 2).
  The other player's copy has no speed there, for the network moves it: the mod takes the one that RVA 0x2406A0 works out from its last eight places (2.4).
- The same kind of trigger for the torch (`triggers/player/torch`, vtable RVA 0xBC2DF8) waits in the list +0x13F8 (count u16 +0x1402) of the player's body and is told by RVA 0x411D68 (trigger+0x68, on);
  its input `check` (0x411ED8) makes the player tell all of them again (vtbl+0x1248). In level scripts, a rat, a cocoon and spiders of `l32_cave`, either player's light counts now: on with the first, off with the
  last. Lit = bit 6 at +0x20 of the lamp (`player_torch` vtbl+0x750, +0x480). Checked with the spiders and the rat, eight changes in a row (`l32_cave` 750E, 1A24).
- `triggers/entity/health threshold` (vtable RVA 0xBBC148) puts block+0x90 into the list +0x390 (count u16 +0x39A) of the body it watches, by RVA 0x40A298 (out again 0x40A324), and keeps
  that body's health (+0x308) at block+0xE4. Every hit on a body goes through its list (0x21EBC0), and 0x40A080 compares: block+0xD8 is the limit (0.3 unless set; 0.2 in `l00`), +0xE0 = 0 "below", 1 "above";
  "Begin" is block+0x20. Two last stands wait for it so that they end before the player dies, `l00_intro` (FE80/77) and `l36_ostankino` (1D53/81), or else after their time. The host's copy now
  hears the hits on both bodies there, not in the scripts of the player's own body. Verified in `l00`: a fall that left the partner 0.11 started the end scene in the same moment, and the
  health was 1 again; one that left 0.23 did not. Without the hook the partner stood there with 0.07 for 24 more seconds, until the time was up.
  Known limit (derived): the list belongs to the body. A partner who drops out and joins again in the middle of a last stand has a new one, and nobody listens to it: the stand ends with the host's health or with its time.
- An `input` block without links that has byte +0xD4 = 0 swallows its key (action id at +0xD0): scripts take jump, crouch,
  sprint and others away with it. The level offers a key to the list in g_level vtbl+0x148 (RVA 0x3D2F30), before the player
  gets it. The client runs the triggers of a level's scripts but not their actions, so a zone in `l19_defence` (E0A) took five
  keys from the partner and nothing gave them back. Such a block now goes on in the client's game only when the host's does,
  and off when either does (message 3, codes 17 and 18). 28 scripts in 14 levels have them; verified with E0A.
- A key press runs `triggers/player/input` in one game only: RVA 0x40A7F0 (block, action, 1 pressed / 2 released). Message 9
  makes the other game run the same block, so a case opens for both.
- Only the use key is sent this way, and never for a script that belongs to a player's own body. Shakes of the camera that follow go to the one who pressed.
- Taking an item works for both without help: it moves to the right body in both games.

### 7.8 Scripts that take hold of a player (verified)
About 145 scripts in the 27 levels wait for the use key and then take the player's hands or camera: metal doors that are
pushed open, wheels, switches, switchboards, shops, diaries, barmen, the bomb in `l14_cursed`. "The player" in them was
always the host.
- The player who starts one owns it until it lets go. Its personal blocks (hands, camera, keys, menus, hints, the player's own
  place) run in the owner's game, all others on the host.
- Blocks are joined by links: an output `{+0x10 pins, +0x1A count}` points to pins `{block, function}` that lie inside the
  block they lead to. The second vtable of a block (block+8) tells its inputs (slot 1) and outputs (slot 2) to a callback,
  with names. RVA 0x735D60 runs an output, but about 40 functions have a copy of that loop, so the mod does not hook it. It
  puts pins of its own in place of those between the two kinds. Their first field has to stay the real block: RVA 0x7364B0
  calls it.
- When the owner is the client, such a pin sends its call to the other game (message 12): the host's call of a personal block
  goes to the client, and what that block sets off comes back.
- Both press the key at the same thing in the same moment: a script needs a frame or more to get hold of a player, and until then the thing looked free. The second one took it over, the script waited
  for an answer from the wrong game, and a mounted gun was dead for both. Whoever comes first now has it for a second. Of 109 scripts that hold the player after a use only four take longer than a frame
  (`l03_chase` 3113 and FEFF, `l26_depository` A502, `l32_cave` 4608). Checked at gun 213 with the two presses 0 to 110 ms apart: 30 times in a row exactly one of the two had it.
- When the owner dies or leaves, the host plays the script to its end alone, as if the keys were pressed. Otherwise the door
  would stay shut for good.
- Two used things never let go of a player who is gone. The crane of `l33_d6` (CA00 `megakran`, 189 blocks) waits for its steering keys (walk, fire, aim) until
  the story is done with it, and the door of `l09_dead_city_1` (6602 `ambush_door`, 56 blocks; ten presses of the use key within 2.8 s or the watchman wins)
  kills the player who loses. For a script that waits for steering keys, or that has told its owner to die, both games go back to what it remembered before the
  use: 3 s after the owner is gone, or at once when a joiner's world is about to be written. Checked: the partner drives the crane in every direction (0 to 2 cm
  apart), dies by the story at the controls or leaves and comes back, and the crane is free again and the same in both games; the partner wins and loses at the
  door.
- Zones inside the script of a used thing: the ones that decide about the use are in 7.6. Those that change something for everybody (a barman's or trader's
  greeting) react to either player. The steam at the wheel of `l05_lost_tunnel` (7011, zone 811) burns whoever stands in it, also while nobody turns the wheel.
- The use trigger (`triggers/entity/use`, vtable RVA 0xBBFE18) asks "is it the player" (0x40EDF0) also for the hand on the
  screen. Only the question from its key press (0x40EA68) counts as a start.
- Scenes that take the camera move both players. Whoever starts one with the use key is told to wait (message 13) until the other one is within 10 m. The
  partner's game asks itself first, at 9 m: its copy of the use trigger works on its own and would be used up. The box of Hunter's things in `l01_hunter` (FE25)
  takes no camera and is never refused: whoever opens it has its loot, and an empty box can't be used again, so a refusal stopped the story there. Checked with
  the partner alone at both.
- Scenes of a level that take the camera run for both players, each with its own camera and hands. Checked: rolling under the gate of
  `l32_cave` (D09 `under_the_gate`: signal of that name, then zone C07; 15.4 s, both behind the gate in the same moment), the visions of
  `l36_ostankino` (1A2 `dark_0004`), the opening scenes of `l22`, `l33` and `l36`.
- The last scene of `l36_ostankino` (189F): both players lie on the ground, get the revolver and must hit the figure that comes near (three hits, then one more). It
  takes hits by either player. Checked with the host alone, the partner alone and both.
- Pins have to be put back before a graph is emptied (graph vtbl+8, RVA 0x752AD0), which happens before its destructor.
- Checked with the partner: metal door (`l02` 2408), wheel (`l00` 6E00), switch and switchboard (`l00` FA01, FC00), bomb (`l14`
  2200), diaries (`l08` B901, BA0F), barman (`l08` B300), shops (9.4).

- Rocks (`l24_alley` 3E0A), claws through a hatch (`l24_alley` 9EF) and a bomb (`l32_cave` 3902) hit "the player" if a zone has opened a gate (`logic/lockers`) in front
  of the blow. The zone knew only the host, so nothing hurt the partner there. The gate now opens for the first of the two and closes behind the last, and
  the blow hits each who stands in the zone. Checked with the claws: the partner alone in front of the hatch, the host alone, both.

### 7.9 Monsters and traps that grab a player (verified unless marked)
- Nosalises, arachnids and watchmen (145 graphs) begin with `scripts/triggers/start script` (vtable RVA 0xBB9C48, callback
  0x730530), which the creature's brain runs when it attacks (RVA 0x3BE950). Other traps wait for a zone
  (`triggers/zone/player`, RVA 0x407874 asks "is it the player"), for a player close by or for a blow.
- Such a script belongs to the player the creature is after, or to the one who walked into the trap. The rest is as in 7.8: the
  victim fights free with the use key in its own game.
- In the story a lost fight ends with loading the save, so these scripts never clean up. Lockers stay locked, the attacker
  immortal, and saving switched off (`actions/engine/disable save`, byte +0x1D80 of the object at 0xFBD7A8). After the
  partner's death the mod puts back what the script remembers (locker: bit 0 of +0x52, counter +0x20, and/or +0xC0 to +0xC2,
  delay) and ends the actions that were left on.
- "A player close by" is `triggers/player/object is close` (vtable RVA 0xBBEF98; start 0x746A0, stop 0x746F0): objects at
  block+0x68, players at +0xC0. If the script names no player, RVA 0x4A3BEC gives it the level's own one, and 28 other places
  ask there too. The question itself waits in a list of the player's body (+0x408, count +0x412, 24 bytes each: callback, object,
  last squared distance, squared distance to fire at), which every living body checks in each frame (0x21E250). It works on the
  partner's body too, so the mod only gives the script the player it belongs to. Scripts that never hold a player: 2.5.
- Demons (`l09`, `l21`, `l24`; scripts of about 110 blocks) wait like that, at 30 m and at 3 m. They lift the player, carry them 7 to
  14 s and drop them, for 0.4 of the player's health in all. While they carry, the script makes the player immortal; only the first blow and the landing (block 40, 0.2) hurt. The mother of `l09_dead_city_1` (D29) wakes only while the host is in her zone
  C034 and comes within 2 m, or hits her; then she goes for both players.
- **Where a demon lets go** (verified on `l21_nazi_outpost`): `actions/entity/move2cover` (class vtable RVA 0xBB3878; its slot 0x1A8 = RVA 0x4006F0 (block, handle** what, matrix*) finds the place and answers 1 or 0) puts a dummy at the
  nearest point of the level's cover table: first a point of the way (type 0) within 10 m, on "failed" one where enemies appear (type 13) within 30 m. The prey goes where the dummy is. In block: least and greatest distance +0xD8 and
  +0xDC, type +0xE0. In single player the demon flies to one of two perches of that square, where no type 0 is near, so it always takes the second kind (16 drops, all on the ground). With two players it also flies elsewhere, beside points
  of type 0 that hang in the air: 87 of 87 around that square do. The partner was let go 20 m up and died, three times of three after a load. Those points are for others: the roof demon of the same level (FD2A) begins its
  scripted deadly fall there (motion `fall_20m`), and in `l24_alley`, where all 16 hang in the air too, they are edges: its script waits for the mark `tag_move_player` in the landing motion and sets the prey down 4 m further, on the
  ground. In `l09_dead_city_1` they lie on the ground, and the demons of the square have the script of that level. So the mod asks the physics (8.2) for a floor where such a script has a second kind to try and no such mark; without a
  floor it goes on as if nothing was found. When a search with no other way finds nothing at all, the prey comes down where it was taken. Checked with both players as prey: 10 of 10 on the ground in `l21`, the climb in `l24` as in the story.
- **Whose grab it is.** A demon's script puts `death protection` and `disable save` on its prey and strikes a quarter of a second later; only that blow leads to the hold on the camera. Between the two the demon once turned to the other
  player: the host was protected, the partner was struck and carried, and a weak blow killed them. While one of the two is switched on, the script now stays with the player it began with (they end 3 s and 5 to 14 s later).
- The cover table: manager at RVA 0xF46B30, covers +0 (0x40 bytes each: place +0x10, number of the kind +0x3C), count +0xA; kinds +0x28D0 (0x70 bytes each: name +0xC, type +0x60), count +0x28DA. Search 0x73A0D0.
- Seen: nosalis (`l12_ghosts`, more than 40 grabs of the partner, some fought off, some deadly), lurker hole (`l19` 9F03),
  anomaly (`l33` DF5B), falling floor (`l09` 7601 and 7603), the demons of `l21_nazi_outpost`, the mother of `l09`, watchmen (`l36`),
  a librarian (`l27` 5200: a blow while the victim has less than 0.3 of its health left, and only where there is room for the scene; the partner fought free).
- RVA 0x3BE950 (brain) starts a creature's attack script. Its attacks are at `*(brain+0x1A70)`, 72 bytes each, count +0x1A7A: flags +0x14 (2
  chosen, 4 runs, 8 script started), script handle +0x40. What they are is the same for all of a kind, at `*(*(brain+0x1288)+0x50)`,
  0x90 bytes each: name +0, distance from +0x20 to +0x24, angle +0x30 (cosine), pause +0x58.
- A watchman of `l36_ostankino` has 12 attacks. The long grab is `watch_melee_attack_1`, from 2.5 to 4.5 m straight ahead (103 blocks: camera,
  hands, knife, then the use key). A signal of the level forbids it to the first wave. Checked with the second wave: both players
  were grabbed within a second of each other and fought free, camera and hands were theirs again 10 s later; without the key the
  partner died and got a new body.
- Zones that only do something to whoever walks in (insects, branches, tin cans, glass, blows, falls, rope traps, the dream floor and the visions of
  `l36_ostankino`): 1116 scripts of zones and things have a player trigger and nothing but effects behind it. 237 of them are felt by the walker alone, 879 change
  something for everybody. They waited for the host only. Now each game runs the first kind for its own player, and the partner's game asks the host for the
  second (message 3 with trigger number 0xFFFF), which runs it with the partner as "the player" (bit 0x80 of the action's code: the host this time).
  A camera effect goes to the body it names (`play camera-effect` calls the target's vtbl+0xC20), particles on the screen always to this game's own screen.
- Most rope traps (`vs_trap_*`, 22 of them in ten levels) have the trigger `triggers/zone/generic` (vtable RVA 0xBBA358), which fires for any living thing. Its
  question is slot 0x190 = RVA 0x488054 (trigger, handle** who), asked by 0x49C1EC, and it tells nobody who it was: the screen of the host shook when the partner
  walked into one. A hook there notes a player. Checked in `l14_cursed` (C20D) and `l24_alley` (C31F).
- Lianas (`new_lian_*`, class vtable RVA 0xA62978; 18 in `l24_alley`, 2 in `l26_depository`) have no trigger for a player. Their own update (RVA 0x311270, each
  frame) watches the level's player at 0x311282, wakes them and strikes. State at +0x6E0 (0 idle, 1 awake, 2 hit), "strikes now" +0x6DC. The blow itself comes from
  the script: the animation event `att_start` switches a zone trigger on. So the partner was struck in its own game only, where a blow takes no health. Now both games
  watch the nearer player: 0.30 health per blow every 3 s, camera, mask and blood at the partner only, and the partner died of the third one. A second class of
  plants (0xA63808, update 0x312CD0) reads the player in the same way. None is placed in the 19 levels that were listed.
- "The creature's attacks" (below) exist only for a brain with RVA 0x3B8EB0 at vtbl+0x78. The falling floors `trap_fall_*` (`l14` 7603, `l24` 7708) carry the script of
  a monster's attack but are physics props. Asking them for attacks was an access violation (caught) whenever a player came near.
- Falls and pits (`l00` DB00, `l14` 244, `l16` BF2C, `l19` 17 `res_lur_hole_death_*`, `l21` 64E) kill the one who falls in and nobody else. They end in the signals
  `player_fall`, `lur_hole` or `player_dead_by_*`; from a script that belongs to one player only that player's own scripts hear them.
- The zones of the story, with its dangers, music, hints and parts of the level that vanish: 7.15.
- The attacker in the water of `l24_alley` (920E) still means the host.
- A provoked librarian (`l26` 193) kills with blows within 4 s, host, partner and single player alike. Its grab was not seen.

### 7.10 Taking an enemy from behind (verified on `l16_frontline`, guard 4301)
- The script is the 1240-block one of the player's body (3.5). Its `has target` trigger looks for an unaware enemy; V kills,
  the use key knocks out. The enemy is protected, a scripted hit kills it, a `zombie` trigger keeps it on its feet (2.7), and
  the scene goes on with the dying body until an event of its animation ends it.
- The copy in the other game has to take hold of the enemy too, so entering and leaving that list is sent like an action.
  Without it the body dropped there at once.
- The enemy's motions come from the owner's script. While one of its own triggers holds a creature, the client ignores the
  host's motion numbers (2.4). A late one used to replace the scene's animation, and the scene never ended.

### 7.11 Zones with a type (verified)
Fire, water, gas and the like are zones that every player's own scripts ask about (3.5).
- The level lists them at level+0x160, count +0x16A. In a zone, +0x288 is the type and +0x278 the list of who is inside
  (16 bytes each, count +0x282). RVA 0x6956C0 (level, handle, type) tells whether somebody is in a zone of that type.
- `triggers/zone spec/player_npc` (vtable RVA 0xBBB948, callback 0x409BAC) waits for the type at block+0x98.
- Types, told from the scripts that wait for them: 1 fire, 2, 13 and 14 radiation (14 the strongest), 3 gas, 4, 5, 6 and 17
  water, 15 shelter from rain, 19 electric anomaly.
- Fire and water were checked with each player alone in the zone: only that player was hurt.

### 7.12 Webs and the lighter (verified on `l12_ghosts` and `l32_cave`)
- The lighter belongs to the map: the map key takes both out, "aim" lights it. Byte player+0xF9E says it burns; RVA 0x270200 (player, on) sets it and tells
  the triggers `triggers/player/is milestone` (vtable RVA 0xBC0F30) that wait at that body. The other player sees the hands
  go up (7.14), but no map, no lighter and no flame.
- Webs one walks through (`web_prog*`, class vtable RVA 0xA7D7A0) keep a list of who touches them (+0x758, count u16 +0x762). RVA 0x37BA10, every third frame,
  takes the first player in it, asks whether the lighter burns and the player faces the web, and calls 0x37B6A0 (web, quiet): it burns, once (+0x776). Its
  script hears that through `triggers/entity/web burn` (vtable RVA 0xBC7F10): seven spiders run. The partner's lighter burns in the partner's game only, so
  that game reports the web (message 22) and the host sets it on fire. Only the host removes it.
- A web slows down the player who is in it: the limit for walking drops to 0.40 (derived). Each game does that for its own player.
- Webs that bar the way (`web_obst_start_*`, 14 in the two levels) need the player in their zone, facing them, with the lighter lit. Each game asks for its own
  player, and the host runs the script.

### 7.13 Sounds and subtitles (verified unless marked)
- RVA 0x74A990 (entity, sound, ...) starts what a thing or a script plays, 0x75F610 (voice, handle** of who speaks, ...) what people say. Both reach the sound's
  vtbl+0x58, which gives the recording.
- A sound can be a group of recordings: of equal weight (vtable RVA 0xE5B730, picked in 0x8BABF0) or not (0xE5B7C0, 0x8BAA00). Name +0x20, recordings +0x28,
  count u16 +0x32. With weights 0x18 bytes each: the sound at +8, the start of its share at +0x14, the total at group+0x38. The block or the voice keeps the
  history: one bit for each recording that had its turn.
- Each game threw its own dice, so the two players heard other tunes, lines and shouts, and what waits for the end of one ("finish") came at another time. Now
  the thing, the group and the host's clock decide, as for the motions (7.3). Steps, shots and the ambience stay each game's own: they have no entity there.
- Checked: the guitar of `l02_exhibition` (28F) twice, `l04_riga` for a minute 158 of 159 sounds, the metal and the shouts of a fight in `l21_nazi_outpost` 472 of
  474. The groans of a man who is hit many times a second can still differ, because the two games do not count the same number of them.
- The engine shows a subtitle when a voice starts (0x8B0E10) and ends it with the voice (0x8B3DD0), in each game for the sounds that it plays. Console variable
  `_show_subtitles` (RVA 0xF450D0), manager at RVA 0xFBD818: text +0x210, shown until +0x258. In `l04_riga` both games showed the same 9 lines in 65 s, 0.04 s
  apart at most.

### 7.14 The other player's hands (verified)
What a player does with bare hands (a wheel, a switch, a door, a case) was seen in its own game only: the script draws a pair of first-person hands. The other
player saw a body in front of the wheel that let its arms hang.
- The hands of a script: link player+0x1740, class vtable RVA 0xA70490, model `dynamic\hud\34_hand\hud`, 96 bones. They are drawn during the action only, and most
  scripts hang them on the thing.
- The hands on a gun are another model (`dynamic\hud\hand\hand_sviter`, 56 bones): the first of the list `*(player+0x12A8)`+8, there +8 = view (vtable RVA 0xB90C30),
  skeleton at view+0x10. Its bones are in the axes of the camera (RVA 0xFC1170: place, ahead, up, 4 floats each). Its animator is the simple kind (7.3), whose
  pointers to the playing motions lie at +0xF8 itself. Shots, reloading and the knife the body shows by itself (7.3). Not so the lighter and the map, mask and filter,
  the charger, the watch, the goggles, pumping up a gun: the mod knows these by the names of the motions (`zazigalka`, `gasmask`, `dynamo`, `_time`, ...).
- The skeleton of a person: +0x50 = 0x90 bytes per bone, a 3x4 matrix in the axes of the body first; +0x60 = 0xA0 bytes per bone, parent u16 +0x32; +0x80 = the order
  in which they are worked out, parents first. Names at motions+0x9D0 (16 bytes each: name, u16 number), count u16 +0x9DA. Turn and place in the parent's axes:
  animator+0x2880, 0x30 bytes each, quaternion (the conjugate) and place at +0x10.
- A limb points along its own x and bends around its own y. Neck and head: x up, y left, z ahead. Root: x ahead, y up, z left. Upper arm 0.330 m, forearm 0.310, thigh
  0.495, calf 0.483; the first-person arms are 0.293 and 0.303.
- RVA 0x7BFFB0 works out the pose of a body, on worker threads. Its last step is 0x7F8EF0 (_, bones in their parents' axes, 0x30, how many, ...), which puts the feet on the
  ground. Right after it the mod puts the arms where the player's hands are (`src/limbs.h`, checked by `tests/limbs_test.cpp`).
- Message 26 tells, 30 times a second, what the hands hang on, neck, view, hands, elbows and all joints of the fingers. The other game shows that 60 ms late, so that it
  always has two messages to go between. If the hands are on a thing, the body goes to where its player's eyes are: it turns, bends its knees and makes steps.
  Otherwise only the arms move. A message of 4 bytes, the clock, says that the hands let go.
- **Why the arms broke at the wheel** (verified by comparing the bones of both games, frame by frame):
  - A person's first-person shoulders are 9 cm ahead of the neck and 15 cm to its sides, those of a body beside it and 19 to 24 cm out, and the arms are 6 cm longer. The elbow's place alone does not say which way a nearly straight arm bends,
    so the forearm rolled against the hand by up to 170 degrees. The mod tells the side the elbow is on instead, as a point 2 m out, and moves the neck so that the shoulders are where they should be. The shoulder blades go along with the hands.
  - The engine turns the skin of the forearm by the roll of the hand against it, from about 95 degrees left to 94 right of the middle. Past 180 it jumps to the other side.
  - The motions of these hands (227 in the model, `ventel_in`, `ventel_idle`, `ventel_open`, `ventel_out` for a wheel) begin and end with the arms straight out to the sides, where their player cannot see them, and a hand that has nothing
    to do stays there the whole time (switches). So a hand counts only while its player can see it (`in_view`), and otherwise that arm does what the body's own motion does.
  - A door puts its player behind it (`entity/move`) while the hands are still at the handle: 2.5 m in half a second at 2602. The body's axes run away from under it then. Feet, neck and hips now stay where they are in the world.
- **What still jerked at doors until v0.5.6** (verified with a recording inside the game, every frame):
  - The engine moves the body after the mod's work of a frame and works out the pose after that. A place turned into the body's axes before is off by what the body moves in one frame: 30 to 70 cm when a scene takes its player through the door. The
    mod now does it in the hook on the pose, with the body's place of that moment.
  - A scene puts its player at the door in one step, up to 2.4 m, and hangs the hands on the thing one frame later. The place comes with the engine's states, shown 50 ms late but from the state before on, the hands with a message of the mod, and both games
    work in frames: the hands were there 3 frames before the body began to slide, or 3 frames after. Too late, it slid along by up to 1.4 m and went back. `place_hook` now keeps the copy where it was for 100 ms after such a step (`is_put`: level, more than
    0.4 m between two states, faster than 12 m/s), and the pose holds the body still from the first frame with hands on, before from the second.
  - The hand that lets go keeps its last place. After the scene a gesture of the gun's hands follows, whose places count from the neck, and the old place, which counts from the body's feet, was read like that: the arm went straight up for 0.2 s.
    Each arm now carries what its places count from.
  - A foot stepped only when the other one stood, 0.3 s for each step, and the one left behind pulled the hips down by up to 0.4 m. A step is now the faster the longer it is, and both feet may be off the floor.
  - A scene's hands are drawn for about 0.1 s before the script hangs them on the thing, and after it takes them off, and are not where they belong then. The other game had them half way there when the right place came: a step of 15 cm. They are told now
    when they hang on something, or after 0.2 s if they never do.
  - The engine's graph has nothing to blend a player's jump and fall from: it drops the nodes of the old motion and starts the new ones at the same moment. At a jump the head goes from 1.61 to 1.86 m in one frame, and a scene that throws its player through a
    door counts as a fall: hands 22 cm at its start and 28 at its end. `limbs::glide` lets the body go over from what was shown last, in 0.15 s, where head or hands come more than 14 or 22 cm (at 60 frames a second) from where their speed takes them. Walking,
    running, crouching, shooting and reloading stay below 13, a gun change moves the hands by up to 19.
  - `metal_door_3` (2504 of `l21_nazi_outpost`) and `metal_door_6` (290E of `l09_dead_city_1`): the head jumped by 30 and 42 cm and ducked to 1.26 m, now it goes at most 11 cm in a frame, evenly, and never below 1.47 m.
- **Scenes that lead only the view** (verified in `l14_cursed` with either player, on film and from the bones): 34 of the 332 scripts with first-person hands hang them on nothing. The camera hangs on a thing (`attach camera`, see "Scenes" in 7.15), and hands, thing
  and what they pick up play the same motion. Told from the body's neck, the hands did not fit: the body stood in the pose of its gun beside the bomb (script 2200) while its player's eyes were 1 m ahead of it and 0.7 m lower, and the bomb flew to where the hands should be. The
  mod counts them from what the camera hangs on now, and the body goes there as at a door: its head is 13 to 15 cm from its player's eyes in the middle, before 80.
- The body goes to the hands only if their neck is at their player's eyes (1.5 m) and within 10 m of the body's place. Script 6C01, which lays the bomb down, puts its player 4.7 m away and 1.1 m lower at once and leaves the eyes at the bomb for 6 s. Where the neck is higher or lower than a
  body that stands or crouches can have it, body and feet are on that other floor. (6C01 starts with a zone, so both players are in it and nobody sees it from outside.)
- Checked with either player as the one who does it. On film: metal door 2602, switches FA01 and FA03, wheel 6E00 and switchboard FC00 of `l00_intro`. From the bones: 6E00 2 cm off on average, the fastest hand turns at 620 degrees a second
  against 579 in first person, the forearm rolls from 131 to 83 and from 64 to 62 degrees to either side; FC00 0.4 cm; 2602 6 and 4 cm (an arm cannot reach all of it), the neck 22 cm from its player's in the middle and 43 at most, against 35 and 147 before; wheel 7011 of `l05_lost_tunnel` 3 cm. Changing the filter, the watch, lighter and map, the charger: 0 to 8 cm. A wheel over a line with
  35 +- 25 ms each way and 4 % loss: 4 cm.
- What is in the hands: things from the pockets hang on the other player's body unseen. The charger (class 0xB0EDB8) is shown on the bone of the right hand while its
  player pumps, where the first-person hands have `bone_hand_right` (4.6, 4.4 and 4.8 cm from the hand, turned by 35 degrees). Map (0xAF0178) and lighter (0xAF5610) have
  no model but the first-person one. The filter stays unseen on purpose: the last one is gone in the middle of the change, and what hangs on a bone then never leaves the
  inventory (2.2).
- The state byte of the inventory (3.2) tells the other game that a medkit (slot 7) or the knife (11) is in hand, and the gun goes on the back meanwhile. For the charger
  (12) it does so only for 0.4 s at the start and at the end, in between it names the gun. The hook on 0x25DB20 makes that "nothing in hand" as long as the charger is out.
- The charger comes out only if the battery (+0x480 of the own charger) is not full. If the partner gets a new body, a copy of the host's, while the host pumps, the copy's
  charger goes into the pocket and works (checked twice).
- Not checked: the goggles, pumping up a gun, the hands in shops. The case 191A of `l05` has no movement of the hands in the game itself.

### 7.15 Zones of the story, and who sets them off (verified unless marked)
- `triggers/zone/player` (vtable RVA 0xBBB090) is how a level learns that the player has come: "Enter" +0x20, "Leave" +0x70, its zones +0x98, the input "check" +0xC8, the player it
  waits for +0xD8 (nobody named: the level's own one, RVA 0x4A3BEC). +0x60 state (0 off, 1 on). +0x61: it also hears of those who are inside already. A script that switches it on (RVA 0x732E20)
  sets it for just that moment, so whoever stands there is heard at once. A trigger that is on since its script began or was loaded has it at 0: they have to leave and come again. +0x90 how
  many times it may still fire: -1 always, 0 never, and it counts down inside the question below, so a trigger that fires once already reads 0 there. A zone to which nobody has listened yet finds a
  body only once it moves.
- Read from the 27 running levels: 3349 of these triggers. With a "Leave" pin 604 fire always, 11 once, 2 twice; without one 881 always, 1848 once, 3 never.
- "Left" asks the same question as "entered", even where no pin waits for it, so it counts too. While a way out waits for the second player, nobody may ask: whoever stepped into the exit of `l24_alley` and out
  again had used it up, and the level had no end any more (seen and fixed 2026-12-28). A body that jumps into a zone comes, goes and comes within two pictures.
- Its functions: slots +0x30 begin to wait (RVA 0x732600), +0x38 stop (0x732580), +0x178 switch on (0x733040), +0x180 switch off (0x732F70), +0x190 "is it the player" (0x407874), +0x198 whom it
  waits for (0x407914); the input "check" is RVA 0x732310. A zone tells its listeners (+0x268, count +0x272) when a body comes (0x49C1EC) or goes (0x49C724); who is inside is at +0x278 (count +0x282).
- The mod follows what a trigger sets off: through logic, signals and the ends of actions, nine steps, not through triggers that are only switched on, nor through a gate that gets shut: "lock" of a locker
  (RVA 0x49C750; "unlock" 0x49CDD8, "in" 0x49C65C), "1-" to "3-" of an "and" of two or three (vtable RVA 0xBD4A58, inputs from +0x40 on: 1+, 2+, 1-, 2-; 0xBD50D8: 1+ to 3+, 1- to 3-; what is set at
  +0xC0, a shut one can only lead to "else"). The last scenes of `l03_chase`, `l09_dead_city_1` and `l36_ostankino` shut a deadly gate elsewhere when they begin. Where somebody may die or be hurt some time later the zone stays
  the host's, and so does a zone that switches such a one on at once: in `l36_ostankino` the radio room (2B00) makes the shaft below it (FB15) deadly, and its ladder leads through there. Everything
  else hears whichever player comes first. One visit of each player makes one event: first in, last out. Where nothing waits for "Leave" the other one may be a minute behind.
- **Where whoever walks in is dead** (a straight way of at most five steps from "Enter" to one of the deadly signals of 7.9 or to `death_from_ghost`: the ghosts of `l12_ghosts` and
  `l19_defence`, the railcar of `l16_frontline`, the shaft and the edges of `l36_ostankino`), each player counts. The death scene runs in both games and both go back to the checkpoint. Not the
  partner who was inside already when it turned deadly.
- **Blows of the story at the player** (`actions/entity/hit`: lightning, closing gates, burning places, falling rocks, claws, forbidden ground) are for whoever stands in the zone, or for whoever has
  just walked in where nothing waits for "Leave". Whoever has left it within the last second is still meant when nobody is inside: in single player the blow finds the player anywhere. The shake, the picture and the push that come with a blow go to the same one. A push by `actions/entity/move` (the ghost 260 of `l14_cursed` throws
  whoever walks into it 2.4 m back) runs in that player's own game, which decides where they stand. A blow has a `target` and an `initiator`: of 1942 in the level scripts 242 are at the player, and 287
  are dealt by the player (to monsters that reach for them). The mod took those for blows at the player as well, and four zones of `l32_cave` (908, C115: the spiders go home) heard the host only.
- **The two demons at the lift of `l36_ostankino`** (207, 16A) strike by script: a zone on each arm and on the body, a mark in the motion (`12_r_kill`, `12_b_push`), one gate for both. 207 never holds the
  player, so it is a monster's script like others. 16A does once: its jump knocks whoever is in the way back into the lift (hit 207, camera on a dummy 216, `entity/move` 217, legs at 0.001 of their speed 218,
  freed by 219 and 247). View, legs and move go to whoever the blow hit. Checked: each alone and both under the arm, and the partner in the way of the jump. It lands before the lift only if somebody stands on
  the platform outside (zone C12F). A zone that a monster carries finds a body at once if that body moves, a standing one 1.7 s later, in either game.
- The lightning of `l12_ghosts` (480C, 8206, 604) strikes whoever moves or shoots while it is over them: a zone, a `velocity` (limit 2 m/s) and an `is fire` trigger behind one gate, switched on by a
  signal of the scene. With two in there it strikes the one who moved or shot. Who stands still, creeps or is outside is left alone.
- **Each player's own places**: where "Enter" and "Leave" lead to nothing but light, colours, drops on the visor, a shake, slow steps, the gun put away or a sound at the player, each game does it for
  its own player (19 zones in `l05`, `l09`, `l14`, `l17`, `l19`, `l22`, `l24`, `l33`). Before, the slow climbs of `l22_black` (F300, F501, F600) slowed both, and `l19_defence` 3801 put both guns away.
- Checked with the partner alone, the host alone, and one inside while the other one is outside: `l12` 4811 (steps, shots, standing still), 3F12, F40B; `l14` 800, 3A00, 1F00; `l15` 810A, 8201; `l16` FC3C;
  `l19` FEBB, 2CE; the rocks of `l24`; the steam of `l05` 811; own places in `l14`, `l19`, `l22`, `l24`. The last scenes of `l03` (6E00), `l09` (6D9) and `l36` (75D) and the way home of the
  spiders in `l32` (908) begin for the partner alone, with the same camera in both games, and the levels go on. Derived only: `l00_intro` 215E and 398, the abysses of `l36` apart from the shaft, its blows apart from the demon 16A.
- Who is ahead in the story decides who is brought to whom when more than 60 m lie between them, and where a checkpoint puts both. Only the host knows it: whoever last set off a trigger that can
  fire only once, at a place where the other one has not been since that trigger waits. For that the host keeps a point every 5 m of both ways. Without the second condition the one who
  comes after set off old weather and sound zones, and in `l24_alley` the players changed places (each game decided for itself then).
- Checked with the partner alone in front, zone by zone: `l16_frontline` and `l24_alley`. People speak, enemies wake, checkpoints are written at the partner's place, the host is brought along, and after a
  death both stand where the partner was. While that one hangs on a ladder, falls or sits somewhere, a checkpoint is written at the host's place (ladder 303 of `l19_defence`).
- **The way out** (signal `nextlevel`, 14 triggers in the 27 levels) waits until both are within 10 m or in the zone, 20 s at most by the game's clock, which stands still while somebody has the menu open. Whoever walks on beyond it ends the
  wait at once: there may be no floor. Several triggers can wait in one place: at the end of `l22_black` (50E, zone 535) one leads to the next level and one to the wall behind the gate, and both are told. (With only one of them told the level still ended: the wall's rule puts the second player into that very zone, and that one's own step then fires the other trigger.)
- **A lift or a train** is a zone that leads to `platform_attach` without a delay (6 in `l32_cave`, 8 in `l33_d6`), or one that switches such zones on: the last train of `l33` (4027) asks who is in which wagon when its doors shut. It waits
  until both are in such a zone of its script (the last train of `l32` has one in each wagon) or ride it already; 10 m away the doors shut in front of them. After 20 s the script is told that "the player" is in. That is not yet the start: the
  lifts of `l33` also wait for Miller. When it really leaves (`platform_attach`), the host brings whoever is not in it to the other one, to the very spot: a step behind them is outside the door. Whoever gets out again takes it back,
  and it waits for them anew. Out means in none of these zones and not on the platform, so whoever goes on to another wagon is still in, and it holds for zones without a "Leave" too (`l32_cave` 3A5: the wagons are 16 m long, and
  somebody who walks through one is still in it). Once it has left, its zone waits for nobody any more: that of 51C (55E) rides along with the lift 12C and stays on, and 52A uses the same zone for the way from floor 2 to 3.
- The partner has to hear of being brought before they hear of the platform, so the host decides that first and tells its scripts' action after it. `platform_attach` takes a body along from wherever it stands, and outside of the lift it
  falls for ever. The body becomes the platform's child only in the next frame (derived: RVA 0x3910C0 queues 0x3924C0 for that). A jump to the lift in the same frame is applied twice and ends beside it, and one frame later the player no
  longer counts as free to go. The other way round goes well only while no packet between the two messages gets lost: in one run over a bad line the partner fell to their death. Verified with a build that carries both out in the order of
  their arrival: 1.6 km deep before, 0.02 m from the host now.
- Only `l18_depot` puts its player on the vehicle itself: `actions/entity/move[M]` (46D, 51), whose "finish" opens `platform_attach` 50 ms later. The move goes to both games, so nobody has to be brought: in the second after such a move the
  host brings nobody. Its copy of the partner still stands at the old place at that moment, 24 m away, and so does the copy of the host in the partner's game. The first version of this rule brought the partner back to that place, and they
  fell out of the world, 770 m deep after 10 s. That took a partner who already waits in the new level when the script runs. The script moves the players 0.1 s after the level's start, the host's wait for the partner begins about then as well,
  and a few milliseconds decide which comes first. In the other order the script is through before the partner is there, and nothing goes wrong. Verified with the change of level from `l17_trolley_combat`, only in the order that counts: the
  build before fell in 3 of 4 runs (not with the host held at 20 frames a second: its copy had arrived by then), with this one the partner stood on the trolley C26 beside the host in 4 of 4. `l33_d6` (521, wagon 202) and `l21_nazi_outpost` (312) begin as closely; both go well in that order (one run each, the host held
  at 20 frames a second).
- Checked with the lift B508 of `l33_d6`: the other one comes after 5 s, never comes, waits 7 m away; whoever is in it alone steps out; one of two steps out and comes back; one is in it long before Miller, and the other one is left alone
  until it goes. The lift 12C of `l33_d6` over both of its rides, with one player who gets out first on floor 2. The train of `l32_cave` (300C, 300E), at the place where `move_train` puts it, with one player who walks through the wagon, gets
  out and in again; and the last one of `l33_d6`. A platform that a script attaches later, after a `logic/delay`, waits for nobody: when the wagon of `l05_lost_tunnel` falls (2CD), whoever is not on it yet is put on it (checked with the
  partner on it and the host 12 m before it). Two who stand 12 m apart in that wagon both stay where they are: its zone is 22 m long, and only the distance from its middle counted before. It falls from 3.4 s to 8.1 s
  after they were put on it, and who is still in its zone then dies, as alone. `platform_detach` runs in both games as soon as the first of the two reaches the way off; the other one still gets out: both got off when
  they ran through it 1.5, 2.5 and 3 s apart, either of them in front.
- **A wall** (`actions/player/restrictor obstacle`, vtable RVA 0xBA7F70, on 0x3F39CC, off 0x3F3A80) is a restrictor with bit 16 set at +0x200. RVA 0x7605F0 then empties its list of bodies (vtbl+0xD70 =
  0x740EB0) and makes its PhysX trigger a solid shape (part +0x110, vtbl+0x110 = 0x7655A0): group 10 instead of 5. The bit is part of a save. In the table at RVA 0xF577E0 (18 by 18 bytes) group 10
  meets group 6 only. It stops the player of that game: the other player's copy walks through it (`l24_alley` AE6, closed for the host, open for the partner; the host sees them pass).
- So a wall that closes behind a zone stays open in the game of whoever has not come into that zone yet, and a checkpoint written meanwhile holds it open. If the partner leaves the game, it still
  waits for the host. Checked: `l08_market` 491 (also with the partner gone), `l19_defence` 5A02, `l24_alley` AE6.
- Not every wall closes at once with its zone. The hospital door of `l01_hunter` (wall 221C, zone E067, script C106) waits until its guard has walked back: two people lost each other there, with the host outside and the way shut. The mod
  now follows the script from each zone that somebody has entered to the wall, through logic, the ends of motions and signals, takes the zone entered last, and asks who of the two has been in it. Checked in both orders at C106 and at BC0B.
  Read from the files, all 27 levels: 251 closings, 26 at once with a zone, 20 later, 205 with no zone in their own script, 5 of those behind a signal (`l14`, `l15`, `l16`, `l32`, `l33`).
- Not every closed wall stops a player, in single player as well: AE6 does from both sides, 550F, 574, 4E6 and B24 of the same level do not. Why is unknown.
- **Scenes**: `actions/player/attach camera` (vtable RVA 0xBA6708, on 0x3F1D60, off 0x3F1F94; the player +0x68, what the camera hangs on +0xC0) moves the view and not the body. Whoever is much farther from it than
  the other one is taken there first; else their body would stand in the old place when the scene ends.
- The camera of a player: `*(player+0x640)` has six of them at +0x38, the active one's number at +0x68, the script block that hung it up at +0x98. `actions/player/lock camera` (the player's vtbl+0xC40,
  RVA 0x271830; off +0xC48, 0x2719A0) makes number 5 the active one (0x393EB0), `attach camera` hangs whichever is active on a bone: owner +0xF0 (a link), bone +0xF8. Whom the view is locked on:
  player+0xF78. A save keeps all that but not the block, so after a death back into a scene the host was in it again and the partner stood beside it. The mod finds the blocks by those two links and gives
  them to whoever joins (checked in `l16_frontline` and `l36_ostankino`).
- **Guides**: a person who leads the player (`actions/ai/lead`, 7 in the story scripts: Bourbon, Khan, Miller) has a task (vtable RVA 0xB92638, each frame 0x4D3120) with a link to who follows at +0x58, the goal at +0x68,
  the distance from which that one counts as left behind at +0xA4 (9.1 m for Bourbon in `l05_lost_tunnel`) and the script block at +0xF8. The link now goes to whoever is nearer, and back to the host once the partner has left the game. Checked with the partner alone behind
  them: Bourbon (`l05`), Khan (`l12`); he went on with the host when the partner left halfway. What the distance changes is unknown (bits of +0x9FC of the body): Bourbon walked on for 100 m with nobody behind him. `actions/ai/follow` (Khan in `l14`, a train in `l15`) stays
  the host's.

## 8. Movement, collision and input

### 8.1 Walking (derived, checked against memory)
RVA 0x1E1850 per frame: wanted directions at +0x134C, filtered by 0x276C10 into +0x1348 (an item in the hands can forbid
walking), then the displacement (0x276F00) and the capsule's move (0x79FAB0). Speed factors on the player: walk +0x16CC, run
+0x16D0, sprint +0x16D4, crouch +0x16D8, jump +0x16DC; a script can set them to 0 for a scene. Crouched = bit 0x10 of +0x1348
(verified); what the other player sees of it at ease is in 7.3. The eyes are 1.80 m above the feet, 1.26 m crouched, before camera tracks (3.6). The view is made from `*(player+0x640)`: place +0, direction +0x10, up +0x20,
written every frame by 0x1E2250 (verified). player+0x1238, which looked like the eyes, was 0 for the host's own player.

### 8.2 The capsule
- Capsule = `*(*(entity+0x4F8)+8)`: flags +0x98, PhysX controller +0xC8, centre +0xE0, height +0x11C.
- Verified: with the MP flag set, RVA 0x79C810 sweeps our own capsule against every other body. Inside another one every
  step is blocked, and two players who leave a shared seat stand on the same spot. The mod makes it an empty function.
- Derived: the normal filter (RVA 0x7A2B40, then the player's vtbl+0x600 and +0x318) lets bodies of the same team pass and
  treats NPCs as in single player. Both players are team 2.
- Is there a floor at a place (verified)? The physics world is at RVA 0xFBD8A0, its PhysX 3.3.1 scene at +0xF8. Virtual functions of the scene: +0x2B0 `raycast`, +0x2B8 `sweep`, +0x2C0 `overlap`, +0x308 and +0x310 lock and
  unlock for reading, +0x318 and +0x320 for writing. The engine leaves the filter of a query to the shapes: what a shape answers to `getQueryFilterData` (its vtbl+0x98) has the collision group in the low bits of the first word (0x80 is
  set for zones, 0x85, and closed walls, 0x8A). Which groups meet is the table at RVA 0xF577E0 (18 by 18 bytes): a player (6) meets 0, 1, 2, 7, 10, 11, 15 and 16, and passes the volumes of zones (5). A ray that begins inside a wall's volume
  hits it at distance 0, so the mod leaves out walls as well. From 1 m above to 2 m below a place such a ray says whether a player who is put there stands or falls: 134 places in `l21_nazi_outpost`, 28 in `l09_dead_city_1`.

### 8.3 Input (verified)
- The object at RVA 0xFBD7B0 has one byte per key at +0x4AC and a stack of receivers at +0x5D0 (count +0x5DA). The top
  one gets everything.
- `@pad` fakes pad 0 through `XInputGetState`. Mouse and keyboard are DirectInput and need the focus.
- Keys become actions with a number: 1 to 4 walk, 0xB jump, 0xC crouch (while held), 0xD crouch (switch), 0xE and 0xF sprint,
  0x18 to 0x1C weapons, 0x1D fire, 0x1E aim, 0x1F reload, 0x21 watch, 0x22 torch, 0x23 use, 0x29 map, 0x2A mask, 0x2B goggles, 0x2C medkit, 0x34 knife,
  0x35 filter, 0x37 dynamite, 0x42 lighter, 0x4B pump, 0x4C charger (table with the names at RVA 0xF2D000). The player's handler is 0x273CA0 for a press and
  0x274780 for holding and letting go; from there they go to vtbl+0x48 of the own inventory (0x4E5B00).
- When its window loses the focus (window procedure RVA 0x753890, then 0x7536E0), the game lets go of the mouse, shows the cursor and calls vtbl+0x38 of the object at RVA
  0xFBD7A8 (0x206460). That pauses with RVA 0x676CF0: the game clock stops and the menu opens. The way back is vtbl+0x30 (0x206420). Byte RVA 0xFBDF54: the window is
  active, 0xFBDF55: the game runs in a window.
- In a session the clock must go on, because the engine's timer for sending needs it. `keep_active` takes out 0x676CF0 there and nothing else; who plays alone keeps the pause. Before, the mod hid the loss of
  the focus from the game (messages swallowed, `GetForegroundWindow` answered): after Alt-Tab the game did not get the mouse back.
- DirectInput (mouse input+0x638, read by 0x9496D0, keyboard +0x630) takes the mouse's movements but does not hold the cursor. The hidden cursor could leave the window,
  and a shot was a click into the window beside it. The mod holds it with `ClipCursor` as long as the game's window is in front.
- The game draws its own text (menus, hints, numbers of the ammo, digits of the watch) only while its window is in front. In the window behind it is missing, and comes back with the focus.
- Alt alone opened the window's own menu (SC_KEYMENU), and the game stood still until that was closed. The mod drops this message.
- Checked in both games, in a window and in full screen: away and back with Alt-Tab and with clicks, several times; the view turns, keys and clicks arrive, the clock goes on.
- **Hotkeys.** RVA 0x6629A0 is a keyboard hook for all of Windows (put in by 0x664CF0, handle at RVA 0xFBD710). While the game is in front in full screen it swallows every key: Alt+Tab, Alt+Enter, the volume keys, the talk key of a voice
  chat. In a window it lets them through, which is why some players never saw that. The mod takes it out. That was half of it: the keyboard is opened with cooperative level 0x16, and in it is `DISCL_NOWINKEY`. With that flag no hotkey of
  any other program arrives while the game is in front, in a window either (verified with F24 as the hotkey of another program: swallowed twice, there without the flag). The mod opens it with foreground and non-exclusive only. The
  Windows key opens the start menu again, which that flag was for.

### 8.4 Ladders (verified on `l19_defence`)
Class vtable RVA 0xA77F30, names `ladder_*`, in `l16`, `l19`, `l21`, `l32`, `l33` and `l36`. Each game lets its own body climb (player+0x1298 =
the ladder), the other one sees the copy go up about 0.3 s later. Host and partner both climbed 3.7 m and got off at the top.
- 0x140273110 sets that link and 0x1402732C0 clears it; ladder+0x210 is who climbs. The gun is put away meanwhile (not if byte ladder+0x263 is set).
- To take a player off: a number other than 0 in the byte ladder+0x25E. The ladder then lets go in its next frame (0x140364080), as when a script switches it off (0x1403638A0, which writes 5).
  Clearing the link alone leaves the player hanging in the air, because the capsule still belongs to the ladder.
- The climber stands 0.5 m before the ladder's origin, on its -z side, and looks along its +z, into the wall. 3.5 m take about a second.
- The game has no motion for a climbing body: the copy went up with its arms down. Message 28 names the ladder 10 times a second, and the mod gives the body a pose
  (`climb` in `src/limbs.h`): it faces the wall, hands and feet hold the wall and go up 0.9 m at a time, left hand with right foot. Where they are follows from the height
  alone, so going down and standing still come by themselves. Checked on film with either player on ladder 303, not with both on one ladder.

### 8.5 The window, full screen and the mouse (verified unless marked)
All of this is the game alone, without a session as well. `src/display.cpp` holds what the mod does about it.
- Settings are bits at RVA 0xF3E4F0: 4 `r_fullscreen`, 0x10 `r_vsync`, 0x200 the mouse upside down. The wanted size is at RVA 0xFD6D40 (two i32). Start (0x665540): defaults, `user.cfg`, the window (0x6C0068), DirectInput (0x665DD8 calls
  `DirectInput8Create`, which is where the mod sits, on the main thread and before the first picture), sound, renderer, `user.cfg` once more with a `r_reset`.
- The window: record at RVA 0xFBDF30, inner size +0 and +4, output size +8 and +0xC, shape of the picture +0x1C, of a pixel +0x20, active +0x24, in a window +0x25, style +0x28, its rectangles +0x34 and +0x44, HWND +0x58. RVA 0x6BFCD4
  (record, width, height) makes it fit a new swap chain. It gives every window a frame and shrinks it until frame and taskbar fit beside it: 2560 x 1440 on a screen of that size became 2544 x 1353, and the picture was scaled to that.
- The engine reads `r_fullscreen` only when it starts. 0xEF710 takes over the settings at a reset, 0x827B10 picks size and refresh rate, 0x828310 lets go of the old swap chain and makes the new one (pointer at RVA 0xF4C760, DXGI factory
  and output at device+0x348 and +0x360). The mod changes byte 0xFBDF55 right before 0xEF710, so full screen, borderless and a window can be switched while the game runs, in a session as well.
- The game's options have neither full screen nor the field of view, only `user.cfg` has. `r_base_fov` (float at RVA 0xF3E4EC, at most 90) is the angle up and down: 50.6 is 80 degrees from side to side at 16:9. It counts at once. The
  first-person arms are drawn with the same angle and end at the elbow: with 90 and more the open sleeve shows while a revolver is aimed, a rifle is fine at 110.
- With vertical sync on, the engine asks for 60 Hz in full screen, whatever the screen can do. The mod asks for the rate of the desktop.
- In full screen the shape of the picture is that of the widest mode which the screen lists (0x835910 sorts them and keeps it at 0xFBDF48, 0x6BFCD4 takes it), not that of the mode in use. A 3440 x 1440 screen that also accepts 3840 x 2160
  would get a picture for 16:9, stretched to its width (the code is read, not seen on such a screen). In a window and borderless it is width by height.
- **Alt+Enter**: DXGI has a handler of its own that sees the key before the window does. It turned the swap chain to full screen behind the engine's back, and the engine crashed at 0x827EAC when it let go of a chain that is in full screen
  (null + 0x330). `DXGI_MWA_NO_ALT_ENTER` alone does not stop that handler, `DXGI_MWA_NO_WINDOW_CHANGES` together with it does. The mod handles the key itself, and turns full screen off before a chain goes.
- **Alt+Tab in full screen** costs 1.6 to 3.5 s every time, because swap chain and all render targets are made anew (from a player's log). Borderless has none of that. Coming back, the engine hears that it is active while its window is still
  at -32000, -32000, and goes to full screen at once: DXGI then took the leftmost screen instead of the one before. The mod puts the window in its place first.
- A minimized window has an inside of 0 x 0, and a picture of that size crashes the engine: the mod brings the window back before a reset.
- For the names of the keys the engine loads the US keyboard layout (RVA 0x94A710) and never gives it back. Windows then lists it beside the player's own, and Alt+Shift or Win+Space switches to it, after the game as well. The mod
  unloads it when the game quits, unless it stands in the player's own list (`HKCU\Keyboard Layout\Preload`). Verified: with only the Hungarian layout in that list, Windows had `040E040E 04090409` loaded while a game ran, and `040E040E` alone after it quit.
- **The mouse** comes from DirectInput, so Windows' pointer speed and acceleration never counted. 0x9496D0 reads at most 256 changes per frame, and the buffer holds 256: a mouse that reports 8000 times a second lost movement at 60 frames per
  second. 0x275010 (receiver = player+0xE20, x, y, wheel) turns the view. It does 90 % of a movement at once and keeps the rest for the next frame (`mouse_inertion` 0.9 at RVA 0xF2EB90, per player +0x1714 and +0x1718), and above
  `sens_border` (0.5, the middle of the slider) it blends in a curve (`mouse_curve_num` at RVA 0xF2EF20; 4 = none).
- With RAW MOUSE the mod reads on until the buffer is empty (8192 changes), keeps nothing back and sets the curve to 4 for the call. Measured with real input: sensitivity 0.4 turns the view by 50.93 degrees for 1000 counts at every speed, also
  at 8000 reports a second; 0.7 by 155.97, where the game alone gave 148 to 379 depending on the speed. Drunk or hurt the player has another `mouse_inertion`, and that one stays.
- Checked with real keys and one game, on two screens: window, borderless, full screen (144 Hz) and back, away and back with Alt+Tab in each, Alt+Enter from each, the start in full screen, another program's hotkey in each. With two games and a
  running session: Alt+Enter in either. Not checked: a screen with HDR, one wider than 16:9, more than one graphics card, Windows 10.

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
- The same class has a table from slot to item at inv+0x38, valid while the u32 at inv+0xE8 is 1 (RVA 0x4F97C0 fills it).
  Whoever changes item+0xAA has to set inv+0xE8 to 0.
- A player has one item of each kind, and how many it stands for depends on its class:

  | class (vtable RVA) | where |
  |---|---|
  | ammunition, money 0xA66500 | u16 +0x4F4 |
  | grenades, dynamite 0xADD7C0, sticky dynamite 0xAE0558, throwing knives 0xAED058 | u32 +0xB2C |
  | medkits 0xB09950 | one bit each in bits 0 to 4 of +0x478, so 5 at most; +0x448 is only the number in the level file |
  | filters 0xB0BFA0, gas mask 0xAFAA90 | seconds, float: +0x680; +0x44C of +0x454 |
  | arrows 0xA67B78, claymores 0xAE66E0 | u32 +0x5BC; +0x74C |
  | guns | rounds with the one in the chamber: vtbl+0x1358(1, 0), set with +0x1350(n, 1), then +0x10E0 and +0x10D8 with the number shown |

- Each game counts what its own player carries and tells the other one when it changes (message 19). Before, the copies drifted, and a
  new body was made from them. The number of medkits is not in what the engine writes when it copies one.
- How much more a player can carry is RVA 0x25CAB0 (inventory vtbl+0x118 of both classes): the limit minus what is carried, by slot (vtbl+0xB8) or kind of
  ammunition (vtbl+0xF8). The limits are in the record of the difficulty: `*(level+0x2A500)` + 0x178 each, ammunition by kind at +0x98, slots from +0xA8 on (medkits
  +0xC0, filters +0xC4), -1 for no limit. The network class (3.2) answered 0 to both questions, so the other game always saw room. A full player who used
  a box of ammunition got nothing in its own game and the box vanished in the other one, then in both. Now the mod counts what the body carries.
- May this player have this thing? One function answers that for the prompt, for what a box offers (0x21F2E0, 0x2208B0), for the use key and, on the host, before a use is
  queued (0x6ACB70): entity vtbl+0x220 = item vtbl+0x88 (thing, player, hint, &full, anyway, _). Each sort of thing asks its own questions first, and all end in RVA
  0x246FF0; only claymores have a copy of it, 0x3505E0. "Full" shows the picture of the thing without a key. The answer is no for a thing at rest (flag 0x20), for one
  that is not useful yet (item+0xAD, 9.7), and for a player who is held by something (a scene, a seat) unless `anyway` is set.
- item+0xB2 = the thing may be taken out of what it is in: 1 in boxes and pockets, 0 for loose things (bit 6 in the level file, 0x243780).
- The throwable that the key throws is the byte at inventory+0x8A8, an item slot: 0 throwing knife, 3 dynamite, 9 sticky, 13 incendiary, 22 none
  (getter vtbl+0x98, setter +0x90). The key goes through 0x273CA0, 0x274780 and 0x4E86C0 to the request byte inventory+0x6CB.
- The story saves that byte as `_fast_slot`, and a new inventory starts with 22 (0x4E1AA0). Half a second after something was taken the engine picks the first
  throwable there is (inventory vtbl+0x238 = RVA 0x4EA410). The partner's new body gets its things another way, so after a respawn or a new connection it had
  three knives and a key that did nothing. The mod gives it the last choice back, or lets the engine pick.
- A throw is a network event (0x6AC43A) that calls the weapon's vtbl+0x2D0 in both games: knife 0x2E86D0, dynamite and sticky bomb 0x348FA0, claymore 0x34FA10.
  Both ask for the thrower's first-person hands, which only a game's own player has (3.2): the other player's knife was a crash (11).
- What flies is the thing from the pocket itself. The host makes the next one for the pocket from it, and for a knife only the thrower's game then sets the number of
  the flying one to 1: whoever picked up the partner's last knife got a thing that counts 0. Now both games set it, half a second later. For dynamite
  both do anyway (derived).
- Checked with knives and dynamite thrown by either player and sticky bombs thrown by the partner: they end in the same spot in both games, dynamite and sticky
  bombs go off within 0.1 s of each other, about 3 s after the throw, and the number left is the same, also after a respawn, a new connection, a
  checkpoint and in the next level. Not checked: sticky bombs thrown by the host.
- Item vtbl+0xD0 draws, +0xE8 holsters, +0x240 hides. An item that is holstered but not hidden stays in the view, lit like a
  world object. The item in hand is inventory vtbl+0x68, the ammo of a type vtbl+0xD0.
- In the game: tapping E on a loose gun takes its ammo, holding E for 1.5 s takes the gun, into a free slot or in place of
  the one in hand.
- The rounds in the magazine are the u32 at entity+0x448. The damage of a shot does not depend on it.
- How a body holds its gun is the animation parameter `player_weapon` (7.3), set from the gun's type (gun vtbl+0x260: rifle 0,
  revolver 1, other 2) by RVA 0x27DD80 and 0x27DFC0. Each type has two values, 3 apart, that alternate so that the draw motion
  plays again: 0 and 3 are the same stance. Both games agree.
- A carried gun is placed by RVA 0x245410 (gun+0x430, out: matrix), only while its +0x120 is FFFF: the body's point times the inverse of the gun's `loc_npc_act`.
  The names of the points are in the gun's settings (*(gun+0x440)): in hand +0x78 (`loc_wpn_rifle` for all guns looked at), put away +0x80, +0x88 and +0x90. Which one:
  body vtbl+0xA70 (body, gun), 0 = in hand (derived). Bones are at skeleton+0x50, 0x90 bytes each; the points follow at skeleton+0x58, 0x40 bytes each.
- An entity's place comes from its vtbl+0xF8 (_, 0, out = entity+0xC0); for a gun that ends in 0x245410. RVA 0x6D2300 asks it of everything that hangs on a body, under a
  lock that holds the thread's id (entity+0xA8): the threads that work out poses come through here too, so a hook must not search the entity table (derived).
- `loc_wpn_rifle` is part of the motions. For a revolver (class 0xAD2B98) it is 0.19 m from the right hand while the player crouches, in the fingers, and 0.33 m while
  the player stands: the gun floated 14 cm in front of the hand. The mod gives the other player's revolver the first place in every pose. Verified in a picture for
  a standing partner. While the partner walks, aims, shoots and reloads only the distance was measured. Not looked at: the revolver's variants with a stock.
- Judge held weapons from full-size, brightened frames. In small thumbnails of dark scenes a held revolver looks like empty
  hands.

### 9.2 Deathmatch rules (verified unless marked)
With the MP flag on the engine plays deathmatch: 248 instructions in 223 functions read the flag (byte RVA 0xFBDF2A). All were looked at. The mod lets single
ones read a byte that is always 0 (`story_rules` has the list), so that these follow the story again:
- A player's own inventory gave each type of gun a fixed slot, threw out what was in it, and could not draw a third gun.
- The network class (take = RVA 0x25C410) throws out an item when another one comes with the same slot (0x25C571). The
  partner's body kept one gun and one of 12 kinds of ammo.
- What a player drops was deleted after 10 s (RVA 0x748B60).
- A player who died threw out the one or two best guns (RVA 0x1E2CB0, for players only; which are best: table at 0xB2CE20), so the partner came back without them.
  Soldiers do that in the story too (0x262B70). The mod takes the function out.
- An empty filter chokes (0x329301, 0x329379).
- The weapon wheel shows the player's guns (0x528DA8, 0x528EA2).
- Things in shops cost their `cost` and not their `mp_cost`, which is 0 everywhere (RVA 0x20D3A0, check at 0x20D4DA).
- A shop can be left: in MP mode the event for it names no player (0x40A4F0).
- The first throwable a player picks up becomes the one the key throws (0x4E969E). Without it neither player could throw what it
  had found.
- A tap of the use key on a gun took it at once if its slot was free (0x28D045). In the story a tap takes the rounds, and holding the key takes the gun. The
  prompt said "replace" also with a free slot (0x2AB938).
- A gun that was picked up brought its spare rounds along (entity+0x458, two or three magazines; 0x2A88D1). In the story they are gone.
- The magazine of a gun whose owner died is entity+0x450, set in the level's data (-1: what was in it). Who takes such a gun finds a share of that: 0.90, 0.34, 0.20
  and 0.20 on the difficulties 0 to 3 (0x2AAF55, record +0x0C). In co-op it was all of it.
  Checked with two loose guns of `l16_frontline` (E37, E00E): a tap and then holding, or only holding, gives the host, the partner and a player alone the same rounds
  in the magazine and in the pocket. A dead soldier's AK in `l21_nazi_outpost` (3304) had 29 rounds for the finder, now 9.
- The gun that the host laid down or swapped was gone after two minutes. RVA 0x2A8CA0 (item part vtbl+0x2C8, "let go", called by the own player's inventory
  only) starts a timer of class+0x11BC ms, which only the host does (0x2A8DE0), and the timer deletes a gun that nobody holds (0x2A8F30). The same check also makes
  the gun a networked one, so it stays and the mod only stops the timer (0x2A8CD4). Seen in `l19_defence`: before, the gun was gone after 2 minutes, now it is there.
- Players started and stopped at once. In the story their speed changes by at most 27.5 m/s2 up and 25 down (0x277B60, class+0xB48 and +0xB4C).
  Measured with both walking: the other player's copy is 145 ms behind, at most 3 cm off at that lag, and never steps back.
- Monsters and soldiers without a prey walked about (2.5).
- Derived: a creature that looks for a place to attack from minds whether its prey sees that place (0x56D7D0); a short press of the map button on a gamepad lights
  the lighter (0x274234).
- What a hit does to a player (RVA 0x1E3110, bullets that miss 0x1E3860). The difficulty (byte at RVA 0xFD51EB) picks a
  record of 0x34 bytes from `*(*(type+0xC68))`; its numbers are u16 / 128:

  | offset | meaning | 0 | 1 | 2 | 3 | 4 | 5 |
  |---|---|---|---|---|---|---|---|
  | +0x10 | damage by people | 0.40 | 0.50 | 1.00 | 0.40 | 1.00 | 1.30 |
  | +0x14 | damage by creatures | 0.30 | 0.50 | 0.80 | 0.40 | 0.80 | 1.00 |
  | +0x16 | chance that a bullet misses (derived, misses were not counted in a game) | 0.59 | 0.20 | 0 | 0 | 0 | 0 |
  | +0x2A | how fast the full damage is back after a hit, x 1000 per ms; at least 0.8 of it, for some body parts 0.1 | 100 | 150 | 255 | 30 | 50 | 50 |

  The first two count in both modes, the others did not count in co-op. The last one is about the pellets of one shot. It
  still has no effect: the host only queues a hit and applies it with the next network frame, so the time of the last hit
  (`*(player+0xA38)`+0x1174) comes too late for the next pellet. Set at once, the pellets after the first did 0.8 of their
  damage, which was not worth a hook.
- The gas mask cracked with every hit and as much as the hit hurt. In the story chance decides (RVA 0x1E3C10), and a crack costs a tenth (0x32B610); see 9.5.

Left as they are, all derived: there is no slow motion (0x6940F0, 0x693E90, 0x694590: time runs at 1.0, and no script of the story asks for another speed by name);
the steps of other players are heard louder (0x239060); hits, removals and what a script prints on the screen go another way because the network carries them.

### 9.3 The guns in both games (verified)
The engine tells the other game which items a player takes, and the slot number in hand. It does not tell which slot a gun
has, or that one was dropped for another. Each game sends the list of its own player's guns with their slots and parts when it
changes (message 10). The other game sets them on its copy of the body, and a gun that is no longer on the list is let go
(queued detach, RVA 0x6D3790). The parts of a gun are one 64-bit mask at entity+0xBB8, set with vtbl+0x10F0 (RVA 0x2ADA40).
A gun left for another lies exactly where the other one was, without a physical part (2.8), so its place is sent with it; before,
it hung in the air in the other game.

Everything else that is left for another thing, for example a gas mask, goes through the player's own inventory: 0x4F8020 remembers where the new thing was,
0x4E9EA0 and 0x4F78E0 put the old one there with RVA 0x6D3F30 (&handle, matrix) or 0x6DDA60 (on a bone, 2.2). That happens in the player's own game only, and
the old mask stayed on the body in the other one. Message 23 tells it. Checked with masks on the ground and on corpses, for both players.
- The rate of fire depends on the frame rate: `wpn_ak_74` fires 7.60 rounds a second at 30 frames per second, 8.77 at 60, 9.52 at 120 and 9.84 at 192 (counted in its magazine, the host of a co-op game; not compared with single player). So in
  co-op whoever has more frames fires faster. The cause: the time to the next shot is the float gun+0x570, in seconds. The shot 0x2A5450 (vtbl+0x1308) adds the gun's interval (vtbl+0x1418) to what is left there, so nothing gets lost by that.
  The gun's update 0x2A9BF0 counts it down (0x2A9E45), and when it has reached 0 the gun first leaves its shooting state (0x2A9DDD) and asks for the next shot in a later frame. So each shot costs the interval and one whole frame:
  1 / (0.0967 s + a frame) is 7.69, 8.82, 9.52 and 9.81. (The code is read, the extra frame derived, and it fits what was counted.)

### 9.4 Shops (verified)
- A shop's page belongs to the player who opened it (7.8). Buying copies the thing on the shelf (RVA 0x6951C0), selling and
  trading in remove the old gun (0x6A9710), and neither does anything on a client (2.6). So the client pays and the host does
  the rest (message 14).
- RVA 0x548EE0 buys a gun, 0x546BA0 sells one, 0x549FF0 and then 0x54A180 trade one in for the difference, 0x54DA20 pays for a
  part, 0x54EA40 fits it. Ammunition only changes counters (9.1).
- The pages tell the scripts about it with events (RVA 0x3D3320, `triggers/menu/menu event`): 2F bought, 30 sold, 3C traded
  in, 37 and 45 part, 31, 33 and 44 left.
- Checked with the partner: ammunition (`l02` 564, `l08` 179), gadgets (`l08` 5908), guns (`l08` E05E; `l19` 5104 with a
  trade-in, a part and a sale).

### 9.5 The gas mask (verified unless marked)
- Class vtable RVA 0xAFAA90, item part +0x430, health +0x308, air +0x44C of +0x454. +0x658 is 3 while it is worn. Tapping the key puts it on or wipes it, holding
  it takes it off. A mask without air can't be put on.
- Nobody saw the other player's mask: the game has no picture of a player with one. The mod hangs the model of the item on the head (bone 1) of the other body while
  it is worn, by bone, offset and visible bits alone (2.2). It takes it off the bone before the engine detaches or deletes it.
- The model shows its own cracks: ten sets of small bones at kind+0x360 (0x48 bytes each: health below which they show, name of the bone). RVA 0x32C410 hides
  them all, 0x32C520 shows the one for the health. Both run after loading, after a hit and when the mask changes hands.
- A hit on a player asks chance whether the mask cracks (0x1E3C10) and then calls 0x32B570 (mask, hit). Every hit on a player comes twice to the host's game, as the hit
  and as its message, and once to the partner's. Each game threw its own dice, so after some blows the partner's mask had 0.64 in one game and 0.41 in the other,
  and broke at different times. Now only the host's dice count, and the crack goes to both games as a hit of its own.
- Flags of a hit (u16 at +0x36): 4 = by a script, goes out whoever did it; 8 = came as a message, counts here only; 0x10 = deadly; 0x20 = no damage.
- A mask that a player has just taken reads 0 of 0 s, also in the host's copy; putting it on loads a spare filter (120 of 120 s). How much air a player has is RVA 0x4E59A0:
  0 while +0x454 is 0, whatever +0x44C says. A mask with 120 of 0 s, as a test tool once left it, takes no filter and its player chokes with the mask on. Tried in the bad air of
  `l09_dead_city_1`: as the game fills it and with the mask of a new body the partner lives, with 120 of 0 s it dies after about 45 s.
- A broken mask is thrown away by an animation of its owner's hands, in the owner's game only, and a client can't delete anything (2.2). The host now
  removes the partner's 3 s after it broke. In bad air the owner dies 37 s after the break, step by step as in single player (`l24`, both players and alone).
- Swapping: holding E on a mask changes it for the own one only if that one is worse.
- Changing the filter (T) needs a filter with time left (float +0x680) and a mask that is below its limit (RVA 0x32BE80): u16 player+0x15E0, 300 s here, and 1800 s in all
  (+0x15E4).
- Checked with both players in turn, 1.0 to 0: blows of the lianas in `l24_alley` (entity 9600, a fifth each), bullets in `l21_nazi_outpost` (a tenth each).

### 9.6 Night vision goggles (verified unless marked)
- Class vtable RVA 0xB11410, item slot 5. Their state is the byte +0x19 of the newest inventory state (0x1E0 bytes each at inventory+0x100, count u16 at +0x6A0):
  0xFF = never put on, 0 = being put on (5 s), 4 = on the head and off, 1 = on. Inventory +0x6C9 is the state that is asked for. +0x18 and +0x6C8 are the same
  for the gas mask.
- The key (action 0x2B, RVA 0x4E5B00) only switches between 4 and 1, and only with a gun in hand (0x273CA0). Alone, too.
- Putting them on is inventory vtbl+0x2E0 (0x4E7A30). The item asks for it when its owner's game sees it picked up (0x261D10, item vtbl+0x2C0). Things that are
  put into an inventory without a pick-up skip that. So goggles from the partner's kit (respawn, next level, rejoin, reload) never answered their key. Now
  the partner's game asks for it as long as the state is 0xFF.
- 0x334080 switches the light on, 0x3341F0 off, both for the level's own player only. The other player sees no goggles: the model is one stiff piece with its
  battery box 0.35 m from the eyepieces, and no person of the story wears one.

### 9.7 What the story hands out and takes (verified unless marked)
- The blocks `trade/take item` (RVA 0x5A86F0), `trade/get player gold` (0x5A8C70) and `trade/purge slot` (0x5A8450) are no `actions/…`, so both games ran them, each
  for its own player. The flamethrower of `l30_darkstar` hung on the host in one game and on the partner in the other, and a beggar in `l02_exhibition` took two
  coins from both players, whoever gave.
- `trade/take item` asks the item whether the player may have it (vtbl+0x88), sets the byte item+0xAD ("may be taken", which the rule 0x246FF0 wants to see) and puts
  the thing on a list with RVA 0x6D40F0: server+0xA8, 0x28 bytes each, thing +0x20, player +0x22. The same game hangs it on the player later in the frame (0x6A3D90).
- Now one game does it and tells the other (message 24): the game of the player who used the script's trigger, else the host. What a script hands out, both players
  get, a gift of the story as well as a prize or what lies in a hidden box: the other one gets a copy, as with `respawn_multi` (RVA 0x6951C0). If the thing has been
  shared out already (9.8), it is only for the one who took it.
- Rounds, coins, filters, medkits and grenades melt into what a player has of that sort: item vtbl+0x2E0 (0x29D060 rounds, 0x32E980 filters, 0x345220 grenades; the
  others have 0x2D630, "no"). Every start kit has one of each sort, if only with 0 in it. Each game counts for its own player (message 19), so a copy that melted
  in the host's game never reached the partner. Of these each game hangs the thing itself on its own player.
- With the network on, the engine finds a second place for a gun only in the slot of its type. The mod counts the three slots itself (two with the play style Survival). Who has
  three guns in `l30_darkstar` hangs one on the railcar first; the script looks at the host's slots only, so the host tells the partner's game to do the same.
- An own player with empty hands draws what it takes: the inventory (vtbl+0xA0 = RVA 0x4E95F0) sets a timer (0x262190) and the byte +0x8B0, but not for a thing that
  comes from the network. The mod does it for a gift.
- Coins: only the giver pays. The other game answers "paid" or "not enough" from the same purse.
- `trade/test my weapon` (RVA 0x5A7DA0: does the player have such a thing?) decides whether the bomb of `l32_cave` (3902) can be set: it looks into the pockets of who used the
  script. Checked with either player, with dynamite and without. No block takes the stick away, in the story neither.
- What a player can't have stays where it is, and the block runs its other output (`toomany` +0x88 instead of `finish` +0x40), the same one in both games. The grenade
  of a trap (`vs_trap`) is refused at the first press, because the script says only afterwards that it is useful (`useful for player`, 0x3EF8EC); a second press on
  the grenade takes it. That is so in single player too.
- Things to search (`proxy_loot…`, vtable RVA 0xB139F8) hold what is in them as children, and the use key hands that to whoever pressed. `useful for player` lets them be
  used (flag 0x100) only while there is something to take in them (item+0xB2), so an empty one is dead.
- Checked with both players: gifts in `l02` (armory), `l08` (a filter, rounds), `l19` (coins), `l30` (flamethrower, also with three guns carried) and `l36` (revolver, filter,
  mask); Hunter's box in `l01`, coins in `l15` (232F, 2428, AF00), a trap's grenade in `l16` and `l19`, the prizes of `l04` (F70C) and `l08` (locker 2402); paying beggars in `l02` and `l08` and the bars of `l08` and `l23`.
  Guns that the story takes away (`l36`, signal `remove_weapon`) leave both players and lie at the same place in both games.

### 9.8 Each takes their own (verified)
The engine has each thing of a level once, so what one player had picked up was gone for the other one. In co-op a thing now disappears for the one who takes it, and the other
one can take it too. What a player leaves behind exists once and can be handed over.
- The first time a player uses a thing (a use on the host, 0x6ACB70: take, take the rounds, take or swap a gun), the host queues a copy in the same place, or in the same box or
  pocket, before the use (2.6). From then on one of the two is the host's and the other one the partner's. Message 27 tells the partner's game.
- Each game hides what is for the other player (vtbl+0xA20), and the rule of 9.1 says no to the wrong one: no prompt, no picture on a box, no use. The host asks the same
  rule before it lets a use of the partner through.
- In the pocket of a dead man the copy would melt into its source (2.2). It hangs on bone 0 instead.
- What a player has carried is nobody's own any more. Arrows, knives, sticky bombs and claymores that somebody shot or laid are not shared out either.
- Ids stay the same in a save, so the marks do too: `<save>.kit` has them behind the partner's things, 4 bytes each, up to the id FFFF (then follow the poses of 7.3). After a join or a checkpoint the host tells all of them
  again.
- Who has no room for a thing leaves the own copy there, and gets it later.
- The copy comes by the game clock, so not while somebody pauses. A mark whose thing has not come after 5 s is dropped, and those seconds count only while the clock runs.
- Pages of the diary count for both, whoever finds them (`actions/ui/add_diary` runs in both games).
- Checked with either player first: `l19_defence` 23 loose things of 14 sorts, all that a dead stalker (C127) and a box (430E) had; a gun in `l16` (E37), a mask in `l21`. The
  marks held over a checkpoint, the partner's death, leaving and joining again and the next level. One player full and the other not: a stick of dynamite in `l19` (34F).

### 9.9 Difficulty and play style (verified unless marked)
- The difficulty (byte at RVA 0xFD51EB): 0 EASY, 1 NORMAL, 2 HARDCORE, 3 RANGER EASY, 4 RANGER, 5 RANGER HARDCORE. The play style (0xFD51EC): 0 SPARTAN,
  1 SURVIVAL, with two slots for guns instead of three, and other numbers for reloading (derived, 0x2A28C0 and 0x2A3720).
- NEW GAME asks for the style and then offers 1, 2, 4 and 5; no menu offers 0 or 3. In a level, OPTIONS, GAME OPTIONS switches between 1 and 2, and on 4 the row is missing.
- From 3 on there is no crosshair and no ammunition display (seen on 4).
- Each exists twice: the byte is what counts now, and the player's setting is the value of the console command (object at 0xF2E110 and 0xF2E130, value at +0x18). The setting goes into
  `user.cfg`.
- `g_game_difficulty <n>` (0x1D7C20) changes both, and number 300 of the player's statistics ("cplayer::save_game_difficulty", an array of u32 at +0x10 of the player in net_core). With
  the MP flag set it changes only the byte (0x6B7590). There a server tells the clients (engine message 2), and the display is made anew (0x68C080, derived). `g_survival_mode`
  works in the main menu only; 0x1E1480 (player, style) switches a body.
- Each new body of a player ends with `g_game_difficulty <number 300>` (0x1DB140), or with 1 if the engine does not find the player's slot by the body (0x6B78F0), as in the next level after
  a co-op level. The statistics of a joiner begin with 1. So a joining partner brought another difficulty into the host's game, the next level fell back to 1, and the partner's own
  setting became 1 for good, as the MP flag is not set yet at that moment.
- Saves and `.player` files hold the play style (`_survival_mode`), not the difficulty: a save made on 4 went on with the 1 that had been set in the main menu (verified in single player, with and
  without the mod's hook). Number 300 starts at 1 for every new player slot, so without the hook a save loaded right after the start of the game went on with 1 although `user.cfg` said 2, and the setting
  became 1 as well. Seen with a stand-in for Steam; whether Steam's own statistics change that is unknown.
- The mod: from `@own_saves`, `@net_host` or `connect` until the main menu is back, the command changes the byte only, and the one that a new body sends gets the co-op game's
  own difficulty. Without a co-op game that one gets the setting, so nothing but the player changes it. The host tells byte and style once a second (message 30), the partner's game takes them over, and the ini keeps them
  with each co-op save. Checked with another setting than the co-op game's: a new game, the next level, a death, a change by the host and a death after it, leaving,
  LAST CHECKPOINT, both games closed in the middle.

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
- The name above the other player's head: the engine keeps the view of the frame at RVA 0xFC11B0, the projection at 0xFC11F0 and both in one at 0xFC1230 (4 x 4 floats, a place is a row: x is place . column 0
  + the last row, w column 3), next to the camera's place 0xFC1170. The point is 0.3 m above the bone `bip01_head`, worked out right after the camera is set (RVA 0x6C3930). It is drawn over the picture, so it
  shows through walls. No name while the other body is hidden (same seat, a scene through the camera), in the menu and while the games wait. Verified in both games.

### 10.2 Input (verified unless marked)
- Input object, pointer at RVA 0xFBD7B0: one byte per key at +0x4AC (0x120 keys: DirectInput codes, mouse buttons from
  0xF0, gamepad from 0x101), receiver stack at +0x5D0, +0x5E6 = 1 when the last input came from a gamepad.
- The receiver on top of the stack gets all keys, mouse moves and sticks. Vtable +0x40 pushes one (receiver, priority),
  +0x48 removes it. A receiver has eight virtual functions and no destructor. With our own on top the game reacts to
  nothing, on any device: checked with keys and stick in `l19_defence`.
- Gamepad buttons are polled in RVA 0x948F20, and START is reported before BACK.
- RVA 0x948CB0 polls the devices once per frame, 0x94B1E0 (input, key, 0 or 0x80, extra) is one key change, 0x94AAD0 gives
  a pressed key to the top receiver (Alt+F4 becomes the command `quit` there).
- The engine's actions have numbers (table at RVA 0xF2D000: name, number; the action of each key is a dword at input+0x2C+4*key). `chat` 0x39 and `team_chat` 0x3A are left from its multiplayer mode and have no key, `menu_enter` 0x33
  is Enter and does nothing in play, 0x5B is no action. `bind chat kU` gives the chat a key, and the game keeps that when it writes `user.cfg`.
- The receiver stack: entries of 16 bytes (receiver, priority) at `*(input+0x5D0)`, count u16 +0x5DA (+0x5D8 is what there is room for, behind the count stand old ones). In play and in scenes the level's own receiver is on top (vtable RVA
  0xB22F10, key down 0x3D2760): it hands a key on to the player's handler (0x273CA0), but not while a scene blocks the input. The pause menu puts its own on top (vtable 0xE319A8). So the mod opens its chat in 0x94AAD0 when the level's
  receiver is on top. A key that was held at that moment comes as "held" to the new receiver every frame.
- The input runs as a job on whatever thread is free (RVA 0x208080 queues 0x2081E0 through 0x33EB0). A keyboard layout and the state of Caps Lock belong to a thread, so the mod asks for the layout of the window's thread and notes Caps Lock where
  the window gets its messages.
- Derived: the keyboard hook RVA 0x6629A0 swallows keys in fullscreen, so `GetAsyncKeyState` may miss them there. F7 and F8
  are taken from RVA 0x94B1E0 instead.

### 10.3 Title screen (verified)
- The first key at the title screen loads the player's profile (`^config_load user.cfg`: key bindings, settings, saves).
  Before that `gameload` is echoed and dropped, and a level runs without the player's key bindings.
- `gameload` (RVA 0x53DA0) is dropped as well while the string at save manager+0x2050 is empty, the level of the last save. The main menu reads it from `auto_save` (RVA 0x678C40), and
  every save that is written sets it (RVA 0x679CF0). Somebody who has only played co-op has no `auto_save`, so LAST CHECKPOINT did nothing after a new start of the game, in any store.
  `engine_gameload` puts a name there for the time of the call, and no longer: the game's menu offers "Continue" by that string. Verified with a copy that has only co-op saves.
- Only "use" (E, or pad A) skips the intro video; Esc and Enter just bring up "PRESS E TO SKIP". The video's thread 0x829510 puts `legal.ogv` into its list only while the dword 0xFE73CC is 0, and sets that to 1 (read, not tried:
  written before that thread starts it should skip the video).
- After 2 minutes without input the main menu plays a video, and a level that loads behind it shows nothing. The console
  command `skip_video` ends it (handler RVA 0x53D40, does nothing without a video).
- A game whose window has no focus at its start, or loses it before the title screen is passed, stays black at 1024x768. As soon as the window gets the focus the log has
  `POP PAUSE - REASON [play_video]` and then `[window] resize`, and the game goes on. Derived from the code: the renderer's frame function (RVA 0x863290) takes the pause of a
  video away once the video's thread has ended, and the main loop (RVA 0x662A10) calls it only while the window is active (byte RVA 0xFBDF54) or the MP flag is on. Keys get through
  all the same, so a level can begin behind that pause (`!P not empty pause stack when loading new level!`). `skip_video` after the end of the video takes the pause away too (RVA 0x8290B0),
  the picture still needs the focus. Seen on 2026-12-30 in tests while somebody typed in another window: 43 s at the title screen, although the mod pressed E every 1.5 s.
  A player who accepts an invite and clicks elsewhere while the game starts meets the same. `@pass_title` now sends `@awake` first: it calls the engine's own
  handler for a window that comes to the front (RVA 0x7536E0) as long as the byte is 0. It takes no focus from the other window.
- While the game starts, moving its window from outside is harmless. A change of the window's style or size from outside froze it, and the engine puts its own style and
  place back later. A window larger than the screen is cut to the work area.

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
| 0x249390 | weapon view right after a respawn | exception handler; its cause, a gun drawn before there were hands, is gone (3.2) |
| random | joining while the host's crosshair spread is 0 | one byte left out of the host's save (4.2) |
| 0x52546C | HUD of a body that was removed while it was being made (setup RVA 0x525440 reads the player's inventory) | it is not removed any more (3.3) |
| 0x7534B5 | host saves for a joiner; a timed call belongs to a deleted script | such calls are removed before the save; not seen running |
| 0x6E577E | the host loads a checkpoint that was written while a sound still waited on the partner's body, at every try | the call is left out of the save like the body (6) |
| 0x65856A | leaving while a level loads | `disconnect` waits for the level (10.4) |
| 0x674ECA | the host's save arrives after leaving, or after a bare `disconnect` | the load fails cleanly (10.4) |
| 0x2F7A21 | the host's `play cover path` reaches an NPC that had no update yet on the client (its task, brain+0x8D8, is null); seen after the change to `l28_driving` | RVA 0x2F7A10 and 0x2F7A40 skipped without a task |
| 0x5231D4 | weapon HUD of a body that was removed after a respawn | the HUD is reset for a new body (3.3) |
| 0x2F7C0F | a creature's state message names an enemy the client does not know, and the game takes the id for the number of a jump | the message is skipped |
| heap | leaving or reloading while a script had pins of the mod | they are put back before the graph is emptied (7.8) |
| none, both games hang | the physics scene's read lock (RVA 0x138780) makes readers wait as soon as a writer waits, and two jobs that held it waited for a creature whose mover needed it | readers pass a waiting writer (RVA 0x1387B6) |
| 0x2721EC | a second `connect` from inside a session | `@join` leaves the session first |
| 0x3955A9 | the other player throws a knife, which starts at first-person hands that have no model | it leaves the hand as a soldier's does (9.1) |
| 0x2F961A | the client's creature loses its enemy while it thinks: creatures think on several threads, and the mod lends them an enemy for a moment (2.5); seen once, in a crowd of `l16_frontline` | one turn for each creature, for its thoughts and for the loan |
| in the mod, garbage at player+0x640 or +0xB70 | the partner left and joined again while the host sat in the pause menu, or lay dead with the menu open | the old body is removed at once (2.3) |
| in the mod, `dice_hook`, a pointer whose lower half is 0 | the engine is link-time optimized: RVA 0x7D9BA0 has eight arguments and keeps a variable in the place of a ninth, 0x6A8A10 writes into the place of a tenth. A hook or a call that declares fewer has a variable of its own there. Which one is up to the compiler: built with Visual Studio 2022 it crashed as soon as somebody fell asleep or died, the released DLLs had nothing there | both declare the extra argument. All 174 functions that the mod hooks or calls by address were checked for it, and the script actions' own |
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

- The game reads its options (`user.cfg`: resolution, sound volume, keys) from Steam's cloud storage, not from the game folder. With a Steam emulator that is the emulator's folder for the
  app, so two copies with the same emulator settings share one file. The start option `-cfg <name>` names another file there.
- Any level: `disconnect;server;map 2033\<level>`, then `@wait_log mapstate_loaded_and_waiting 90;@finish_load;@unpause_all`.
- `@pad` buttons are hexadecimal XInput bits, `lx` comes before `ly`.
- Case for tests: `l05_lost_tunnel`, entity 191A at (475, 1, -58) with the medkit 1D00 in it; `@goto 191A 1.2`, then
  `@aim 1D00`.
- Bad air: the same level around entity 3401 (177, -6, -2). Nobody has a mask there, so both players suffocate after 35 to 45
  s.
- Mask for tests: `l09_dead_city_1`, entity 4501, 20 m from the start; the bad air begins 10 m from the start. The mask lies
  there without a filter: set +0x44C and +0x454 to 150 with `@poke`.
- Gas: `l09`, `l21`, `l24`, `l26` and `l33` started with `map` give nobody a mask, and both players choke, in single player
  too. `@signal gas_off` in both games stops it until the next load.
- Water: `l09`, `@goto AD03 2`. Enemy to take from behind: `l16_frontline`, `@goto 4301 -1.1`, `@aim 4301 300`, then V or the
  use key.
- `@blocks <text>` lists the running level's script blocks whose class name contains the text, `@blocks #<id>` those of one
  entity; the first use also logs all class names with their vtables.
- To the story's next level: `nextlevel`, then the same wait. Not `save_player` and `change_map` typed by hand: that can leave
  the player without hands (5), and then loading a save can crash too (RVA 0x512E6).
- A crash in a test can come from the test. Repeat it in single player before looking for a cause in the mod. A dead player
  whose health was set above 0 crashed both games at RVA 0x2F13D7, so `@health` leaves the dead alone.

## 13. Dead ends

- A level loaded in MP mode has no player.
- Letting the client run `change_map_cl` loads the level without network and without a player.
- `time_mul 0.001` does not slow the world, and hosting while the game waits for a key freezes the network time. A pause with
  our own reason works (4.1).
- Holstering the client's weapon by pushing an empty state, or with vtbl+0xE8 alone: the game draws it again after 1.7 s.
- Attaching the client's body to the handcar without the bone and the offset of the seat: it gets the parent but is not carried (7.5).
- Streaming the host's camera to the client during scenes: 60 reliable messages a second push the engine's own packets out
  (1.2). Each game's own camera is right once the scripts are in step.

## 14. Open

- The weak spots of demons count for the partner's shots by construction (RVA 0x2FF500 is asked with whoever shot); no such hit was seen in a test.
- Two people on two PCs played over Steam on 2026-12-26 (3 minutes of `l00_intro`) and on 2026-12-30 (21 minutes, `l00_intro` to `l02_exhibition`). What they saw wrong is in 7.3, 7.14, 7.15, 8.3, 8.5 and 9.8. Not tested by people: later
  levels, LAN, REVIVE, more than two players.
- Not tested: soldiers at the mounted guns of `l05`, `l19` (9507) and `l36` (1DF8), the harpy 207 of `l36`, the other player's hands while they pump up a gun or wear night vision goggles.
- The ambush of `l17_trolley_combat` (2D7/38 waits for the fire key) starts early only with the host's shot, and by itself without one.

## 15. Tools

- [zword](https://github.com/sai2fast/zword) decompiles single functions, lists callers and searches constants, strings
  and instructions.
- A caught access violation inside the mod's own DLL shows up in the log as `metro_coop.dll+RVA` in the stack. A build with
  `-DCMAKE_SHARED_LINKER_FLAGS=-MAP` gives the names.
- In the running game: `@dump`, `@blocks`, `@tracks`, `@hexdump`, `@watch` and more, listed in [DEVELOPING.md](DEVELOPING.md). Commands go into
  `metro_coop/cmd.txt` while the game runs.

## 16. What the files say, read without running a game

### 16.1 Last Light Redux is the same program (verified)
- The `metro.exe` of Metro: Last Light Redux (Steam app 287390, build 26163386, the Next-Gen update) is the one of 2033 Redux: same PE time stamp and linker id, and without Steam's encryption all seven
  sections are identical byte for byte. Every address in this document holds for it. On disk only the encrypted `.text` and Steam's `.bind` differ.
- Which game it is, the exe finds out at its start (derived, RVA 0x65938C): it looks for `content\maps\2033\000\level` and `content\maps\2034\000\level` and keeps "2033", "2034" or, with both, "33_34" as an
  interned string at RVA 0xF43ED0. Menus, save names, the first level and the watch go by it, about 50 functions in all.
- The check of this mod for the right exe lets Last Light in, but the menu then offers levels that are not there. The mod is not for that game yet.

### 16.2 Archives and level files (verified: the counts are those of the running game)
- `content.vfx` is the index: u32 version 1, u32 packing, a GUID, then u32 numbers of archives, entries and duplicates. Archives: name, u32 count and names of their levels, u32 size. Entries: u16 flags; 8 = folder
  with u16 count and u32 first entry; else u16 archive, u32 offset, size and packed size; then u8 length and u8 key of the name, whose characters are XORed with the key. Packed data is a row of LZ4 blocks {u32 length with this
  header, u32 unpacked length}, and each block refers back into the 64 KB before it.
- `level.bin` holds a level's entities and scripts without names. A script block starts with the CRC32 of its class name. That name is not always the one in the registry: `triggers/zone/player` is `triggers/player` there,
  `triggers/entity/use` is `triggers/use`. The names are strings in the exe.
- Counted that way, 2033 Redux has 159,609 blocks in 27 levels, Last Light 183,520 in 30 levels and 122,576 in the 9 of its old add-ons.
- Many of these blocks have a page of their own in the manual of the [Metro Exodus SDK](https://exodus-sdk.atlassian.net/wiki/spaces/ESDK/pages/1714585662/Editor+Documentation), the only official text
  about them. It is about a later version of the engine, so check what it says.

### 16.3 4A's own co-op (derived, none of it was run)
- The settings of both games (`content/config.bin`) still name two co-op game types beside deathmatch, team deathmatch, siege, capture points, flags and survival: `game_type_coop_rush` with two characters
  (`coop_player_rush_1` and `_2`) and `game_type_coop_def` with four (scout, soldier, heavy, ranger), ten stages (`coop_stage_1` to `_10`), and the levels `l03_camp_1_coop`, "Camp (COOP)", and
  `l06_revolution_coop`, "Revolution (COOP)", with the task "Destroy Red Line battle railcars". Neither level is in the archives of either game.
- A fallen player was to be healed by the partner: `net_require_medkit`, `mp_wounded_coop_rush_1`, `mp_healing_...`, `mp_thx_heal_coop_rush_1`.
- The exe has the blocks for it: `triggers/player/revive`, `triggers/net/mp/avenger`, `triggers/game/coop person trigger`, four "respawn coop" points, and the actor names `mp_actor` and `mp_actor_coop`
  (RVA 0x3D95D0 tells whether a name is one of the two). No level of either game uses these blocks.
