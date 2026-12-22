# Changelog

## v1.2.2 (2026-12-22)
- CI release workflow now attests `dist/SHA256SUMS.txt` alongside the release `.zip` and `.asi` via `actions/attest-build-provenance@v2`.
- Standardized the **Security & Verification** section in `README.md` with offline-by-default single-player details, GPL-3.0-or-later licensing, and `SHA256SUMS.txt` + GitHub attestation verification commands.
- Maintenance release only: zero functional, gameplay, or config-breaking changes.

## v1.2.1
- Installing and restoring the shared script-tick hook now holds the `Local\ViceSuite_ScriptHook_Lock` mutex (bounded wait), so VImenu, ViceCam and ViceDrive never patch the hook at the same time, whatever order they load in.

## v1.2.0
- Automatic live telemetry in the supported game build, with no INI setup and no other plugin. ViceDrive finds the launcher-mapped game image by its PE fingerprint (ASLR-safe), builds the native table and hooks the script tick, chaining with VImenu or ViceCam. It then reads in-vehicle state, speed and lateral G through script natives.
- `demo_mode=auto` order: your `vehicle_ptr_chain` / `pattern`, then the native bridge, then the demo drive (outside the game only; in the game the badge waits on `NO SIGNAL`).
- Gear and RPM are estimated from speed when the source has none (6-speed model, reverse from the car's forward velocity).
- `base_module=@game` starts a pointer chain at the mapped game image, so offsets relative to it work.
- `speed_scale` applies to native speed too.
- Unit tests for the source priority, the gear estimate and lateral G.

## v1.1.0
- Live vehicle data from a module-relative pointer chain: `base_module`, `vehicle_ptr_chain`, `in_vehicle_offset`, `speed_is_vec3` and `demo_mode=auto|0|1` in `[telemetry]`. Reads are guarded by `VirtualQuery` checks and SEH. The dash badge shows `LIVE`, `ON FOOT`, `NO SIGNAL` or `DEMO`.
- Spotify in-car radio: Spotify is the last station, with the `[ SPOTIFY ]` badge and Artist — Title on the dash, the radio panel and the banner. It uses Windows media controls, with no key or login. `[` / `]` skip tracks; `Shift+[` / `Shift+]` change station.
- `spotify_car_sync=1`: Spotify resumes when you enter a vehicle and pauses when you leave it or tab out. If the pause command is refused, it falls back to muting Spotify's audio session.
- `spotify_cabin_eq=1`: low-end warmth through ViceDrive's output, using Windows process loopback. It stays off if loopback is unavailable.
- Unit tests for pointer chains, guarded reads (null, no-access, guard and freed pages), vehicle enter/exit, car sync, track formatting and the EQ filter.

## v1.0.0
- Initial release: DirectX 12 digital dash (speed, RPM, gear, G-meter, 0–100 km/h / 0–60 mph timer) with a demo drive and an INI pattern binding for live vehicle data.
- Car radio on `F8`: HTTP/HTTPS streams from `stations.json` (six synthwave presets) and local `.mp3` / `.wav` / `.ogg` / `.flac` playlists, with spectrum bars, volume, mute, now-playing banner and auto-pause on focus loss.
- Settings and data in `%LOCALAPPDATA%\ViceSuite\ViceDrive\`.
