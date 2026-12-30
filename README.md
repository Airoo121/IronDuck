<p align="center">
  <img src="images/ironduck-wink-transparent.gif" alt="IronDuck logo: the duck rewinds, winks and gives a thumbs up" width="220">
</p>

# IronDuck

**Duck the lag.** 🦆

IronDuck is an unofficial, fan-made fork of the PPSSPP emulator with rollback netcode, so online matches feel smoother and more responsive. It runs on Windows and Android.

It works with the original Tekken 6 USA game (ULUS10466). Use your own copy: the game is not included.

*IronDuck is the new name of RollbackPSPTekken.*

**[Download the latest version](https://github.com/Airoo121/IronDuck/releases/latest)**

## Why "IronDuck"?

In fighting games, ducking at the right moment saves you. IronDuck does the same for your online matches: when lag attacks, it ducks, rewinds and keeps fighting.

**Iron**, because it's built to be tough. **Duck**, because every good fighter knows when to duck.

The logo tells the same story: the two darker ducks are the earlier frames, and the arrows point back, like a rollback.

## Rollback in action

A rollback match over an online server:

<img src="images/rollback-match.jpg" alt="An online match with rollback netcode" width="830">

## What's new in v1.0.8

### Quick Match
Choose your side and your character. IronDuck finds an opponent with a good ping, and shows it before you accept.

<img src="images/quick-match-select.jpg" alt="Quick Match: choose your character" width="410"> <img src="images/quick-match-found.jpg" alt="Quick Match: opponent found, ping 56 ms" width="410">
<img src="images/quick-match-vs.jpg" alt="Quick Match: the battle starts" width="410">

### Player Lobby
Your own lobby for 2 to 10 players. Two fight, the winner stays, the next player comes. Choose battles, rounds, time and a passcode.

<img src="images/player-lobby.jpg" alt="Player Lobby with a waiting list" width="620">

### Spectating
Waiting for your turn? Watch the battle.

<img src="images/spectating.jpg" alt="Spectating a battle in the lobby" width="410"> <img src="images/spectating-2.jpg" alt="Spectating a battle in the lobby" width="410">

### Server list
See which servers are online, how many players they have, and your own ping to them.

<img src="images/server-list.jpg" alt="Server list with status and ping" width="480">

### New name and look
RollbackPSPTekken is now IronDuck, with its own logo, intro and menus.

<img src="images/intro.jpg" alt="The IronDuck intro" width="410"> <img src="images/main-menu-android.jpg" alt="The main menu on Android" width="410">

## Features

- **GGPO-Based Rollback Netcode** – Reduces the lag you feel in online matches.
- **Automatic Input Delay** – Sets the input delay to fit your connection.
- **Quick Match** – Pick your side and character, and the app finds an opponent with a good ping. Rematch or find a new match after the fight.
- **Player Lobby** – Create or join a lobby for 2 to 10 players, with an optional passcode. The winner stays and the next player goes up.
- **Spectating** – Watch the battles in your lobby while you wait for your turn.
- **Same Side Play** – In Quick Match and Player Lobby, both players can choose the same side. Each one sees the fight from their own side.
- **Server List** – See which servers are online, how many players they have, and your own ping to them.
- **Rollback Profiles** – Choose how the netcode plays, for example smoother or more responsive.
- **Network Statistics Overlay** – See your connection during a match.
- **Lobby and Global Chat** – Talk to other players inside the emulator.
- **Built-in Tekken 6 Features** – The lobby system, rank overlay and all multiplayer stages are added automatically. No modded ISO needed.
- **Lobby Picker** – On the NETWORK menu, highlight BATTLE LOBBY and press L/R to choose ROLLBACK LOBBY, BTLLOBBY or Room 01-20.
- **Rollback over LAN/VPN** – The built-in ad hoc server includes the rollback relay, so you can play without the internet relay.
- **Video Recording** – Record your matches with game audio, using an on-screen button.
- **Instant Replay** – Save the last 15, 30, 60 or 120 seconds of play with one tap.
- **Report a Problem** – Makes a .zip with a match summary, so problems are easier to find and fix.

Quick Match and Player Lobby need the same IronDuck version and the same ad hoc server for everybody.

## What's Next

Tekken 6 is only the start. We're looking forward to bringing rollback netcode to more PSP fighting games in the future.

Each game needs its own work and testing, so there are no dates yet. Which game would you like to see next? Tell us in [Issues](https://github.com/Airoo121/IronDuck/issues).

## Install

- **Windows:** download the file that ends with `PC.zip`, extract it to a folder you can write to (not Program Files) and run the .exe.
- **Android:** download and install the Android .apk. It updates older versions and keeps your settings and saves.

Already have the app? Press **Check for Updates** inside it.

## Source Code

The source code for each release is published in this repository, one branch per release. The first commit in each branch is the unmodified PPSSPP source it is based on ([`3c6c7f5`](https://github.com/hrydgard/ppsspp/commit/3c6c7f548b1582956478779952e424e2e3ed8ddd)), and the commits after it add the changes. Build steps and license details are in `ROLLBACK-SOURCE.md` in each branch. The source of the built-in game changes is in `Tools/tekken6_mods` of the `source-v1.0.8` branch. The older branches miss some of its build files; they are the same there.

| Release | Source code |
|---|---|
| v1.0.8 | [`source-v1.0.8`](https://github.com/Airoo121/IronDuck/tree/source-v1.0.8) |
| v1.0.7.1 | [`source-v1.0.7.1`](https://github.com/Airoo121/IronDuck/tree/source-v1.0.7.1) |
| v1.0.7 | [`source-v1.0.7`](https://github.com/Airoo121/IronDuck/tree/source-v1.0.7) |
| v1.0.6.2 | [`source-v1.0.6.2`](https://github.com/Airoo121/IronDuck/tree/source-v1.0.6.2) |
| v1.0.6.1 | [`source-v1.0.6.1`](https://github.com/Airoo121/IronDuck/tree/source-v1.0.6.1) |
| v1.0.6 | [`source-v1.0.6`](https://github.com/Airoo121/IronDuck/tree/source-v1.0.6) |

## Credits

IronDuck is based on **PPSSPP**, the free and open-source PSP emulator created by **Henrik Rydgård** (hrydgard) and the PPSSPP contributors. Thank you to everyone who made it. All original PPSSPP credit belongs to them.

- PPSSPP source code: https://github.com/hrydgard/ppsspp
- PPSSPP website: https://www.ppsspp.org/

Other components:

- **GGPO** rollback library (MIT License) – https://github.com/pond3r/ggpo
- **aemu_postoffice** packet relay by Kethen (GPL-3.0) – https://github.com/Kethen/aemu_postoffice

## Disclaimer

IronDuck is an independent community project and is not an official PPSSPP release.

It is not affiliated with, endorsed by, or sponsored by the PPSSPP development team, Sony Interactive Entertainment or Bandai Namco Entertainment. Tekken 6 and all other trademarks belong to their respective owners.

The game is not included in this project. Use your own legally obtained copy.

## License

This project is derived from PPSSPP, which is licensed under the GNU General Public License version 2.0 or later (GPL-2.0-or-later). All modifications are released under the same license. See [LICENSE](LICENSE) (GPL-2.0 text) and [PPSSPP-NOTICES.TXT](PPSSPP-NOTICES.TXT) (PPSSPP's original license file, including the PSPSDK notice).

The program also includes aemu_postoffice, which is licensed under the GNU General Public License version 3 (GPL-3.0). Because it is compiled into the program, the distributed builds as a whole are covered by GPL-3.0-or-later, see [LICENSE-GPL-3.0.txt](LICENSE-GPL-3.0.txt). There is no warranty. Third-party components keep their own licenses and notices (see `PPSSPP-NOTICES.TXT` and the `ext/` folders in the source branches).
