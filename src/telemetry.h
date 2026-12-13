// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "config.h"
#include "drive.h"

#include <cstdint>
#include <vector>

namespace vd {

// A read that a bad pointer can't crash: VirtualQuery must show committed, readable, non-guard
// memory for the whole range, and an SEH frame catches whatever changes between the check and the copy.
bool SafeRead(uintptr_t addr, void* out, size_t size);

using PtrReader = bool (*)(uintptr_t addr, uintptr_t& out);
bool SafeReadPtr(uintptr_t addr, uintptr_t& out);

// v = start; v = read(v + off) for each offset. 0 when a read fails or a link is null.
uintptr_t ResolveChain(uintptr_t start, const std::vector<int64_t>& offsets, PtrReader read = SafeReadPtr);

enum class FeedState : uint8_t {
    Demo,      // demo_mode=1, or auto outside the game: the built-in drive
    Live,      // in a vehicle, live fields
    OnFoot,    // bound, but no vehicle right now
    NoSignal,  // bound, but the module / pattern / native bridge isn't there (yet)
};

// What the script-native bridge last saw (filled on the game's script thread, see telemetry_native.h).
struct NativeReading {
    bool gamePresent = false;  // the supported game image is mapped in this process
    bool attached = false;     // natives are being called on the script thread
    bool inVehicle = false;
    float speedMps = 0.0f;
    float forwardMps = 0.0f;   // signed, < 0 when rolling backwards
    float latG = 0.0f;
    uint64_t imageBase = 0;    // for base_module=@game
};

// Sideways acceleration in G: the change of the world velocity, projected on the vehicle's right
// (forward rotated -90 degrees about the up axis z). Positive = pushed to the right.
float LateralG(const float prevVel[3], const float vel[3], const float fwd[3], float dt);

// Feeds the dash. Priority: demo_mode=1 -> demo; a [telemetry] pointer chain / pattern -> live memory;
// otherwise the native bridge; demo only when auto and the game isn't in this process (test hosts).
class VehicleFeed {
public:
    void Configure(const TelemetryBinding& binding);
    DriveSample Step(float dt, const NativeReading& native = {});
    FeedState State() const { return state_; }
    bool Live() const { return state_ == FeedState::Live; }
    bool InVehicle() const { return state_ == FeedState::Live || state_ == FeedState::Demo; }

private:
    bool Resolve(uint64_t gameBase);
    bool ReadVehicle(uintptr_t v, DriveSample& out) const;
    DriveSample StepMemory(float dt, uint64_t gameBase);
    DriveSample StepNative(float dt, const NativeReading& native);
    DriveSample Finish(DriveSample s, float dt);

    TelemetryBinding binding_;
    std::vector<int> pattern_;
    std::vector<int64_t> patternChain_;  // 0 then binding.chain: the pattern target points at the object
    uintptr_t base_ = 0;                 // module base, or the resolved pattern global
    unsigned long long nextResolve_ = 0;
    FeedState state_ = FeedState::Demo;
    float lastKmh_ = 0.0f;
    DemoDrive demo_;
    GearEstimate gearbox_;
};

} // namespace vd
