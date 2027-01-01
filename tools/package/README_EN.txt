SunsetOnline @VERSION@
====================

Unofficial mod to play Sunset Overdrive (Steam, PC) in a group.
Every player needs their own copy of the game on Steam and this same version of
the mod (@VERSION@). It works the same for the player who invites and the players
who join. To play over the internet you must be friends on Steam.


BEFORE YOU START
----------------
1. Check that the files have not changed. Open PowerShell in this folder and
   type:
       Get-FileHash *.dll, *.ini
   The codes must match the ones in SHA256SUMS.txt. Compare the one for
   SunsetOnline.dll with the one shown on the download page.
2. Back up your save: the mod uses your normal one. It is in this folder (paste
   it in the File Explorer address bar):
       %LOCALAPPDATA%\Sunset\Saves
3. Do not turn off your antivirus. If it warns you about something, stop and ask
   before you continue.


INSTALL
-------
1. In Steam: right-click Sunset Overdrive > Manage > Browse local files. The
   folder with Sunset.exe opens.
2. Make a copy of commandline.txt and name it commandline.original.txt.
3. Open commandline.txt with Notepad. At the end of the existing line, add a
   space and this text (do not delete anything, keep it all on one line):
       -riot_squad -lan -cryptography none
4. Copy these three files to that folder:
       XInput9_1_0.dll
       SunsetOnline.dll
       SunsetOnline.ini
   If a file with the same name is already there, back up the original first.
You do not need to change SunsetOnline.ini. Its comments are in Spanish.


UPDATE FROM AN OLDER VERSION
----------------------------
1. Close the game.
2. Copy the same three files (XInput9_1_0.dll, SunsetOnline.dll and
   SunsetOnline.ini) to the game folder and replace the old ones.
You do not need to uninstall anything or edit commandline.txt again. Your save
does not change. All players must update to the same version.


INVITE
------
1. Open the game from Steam and load your save.
2. Press Ctrl + F10, or invite from your Steam friends list. The player who
   invites is the host.
For Chaos Squad, use its tab in the pause menu.


JOIN A GAME
-----------
1. The host opens the game, loads their save and invites you on Steam.
2. Open your game normally from Steam and stay in the main menu.
3. Accept the invite. You do not have to choose anything else. If the host is in
   the Chaos Squad lobby, it opens for you too: wait there.
4. If the host is playing the campaign, your game loads your own save first. A
   few seconds later it goes back to the menu for a moment and joins the host.
You can also accept while playing alone: you stay in your game and, when the host
starts, your game joins theirs by itself.
If Windows asks about the firewall, allow private networks only.


IF SOMETHING GOES WRONG
-----------------------
Close the game and copy the file SunsetOnline.log, which is next to Sunset.exe.
Do it before you open the game again, because the file is replaced.
The log is in Spanish. It may include IP addresses and your Steam name: send it
only to someone you trust and do not post it publicly.


UNINSTALL
---------
Delete the three files (or restore the originals if you backed any up) and put
your original commandline.txt back.
