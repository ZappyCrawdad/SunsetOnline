# SunsetOnline

[Español](README.md) · **English**

Unofficial mod that brings multiplayer back to **Sunset Overdrive** on Steam (PC). Play the campaign in a group and get back
**Chaos Squad**, the co-op mode that the PC version does not offer in its menus.

> [!WARNING]
> The mod is still in development. It is playable, but there are still bugs. Back up your save before you use it.

**[Downloads and release notes](https://github.com/ZappyCrawdad/SunsetOnline/releases)** ·
[How it works inside](docs/HOW_IT_WORKS.md)

<p align="center"><img src="docs/img/separador_principal.webp" alt="" width="100%"></p>

## What you can do

- **Play over the internet** with Steam invites, without opening ports, or on your local network (LAN).
- **Share the campaign:** missions, enemies, characters and challenges.
- **Play Chaos Squad:** missions, scores, voting and Night Defense, from the pause menu.
- **Keep your progress:** each player saves their character, money and purchases on their own PC.
- **Travel separately:** fast travel only moves the player who uses it.
- **See your group on the map:** each player shows up on the minimap and as a colored arrow on the pause map.

The mod's messages are in Spanish if your game is in Spanish, and in English for any other language.

## Screenshots

The game is in Spanish in these screenshots. We changed the players' names.

<table>
  <tr>
    <td width="50%"><img src="docs/img/captura_ciudad.webp" alt="Three players on a Sunset City street during a mission"><br><b>The campaign, in a group.</b> Three players in the same mission.</td>
    <td width="50%"><img src="docs/img/captura_azotea.webp" alt="One player jumps through the air while the other two stand on a rooftop"><br><b>Everyone at their own pace.</b> Players move freely, with their names in view.</td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/img/captura_grupo.webp" alt="Two characters with different clothes and hair, side by side"><br><b>Your own character.</b> Each player joins with their own character and clothes.</td>
    <td width="50%"><img src="docs/img/captura_puntuacion.webp" alt="Chaos Squad scoreboard with three players"><br><b>Chaos Squad.</b> The scores at the end of a mission.</td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/img/captura_sala.webp" alt="Chaos Squad lobby with the list of districts and players"><br><b>The Chaos Squad lobby.</b> The host picks the district and invites friends here.</td>
    <td width="50%"><img src="docs/img/captura_votacion.webp" alt="Vote between two Chaos Squad missions"><br><b>Voting.</b> The group picks the next mission.</td>
  </tr>
</table>

## Status

| Feature | Status |
| --- | --- |
| Two players on a local network | Works |
| Two players over the internet (Steam) | Works, being tested |
| Campaign in a group | Works, being tested |
| Chaos Squad with two players | Playable, with known bugs |
| Three players over the internet | Playable, with known bugs |
| More than three players | Not tested |
| DLC missions in a group | Not tested |
| Game in English | The mod has English text, not tested |

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Install

You need your own copy of Sunset Overdrive on Steam. All players must use **the same version** of the mod.

1. Download the `.zip` of the [latest version](https://github.com/ZappyCrawdad/SunsetOnline/releases) and unzip it.
2. In Steam, right-click Sunset Overdrive, **Manage**, **Browse local files**. The folder with `Sunset.exe` opens.
3. Copy `XInput9_1_0.dll`, `SunsetOnline.dll` and `SunsetOnline.ini` there.
4. Make a copy of `commandline.txt`. Then add this at the end of its line, without deleting what is already there:

   ```
   -riot_squad -lan -cryptography none
   ```

The `.zip` includes full instructions in `README_EN.txt` and the SHA-256 codes to check the files.

**Uninstall:** delete those three files and put your original `commandline.txt` back.

## Play in a group

You do not pick a role: the player who invites is the **host** and the player who joins is the **guest**. When you leave the group, you go back to hosting your own game.

**Over the internet**

1. The host loads their save and invites with **Ctrl + F10**, or from the Steam friends list.
2. The guest accepts the invite, in the main menu or while playing alone. The game loads and joins by itself.

**On a local network**

1. The host loads their save.
2. The guest loads theirs and presses **Ctrl + F9**. The game goes to the menu, loads again and joins by itself.

In both cases, the guest's game goes back to the menu for a moment before it joins. This is normal. If the invite is for Chaos Squad, the guest first waits in their own game until the host starts.

**Missions** come from the host's story. If you are near the player who started one, you watch the scene and play it together. If you are far away, you keep doing your own thing and can walk over to help.

## Play Chaos Squad

- **Enter:** use the **Chaos Squad** tab in the pause menu.
- **The lobby:** it is the game's original one. The host marks a district, invites friends and starts with the search button.
- **Guests:** if you accept the invite in the main menu, the lobby opens by itself. If you accept while playing your campaign, you stay in it. Either way, you join the match when the host starts.
- **Closing is not leaving:** if you close the lobby you are still in the group, and a small sign blinks at the bottom right while you wait. To leave the group, press L in the lobby.
- **Lobby keys:** WASD or arrows to move, Enter to select, X to invite, L to leave the group and Esc to close.
- **Leave:** use the same pause menu tab, or the last item in **Options**. You go back to your campaign.

You need a saved campaign game.

## Keys

| Key | Who | What it does |
| --- | --- | --- |
| **Ctrl + F9** | Player who joins | Finds a game on the local network and joins it |
| **Ctrl + F10** | Host | Opens the Steam window to invite friends |
| **Ctrl + F8** (2 seconds) | Host | Fails a stuck Chaos Squad mission so the round can go on |

## If something goes wrong

The mod writes what happens to `SunsetOnline.log`, next to `Sunset.exe` (in Spanish). Copy it before you open the game again, because it is replaced.
It may include IP addresses and Steam names: share it only with someone you trust and do not post it publicly.

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## For programmers

It is written in C++20. With Visual Studio 2022 (the "Desktop development with C++" workload), choose
*File → Open → Folder* and then *Build → Build All*. From the command line:

```
cmake -S . -B build
cmake --build build --config Release
```

[docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md) explains the parts of the mod and what we know about the game. The code comments are in Spanish.

**Project rules**

- Game files (executables, assets or memory dumps) are never uploaded.
- Game addresses are in `src/`, next to the code that uses them. The main ones are in `src/game/`.
- Changes in each version go in [Releases](https://github.com/ZappyCrawdad/SunsetOnline/releases), not in this file.

## Credits

Several solutions are based on [Sunset Overdrive Reborn](https://github.com/KowabungaOfficial/Sunset-Overdrive-Reborn), by Kowabunga
(see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)).

This project is not affiliated with the creators or owners of Sunset Overdrive. Trademarks belong to their respective owners.
