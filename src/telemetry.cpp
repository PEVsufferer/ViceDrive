// SPDX-License-Identifier: GPL-3.0-or-later
#include "telemetry.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vd {

namespace {

constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

bool Readable(uintptr_t addr, size_t size) {
    const uintptr_t end = addr + size;
    if (end < addr) {
        return false;
    }
    while (addr < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(addr), &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mbi.Protect & kReadable)) {
            return false;
        }
        addr = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;  // a read may span two regions
    }
    return true;
}

// No C++ objects in here: __try needs a plain frame.
bool GuardedCopy(uintptr_t addr, void* out, size_t size) {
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

bool SafeRead(uintptr_t addr, void* out, size_t size) {
    return addr >= 0x10000 && Readable(addr, size) && GuardedCopy(addr, out, size);
}

bool SafeReadPtr(uintptr_t addr, uintptr_t& out) {
    return Read(addr, out);
}

uintptr_t ResolveChain(uintptr_t start, const std::vector<int64_t>& offsets, PtrReader read) {
    uintptr_t v = start;
    for (int64_t off : offsets) {
        if (!v || !read(v + static_cast<uintptr_t>(off), v)) {
            return 0;
        }
    }
    return v;
}

void VehicleFeed::Configure(const TelemetryBinding& binding) {
    binding_ = binding;
    pattern_ = binding.vehicleChain.empty() && binding.Enabled() ? ParsePattern(binding.pattern) : std::vector<int>{};
    patternChain_ = { 0 };
    patternChain_.insert(patternChain_.end(), binding.chain.begin(), binding.chain.end());
    base_ = 0;
    nextResolve_ = 0;
    state_ = binding.UseDemo() ? FeedState::Demo : FeedState::NoSignal;
}

bool VehicleFeed::Resolve() {
    if (!binding_.vehicleChain.empty()) {
        const HMODULE m = binding_.baseModule.empty() ? GetModuleHandleW(nullptr) : GetModuleHandleA(binding_.baseModule.c_str());
        base_ = reinterpret_cast<uintptr_t>(m);
        return base_ != 0;
    }
    if (pattern_.empty()) {
        return false;
    }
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

bool VehicleFeed::ReadVehicle(uintptr_t v, DriveSample& out) const {
    if (binding_.inVehicleOffset >= 0) {
        uint8_t flag = 0;
        if (!Read(v + static_cast<uintptr_t>(binding_.inVehicleOffset), flag) || flag == 0) {
            return false;
        }
    }
    if (binding_.speedOffset >= 0) {
        float vel[3]{};
        const size_t n = binding_.speedIsVec3 ? 3 : 1;
        if (!SafeRead(v + static_cast<uintptr_t>(binding_.speedOffset), vel, n * sizeof(float))) {
            return false;  // a stale vehicle pointer: treat as on foot
        }
        const float speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
        out.speedKmh = std::isfinite(speed) ? std::min(speed * std::fabs(binding_.speedScale), 999.0f) : 0.0f;
    }
    if (binding_.rpmOffset >= 0 && Read(v + static_cast<uintptr_t>(binding_.rpmOffset), out.rpm)) {
        out.rpm = std::isfinite(out.rpm) ? std::clamp(out.rpm, 0.0f, 1.0f) : 0.0f;
    }
    if (binding_.gearOffset >= 0) {
        int8_t g = 0;
        if (Read(v + static_cast<uintptr_t>(binding_.gearOffset), g)) {
            out.gear = std::clamp(static_cast<int>(g) + binding_.gearBias, -1, 9);
        }
    }
    if (binding_.latGOffset >= 0 && Read(v + static_cast<uintptr_t>(binding_.latGOffset), out.latG)) {
        out.latG = std::isfinite(out.latG) ? std::clamp(out.latG, -3.0f, 3.0f) : 0.0f;
    }
    return true;
}

DriveSample VehicleFeed::Step(float dt) {
    if (binding_.UseDemo()) {
        state_ = FeedState::Demo;
        return demo_.Step(dt);
    }
    if (!base_ && GetTickCount64() >= nextResolve_) {
        nextResolve_ = GetTickCount64() + 5000;  // the host may still be loading / unpacking: try again later
        Resolve();
    }
    DriveSample s;
    const uintptr_t v = base_ ? ResolveChain(base_, binding_.vehicleChain.empty() ? patternChain_ : binding_.vehicleChain) : 0;
    if (!base_) {
        state_ = FeedState::NoSignal;
    } else if (!v || !ReadVehicle(v, s)) {
        state_ = FeedState::OnFoot;
    } else {
        state_ = FeedState::Live;
        if (dt > 0.0f) {
            s.lonG = std::clamp((s.speedKmh - lastKmh_) / 3.6f / dt / 9.81f, -3.0f, 3.0f);
        }
        lastKmh_ = s.speedKmh;
        return s;
    }
    lastKmh_ = 0.0f;
    return {};
}

} // namespace vd
