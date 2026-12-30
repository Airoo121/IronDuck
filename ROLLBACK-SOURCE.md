# IronDuck v1.0.8 - corresponding source code

This tree is the complete corresponding source code of the **IronDuck v1.0.8** release
(Windows `IronDuck.v1.0.8.PC.zip` and `RollbackPSPTekken.v1.0.8.Windows.zip`, which hold the
same program, and Android `IronDuck.v1.0.8.Android.apk`), published at
https://github.com/Airoo121/PPSSPPTekken-6Rollback/releases/tag/v1.0.8

Up to v1.0.7.1 the app was called RollbackPSPTekken.

IronDuck is a modified version of **PPSSPP**, the PSP emulator by Henrik Rydgård
and the PPSSPP contributors (https://github.com/hrydgard/ppsspp). It adds GGPO-style
rollback netcode for Tekken 6 (USA, ULUS10466) on Android and Windows.

## Based on

Upstream PPSSPP commit `3c6c7f5` (2026-10-06, "Merge pull request #22433 from
hrydgard/softgpu-threading", https://github.com/hrydgard/ppsspp/commit/3c6c7f548b1582956478779952e424e2e3ed8ddd).
The first commit of this branch is that upstream tree, unmodified; the next commit adds
v1.0.6.1, v1.0.6.2, v1.0.7, v1.0.7.1, and the last commit adds this release, so `git diff HEAD~1 HEAD`
shows every change since v1.0.7.1 and the diff against the first commit shows every modification.

Main modifications:
- `Core/GGPORollback.*`, `Core/Tekken6Rollback*`, `Core/Rollback*`: rollback session,
  input handling, save/restore and delay negotiation for Tekken 6.
- `ext/ggpo/`: GGPO rollback library (MIT, see `ext/ggpo/LICENSE`), adapted; see
  `ext/ggpo/UPSTREAM.md`.
- `Core/HLE/` (ad hoc networking, relay, module loader), `Core/SaveState.cpp`,
  `Core/MIPS/`, `Core/HW/`, `GPU/`: emulator changes needed by rollback.
- `Core/Tekken6Mods.*`, `assets/tekken6/ulus10466-mods.bin`,
  `Tools/tekken6_mods/make_ulus10466_mods.py`: lobby picker, rank overlay and
  all-stages patch applied in memory to the original game executable at boot.
- `Core/HLE/proAdhocServer.*`: packet relay (TCP 27313) next to the built-in ad hoc
  server, for rollback over LAN/VPN.
- `ext/aemu_postoffice/`: the aemu_postoffice relay client/server (GPL-3.0), with local
  changes. It is included here as plain files instead of a submodule because the changes
  are not in the upstream repository (https://github.com/Kethen/aemu_postoffice).
- `Core/Capture/`, `UI/Rollback*`, `UI/CaptureSettingsScreen.*`, `Core/RollbackUpdater.*`,
  Android `Rollback*.java`: video capture, about/update screens and the in-app updater.
- `Core/RollbackReport.*`, `UI/RollbackReportScreen.*`, Android `RollbackReportSaver.java`:
  Report a Problem (sanitized log .zip).
- `UI/GameSettingsScreen.*`: Rollback Netcode settings section and the Enhanced Features
  pop-up; `Core/Tekken6Mods.*` and the version-3 mods asset add per-feature switches.
- `Core/HLE/sceCtrl.cpp`: taps made between two controller samples reach the next sample.
- v1.0.7: `Core/RollbackUdpP2P.h` (optional direct UDP between players), `Core/HLE/proAdhoc.cpp`
  and `ext/aemu_postoffice/` (ad hoc server and relay over UDP, ENet), `Core/RollbackWriteTracker.h`
  and `Core/SaveState.cpp` (lighter rollback), `Core/RollbackFastCores.h` and
  `android/jni/PerformanceHint.*` (phone speed in matches), `Core/HW/StereoResampler.*` and
  `Core/HW/GranularMixer.*` (sound during connection stops), `GPU/GPUCommon.cpp` (movie speed fix
  from PPSSPP v2.0), `UI/MainScreen.cpp` (main screen in the style of PPSSPP 2.0).
- v1.0.7.1: `Core/HLE/__sceAudio.cpp` (a rollback no longer clears the queued sound), and
  `Core/HLE/sceNetAdhoc.cpp`, `Core/Tekken6RollbackSession.cpp`, `Core/Tekken6RollbackGame.h`
  (the opponent's "syncing" messages are answered while the game is held between rounds).
- v1.0.8: `Core/Tekken6QuickMatch.*`, `Core/Tekken6Lobby.*`, `Core/Tekken6Watch.*` (Quick Match, Player
  Lobby, spectating), `Core/AdhocServerPing.*` and `UI/AdhocServerScreen.*` (server list),
  `Core/RollbackLogs.*` (log folder), `UI/MiscScreens.cpp`, `UI/Background.cpp`, `UI/MainScreen.cpp`,
  `assets/ui_images/duck_*` (intro and look), `UI/RollbackAboutScreen.cpp` and `assets/licenses`.
- `Tools/tekken6_mods/`: the source of `ulus10466-mods.bin`, now complete. Versions before v1.0.8 were
  published without the source of the lobby controller (`lobby/native/`), the lobby and rank build
  scripts (`build_lobby_iso.py`, `earlier_steps/`); they apply to those versions, too.
- `docs/GGPORollback.md`, `docs/rollback-*.md`, `Tools/rollback/`: design notes and tools.

## License

- PPSSPP and all modifications in this tree are licensed under the **GNU General Public
  License, version 2 or (at your option) any later version** - see `LICENSE.TXT`.
  Files added by this project that carry no license header are under the same
  license (GPL-2.0-or-later).
- `ext/aemu_postoffice/` is licensed under the **GNU GPL version 3**
  (`ext/aemu_postoffice/gpl-3.0.txt`). Because it is compiled into the program, the
  distributed IronDuck binaries as a whole are covered by GPL-3.0-or-later (`LICENSE-GPL-3.0.txt`),
  as also `ext/libkirk/` and `ext/xbrz/` are under GPL 3.0. All license texts: `assets/licenses/`.
- Third-party components keep their own licenses and notices, including:
  `ext/ggpo/` (MIT), `ext/at3_standalone/` (LGPL-2.1-or-later), and the other `ext/`
  libraries and submodules listed in `LICENSE.TXT` and their own folders.
- `assets/tekken6/ulus10466-mods.bin` holds the changes to the game in memory. Its source is in
  `Tools/tekken6_mods/`, under the same license. Tekken 6 is (c) Bandai Namco; you need your own copy
  of the game.

## Building the release

Submodules (unmodified upstream versions, pinned by this commit): run
`git submodule update --init --recursive`.

### Windows (x64)
- Visual Studio 2026 (18) Community, MSVC toolset 14.51, Windows SDK.
- `MSBuild Windows\PPSSPP.sln /m /p:Configuration=Release /p:Platform=x64`
- Output: `PPSSPPWindows64.exe`, distributed as `IronDuck v1.0.8.exe` next to
  the `assets` folder. `UnitTest.exe all` (run from the repository root) runs the unit tests (146 pass; 6 older rollback tests are out of date and fail).

### Android
- JDK 21, Android SDK (compileSdk 37), NDK 29.0.14206865, Gradle wrapper in this tree.
- `gradlew :android:assembleNormalOptimized -PANDROID_VERSION_CODE=1200852 -PANDROID_VERSION_NAME=v1.0.8`
- The application id `org.ppsspp.ppsspp.rollbacktest` (same as v1.0.7.1, so it installs as an
  update) is set in `android/build.gradle.kts` and the app name `IronDuck` in
  `android/res/values/strings.xml`; no init script is needed.
- Output: `android/build/outputs/apk/normal/optimized/android-normal-optimized.apk`,
  signed with the PPSSPP repository's debug key (`android/debug.keystore`).

## Released files (SHA-256)

- Windows exe `IronDuck v1.0.8.exe`: `9d3162cf7823927d5e7be45fe715127963b8e1024074537eed4cd8a0bef7da4d`
- `IronDuck.v1.0.8.PC.zip`: `2352d9aa6e80b2b90236f3d0bf8ef28fef763516b3259b4dc55c241bb14f8332`
- `RollbackPSPTekken.v1.0.8.Windows.zip`: `daecb2482952f5f58a05ba19e8c8223190cb2e21fa93457a0a8a5c595074fe44`
- `IronDuck.v1.0.8.Android.apk`: `f95db5f8944c6ee0fba6f6dba33bcb3a237f8aa571a7c3d40828ed4ffa91636f`

Exact byte-for-byte rebuilds depend on the build paths and build date (embedded in the
binaries); the code itself rebuilds identically from this tree.
