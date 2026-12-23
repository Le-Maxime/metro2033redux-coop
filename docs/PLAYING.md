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

Host
1. Run metro_coop\MetroCoopLauncher.exe and click "Host a game".
2. Load a save or start a new game. The window title changes to "Metro Redux [host]" once the level is running.
3. Allow metro.exe in Windows Firewall when Windows asks (UDP port 1000).
4. Tell your friend your IP address. In the same home network that is your local address (ipconfig shows it). Over the
   internet, forward UDP port 1000 to your PC, or put both PCs into one virtual network (a VPN such as Tailscale).

Join
1. Wait until the host is in the level.
2. Run metro_coop\MetroCoopLauncher.exe, type the host's IP address, click "Join". Press a key at the title screen.
3. The game loads the host's level. Your character appears about 15 seconds later.

Keys
- F8  (joining player) jump to the host. Use it when you are stuck, or behind a door that only opened for the host.
      It also happens by itself when you are more than 60 m away for 6 seconds.
- F9  host the level you are in, if the launcher did not do it.
- F11 join again from the main menu.

How the story works in co-op
- The host's game runs the story. Let the host open doors, talk to people and start scenes.
- During the host's scripted scenes the joining player can walk around.
- When the host reaches the next level, the joining player follows automatically. This takes about a minute.
- If the joining player dies, a new body appears next to the host after 5 seconds.
- If the host dies, both games restart from the last checkpoint. This takes about a minute.

If something breaks
- Both players: close the game, start again with the launcher, and let the host load the last save.
- The logs are metro_coop.log and engine.log in the metro_coop folder.
