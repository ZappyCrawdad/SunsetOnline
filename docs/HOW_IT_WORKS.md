# How SunsetOnline works

[Español](COMO_FUNCIONA.md) · **English**

This document explains the parts of the mod and what we know about the game. The changes in each version are in
[Releases](https://github.com/ZappyCrawdad/SunsetOnline/releases). The code comments and the log are in Spanish.

## The pieces

```
Sunset.exe ──loads──> XInput9_1_0.dll (our loader) ──loads──> SunsetOnline.dll (the mod)
                          │
                          └── forwards the controller to the real Windows XInput
```

| Folder | What is in it |
| --- | --- |
| `src/loader/` | The loader. It poses as `XInput9_1_0.dll`. It almost never changes. |
| `src/core/` | Reusable pieces that know nothing about the game: log, settings, memory reading, crashes and hooks. |
| `src/game/` | What we know about Sunset.exe: the supported version and the main addresses. |
| `src/mod/` | The mod's entry point and each feature, in its own file. |

The exe is encrypted and decrypts itself when it opens: `code_gate.cpp` waits for it to finish before it changes anything. If the game is
updated, the mod sees that the version is different and does nothing until the addresses are updated.

`game_fixes.cpp` fixes bugs in the game itself that only show up in network play. If the game freezes, `hang_watcher.cpp` writes to the
log where each thread is (also with Ctrl + F12).

## Settings

`SunsetOnline.ini` explains each option (in Spanish). The main one is `lan_role`, the role of the PC:

| `lan_role` | What it does |
| --- | --- |
| 0 | Nothing |
| 1 | In the main menu, searches for games on the local network |
| 2 | **Normal.** Hosts its own game and becomes a guest when it joins another one |
| 3 | (Testing) Joins the first game it finds at startup |
| 4 | (Testing) Loads its own world and then joins the first game it finds |
| 5 | The same as 2. Left over from when the role was chosen by hand |

3 and 4 need `union_automatica=1`. If you open two copies of the game on the same PC, the second one uses
`lan_role_2` and writes `SunsetOnline_2.log`.

`commandline.txt` needs `-cryptography none` because the original encryption uses a key from the online service, which no longer exists.

## Connection

**Steam (`steam_lobby.cpp`, `steam_tunnel.cpp`).** The game only knows how to play on a local network. The mod gives each player in the
lobby a made-up IP (10.77.x.y) and sends through Steam whatever the game sends to it. That is why no ports need to be opened.

**Changing roles (`lan_role.cpp`, `lan_host.cpp`).** Nobody picks it: everyone is a host until they join someone else. The change happens in
the main menu, where there is no game to cut off: it closes the network session and repeats the step that creates it. That is why Ctrl + F9 goes through there.

**Joining a game in progress (`guest_world.cpp`).** The host sends their position through the Steam lobby, and the guest loads the city
around them. If a part does not arrive, it asks for it again and, in the end, joins without it. On a local network the position is not sent.

**Leaving as a guest (`guest_exit.cpp`).** The game only closes the match if you are the host. The mod lets the guest leave the
session without affecting the others.

**Names and profiles (`player_identity.cpp`).** Each PC introduces itself with its Steam name and SteamID.

## Making everyone see the same thing

- **City zones (`zone_keeper.cpp`).** The city loads in zones, and each character only exists where its zone is loaded. A guest cannot
  activate a zone that the host does not have. So the host also loads the zones near the guests, the mission's allies and the respawn
  point. When the fullest table in the game reaches 80%, no more zones are requested.
- **Game tables (`bigger_tables.cpp`).** At startup the game reserves a fixed space for models, components, actors and so on, sized for the
  city around one player. If it fills up, the game closes. The mod makes the tables bigger before the engine starts. Turn it off with
  `tablas_grandes=0`.
- **Objects (`city_sync.cpp`).** The scripts that add or remove things only run on the host, which sends the list of changes to the others
  through the Steam lobby. Objects that a script moves or animates are not sent yet.
- **Scene characters (`scene_cast.cpp`).** The game said who plays each role with a number that is only valid on one PC. The mod uses one
  that is valid on all of them.
- **Scenes and people (`cinematic_sync.cpp`, `message_queues.cpp`).** A scene waits for its part of the city to load, and the queues where
  the host describes what is in the city are bigger, so that no messages are lost.
- **Diagnostics (`people_watch.cpp`, `wardrobe_watch.cpp`).** They only write to the log: why a character is missing for the guest
  (`[Personas]`) and what clothes each ally has (`[Ropa]`).

## Campaign in a group

On Xbox the campaign was single-player and the co-op mode was Chaos Squad. Even so, the game has what it takes to share missions: when
someone joins, the host sends them which ones are completed and which are in progress, and the guest keeps them in a list separate
from their own save.

- **Black screens (`black_screen.cpp`, `challenge_loading.cpp`).** Missions and challenges cover everyone's screen, but only uncover it on
  the PC of the player who opened them. The mod uncovers the others. In the story in a group, it also removes a black screen that lasts more
  than 8 seconds with no loading or mission screen to explain it. The game has two different kinds of black: the full-screen fade and a
  curtain that covers the city but sits under the windows (`ShowHUDFullBlack`). The mission window removes the curtain when it closes, so on
  a PC where that window never opens it has to be removed separately.
- **Fast travel (`fast_travel.cpp`).** The original reloads the city for everyone. In a group, the mod only moves the character of the player
  who traveled, without cancelling the mission in progress.
- **Moving away from a mission (`mission_limits.cpp`).** Many missions fail if a player moves away from the objective, and the game checks
  everyone. With the mod, only the best placed player counts: the mission fails when nobody is left nearby.
- **Challenges (`challenge_players.cpp`, `challenge_loading.cpp`).** The original only puts the player who picked the challenge in it. The mod
  adds the players within 60 m of them. The others keep doing their own thing: no window, no loading screen, no trip to the start and no
  scoreboard. Leaving the area only fails the challenge when nobody is left inside. When it ends, the game restarts the city and moves
  everyone; if someone is far away, the mod skips that restart. When the results are accepted, the game puts up a black curtain that only the
  host removes: on the other PCs the mod removes it. Race rings are drawn on every PC, as in the original. In Chaos Squad everyone takes
  part, as in the original.
- **Everyone at their own pace (`own_pace.cpp`).** A mission's scripts play the scene, fade to black and take everyone to the same place. The
  mission belongs to whoever is within 60 meters of its scenes. A player who is far away skips all three; a player who is near takes part as
  usual.
- **The host and other players' scenes (`scene_bystander.cpp`).** The host cannot skip a guest's scene, because the mission waits for it to
  end. The mod lets it run without the host: the guest's character is the lead, and the camera is not applied.
- **Interface and controls (`player_freedom.cpp`).** A mission's scripts hide the interface and lock the character on every PC, and give them
  back when the scene or the mission screen closes. Where those never open, nobody gave them back. For a player who is far away, the mod
  ignores those orders; if they arrived before it knew the mission was someone else's, it undoes them.
- **Going back to your place (`return_place.cpp`).** When a mission is cancelled or retried, the game reloads the city for everyone and puts
  them at the checkpoint. That cleans up the mission, so it stays: a player who was far away also sees the loading screen, and then returns to
  where they were.
- **The screen of a new mission only has one button.** That is how the original game works (`missionscreens.gfx`): the B button does nothing
  there. You cancel it later, from the pause menu.
- **Respawning (`respawn.cpp`, `fall_rescue.cpp`).** The game uses the mission's last checkpoint, which belongs to the host. For a guest who
  is far away, the mod picks the nearest point in the part of the city they have loaded. If someone falls through the floor, they go back to
  the last place where they were standing.
- **Scene voices (`scene_voices.cpp`).** Each PC plays the scene with its own character, but the game sent its lines to the others and two
  voices were heard. The mod plays those lines only on each player's own PC. What someone far away says during another player's mission runs
  silently and without subtitles: it cannot be skipped, because the mission script waits for the line to end.
- **Join and leave notices (`player_notices.cpp`).** Each PC checks the game's player list twice per second and shows who joined or left with
  the banner the game uses for Chaos Squad (`hud_notice.cpp`). It works for Steam and for the local network.
- **Missions started by a guest (`guest_missions.cpp`).** Scripts only run on the host's PC and always name the host's character. If the
  mission belongs to a guest who is far away, the mod opens the start screen on the guest's PC and tells the host when they accept or abandon
  it (the game only lets the host abandon). The messages travel through the Steam lobby (topic 9); without a lobby, everything stays as in the
  original. During the scene, `player_freedom.cpp` applies to the guest's character what the script asks for the host's: hiding it and locking
  its controls.
  It also fixes the activity list in the pause menu: in the campaign the game filled it from the guest's own save, and now it uses the host's.
  Picking another mission in that list only changes the one the guest follows; it does not cancel the group's.
- **Black screen when the city reloads (`world_reload.cpp`).** When a mission is cancelled the city reloads and the game covers it with a
  curtain. It does not remove it if it believes a mission window is about to open. If none is open on this PC, the mod removes it when play
  resumes. For 20 seconds it writes to the log whether the screen looks black (`screen_light.cpp`: only the average brightness, no images are saved).

## Players on the map

`player_map.cpp` shows them on both maps, and `player_icons_patch.cpp` changes their drawings in memory.

- **Minimap.** The game already draws the others as a dot, but removes it beyond 107 meters. The mod keeps it at the edge of the circle.
- **Pause map.** The game sends everyone's position, but the menu only has one arrow, for this PC. The mod adds eight colored arrows and moves
  them with the menu's own function, 10 times per second. That function was private and the mod makes it public. The color depends on the order
  in the player list.

## Chaos Squad

The game decides the type of match in `ModeLobby_StartGame` (0 = campaign, 1 = Chaos Squad). On PC that function can still start
Chaos Squad, but the menu and the booths that did it on Xbox were removed.

- **The round.** `GameManagerRiotSquad` runs it. It needs to know which district to use, which on Xbox came from matchmaking. The mod fills
  it in the same way as the game's own `-area` option.
- **Menus.** `chaos_tab.cpp` adds the pause menu tab. `title_menu.cpp` does not change the main menu: it only follows the invites. The menus
  are Flash files: the mod gives the game a modified copy in memory, without touching its files. `chaos_squad_fondo.bc7` is an optional
  image for the tab, created with `tools/make_background.py`.
- **The lobby (`chaos_lobby.cpp`).** The original screen (`PopupRiotSquadMenuUI`) is still in the game, but on PC nobody opens it and it
  depends on the Xbox party. The mod opens it from the pause menu tab, which is what the game did on Xbox, gives it the players in the Steam
  lobby and changes two buttons: the search one starts the match in the marked district and the invite one opens the Steam window. The match
  is always "public", which here means open to your friends. Through the Steam lobby, the host shares whether they are waiting there or
  already playing: so the guest sees the lobby when they accept the invite, and joins when the match exists. If the guest accepts in the
  middle of their own game, they join the Steam lobby without leaving that game, which they still host. When the other player starts, the mod
  takes the guest to the main menu, changes their role and joins them directly. An invite sent from the Chaos Squad lobby counts as "waiting
  there" even if the host closes it. The star marks the owner of the Steam lobby.
- **Joining directly (`direct_join.cpp`).** To join someone else, our character must already be loaded. If the game was just opened, the guest
  loads their own save first and then moves to the host's game. If they were already playing, the character is still in memory: the mod looks
  for the host from the main menu and joins there, which is what the game does when an invite is accepted. If that fails, it takes the long way.
- **Appearing on the ground (`player_guard.cpp`, `spawn_settle.hpp`).** The game creates the character in the center of the map and removes the
  loading screen even if the ground at its spawn point takes a few more seconds. The mod keeps that screen up and, if the character drops more
  than 3 meters, puts it back, until it is standing (12 seconds at most). Only at the start of the match, not when respawning.
- **The lobby keyboard (`lobby_keys.cpp`).** The menus do not receive the keyboard: the game translates arrows, WASD, Enter, Space, Backspace
  and Esc into controller buttons, and sends each button with its own key code (the X button is Tab, Y is Space). X and Y have no key, so the
  mod reads the X and L keys and sends those codes. In `riotsquadmenu.gfx`, in memory, WASD becomes movement and Esc closes.
  The game decides who gets the keyboard with a stack of contexts, and the lobby shares a number with the mission and challenge screens. If one
  of them closes while the lobby is open, the lobby loses the keyboard: the mod checks for this and gives it back.
- **Waiting as a group (`group_wait.cpp`).** Closing the lobby is not leaving the group. The sign is the original "searching for a match" one:
  the mod changes its text (`CS_LOBBY_SEARCHING`) and shows it 4 out of every 7 seconds. If the host starts, whoever was waiting joins by itself.
- **Changing modes (`mode_switch.cpp`).** Goes from the campaign to Chaos Squad, and back, behind the loading screen.
- **Missions (`mission_world.cpp`, `campaign_guard.cpp`).** Both modes share the save file. The mod resets the Chaos Squad missions when a
  round starts and protects the state of the campaign ones.
- **Character (`hero_look.cpp`).** The game has one character sheet for each mode, and the Chaos Squad one starts empty. The mod copies your
  campaign body into it.
- **Dying (`solo_rules.cpp`).** In a group, the mission fails if everyone is down at the same time, as in the original. When you play alone,
  dying does not fail it.
- **Inactivity.** The game used to kick the player after 5 minutes and 10 seconds. This is turned off.
- **Stuck mission (`mission_rescue.cpp`).** Missions have no general time limit. Ctrl + F8 fails the current one.
- **Scavenger Scramble.** It has 5 rounds that ask for 60, 65, 75, 80 and 85% of the points. The first one lasts 90 seconds, and each of the
  next ones lasts the time left over plus 30.

## Saves

The mod uses your normal save, the same one as without the mod.

- **Protection (`save_keeper.cpp`).** When saving, the game deletes the previous file, and if it saves twice in the same second it may delete the
  new one. The mod moves whatever is deleted to `SunsetOnline_partidas` (the last 500) and never lets the last complete save be deleted. So
  deleting your only save from the game's menu has no effect. Damaged saves are not listed, and when the game opens all of them are copied to
  `SunsetOnline_respaldos` if they changed (the last 10 backups).
- **Sessions (`session_saves.cpp`).** In someone else's game or in Chaos Squad, the game saves to `SunsetOnline_sesion` and your own save is not
  touched. Back in the main menu the two are merged: your character as it ended up (money, weapons, clothes, level) with your own story's
  missions. What is completed in the host's story does not count in yours. If the game closes halfway, the merge happens the next time it opens.
  It works the same way as Sunset Overdrive Reborn.
- **Progress in a group (`session_saver.cpp`).** During a session it requests a save every 5 minutes and if the connection drops.
- **Development (`own_saves.cpp`).** With `carpeta_propia=1`, the test copy saves separately, in `SunsetOnline_perfil`. The first time, it copies
  your saves there, and the normal one is only read.

## Preparing a version

`tools/make_package.sh` builds the `.zip` with the files, the settings and the instructions. It is the same for all players. Each version is
published in [Releases](https://github.com/ZappyCrawdad/SunsetOnline/releases) with its list of changes.
