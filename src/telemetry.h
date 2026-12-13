// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "config.h"
#include "drive.h"

namespace vd {

// Feeds the dash: live memory when [telemetry] resolves, the demo drive otherwise.
class VehicleFeed {
public:
    void Configure(const TelemetryBinding& binding);
    DriveSample Step(float dt);
    bool Live() const { return live_; }

private:
    bool Resolve();
    bool ReadLive(DriveSample& out);

    TelemetryBinding binding_;
    std::vector<int> pattern_;
    uintptr_t base_ = 0;        // resolved global
    unsigned long long nextResolve_ = 0;
    bool live_ = false;
    float lastKmh_ = 0.0f;
    DemoDrive demo_;
};

} // namespace vd
