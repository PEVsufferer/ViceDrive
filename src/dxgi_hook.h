// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <Windows.h>

namespace vd::DxgiHook {

void Install(HMODULE hModule);
void ShutdownForProcessExit();

} // namespace vd::DxgiHook
