// SPDX-License-Identifier: GPL-3.0-or-later
// Pure radio data: stations.json, the playlists/ folder, and spectrum bands.
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vd {

struct Station {
    std::string name;
    std::string url;
    std::string genre;
};

// A JSON array of flat objects with string fields name / url / genre. Entries without a url are
// skipped; other keys and non-string values are ignored. Returns false (and leaves out empty) on
// malformed JSON.
bool ParseStations(std::string_view json, std::vector<Station>& out);

// The presets written to stations.json on first run.
const char* DefaultStationsJson();

struct Playlist {
    std::string name;                              // UTF-8
    std::vector<std::filesystem::path> tracks;     // sorted
};

bool IsAudioFile(const std::filesystem::path& p);

// Each sub-folder of dir is one playlist (its files, recursively); loose files in dir form "Local Files".
std::vector<Playlist> ScanPlaylists(const std::filesystem::path& dir);

std::string PathToUtf8(const std::filesystem::path& p);

constexpr size_t kFftSize = 1024;
constexpr size_t kBands = 16;

// Log-spaced magnitude bands (40 Hz .. 16 kHz) of kFftSize mono samples, each mapped from
// -60..0 dBFS to 0..1.
std::array<float, kBands> ComputeBands(const float* mono, float sampleRate);

} // namespace vd
