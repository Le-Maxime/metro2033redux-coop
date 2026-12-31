METRO 2033 REDUX CO-OP: HOW TO PLAY
===================================

An early test build. Expect bugs. New versions: https://github.com/realblastex/metro2033redux-coop/releases

What you need
- Each player: Metro 2033 Redux from Steam, Epic Games or GOG (the Next-Gen update), Windows, and the same version of this mod. The
  mod contains no game files.
- The game from Epic Games or GOG plays over LAN / DIRECT IP, also with friends who have it on Steam. Lobbies and invites need Steam.
- Two or three of you. This guide speaks of two; what is different with three stands under "Three players".

Install (every player)
1. Back up your saves.
2. Open the game folder. In Steam: right-click the game, Manage, Browse local files. In Epic Games: Library, the three dots at the
   game, Manage, the folder at Installation. In GOG Galaxy: right-click the game, Manage installation, Show folder.
3. Extract the zip there. dinput8.dll has to lie next to metro.exe, beside the folder metro_coop.
- An antivirus program may distrust the file, because it changes a running game. The source code is at
  https://github.com/realblastex/metro2033redux-coop if you want to check it or build the file yourself.

Start
- Start the game from Steam, Epic Games or GOG Galaxy as always.
- F7 opens the co-op menu, at the title screen, in the main menu and while you play. On a gamepad: BACK and START together.
  The menu works with the mouse, with the arrow keys and ENTER, and with a gamepad.

Play over Steam (both of you have the game there)
1. One player, the host: F7, CREATE LOBBY. LEVEL chooses what to play: your last checkpoint, a new game, or a level you have
   reached. For the last two you pick the play style and the difficulty, as in the game's own menu. IF ONE DIES chooses between
   CHECKPOINT and REVIVE, see "While you play". Your friend sees all of it in the lobby.
2. Host: INVITE FRIENDS and pick your friend.
3. Friend: accept the invite in Steam. If the game is not running, Steam starts it and you land in the lobby. You can also
   open F7 and pick the host under FRIENDS PLAYING CO-OP, or use Join Game in Steam's friend list.
4. Friend: I AM READY. Host: START GAME.
5. The level loads for both and begins when both have loaded it.
- START WITHOUT PARTNER lets the host begin alone. A friend can still join later, right into the level.
- Nobody needs an address or an open port.

Play without Steam's lobby (same network, or by address; the way for the game from Epic Games or GOG)
1. Host: F7, LAN / DIRECT IP, HOST A GAME, and choose what to play. Allow metro.exe in Windows Firewall when Windows asks: the
   game uses UDP port 1000, the list of games UDP port 2033.
2. Friend: F7, LAN / DIRECT IP, JOIN A GAME. Pick the game from the list, or type the host's address, which the host sees in
   this menu.
- Over the internet this way needs the host's public address and UDP port 1000 forwarded to the host's PC.

Three players (new in v0.6.0)
- Everything goes as this guide says for two, only with one friend more: the host invites both. Where it says "both", all of you are
  meant, and some texts in the game still say "partner".
- A friend with the game from Epic Games or GOG cannot be in the Steam lobby. The host invites the friend on Steam and starts the game.
  When the level runs, the other friend opens F7, LAN / DIRECT IP, JOIN A GAME and types the host's address. For that the host needs
  v0.6.1 or newer; with v0.6.0 all three of you use LAN / DIRECT IP instead. The host allows metro.exe in Windows Firewall when Windows
  asks. Over the internet the host's router has to forward UDP port 1000 to the host's PC. Or all of you use a VPN, and the address is the
  host's address there.
- Everybody can leave and come back while the others play on.
- F8 takes a friend to the host, and the host to the friend who is ahead.
- With REVIVE only one of you can be down at a time. When a second one goes down, it is back to the checkpoint for all.
- A fourth player is turned away.
- You host and want nobody else in your game: max_players = 2 in the settings file, see "Settings".

While you play
- The host's game runs the story. Both players see the scenes, and both can open doors, cases and lockers, turn wheels, use
  levers and switches, buy and sell in shops, read diaries and pick things up.
- Whoever of you walks ahead sets off the story: people speak, enemies come, a checkpoint is saved. Nobody has to wait for the host.
- If you are more than 60 m behind when the story goes on, you are brought to the one ahead. As long as nothing new begins, each of
  you can look around wherever you like.
- A level ends, and a lift or a train leaves, when you are both there, or 20 seconds after the first of you got there. Whoever is
  not there yet is taken along.
- A few doors move both of you. They wait until you stand together.
- Your partner's name stands above their head. You see it through walls too.
- You cannot hurt each other. Your own grenades still hurt you.
- A monster or a trap grabs the one it catches. Tap the use key (E) to get free, as in the story.
- Lightning, ghosts, falling rocks and pits hit whichever of you is there. Lightning strikes whoever moves or shoots below it, so both of
  you stand still. When a ghost or a pit kills one, both go back to the last checkpoint.
- Both of you can take an enemy from behind: V kills, E knocks out.
- On the trolley of Trolley Combat the story puts both of you at the gun. Each of you turns and fires your own.
- On the handcar of Chase each of you has Artyom's seat, in your own game. You don't see each other during the ride.
- A friend who joins for the first time gets a copy of what the host carries. From then on each of you has your own things. The
  friend keeps them in the next level, and gets back what they had when you go back to a checkpoint.
- Where the air is bad each of you needs a gas mask and puts it on (G). When the host already wears one, the friend's new body
  puts it on by itself. Filters run out: change yours with T, and look for new ones. Each of you has your own.
