# Source of `assets/tekken6/ulus10466-mods.bin`

IronDuck adds its features to Tekken 6 (USA, ULUS10466) in memory when the game starts. This
folder is the source of that file: Quick Match, the Player Lobby, the automatic lobby, the room
picker, the rank overlay and the stage list. It is under the same license as the rest of the app
(see `LICENSE.TXT` and `assets/licenses`).

**No part of the game is here.** You need your own copy of the game. The build reads its program
(`EBOOT.BIN`) and writes only the differences. `.gitignore` keeps `.bin`, `.iso` and patch lists
with bytes of the game out of the repository. Please keep it that way.

## What is what

| Folder / file | What it makes |
|---|---|
| `quick_match/` | Quick Match and the Player Lobby inside the game (C and MIPS assembly) |
| `lobby/native/` | the automatic lobby controller, `native_adapter.c` and what it uses. `build_target.py` compiles it, the `test_*_mips.py` files test it |
| `lobby/` | puts the controller into the program of the game |
| `earlier_steps/` | the room picker, the stage list and the rank overlay |
| `build_lobby_iso.py` | puts the lobby and the rank overlay together (`combine_executables`) |
| `make_ulus10466_mods.py` | makes `ulus10466-mods.bin` from all of that. Its first lines describe the format |

## Tools

Python 3.12, [Zig](https://ziglang.org) 0.12.0 as the MIPS compiler (`ZIG`) and LLVM's `ld.lld`
(`LLD`). Two variables point to your own files: `T6_ISO` (the ISO) and `T6_EBOOT` (PPSSPP's
decrypted dump, `PSP/SYSTEM/DUMP/ULUS10466_EBOOT.BIN`).

## Order

1. `earlier_steps/`, each script reads what the one before wrote (folders `work` and `outputs`
   beside each other, the scripts in `work`): `build_selector_public`, `build_stages_public`,
   `build_combo_stages`, `build_combo_v2` to `v5` with their `pack_...` scripts,
   `build_stage_pool_experiment`, `build_restored_stage_pool`, `build_practice_stages`,
   `build_practice_pool_fix`, `build_separate_stage_pool`, `build_stage_heap_reservation`,
   `build_unified_stage_pool`, `build_total_aligned_meter`. The result is
   `rank-meter-test19-eboot.bin`. The combo display of these steps is not used by the app.
2. `lobby/native/build_target.py`, its tests, then `lobby/build_private_lobby_iso.py`
   (`T6_LOBBY_BASE_ISO`, `T6_OUTPUT_ISO`).
3. `make_ulus10466_mods.py <T6_EBOOT> build_lobby_iso.py <work folder> <output> --zig ... --linker ...`

These are the scripts as they were used, step by step, so the early ones are rough. They check
the SHA-256 of what they read and stop when something does not fit.
