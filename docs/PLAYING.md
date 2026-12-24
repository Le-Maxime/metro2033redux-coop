METRO 2033 REDUX CO-OP: HOW TO PLAY
===================================

An early test build for two players. Expect bugs.

What you need
- Both players: Metro 2033 Redux on Steam (the Next-Gen update) and the same version of this mod. The mod contains no game
  files.

Install (both players)
1. Back up your saves.
2. Open the game folder: in Steam, right-click the game, Manage, Browse local files.
3. Extract the zip there. dinput8.dll has to lie next to metro.exe, beside the folder metro_coop.
- An antivirus program may distrust the file, because it changes a running game. The source code is at
  https://github.com/realblastex/metro2033redux-coop if you want to check it or build the file yourself.

Start
- Start the game from Steam as always.
- F7 opens the co-op menu, at the title screen, in the main menu and while you play. On a gamepad: BACK and START together.
  The menu works with the mouse, with the arrow keys and ENTER, and with a gamepad.

Play over Steam
1. One player, the host: F7, CREATE LOBBY. LEVEL chooses what to play: your last checkpoint, a level you have reached in the
   story, or the game's own menu for a new game.
2. Host: INVITE FRIENDS and pick your friend.
3. Friend: accept the invite in Steam. If the game is not running, Steam starts it and you land in the lobby. You can also
   open F7 and pick the host under FRIENDS PLAYING CO-OP, or use Join Game in Steam's friend list.
4. Friend: I AM READY. Host: START GAME.
5. The level loads for both and begins when both have loaded it.
- START WITHOUT PARTNER lets the host begin alone. A friend can still join later, right into the level.
- Nobody needs an address or an open port.

Play without Steam's lobby (same network, or by address)
1. Host: F7, LAN / DIRECT IP, HOST A GAME, and choose what to play. Allow metro.exe in Windows Firewall when Windows asks: the
   game uses UDP port 1000, the list of games UDP port 2033.
2. Friend: F7, LAN / DIRECT IP, JOIN A GAME. Pick the game from the list, or type the host's address, which the host sees in
   this menu.
- Over the internet this way needs the host's public address and UDP port 1000 forwarded to the host's PC.

While you play
- The host's game runs the story. Both players see the scenes, and both can open doors, cases and lockers, use levers and
  pick things up. What takes over your hands and view, such as a wheel or a seat, only the host can start.
- Your shots hurt your partner.
- The friend gets a copy of what the host carries: when joining, in every new level, and with every new body after a death.
- Where the air is bad each of you needs a gas mask and puts it on (G). When the host already wears one, the friend's new body
  puts it on by itself. Filters do not run out in co-op.
- When one player opens the pause menu, the game stands still for both.
- When the host reaches the next level, the friend follows without doing anything.
- When the friend dies, a new body appears next to the host after 5 seconds. When the host dies, both go back to the last
  checkpoint, which takes about 20 seconds. The friend's game stands still until then.
- Friend: F8, or GO TO MY PARTNER in the co-op menu, takes you to the host. Use it when you are stuck, or behind a door that
  has closed. It happens by itself when you are more than 60 m away for 6 seconds.
- To stop: F7, LEAVE THE SESSION, or quit in the game's pause menu. When the host leaves, the session ends for both.

Saves
- The host's checkpoints during co-op go to a save of their own (coop_auto_save). LAST CHECKPOINT goes on from
  your newest checkpoint, whether you played it alone or together.
- When the host reaches the next level, the game notes the host's equipment for that level, as it does in a story played
  alone. It is one more reason to back up your saves first.
- The friend's game saves nothing during co-op.

If something breaks
- Both players: F7, LEAVE THE SESSION, then make a new lobby and go on from the last checkpoint. If that does not help, start
  the game again.
- "Steam is offline" or no friends in the list: check that Steam is running and online.
- The logs are metro_coop.log and engine.log in the metro_coop folder. They help when you report a bug. Look at them
  before you share them: they contain folder names of your PC, your partner's Steam name, and the address you joined by.

Settings (metro_coop.ini in the metro_coop folder)
- menu_key: F1 to F12 (not F10), if F7 does not suit you.
- player_name: the name others see in the list of games on the local network. Empty = your Steam name.

Remove the mod
- Delete dinput8.dll and the metro_coop folder from the game folder.
