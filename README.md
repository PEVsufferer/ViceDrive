<p align="center"><img src="assets/banner.png" alt="ViceDrive — part of ViceSuite" width="100%"></p>

> Part of **[ViceSuite](https://github.com/PEVsufferer/ViceSuite)**: [ViceASI](https://github.com/PEVsufferer/ViceASI) · [ViceCrash](https://github.com/PEVsufferer/ViceCrash) · [ViceMon](https://github.com/PEVsufferer/ViceMon) · [ViceCam](https://github.com/PEVsufferer/ViceCam) · [VImenu](https://github.com/PEVsufferer/VImenu) · **ViceDrive**. Settings, stations and playlists live in `%LOCALAPPDATA%\ViceSuite\ViceDrive\`.

# ViceDrive

![Platform](https://img.shields.io/badge/Platform-Windows%20x64-29C2FF)
![DX12](https://img.shields.io/badge/Graphics-DirectX%2012-FF2A85)
![License](https://img.shields.io/badge/License-GPL--3.0-blue)

In-vehicle digital dash and custom car radio for DirectX 12 games, in one `.asi` plugin.

- **Digital dash** (bottom-left): magenta digital speedometer (`KM/H` or `MPH`), sky-blue-to-magenta RPM bar with a redline, gear (`R`, `N`, `1`–`6`), G-force dot meter, and a `0–100 km/h` (`0–60 mph`) launch timer with your best time.
- **Car radio** (`F8`): plays HTTP/HTTPS streams from `stations.json` and your own `.mp3`, `.wav`, `.ogg` and `.flac` files from `playlists\`. It has a station switcher, live spectrum bars, a volume slider, mute, and an optional auto-pause when the game loses focus. Six synthwave and retrowave stations are preset.
- **Spotify in-car radio** (v1.1): a running Spotify app appears as the last station, `[ SPOTIFY ]`, with the live **Artist — Title** on the dash, the radio panel and the NOW PLAYING banner. `[` / `]` skip tracks. With `spotify_car_sync=1`, Spotify plays when you get in a car and pauses when you get out or tab away. No API key or login is needed.
- **Automatic live telemetry** (v1.2): in the supported game build, ViceDrive finds the game image on its own (ASLR-safe, by its PE fingerprint) and reads speed, in-vehicle state and lateral G through the game's script natives. It needs no setup and no other plugin.
- **Live vehicle data** (v1.1): a module-relative pointer chain in `ViceDrive.ini` drives speed, RPM, gear and the in-vehicle state. Every read is guarded, so a bad pointer never crashes the game.

## Installation

Download `ViceDrive-v<version>-win64.zip` from [Releases](https://github.com/PEVsufferer/ViceDrive/releases).

### Standard ASI loader

1. Put [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) (x64) in the game's root folder, named `dinput8.dll`, `winmm.dll` or `version.dll`.
2. Put `ViceDrive.asi` in the root folder, `plugins/` or `scripts/`.
3. Start the game. The dash appears in the bottom-left corner.

### VISE

1. Install VISE.
2. Put `ViceDrive.asi` in `plugins/`, or install it with your mod manager.
3. Start the game. The dash appears in the bottom-left corner.

No extra runtime DLLs are needed: audio uses Windows Media Foundation and WASAPI.

## Hotkeys

In-game hotkeys (the game window must have focus):

| Hotkey | Action |
| :--- | :--- |
| `F8` | Open or close the radio panel |
| `Shift+F8` | Show or hide the dash |
| `[` / `]` or mouse wheel | Previous / next station (panel open) |
| `[` / `]` on the Spotify station | Previous / next Spotify track; `Shift+[` / `Shift+]` or the wheel change station |
| `,` / `.` | Volume down / up (panel open) |
| `\` | Mute (panel open) |
| `'` | Radio power on / off (panel open) |

The panel keys and the wheel only reach ViceDrive while the radio panel is open. When another ViceSuite menu (VImenu, ViceCam) is open, that menu keeps the mouse wheel. `F8` can be changed with `radio_key=` in `ViceDrive.ini`. It does not clash with `F7` (VImenu), `F11` (ViceCam) or `Ctrl+Shift+M` / `Ctrl+Shift+B` (ViceMon).

After a station or track change, a small **NOW PLAYING** banner shows for 5 seconds while the panel is closed.

## Screenshots

**Car radio panel**

[<img src="docs/screenshots/dash-radio.png" width="830" alt="Car radio panel">](docs/screenshots/dash-radio.png)

**Spotify in-car radio with live vehicle data** (headless test host)

[<img src="docs/screenshots/spotify-mode.png" width="830" alt="Spotify station with live telemetry">](docs/screenshots/spotify-mode.png)

**Now-playing banner**

[<img src="docs/screenshots/now-playing.png" width="830" alt="Now-playing banner">](docs/screenshots/now-playing.png)

**With VImenu, ViceCam and ViceMon open at 1920x1080**

[<img src="docs/screenshots/vicesuite-1080p.png" width="900" alt="All four ViceSuite overlays">](docs/screenshots/vicesuite-1080p.png)

The radio shot is from the game. The other two come from a headless DirectX 12 test host, with the dash in demo mode.

## Radio

- **Stations:** `stations.json` is a list of `{ "name", "genre", "url" }` objects. It is created with the presets on first run; edit it to add your own stations. If it cannot be read, the presets are used.
- **Playlists:** each subfolder of `playlists\` is one source. Files placed directly in `playlists\` form one more playlist, `Local Files`. Tracks play in name order and the playlist moves on to the next track by itself.
- The radio starts **off**, so nothing plays until you open the panel and press `'`, or switch stations. Set `autoplay=1` to start playing at launch.
- A dropped stream reconnects by itself. Stream titles are shown as `LIVE STREAM` (ICY song titles are not read).
- With `pause_on_focus_loss=1` (the default) the radio pauses while you are tabbed out.

## Spotify in-car radio

ViceDrive reads Spotify (the desktop app or the Microsoft Store app) through Windows' media controls, the same ones the volume flyout uses, so no Spotify account link, API key or login is needed. Spotify still plays through its own app; ViceDrive shows and steers it.

- **Station:** `Spotify` is always the last station. Tune to it with `[` / `]` or the wheel. If Spotify isn't running, it shows `SPOTIFY NOT RUNNING`.
- **Track keys:** while it's tuned, `[` / `]` skip tracks; `Shift+[` / `Shift+]` change station.
- **Car sync** (`spotify_car_sync=1` under `[radio]`): with the Spotify station tuned and the radio on, Spotify resumes when you enter a vehicle and pauses when you leave it or the game loses focus. If the pause command is refused, ViceDrive mutes Spotify's audio session instead and unmutes it when you get back in. In demo mode, the demo car counts as "in a vehicle".
- **Cabin EQ** (`spotify_cabin_eq=1`): captures Spotify's audio with Windows process loopback (Windows 10 2004 or later) and plays a low-passed copy (below about 120 Hz) through ViceDrive's output, adding low-end warmth. If loopback is unavailable, it silently stays off; track info, keys and car sync still work. The badge detail shows `CABIN EQ` while it runs.

## Live vehicle data

With `demo_mode=auto` (the default) the dash picks its source in this order:

1. A `vehicle_ptr_chain` (or v1.0 `pattern`) in `[telemetry]`, if you set one.
2. The **native bridge**, in the supported game build (the one VImenu and ViceCam attach to). ViceDrive scans for the game image by its PE fingerprint, so ASLR doesn't matter. It hooks the script tick (chaining with VImenu or ViceCam if they are loaded) and on each tick calls `PLAYER_PED_ID`, `IS_PED_IN_ANY_VEHICLE`, `GET_VEHICLE_PED_IS_USING`, `GET_ENTITY_SPEED`, `GET_ENTITY_SPEED_VECTOR`, `GET_ENTITY_VELOCITY` and `GET_ENTITY_FORWARD_VECTOR`. Speed is `GET_ENTITY_SPEED * speed_scale` (3.6 = km/h). Lateral G comes from the velocity change projected on the car's right-hand side. The game has no verified native or offset for gear or RPM, so both are **estimated from speed** with a 6-speed model; reversing shows `R`.
3. The **demo drive** `[ DEMO ]`, only outside the game (test hosts). In the game, before the hook is ticking, the badge reads `[ NO SIGNAL ]`; it never shows fake data.

`demo_mode=1` always shows the demo; `demo_mode=0` never does. To use your own offsets, fill in `[telemetry]` in `ViceDrive.ini`:

| Key | Meaning |
| :--- | :--- |
| `demo_mode` | `auto` (default): demo only when nothing is configured. `1`: always demo. `0`: never demo |
| `base_module` | Module the chain starts from, e.g. `game.exe` or `engine.dll`. Empty = the main executable. `@game` = the launcher-mapped game image the native bridge found, for Cheat Engine offsets taken relative to it |
| `vehicle_ptr_chain` | Offsets from the module base: `v = base`, then `v = *(v + offset)` for each one. Example: `0x3A1B2C8, 0x10` reads `*(*(base + 0x3A1B2C8) + 0x10)`, the player's vehicle |
| `in_vehicle_offset` | Byte in the vehicle, non-zero = driving. `-1` (default): a non-null vehicle pointer is enough |
| `speed_offset`, `speed_scale`, `speed_is_vec3` | Float speed in m/s and the scale to km/h (`3.6`). With `speed_is_vec3=1`, three floats (a velocity) whose length is the speed |
| `rpm_offset` | Float 0..1 |
| `gear_offset`, `gear_bias` | Signed byte gear, and the value added to it (`-1` if the game stores reverse as 0) |
| `latg_offset` | Float lateral G |

The dash badge shows the state:

| Badge | Meaning |
| :--- | :--- |
| `[ LIVE ]` | In a vehicle, live data |
| `[ ON FOOT ]` | Bound, but the vehicle pointer is null or unreadable, or the in-vehicle byte is 0 |
| `[ NO SIGNAL ]` | `base_module` (or the pattern) isn't loaded yet, retried every 5 seconds; or in the game, waiting for the native bridge |
| `[ DEMO ]` | The built-in demo drive |

Every read checks the memory with `VirtualQuery` (committed, readable, no guard page) and runs under an SEH guard, so a stale or garbage pointer reads as "on foot" instead of crashing. Longitudinal G is computed from the speed.

The v1.0 signature binding still works instead of `vehicle_ptr_chain`: `pattern` (bytes in the main module's code, `??` wildcards), `rip_offset` / `instr_len` (resolve a RIP-relative `disp32`, `-1` uses the match itself) and `chain` (offsets from the global it finds).

## Where Files Are Saved

Everything lives in `%LOCALAPPDATA%\ViceSuite\ViceDrive\` (never the game folder):

- `ViceDrive.ini`: settings with comments. Edits are picked up while the game is running. Volume, mute, station and dash visibility are saved back.
- `stations.json`: radio stations.
- `playlists\`: your music.

## Limits

- Windows x64 and DirectX 12 games only.
- Automatic telemetry covers one game build (matched by image size and timestamp). Other builds and other games need a `[telemetry]` binding, and offsets change with game updates.
- In native mode, gear and RPM are estimated from speed, not read from the car; set a `vehicle_ptr_chain` (with `base_module=@game`) plus `rpm_offset` / `gear_offset` for real values.
- Only ViceDrive's keys are swallowed. A game that reads raw input still sees the panel keys.
- Tested in the game together with VImenu, ViceCam and ViceMon. The v1.1 pointer chain, Spotify mode and the v1.2 native bridge are covered by unit tests and the headless test host, not yet in the game.
- Spotify mode needs the Spotify app; the browser player isn't detected. Cabin EQ adds a little latency to the low end it adds (tens of milliseconds) and needs Windows 10 2004 or later.

## Building from Source & Verification

Requirements: Windows 10/11 x64, Visual Studio 2022 or newer (MSVC, C++20), CMake 3.20+, and Internet access during configure so CMake `FetchContent` can download upstream dependencies.

```powershell
cmake -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\package_release.ps1
```

The plugin is written to `build\Release\ViceDrive.asi` and the release zip to `dist\`. The tests cover the INI, `stations.json`, playlists, the launch timer, pattern scanning and the spectrum.

## Security & Verification

- **Single-player design (offline by default):** only the opt-in car radio goes online, and only to the stream URLs in your `stations.json` via Windows Media Foundation; with the radio off, no connection is made and no telemetry is sent. Do not use ViceDrive in online games with anti-cheat software.
- **Local writes only:** settings and stations are written to `%LOCALAPPDATA%\ViceSuite\ViceDrive\`.
- **Stations:** preset entries link to [Nightride FM](https://nightride.fm) streams; ViceDrive ships no audio.
- **License & upstream dependencies:** Licensed under **GPL-3.0-or-later** (see [LICENSE](LICENSE)). MinHook and Dear ImGui are fetched unmodified by CMake `FetchContent`; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- **Verify downloads:** Antivirus tools can flag ASI plugins because they hook functions inside a game. Every release includes `SHA256SUMS.txt` and GitHub build-provenance attestations:

```powershell
Get-FileHash .\ViceDrive-v<version>-win64.zip -Algorithm SHA256
gh attestation verify .\ViceDrive-v<version>-win64.zip --owner PEVsufferer
```

## More DirectX 12 & .asi Tools by PEVsufferer

| Tool | What it does |
| --- | --- |
| [ViceASI](https://github.com/PEVsufferer/ViceASI) | Small, auditable x64 `.asi` loader with a Setup & Plugin Manager. |
| [ViceCam](https://github.com/PEVsufferer/ViceCam) | DirectX 12 freecam, teleport and benchmark-tour overlay for controller and keyboard/mouse. |
| [ViceCrash](https://github.com/PEVsufferer/ViceCrash) | Crash catcher, D3D12 DRED GPU-fault analyzer and diagnostic viewer. |
| [ViceMon](https://github.com/PEVsufferer/ViceMon) | In-process DirectX 12 performance overlay and FrameView-compatible CSV benchmarker. |
| [VImenu](https://github.com/PEVsufferer/VImenu) | Single-player, offline mod menu and trainer overlay for DirectX 12. |
| **[ViceDrive](https://github.com/PEVsufferer/ViceDrive)** (this repo) | Digital vehicle dash and custom car radio overlay for DirectX 12. |
| [ViceSuite](https://github.com/PEVsufferer/ViceSuite) | Hub for all six: unified keymap, `%LOCALAPPDATA%\ViceSuite\` layout and the all-in-one bundle. |

## License

ViceDrive is released under the GNU General Public License v3.0 or later. See [LICENSE](LICENSE).

Copyright (C) 2026 PEVsufferer

Free & open source forever — if you'd like to help cover dev costs or buy me a coffee, [Ko-fi](https://ko-fi.com/devsott) is open (totally optional!).
