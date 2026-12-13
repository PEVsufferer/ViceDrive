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
    Demo,      // nothing configured (or demo_mode=1): the built-in drive
    Live,      // in a vehicle, live fields
    OnFoot,    // bound, but no vehicle right now
    NoSignal,  // bound, but the module / pattern wasn't found
};

// Feeds the dash: live memory when [telemetry] resolves, the demo drive when nothing is configured.
class VehicleFeed {
public:
    void Configure(const TelemetryBinding& binding);
    DriveSample Step(float dt);
    FeedState State() const { return state_; }
    bool Live() const { return state_ == FeedState::Live; }
    bool InVehicle() const { return state_ == FeedState::Live || state_ == FeedState::Demo; }

private:
    bool Resolve();
    bool ReadVehicle(uintptr_t v, DriveSample& out) const;

    TelemetryBinding binding_;
    std::vector<int> pattern_;
    std::vector<int64_t> patternChain_;  // 0 then binding.chain: the pattern target points at the object
    uintptr_t base_ = 0;                 // module base, or the resolved pattern global
    unsigned long long nextResolve_ = 0;
    FeedState state_ = FeedState::Demo;
    float lastKmh_ = 0.0f;
    DemoDrive demo_;
};

} // namespace vd
