<p align="center"><img src="assets/banner.png" alt="ViceDrive — part of ViceSuite" width="100%"></p>

> Part of **[ViceSuite](https://github.com/PEVsufferer/ViceSuite)**: [ViceASI](https://github.com/PEVsufferer/ViceASI) · [ViceCrash](https://github.com/PEVsufferer/ViceCrash) · [ViceMon](https://github.com/PEVsufferer/ViceMon) · [ViceCam](https://github.com/PEVsufferer/ViceCam) · [VImenu](https://github.com/PEVsufferer/VImenu) · **ViceDrive**. Settings, stations and playlists live in `%LOCALAPPDATA%\ViceSuite\ViceDrive\`.

# ViceDrive

![Platform](https://img.shields.io/badge/Platform-Windows%20x64-29C2FF)
![DX12](https://img.shields.io/badge/Graphics-DirectX%2012-FF2A85)
![License](https://img.shields.io/badge/License-GPL--3.0-blue)

In-vehicle digital dash and custom car radio for DirectX 12 games, in one `.asi` plugin.

- **Digital dash** (bottom-left): magenta digital speedometer (`KM/H` or `MPH`), sky-blue-to-magenta RPM bar with a redline, gear (`R`, `N`, `1`–`6`), G-force dot meter, and a `0–100 km/h` (`0–60 mph`) launch timer with your best time.
- **Car radio** (`F8`): plays HTTP/HTTPS streams from `stations.json` and your own `.mp3`, `.wav`, `.ogg` and `.flac` files from `playlists\`. It has a station switcher, live spectrum bars, a volume slider, mute, and an optional auto-pause when the game loses focus. Six synthwave and retrowave stations are preset.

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
| `,` / `.` | Volume down / up (panel open) |
| `\` | Mute (panel open) |
| `'` | Radio power on / off (panel open) |

The panel keys and the wheel only reach ViceDrive while the radio panel is open. When another ViceSuite menu (VImenu, ViceCam) is open, that menu keeps the mouse wheel. `F8` can be changed with `radio_key=` in `ViceDrive.ini`. It does not clash with `F7` (VImenu), `F11` (ViceCam) or `Ctrl+Shift+M` / `Ctrl+Shift+B` (ViceMon).

After a station or track change, a small **NOW PLAYING** banner shows for 5 seconds while the panel is closed.

## Screenshots

**Car radio panel**

[<img src="docs/screenshots/dash-radio.png" width="830" alt="Car radio panel">](docs/screenshots/dash-radio.png)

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

## Live vehicle data

Out of the box the dash runs a **demo drive** and shows `[ DEMO ]`. To bind it to a game's vehicle data, fill in `[telemetry]` in `ViceDrive.ini`:

| Key | Meaning |
| :--- | :--- |
| `pattern` | Byte pattern in the main module's code, e.g. `48 8B 05 ?? ?? ?? ?? 48 85 C0` |
| `rip_offset` / `instr_len` | Resolve a RIP-relative address: offset of the `disp32` in the match and the instruction length. `-1` uses the match address itself |
| `chain` | Pointer offsets followed from there, e.g. `0x0, 0x28` |
| `speed_offset`, `speed_scale` | Float speed in m/s, and the scale to km/h (`3.6`) |
| `rpm_offset` | Float 0..1 |
| `gear_offset`, `gear_bias` | Signed byte gear, and the value added to it (`-1` if the game stores reverse as 0) |
| `latg_offset` | Float lateral G |

When the pattern resolves, the badge switches to `[ LIVE ]`. Reads are guarded, so a bad binding falls back to the demo instead of crashing. The pattern is re-resolved every 5 seconds until it matches. Longitudinal G is computed from the speed.

## Where Files Are Saved

Everything lives in `%LOCALAPPDATA%\ViceSuite\ViceDrive\` (never the game folder):

- `ViceDrive.ini`: settings with comments. Edits are picked up while the game is running. Volume, mute, station and dash visibility are saved back.
- `stations.json`: radio stations.
- `playlists\`: your music.

## Limits

- Windows x64 and DirectX 12 games only.
- The dash shows demo data until you supply a telemetry binding for your game; none is shipped.
- Only ViceDrive's keys are swallowed. A game that reads raw input still sees the panel keys.
- Tested in the game together with VImenu, ViceCam and ViceMon. Live speed, RPM and gear need a `[telemetry]` pattern; without one the dash runs its demo drive.

## Building from Source & Verification

Requirements: Windows 10/11 x64, Visual Studio 2022 or newer (MSVC, C++20), CMake 3.20+, and Internet access during configure so CMake `FetchContent` can download upstream dependencies.

```powershell
cmake -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\package_release.ps1
```

The plugin is written to `build\Release\ViceDrive.asi` and the release zip to `dist\`. The tests cover the INI, `stations.json`, playlists, the launch timer, pattern scanning and the spectrum.

### Verifying a download

Every release includes `SHA256SUMS.txt`. Compare it with:

```powershell
Get-FileHash .\ViceDrive-v<version>-win64.zip -Algorithm SHA256
```

## Transparency & Security

- **Network:** only the radio goes online, and only to the URLs in your `stations.json`, through Windows Media Foundation. Nothing else is sent. With the radio off, no connection is made.
- **Local writes only:** settings and stations are written to `%LOCALAPPDATA%\ViceSuite\ViceDrive\`.
- **Stations:** the presets are links to [Nightride FM](https://nightride.fm) streams. ViceDrive ships no audio.
- **Upstream dependencies:** MinHook and Dear ImGui are fetched unmodified by CMake `FetchContent`. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Antivirus tools can flag ASI plugins because they hook functions inside a game. Check the hash, or build it yourself.

Do not use this in online games with anti-cheat. Anti-cheat systems can treat any plugin that hooks the game as a cheat.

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
