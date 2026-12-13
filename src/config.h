// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vd {

enum class Units : uint8_t { Kmh = 0, Mph = 1 };
enum class DemoMode : uint8_t { Auto = 0, Off = 1, On = 2 };

// Optional binding of the dash to live vehicle memory ([telemetry] in ViceDrive.ini). Two ways to
// find the vehicle object, the first configured wins:
//  vehicle_ptr_chain: module-relative. v = *(base_module + c0), then v = *(v + ci) for each next ci.
//  pattern (v1.0): match; rip_offset >= 0: the match holds a RIP-relative disp32 at that offset and
//    the instruction ends at match + instr_len; the target is a pointer, followed through `chain`.
// A null vehicle means "on foot". Fields are read from the vehicle object with guarded reads.
struct TelemetryBinding {
    std::string baseModule;           // "" = the host exe
    std::vector<int64_t> vehicleChain;
    std::string pattern;              // IDA-style, "48 8B 05 ?? ?? ?? ?? 48 85 C0"
    int ripOffset = -1;
    int instrLen = 0;
    std::vector<int64_t> chain;       // dereference offsets, applied in order
    int speedOffset = -1;             // float, m/s (times speedScale gives km/h)
    bool speedIsVec3 = false;         // speed_offset holds a float3 velocity: use its length
    float speedScale = 3.6f;
    int rpmOffset = -1;               // float, 0..1
    int gearOffset = -1;              // int8, + gearBias: -1 R, 0 N, 1..
    int gearBias = 0;
    int latGOffset = -1;              // float, g
    int inVehicleOffset = -1;         // byte, != 0 = in the vehicle; -1 = a non-null vehicle is enough
    DemoMode demoMode = DemoMode::Auto;

    bool Enabled() const { return !pattern.empty() && speedOffset >= 0; }
    bool Configured() const { return !vehicleChain.empty() || Enabled(); }
    bool UseDemo() const { return demoMode == DemoMode::On || (demoMode == DemoMode::Auto && !Configured()); }
};

struct Config {
    uint32_t radioVk = VK_F8;         // F8 radio panel, Shift+F8 dash
    Units units = Units::Kmh;
    bool showDash = true;
    float opacity = 0.88f;
    float volume = 0.6f;
    bool muted = false;
    int station = 0;
    bool autoplay = false;
    bool pauseOnFocusLoss = true;
    bool spotifyCarSync = false;      // resume Spotify in a vehicle, pause it on foot / unfocused
    bool spotifyCabinEq = false;      // add a low-end boost of Spotify's audio through our output
    TelemetryBinding telemetry;
};

/// Reads iniPath, writing a commented default file first if it is missing.
Config LoadOrCreateConfig(const std::filesystem::path& iniPath);

/// Persists the radio's volume / mute / station so the next session resumes there.
void SaveRadioState(const std::filesystem::path& iniPath, float volume, bool muted, int station);

/// Persists dash visibility.
void SaveShowDash(const std::filesystem::path& iniPath, bool show);

/// Hex or decimal integers separated by commas/spaces ("0x10, 0x28"). Invalid tokens are skipped.
std::vector<int64_t> ParseOffsetList(const std::string& text);

} // namespace vd
