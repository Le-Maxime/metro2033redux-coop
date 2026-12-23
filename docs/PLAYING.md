METRO 2033 REDUX CO-OP: HOW TO PLAY
===================================

An early test build for two players. Expect bugs. Back up your saves first.

What you need
- Both players: Metro 2033 Redux, Next-Gen update, with an unpacked metro.exe (SteamStub removed). The launcher checks
  this and tells you when the exe is a different build. The mod does not include any game files.
- Both players: the same version of this mod.

Install (both players)
1. Copy the metro_coop folder into the game folder, next to metro.exe.
2. If Windows Defender blocks the launcher: the mod loads a DLL into the game, which antivirus programs distrust. The
   source code is at https://github.com/realblastex/metro2033redux-coop if you want to check or build it yourself.

Start (both players)
- Run metro_coop\MetroCoopLauncher.exe. It starts the game with the mod.
- F7 opens the co-op menu, at the title screen, in the main menu and while you play. On a gamepad: BACK and START
  together. The menu works with the mouse, with the arrow keys and ENTER, and with a gamepad.

Host
1. F7, HOST A GAME. Pick LAST CHECKPOINT or a level, or USE THE GAME'S MENU to start with NEW GAME, CHAPTERS or
   CONTINUE as usual. If you are already playing: F7, HOST THIS LEVEL.
2. The level loads and stands still on its first frame until your partner is in, so you both see it from the start. The
   co-op menu shows that. START WITHOUT PARTNER starts it alone, and your partner can still join later.
3. Allow metro.exe in Windows Firewall when Windows asks. The game uses UDP port 1000, the game list UDP port 2033.
4. In the same home network your partner finds your game in a list. Over the internet, forward UDP port 1000 to your PC
   and tell your partner your public address, or put both PCs into one virtual network (a VPN such as Tailscale).
   The co-op menu shows your local address while you host.

Join
1. Wait until the host's level has loaded.
2. F7, JOIN A GAME. Pick your partner's game from the list, or type the address and press ENTER.
3. The game loads the host's level and your character appears next to the host.

While you play
- F7 shows who is connected. The joining player finds GO TO MY PARTNER there (or presses F8): use it when you are stuck,
  or behind a door that only opened for the host. It also happens by itself when you are more than 60 m away for 6
  seconds.
- To stop: F7, LEAVE THE SESSION, or quit in the game's own pause menu. When the host leaves, the session ends for both.

How the story works in co-op
- The host's game runs the story. Let the host open doors, talk to people and start scenes.
- During the host's scripted scenes the joining player can walk around.
- When the host reaches the next level, the joining player follows automatically.
- If the joining player dies, a new body appears next to the host after 5 seconds.
- If the host dies or loads the last checkpoint, the joining player comes back by itself. This takes about half a minute.

If something breaks
- Both players: F7, LEAVE THE SESSION, then host the last checkpoint and join again. If that does not help, close the
  game and start it again with the launcher.
- The logs are metro_coop.log and engine.log in the metro_coop folder.

Settings (metro_coop.ini in the metro_coop folder)
- player_name: the name your partner sees in the list. Empty = your Steam name.
- menu_key: F1 to F12 (not F10), if F7 does not suit you.
