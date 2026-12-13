// SPDX-License-Identifier: GPL-3.0-or-later
// The car radio: one background thread decodes with Media Foundation and plays through WASAPI.
#pragma once

#include "media.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

namespace vd::radio {

enum class State : uint8_t { Off, Connecting, Playing, Paused, Error };

struct Status {
    State state = State::Off;
    std::string source;      // station or playlist name
    std::string detail;      // genre, or "track 3/12"
    std::string title;       // track title, or the genre for streams
    std::string error;
    bool isStream = true;
    bool isSpotify = false;  // the Spotify source: it plays itself, the radio shows and steers it
    bool muted = false;
    float volume = 0.6f;
    int index = 0;
    int count = 0;
    uint64_t changeTick = 0; // GetTickCount64 of the last station / track change
    std::array<float, kBands> bands{};
};

/// Loads stations.json (writing the presets if missing) and playlists/ from dataDir, adds the Spotify
/// source last (so saved station indices keep their meaning) and starts the thread.
void Start(const std::filesystem::path& dataDir, float volume, bool muted, int index, bool autoplay);

void SetPower(bool on);
bool Power();
void Step(int dir);              // previous / next source (powers on)
void SetVolume(float volume);    // 0..1
void ToggleMute();
void SetFocusPaused(bool paused);
bool SpotifySelected();          // powered on with the Spotify source tuned
Status Snapshot();

/// Process exit only: stops output, never waits.
void ShutdownForProcessExit();

} // namespace vd::radio
