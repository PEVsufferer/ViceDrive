// SPDX-License-Identifier: GPL-3.0-or-later
#include "telemetry.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vd {

namespace {

// A read that a bad pointer can't crash. No C++ objects in here: __try needs a plain frame.
bool SafeRead(uintptr_t addr, void* out, size_t size) {
    if (addr < 0x10000) {
        return false;
    }
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(addr), size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
bool Read(uintptr_t addr, T& out) {
    return SafeRead(addr, &out, sizeof(T));
}

} // namespace

void VehicleFeed::Configure(const TelemetryBinding& binding) {
    binding_ = binding;
    pattern_ = binding.Enabled() ? ParsePattern(binding.pattern) : std::vector<int>{};
    base_ = 0;
    nextResolve_ = 0;
    live_ = false;
}

bool VehicleFeed::Resolve() {
    const auto* mod = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(mod);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(mod + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) {
            continue;
        }
        const uint8_t* hit = FindPattern(mod + sec->VirtualAddress, sec->Misc.VirtualSize, pattern_);
        if (!hit) {
            continue;
        }
        uintptr_t addr = reinterpret_cast<uintptr_t>(hit);
        if (binding_.ripOffset >= 0) {
            int32_t disp = 0;
            if (!Read(addr + static_cast<uintptr_t>(binding_.ripOffset), disp)) {
                return false;
            }
            addr = addr + static_cast<uintptr_t>(binding_.instrLen) + static_cast<intptr_t>(disp);
        }
        base_ = addr;
        return true;
    }
    return false;
}

bool VehicleFeed::ReadLive(DriveSample& out) {
    uintptr_t obj = 0;
    if (!Read(base_, obj)) {
        return false;
    }
    for (int64_t off : binding_.chain) {
        if (!Read(obj + static_cast<uintptr_t>(off), obj)) {
            return false;
        }
    }
    float speed = 0.0f;
    if (!Read(obj + static_cast<uintptr_t>(binding_.speedOffset), speed) || !std::isfinite(speed)) {
        return false;
    }
    out.speedKmh = std::fabs(speed) * binding_.speedScale;
    if (binding_.rpmOffset >= 0) {
        Read(obj + static_cast<uintptr_t>(binding_.rpmOffset), out.rpm);
        out.rpm = std::isfinite(out.rpm) ? std::clamp(out.rpm, 0.0f, 1.0f) : 0.0f;
    }
    if (binding_.gearOffset >= 0) {
        int8_t g = 0;
        Read(obj + static_cast<uintptr_t>(binding_.gearOffset), g);
        out.gear = std::clamp(static_cast<int>(g) + binding_.gearBias, -1, 9);
    }
    if (binding_.latGOffset >= 0) {
        Read(obj + static_cast<uintptr_t>(binding_.latGOffset), out.latG);
        out.latG = std::isfinite(out.latG) ? std::clamp(out.latG, -3.0f, 3.0f) : 0.0f;
    }
    return true;
}

DriveSample VehicleFeed::Step(float dt) {
    if (!pattern_.empty() && !base_ && GetTickCount64() >= nextResolve_) {
        nextResolve_ = GetTickCount64() + 5000;  // the host may still be unpacking: try again later
        Resolve();
    }
    DriveSample s;
    live_ = base_ && ReadLive(s);
    if (!live_) {
        return demo_.Step(dt);
    }
    if (dt > 0.0f) {
        s.lonG = std::clamp((s.speedKmh - lastKmh_) / 3.6f / dt / 9.81f, -3.0f, 3.0f);
    }
    lastKmh_ = s.speedKmh;
    return s;
}

} // namespace vd
