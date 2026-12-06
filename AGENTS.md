# AGENTS.md — MinUI (Personal Fork)

## Project Context
Personal fork of [shauninman/MinUI](https://github.com/shauninman/MinUI) — a minimal C99/SDL launcher and libretro frontend for retro handhelds.

- **Purpose:** Personal build for Pasha (`ps`) focused on UX improvements.
- **Scope:** Prioritize UX, simplicity, and clean C over upstream compatibility or licensing/attribution ceremony.
- **Non-targets:** Other device folders (`rg35xx`, `tg5040`, `trimuismart`, etc.) remain in the tree, but do not spend time updating or testing them (and do not delete them unless asked).
- **Roadmap:** Track multi-session work in `PLAN.md`.

## Target Hardware
All changes must work on both devices on hand:

| Platform | Device | Arch / SDK | SDL | Screen | Layout | Input | SD Root |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `miyoomini` | Miyoo Mini Plus | 32-bit ARM (`HAS_NEON`), `libmi_sys`/`libmi_gfx` | **SDL 1.2** | 640x480 (4:3, 16bpp) | `MAIN_ROW_COUNT=6`, `PADDING=10`, `is_plus=1` | Keyboard (`BUTTON_*`/`CODE_*`) | `/mnt/SDCARD` |
| `rgb30` | Powkiddy RGB30 | 64-bit ARM (`cortex-a55`), `librga` | **SDL2** (`-DUSE_SDL2`) | 720x720 (1:1, 16bpp, `HAS_HDMI=1`) | `MAIN_ROW_COUNT=8`, `PADDING=40` | Joystick (`JOY_*`) + `CODE_*` | `/storage/roms` |

### Cross-Device Constraints
1. **SDL 1.2 + SDL2 compatibility:** `miyoomini` uses SDL 1.2 while `rgb30` uses SDL2. Shared code in `workspace/all/` must compile and run under both. Use shims in `workspace/all/common/sdl.h` (e.g. `SDLX_SetAlpha`, `SDLKey`) and `#ifdef USE_SDL2` when APIs diverge.
2. **Aspect ratio & scaling:** Never hardcode pixel coordinates for one screen. Use `FIXED_WIDTH`, `FIXED_HEIGHT`, `MAIN_ROW_COUNT`, `PADDING`, and `SCALE1()` / `SCALE2()` / `SCALE4()` macros so UI renders cleanly on both 4:3 (640x480) and 1:1 (720x720).
3. **Single-SD-card model:** The same SD card can move between devices. Put shared data (recents, auto-resume, collections, user config) under `SHARED_USERDATA_PATH` (`/.userdata/shared`), and device-specific state under `USERDATA_PATH` (`/.userdata/<PLATFORM>`).
4. **Resource budget:** Miyoo Mini Plus has limited RAM and software-rendered SDL 1.2 surfaces. Avoid heavy allocations, per-frame surface leaks, or unnecessary full-screen redraws.

## Repository Layout
- `workspace/all/minui/` — Main launcher UI (`minui.c`).
- `workspace/all/minarch/` — Libretro frontend and in-game menu (`minarch.c`).
- `workspace/all/common/` — Shared API: rendering, input, sleep/power, audio, filesystem, scaling (`api.c/h`, `defines.h`, `sdl.h`, `scaler.c/h`, `utils.c/h`).
- `workspace/all/{clock,minput,syncsettings,say}/` — Auxiliary system utilities.
- `workspace/miyoomini/` & `workspace/rgb30/` — Platform HAL (`platform/platform.c/h`, `platform/makefile.env`), `keymon`, `libmsettings`, `cores`, `show`, plus Miyoo-specific `batmon`, `lumon`, `overclock`, `install`.
- `workspace/macos/` — Dummy SDL2 macOS target for quick local compile/ASAN checks (see `workspace/macos/notes.txt`).
- `skeleton/` — SD card directory template (`BASE/`, `BOOT/`, `EXTRAS/`, `SYSTEM/`) staged into `build/` and zipped into `releases/`.
- `PAKS.md` — Conventions for `.pak` emulators and tools.

## Building & Testing
Cross-compilation runs inside per-platform Docker toolchains managed by `makefile` and `makefile.toolchain` (which auto-clone `shauninman/union-<PLATFORM>-toolchain` into `toolchains/`). Both `miyoomini-toolchain` and `rgb30-toolchain` build natively on Apple Silicon (`aarch64`) under **Colima** (`colima start --vm-type vz --cpu 4 --memory 4`).

```sh
# Fast build of just libmsettings + minui + minarch (~20s each, skips libretro cores)
docker run --rm -v "$(pwd)/workspace:/root/workspace" miyoomini-toolchain \
  /bin/bash -c '. ~/.bashrc && cd /root/workspace/miyoomini/libmsettings && make && cd /root/workspace/all/minui && make && cd /root/workspace/all/minarch && make'

docker run --rm -v "$(pwd)/workspace:/root/workspace" rgb30-toolchain \
  /bin/bash -c 'cd /root/workspace/rgb30/libmsettings && make && cd /root/workspace/all/minui && make && cd /root/workspace/all/minarch && make'

# Full build for a single target (including cores; note makefile.toolchain uses -it)
make PLATFORM=miyoomini build
make PLATFORM=rgb30 build

# Full package for only our two targets (note: setup requires a TTY)
make PLATFORMS="miyoomini rgb30"
```

### Fast Local Iteration (macOS)
`workspace/macos/notes.txt` documents a direct `gcc` + ASAN build of `minui` against Homebrew SDL2 (`sdl2`, `sdl2_image`, `sdl2_ttf`) for rapid UI/logic iteration without a Docker or SD-card roundtrip. Because it builds with `-DUSE_SDL2`, it does **not** catch SDL 1.2 regressions — always verify builds for both `miyoomini` and `rgb30` before wrapping up a feature.

## Coding Conventions
- Plain C99 (`-std=gnu99`), no new external dependencies unless explicitly approved.
- Match existing naming and formatting: tabs for indentation, `GFX_*`, `PAD_*`, `PLAT_*`, `PWR_*`, `SND_*`, `LOG_*` prefixes, and weak `FALLBACK_IMPLEMENTATION` hooks in `api.c` when a platform can override behavior.
- Keep existing SD card userdata formats backwards-compatible (`recent.txt`, `auto_resume.txt`, save states, `.cfg` files) unless a migration is explicitly planned.
- Verify memory ownership and SDL surface lifetimes (`SDL_FreeSurface`) on every UI path.
