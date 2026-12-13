# Changelog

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
