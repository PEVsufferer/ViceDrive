// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "config.h"
#include "drive.h"
#include "radio.h"
#include "telemetry.h"

#include <cstdint>

namespace vd {

struct DashView {
    DriveSample sample;
    LaunchTimer timer;
    double now = 0.0;
    bool live = false;
    FeedState feed = FeedState::Demo;
};

void InitOverlayStyle();
void LoadOverlayFonts();
void ShutdownOverlay();

// Dash bottom-left; radio panel (or the now-playing banner) beside it, bottom-aligned.
void RenderOverlay(const DashView& dash, const radio::Status& radio, bool radioOpen, const Config& config,
                   uint32_t backbufferWidth, uint32_t backbufferHeight);

} // namespace vd
