METRO 2033 REDUX CO-OP: HOW TO PLAY
===================================

An early test build for two players. Expect bugs. New versions: https://github.com/realblastex/metro2033redux-coop/releases

What you need
- Both players: Metro 2033 Redux on Steam (the Next-Gen update), Windows, and the same version of this mod. The mod contains no
  game files.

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
- The host's game runs the story. Both players see the scenes, and both can open doors, cases and lockers, turn wheels, use
  levers and switches, buy and sell in shops, read diaries and pick things up.
- The story goes on where the host is. When nothing happens, let the host walk ahead.
- A few doors move both of you. They wait until you stand together.
- You cannot hurt each other. Your own grenades still hurt you.
- A monster or a trap grabs the one it catches. Tap the use key (E) to get free, as in the story.
- Both of you can take an enemy from behind: V kills, E knocks out.
- A friend who joins for the first time gets a copy of what the host carries. From then on each of you has your own things. The
  friend keeps them in the next level, after a death, and when you go back to a checkpoint.
- Where the air is bad each of you needs a gas mask and puts it on (G). When the host already wears one, the friend's new body
  puts it on by itself. Filters run out: change yours with T, and look for new ones. Each of you has your own.
- Each of you takes your own: what you pick up disappears for you only, and your friend still finds it there. That goes for things on
  the ground, in boxes and on the dead. What the story hands out, both of you get. What you drop exists once: your friend can take it.
- When one player opens the pause menu, the game stands still for both.
- When the host reaches the next level, the friend follows without doing anything. The host presses a key when the loading
  screen asks for one; until then the friend's game waits.
- When the friend dies, a new body appears next to the host after 5 seconds. When the host dies, both go back to the last
  checkpoint, which takes about 20 seconds. The friend's game stands still until then.
- Friend: F8, or GO TO MY PARTNER in the co-op menu, takes you to the host. Use it when you are stuck, or behind a door that
  has closed. It happens by itself when you are more than 60 m away for 6 seconds.
- To stop: F7, LEAVE THE SESSION, or quit in the game's pause menu. When the host leaves, the session ends for both.

What your friends see
- Discord shows the level, co-op or single player, and how many of two are in, while it runs on your PC. There is nothing to
  set up.
- Steam shows the same when a friend looks at "View game info". The two of you stand together in the friends list.
- You don't want that? F7, SETTINGS switches each of the two off. Discord may still show the game by itself; that is a matter of
  Discord's own settings.

Saves
- The host's checkpoints during co-op go to a save of their own (coop_auto_save). LAST CHECKPOINT goes on from
  your newest checkpoint, whether you played it alone or together.
- When the host reaches the next level, the game notes the host's equipment for that level, as it does in a story played
  alone. It is one more reason to back up your saves first.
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
- player_name: the name others see in the list of games on the local network. Empty = your Steam name.
- discord_status, steam_status: true or false, the same as F7, SETTINGS.
- fps_limit: frames per second at most, for example 60. 0 = no limit. Try it when the graphics card gets too hot or the driver
  resets: in a window the game's own vertical sync does nothing.

Remove the mod
- Delete dinput8.dll and the metro_coop folder from the game folder.
