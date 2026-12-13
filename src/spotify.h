// SPDX-License-Identifier: GPL-3.0-or-later
// Spotify as a radio source: the system media session (no API key, no login) for track info and
// transport, the WASAPI session of Spotify.exe for mute, and an optional process-loopback cabin EQ.
#pragma once

#include <cstdint>
#include <string>

namespace vd::spotify {

struct Snapshot {
    bool running = false;    // a Spotify media session exists
    bool playing = false;
    bool cabinEq = false;    // the loopback boost is running
    std::string artist;      // UTF-8
    std::string title;
    uint64_t changeTick = 0; // GetTickCount64 of the last track change
};

/// Starts the worker threads (once).
void Start();
Snapshot Get();

void Next();
void Previous();
void Resume();               // unmute (if we muted it) + play
void Pause();                // pause; mutes Spotify's audio session only if the pause command fails
void SetCabinEq(bool on);    // run the loopback boost while Spotify plays

/// Process exit only: never waits.
void ShutdownForProcessExit();

} // namespace vd::spotify
