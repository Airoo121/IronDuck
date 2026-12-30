# IronDuck (Tekken 6 rollback)

Experimental online rollback for **Tekken 6 on Android and Windows**, with
relay support and **1 frame of local input delay**.

[Download Test 38 and read the update notes](https://github.com/Airoo121/PPSSPP-Tekken-6-Rollback/releases/tag/rollback-test-38)

## Features

- Opt-in rollback with peer activation negotiation for the verified Tekken 6 USA profile (ULUS10466).
- Input prediction, machine snapshots, correction replay and independent replay verification.
- Relay multiplayer support and rollback connection status.
- Separate Android test app alongside the official emulator.
- Android ARM64, ARMv7 and x86-64 APK; Windows x64 download.

## Test 38 update

Rebases the host input-wait pacing baseline after a successful verified
correction/reference replay. This prevents replay processing time from being
charged as fresh native timer catch-up debt at the same input sequence.
1F delay, real network-wait catch-up and full validation are retained.

**Known issues:** Android-to-Android severe intermittent FPS drops and earlier
freezes remain under investigation. This candidate does not remove the cost
of replaying already-recorded waits. Its live FPS benefit is not verified yet.

## Checks

95 Release unit tests, 95 Debug unit tests and 446 PSP tests passed.
Android-to-Android live comparison, later rounds, rematches and disconnect
recovery are pending for this candidate.

## Setup and development

Use matching test builds and the exact same legally obtained ISO on both peers.
Enable Experimental Rollback on both, use matching relay settings and start
fresh without a savestate. No games, saves or private device logs are included.

See [build instructions, results and limitations](docs/rollback-test38-build.md).
Custom iOS work is paused in the [separate iOS repository](https://github.com/Airoo121/PPSSPP-Tekken-6-Rollback-IOS).

## Credits and license

Based on [PPSSPP](https://github.com/hrydgard/ppsspp), created by Henrik Rydgård
and contributors (GPL 2.0 or later, see [LICENSE.TXT](LICENSE.TXT)). It also uses
[aemu_postoffice](https://github.com/kethen/aemu_postoffice), libkirk and xBRZ, which are under
GPL 3.0, so the app as a whole is distributed under **GPL 3.0 or later**, see
[LICENSE-GPL-3.0.txt](LICENSE-GPL-3.0.txt). There is no warranty.

Rollback networking: [GGPO](https://github.com/pond3r/ggpo) (MIT). All other parts and their
licenses are in [assets/licenses](assets/licenses). The source of the changes to the game is in
[Tools/tekken6_mods](Tools/tekken6_mods). No game files are included.

Not affiliated with the PPSSPP team, Sony Interactive Entertainment or Bandai Namco Entertainment.