- Each of you takes your own: what you pick up disappears for you only, and your friend still finds it there. That goes for things on
  the ground, in boxes and on the dead. What the story hands out, both of you get. What you drop exists once: your friend can take it.
- When one player opens the pause menu, the game stands still for both.
- When the host reaches the next level, both games load it at the same time and the friend follows without doing anything. The host
  presses a key when the loading screen asks for one, and that starts the level for both. The friend's own keys do nothing there.
- To talk: Enter opens a line at the bottom left, Enter sends it, Esc closes it. The game goes on while you type. When the story
  goes on in the next level, the friend can also write from the loading screen.
- When one of you dies, both of you go back to the last checkpoint, as in single player. After about 15 seconds you play again.
  Without a death only the host can go back to it. When the friend picks that in the pause menu, the host gets a line in the chat.
- The host can switch that to REVIVE: IF ONE DIES in the lobby, under LAN / DIRECT IP, or in the co-op menu while you play. Then
  whoever is shot goes down instead. An arrow and the distance show the way. Hold the use key (E, X on a gamepad) beside your
  partner for 4 seconds and they are up again. On the ground you can still look around, shoot and reload. After 30 seconds without
  help, or when you are both down, it is back to the checkpoint. Bad air, deep water, pits and scenes of the story kill as before.
  Nobody goes down while a creature carries them off or a scene has hold of them.
- F8, or GO TO MY PARTNER in the co-op menu, takes you to the other one. Use it when you are stuck, or behind a door that has
  closed.
- To stop: F7, LEAVE THE SESSION, or quit in the game's pause menu. When the host leaves, the session ends for both.

Screen and mouse
- F7, SETTINGS, DISPLAY switches between FULL SCREEN, BORDERLESS and WINDOW while you play. Borderless looks like full screen, in
  the size of your screen, and you get to other programs and back without waiting. The game itself has no such choice.
- Alt+Enter switches to a window and back.
- FIELD OF VIEW: 80 is the game's own, 90, 100 and 110 show more to the sides. Above 80 you see where the sleeve ends when you aim a
  revolver, because the game's arms are made for 80.
- RAW MOUSE is on: the view turns exactly as far as you move the mouse, at any speed. If aiming feels different from before, set
  the sensitivity again in the game's options, or switch it off to get the game's own smoothing and acceleration back.
- Hotkeys of other programs, the talk key of a voice chat and the Windows key work while the game is in front. The game alone
  blocks them.

What your friends see
- Discord shows the level, co-op or single player, and how many players are in, while it runs on your PC. There is nothing to
  set up.
- Steam's friends list shows only which game you play. A mod cannot change that: Steam takes such texts from the game's publisher, and
  there are none for this game. A friend who clicks your name with the right button and picks "View game info" sees the same as on
  Discord. The two of you stand together in the friends list.
- Epic Games shows the same to your friends there, if you have the game from Epic.
- You don't want that? F7, SETTINGS switches each of them off. Discord may still show the game by itself; that is a matter of
  Discord's own settings.

Saves
- Co-op has saves of its own on the host's PC, and your single-player game stays where it was. LAST CHECKPOINT goes on with the
  co-op game. There is one at a time: a new game, or a level you pick from the list, takes the place of the last checkpoint.
- A level you pick from the list starts with what the host had there in co-op, or else in the single-player game.
- To go on together from your single-player game: LEVEL, USE THE GAME'S MENU, and then CONTINUE or CHAPTERS in the game's menu.
- Play style and difficulty belong to the co-op game and hold for both of you. As in single player, the host can switch between
  NORMAL and HARDCORE later (Esc, OPTIONS, GAME OPTIONS), and RANGER stays. Your single-player games keep their own.
- The friend's game saves nothing during co-op. What the friend carries is kept with the host's checkpoints, in the files ending
  in .kit in the host's metro_coop folder.

If something breaks
- F7 does nothing: look whether dinput8.dll still lies next to metro.exe, because an antivirus program may have removed it. After
  a start with the mod there is a file metro_coop.log in the metro_coop folder. On some laptops F7 needs the Fn key.
- Both players: F7, LEAVE THE SESSION, then make a new lobby and go on from the last checkpoint. If that does not help, start
  the game again.
- "Steam is offline" or no friends in the list: check that Steam is running and online.
- Report bugs at https://github.com/realblastex/metro2033redux-coop/issues: the level, who hosted, what happened, and the logs of
  both players: metro_coop.log and engine.log in the metro_coop folder. Look at them before you share them: they contain folder
  names of your PC, your partner's Steam name, and the address you joined by.

Settings (metro_coop.ini in the metro_coop folder)
- menu_key: F1 to F12 (not F10), if F7 does not suit you.
- player_name: the name above your head in your partner's game, and in the list of games on the local network. Empty = your name
  in Steam, Epic Games or GOG.
- discord_status, steam_status, epic_status: true or false, the same as F7, SETTINGS.
- revive: true or false, the same as IF ONE DIES in the menu. Only the host's counts.
- max_players: 2 or 3, how many can play in a game that you host, you included.
- raw_mouse: true or false, the same as F7, SETTINGS, RAW MOUSE.
- fps_limit: frames per second at most, for example 60. 0 = no limit. Try it when the graphics card gets too hot or the driver
  resets: in a window the game's own vertical sync does nothing.

Remove the mod
- Delete dinput8.dll and the metro_coop folder from the game folder.

License
- GPL-3.0 or later, see LICENSE.txt and NOTICE.txt. The source code of every version is next to its zip on the releases page.
