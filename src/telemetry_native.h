// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "telemetry.h"

// Live vehicle data from the game's own script natives, called on its script thread through the
// fingerprinted-image runtime in src/rage (no dependency on any other plugin). Not in vicedrive_core:
// the feed logic only sees the plain NativeReading it produces.
namespace vd::native {

void Start();                 // starts the background image scan + script-tick hook; idempotent
NativeReading Get();          // latest snapshot, any thread
void ShutdownForProcessExit() noexcept;

} // namespace vd::native
