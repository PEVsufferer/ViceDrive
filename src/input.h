// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps ViceDrive's keys away from the game. The hotkeys themselves are polled from raw key
// state (see dxgi_hook.cpp), so another overlay's input filter can never swallow them.
#pragma once

#include <Windows.h>

namespace vd::input {

bool Install(HWND gameHwnd);
void Shutdown();

void SetRadioKey(UINT vk);
void SetPanelOpen(bool open);
int TakeWheelNotches();   // wheel turns seen while the panel was open, + = away from the user

// Panel keys: [ ] , . \ '
bool IsPanelKey(UINT vk);

} // namespace vd::input
