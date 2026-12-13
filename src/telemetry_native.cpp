// SPDX-License-Identifier: GPL-3.0-or-later
#include "telemetry_native.h"

#include "rage/rage_runtime.h"
#include "rage/vise_sdk.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace vd::native {
namespace {

namespace N = vise::natives;

std::mutex g_mutex;
NativeReading g_reading;          // guarded by g_mutex
std::atomic<uint64_t> g_ticks{ 0 };

// Script thread only.
float g_prevVel[3]{};
bool g_havePrev = false;
float g_latG = 0.0f;

void OnScriptTick(const vise_host_api_v1* host, float dt) {
    const vise::game::NativeInvoker inv(host);
    const vise::game::Player player = vise::game::Player::local(host);
    const vise::NativeHandle ped = player.ped_handle();

    NativeReading r;
    if (ped.valid() && inv.call<bool>(N::PED::IS_PED_IN_ANY_VEHICLE, ped, false)) {
        const vise::game::Vehicle veh = player.current_vehicle(false);
        if (veh.valid()) {
            r.inVehicle = true;
            r.speedMps = veh.speed();
            r.forwardMps = veh.speed_vector(true).y;
            const vise::Vec3 v = veh.get_velocity();
            const vise::Vec3 f = veh.forward();
            const float vel[3] = { v.x, v.y, v.z };
            const float fwd[3] = { f.x, f.y, f.z };
            if (g_havePrev) {
                g_latG += 0.15f * (LateralG(g_prevVel, vel, fwd, dt) - g_latG);  // ~120 Hz ticks: smooth the derivative
            }
            std::copy(vel, vel + 3, g_prevVel);
            g_havePrev = true;
            r.latG = g_latG;
        }
    }
    if (!r.inVehicle) {
        g_havePrev = false;
        g_latG = 0.0f;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_reading = r;
    }
    g_ticks.fetch_add(1, std::memory_order_release);
}

} // namespace

void Start() {
    rage::Start(&OnScriptTick);
}

NativeReading Get() {
    NativeReading r;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        r = g_reading;
    }
    const rage::RuntimeStatus st = rage::GetStatus();
    r.imageBase = st.imageBase;
    r.gamePresent = st.imageBase != 0;
    r.attached = rage::IsReady() && g_ticks.load(std::memory_order_acquire) > 0;
    return r;
}

void ShutdownForProcessExit() noexcept {
    rage::ShutdownForProcessExit();
}

} // namespace vd::native
