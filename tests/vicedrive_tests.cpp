// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for the pure parts of ViceDrive: INI, stations.json, the 0-100 timer, the demo drive,
// AOB patterns, playlists, the spectrum, guarded pointer chains, vehicle enter/exit and Spotify formatting.
#include "config.h"
#include "drive.h"
#include "media.h"
#include "telemetry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

std::filesystem::path TempDir(const wchar_t* name) {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir);
    return dir;
}

void Touch(const std::filesystem::path& p) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << "x";
}

void TestIni() {
    const std::filesystem::path dir = TempDir(L"vicedrive_test_ini");
    const std::filesystem::path ini = dir / L"ViceDrive.ini";

    vd::Config c = vd::LoadOrCreateConfig(ini);
    CHECK(std::filesystem::exists(ini));
    CHECK(c.radioVk == VK_F8);
    CHECK(c.units == vd::Units::Kmh);
    CHECK(c.showDash);
    CHECK(std::fabs(c.volume - 0.6f) < 1e-4f);
    CHECK(!c.autoplay);
    CHECK(c.pauseOnFocusLoss);
    CHECK(!c.telemetry.Enabled());

    vd::SaveRadioState(ini, 0.35f, true, 3);
    vd::SaveShowDash(ini, false);
    c = vd::LoadOrCreateConfig(ini);
    CHECK(std::fabs(c.volume - 0.35f) < 1e-3f);
    CHECK(c.muted);
    CHECK(c.station == 3);
    CHECK(!c.showDash);

    std::ofstream(ini, std::ios::binary)
        << "[ViceDrive]\r\nradio_key=F9 ; comment\r\nunits=mph\r\nopacity=7\r\n"
           "[radio]\r\nvolume=-2\r\n"
           "[telemetry]\r\npattern=48 8B 05 ?? ?? ?? ??\r\nrip_offset=3\r\ninstr_len=7\r\n"
           "chain=0x10, 0x28\r\nspeed_offset=0x40\r\ngear_offset=0x50\r\ngear_bias=-1\r\n";
    c = vd::LoadOrCreateConfig(ini);
    CHECK(c.radioVk == VK_F9);
    CHECK(c.units == vd::Units::Mph);
    CHECK(c.opacity <= 1.0f);
    CHECK(c.volume == 0.0f);
    CHECK(c.telemetry.Enabled());
    CHECK(c.telemetry.ripOffset == 3 && c.telemetry.instrLen == 7);
    CHECK(c.telemetry.chain.size() == 2 && c.telemetry.chain[1] == 0x28);
    CHECK(c.telemetry.speedOffset == 0x40 && c.telemetry.gearBias == -1);

    std::ofstream(ini, std::ios::binary)
        << "[radio]\r\nspotify_car_sync=1\r\nspotify_cabin_eq=1\r\n"
           "[telemetry]\r\ndemo_mode=0\r\nbase_module=engine.dll\r\nvehicle_ptr_chain=0x3A1B2C8, 0x10\r\n"
           "in_vehicle_offset=0x28\r\nspeed_offset=0x10\r\nspeed_is_vec3=1\r\n";
    c = vd::LoadOrCreateConfig(ini);
    CHECK(c.spotifyCarSync && c.spotifyCabinEq);
    CHECK(c.telemetry.demoMode == vd::DemoMode::Off && c.telemetry.baseModule == "engine.dll");
    CHECK(c.telemetry.vehicleChain.size() == 2 && c.telemetry.vehicleChain[0] == 0x3A1B2C8);
    CHECK(c.telemetry.inVehicleOffset == 0x28 && c.telemetry.speedIsVec3);
    CHECK(c.telemetry.Configured() && !c.telemetry.UseDemo());

    const std::vector<int64_t> offs = vd::ParseOffsetList("0x10, 32 junk -0x8");
    CHECK(offs.size() == 3 && offs[0] == 16 && offs[1] == 32 && offs[2] == -8);
    std::filesystem::remove_all(dir);
}

void TestStations() {
    std::vector<vd::Station> s;
    CHECK(vd::ParseStations(vd::DefaultStationsJson(), s));
    CHECK(s.size() == 6);
    for (const vd::Station& st : s) {
        CHECK(st.url.rfind("https://", 0) == 0);
        CHECK(!st.name.empty());
    }

    s.clear();
    CHECK(vd::ParseStations("\xEF\xBB\xBF[{\"name\":\"A \\\"q\\\" \\u00e9\",\"url\":\"http://x/a\",\"bitrate\":128,\"tags\":[1,2]},"
                            "{\"name\":\"no url\"},{\"url\":\"http://x/b\"}]",
                            s));
    CHECK(s.size() == 2);
    CHECK(s.size() == 2 && s[0].name == "A \"q\" \xC3\xA9");
    CHECK(s.size() == 2 && s[1].name == "http://x/b");  // name falls back to the url

    s.clear();
    CHECK(!vd::ParseStations("[{\"name\":\"x\",\"url\":\"y\"", s));
    CHECK(!vd::ParseStations("{}", s));
    CHECK(s.empty());
    CHECK(vd::ParseStations("[]", s) && s.empty());
}

void TestLaunchTimer() {
    vd::LaunchTimer t;
    const float target = vd::LaunchTargetKmh(false);
    CHECK(target == 100.0f);
    CHECK(std::fabs(vd::LaunchTargetKmh(true) - 96.56f) < 0.01f);

    t.Update(0.0f, 0.0, target);
    CHECK(t.GetState() == vd::LaunchTimer::State::Armed);
    t.Update(5.0f, 1.0, target);
    CHECK(t.GetState() == vd::LaunchTimer::State::Running);
    CHECK(std::fabs(t.Elapsed(2.0) - 1.0) < 1e-9);
    t.Update(100.0f, 5.2, target);
    CHECK(t.GetState() == vd::LaunchTimer::State::Idle);
    CHECK(std::fabs(t.Last() - 4.2) < 1e-9);
    CHECK(std::fabs(t.Best() - 4.2) < 1e-9);

    // Moving while idle doesn't start a run; a stop re-arms.
    t.Update(60.0f, 6.0, target);
    CHECK(t.GetState() == vd::LaunchTimer::State::Idle);
    t.Update(0.0f, 7.0, target);
    t.Update(1.0f, 8.0, target);
    t.Update(0.0f, 9.0, target);  // aborted
    CHECK(t.GetState() == vd::LaunchTimer::State::Armed);
    t.Update(1.0f, 10.0, target);
    t.Update(120.0f, 16.0, target);  // slower run keeps the best
    CHECK(std::fabs(t.Last() - 6.0) < 1e-9);
    CHECK(std::fabs(t.Best() - 4.2) < 1e-9);
}

void TestDemoDrive() {
    vd::DemoDrive demo;
    vd::LaunchTimer timer;
    float top = 0.0f;
    bool sawReverse = false;
    int maxGear = 0;
    double now = 0.0;
    for (int i = 0; i < 60 * 120; ++i) {  // two minutes at 60 Hz
        const vd::DriveSample s = demo.Step(1.0f / 60.0f);
        now += 1.0 / 60.0;
        timer.Update(s.speedKmh, now, 100.0f);
        CHECK(s.speedKmh >= 0.0f && s.speedKmh < 260.0f);
        CHECK(s.rpm >= 0.0f && s.rpm <= 1.0f);
        CHECK(s.gear >= -1 && s.gear <= vd::kTopGear);
        top = std::max(top, s.speedKmh);
        maxGear = std::max(maxGear, s.gear);
        sawReverse = sawReverse || s.gear == -1;
    }
    CHECK(top >= 100.0f);
    CHECK(maxGear >= 4);
    CHECK(sawReverse);
    CHECK(timer.Best() > 2.0 && timer.Best() < 15.0);
}

void TestPatterns() {
    CHECK(vd::ParsePattern("48 8B 05 ?? ? ff").size() == 6);
    CHECK(vd::ParsePattern("48 8B 05 ?? ? ff")[3] == -1);
    CHECK(vd::ParsePattern("48 8B 05 ?? ? ff")[5] == 0xFF);
    CHECK(vd::ParsePattern("48 zz").empty());
    CHECK(vd::ParsePattern("488").empty());

    const uint8_t data[] = { 0x00, 0x48, 0x8B, 0x48, 0x8B, 0x05, 0x11, 0x22, 0x90 };
    const uint8_t* hit = vd::FindPattern(data, sizeof(data), vd::ParsePattern("48 8B 05 ?? 22"));
    CHECK(hit == data + 3);
    CHECK(vd::FindPattern(data, sizeof(data), vd::ParsePattern("22 90 00")) == nullptr);
    CHECK(vd::FindPattern(data, sizeof(data), {}) == nullptr);
}

void TestPlaylists() {
    const std::filesystem::path dir = TempDir(L"vicedrive_test_playlists");
    Touch(dir / L"Night Drive" / L"b.mp3");
    Touch(dir / L"Night Drive" / L"a.FLAC");
    Touch(dir / L"Night Drive" / L"cover.jpg");
    Touch(dir / L"Night Drive" / L"disc2" / L"c.ogg");
    Touch(dir / L"Empty" / L"notes.txt");
    Touch(dir / L"loose.wav");

    CHECK(vd::IsAudioFile(L"x.Mp3") && vd::IsAudioFile(L"x.wav") && !vd::IsAudioFile(L"x.m4a") && !vd::IsAudioFile(L"mp3"));
    const std::vector<vd::Playlist> lists = vd::ScanPlaylists(dir);
    CHECK(lists.size() == 2);
    if (lists.size() == 2) {
        CHECK(lists[0].name == "Night Drive");
        CHECK(lists[0].tracks.size() == 3);
        CHECK(lists[0].tracks.size() == 3 && lists[0].tracks[0].filename() == L"a.FLAC");
        CHECK(lists[1].name == "Local Files");
        CHECK(lists[1].tracks.size() == 1);
    }
    CHECK(vd::ScanPlaylists(dir / L"missing").empty());
    std::filesystem::remove_all(dir);
}

void TestSpectrum() {
    constexpr float kRate = 48000.0f;
    std::vector<float> sine(vd::kFftSize);
    for (size_t i = 0; i < sine.size(); ++i) {
        sine[i] = 0.8f * std::sin(2.0f * 3.14159265f * 1000.0f * static_cast<float>(i) / kRate);
    }
    const std::array<float, vd::kBands> bands = vd::ComputeBands(sine.data(), kRate);
    size_t peak = 0;
    for (size_t b = 0; b < vd::kBands; ++b) {
        CHECK(bands[b] >= 0.0f && bands[b] <= 1.0f);
        if (bands[b] > bands[peak]) {
            peak = b;
        }
    }
    // 1 kHz on a 40 Hz..16 kHz log scale sits a little past the middle.
    CHECK(peak >= 6 && peak <= 9);
    CHECK(bands[peak] > 0.6f);
    CHECK(bands[0] < 0.3f && bands[vd::kBands - 1] < 0.3f);

    const std::vector<float> silence(vd::kFftSize, 0.0f);
    for (float v : vd::ComputeBands(silence.data(), kRate)) {
        CHECK(v == 0.0f);
    }
}

// A fake process for ResolveChain: address -> value.
bool FakeRead(uintptr_t addr, uintptr_t& out) {
    switch (addr) {
        case 0x1000 + 0x10: out = 0x2000; return true;
        case 0x2000 + 0x08: out = 0x3000; return true;
        case 0x2000 + 0x18: out = 0; return true;  // a null link
        default: return false;
    }
}

void TestChain() {
    CHECK(vd::ResolveChain(0x1000, {}, FakeRead) == 0x1000);
    CHECK(vd::ResolveChain(0x1000, { 0x10 }, FakeRead) == 0x2000);
    CHECK(vd::ResolveChain(0x1000, { 0x10, 0x08 }, FakeRead) == 0x3000);
    CHECK(vd::ResolveChain(0x1000, { 0x10, 0x18 }, FakeRead) == 0);        // null pointer in the chain
    CHECK(vd::ResolveChain(0x1000, { 0x10, 0x18, 0x08 }, FakeRead) == 0);  // never dereferences null + 8
    CHECK(vd::ResolveChain(0x1000, { 0x44 }, FakeRead) == 0);              // unreadable
    CHECK(vd::ResolveChain(0, { 0x10 }, FakeRead) == 0);
}

void TestSafeRead() {
    uintptr_t v = 1;
    CHECK(!vd::SafeReadPtr(0, v));
    CHECK(!vd::SafeReadPtr(0x10, v));
    CHECK(vd::ResolveChain(0, { 0x10 }) == 0);
    const uint64_t local = 0x1122334455667788ull;
    uint64_t got = 0;
    CHECK(vd::SafeRead(reinterpret_cast<uintptr_t>(&local), &got, sizeof(got)) && got == local);

    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const size_t page = si.dwPageSize;
    auto* mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, page * 2, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    CHECK(mem != nullptr);
    if (!mem) {
        return;
    }
    DWORD old = 0;
    VirtualProtect(mem + page, page, PAGE_NOACCESS, &old);
    CHECK(vd::SafeRead(reinterpret_cast<uintptr_t>(mem + page - 8), &got, 8));
    CHECK(!vd::SafeRead(reinterpret_cast<uintptr_t>(mem + page - 4), &got, 8));  // straddles into no-access
    CHECK(!vd::SafeRead(reinterpret_cast<uintptr_t>(mem + page), &got, 8));

    VirtualProtect(mem, page, PAGE_READWRITE | PAGE_GUARD, &old);
    CHECK(!vd::SafeRead(reinterpret_cast<uintptr_t>(mem), &got, 8));
    MEMORY_BASIC_INFORMATION mbi{};
    VirtualQuery(mem, &mbi, sizeof(mbi));
    CHECK((mbi.Protect & PAGE_GUARD) != 0);  // the read didn't trip (and so remove) the guard
    VirtualFree(mem, 0, MEM_RELEASE);
    CHECK(!vd::SafeRead(reinterpret_cast<uintptr_t>(mem), &got, 8));  // freed
}

#pragma pack(push, 1)
struct FakeVehicle {
    uint8_t pad[0x10];
    float velocity[3];  // 0x10
    float rpm;          // 0x1C
    int8_t gear;        // 0x20
    uint8_t pad2[7];
    uint8_t driving;    // 0x28
};
#pragma pack(pop)

} // namespace

FakeVehicle* volatile g_playerVehicle = nullptr;  // the "game global": module + RVA -> vehicle

namespace {

void TestVehicleFeed() {
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const int64_t rva = static_cast<int64_t>(reinterpret_cast<uintptr_t>(&g_playerVehicle) - base);
    vd::TelemetryBinding b;
    b.vehicleChain = { rva };
    b.speedOffset = 0x10;
    b.speedIsVec3 = true;
    b.rpmOffset = 0x1C;
    b.gearOffset = 0x20;

    vd::VehicleFeed feed;
    feed.Configure(b);
    g_playerVehicle = nullptr;
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::OnFoot && !feed.InVehicle());

    FakeVehicle car{};
    car.velocity[0] = 3.0f;
    car.velocity[1] = 4.0f;  // |v| = 5 m/s = 18 km/h
    car.rpm = 0.5f;
    car.gear = 3;
    g_playerVehicle = &car;
    vd::DriveSample s = feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::Live && feed.InVehicle());
    CHECK(std::fabs(s.speedKmh - 18.0f) < 1e-3f && s.gear == 3 && std::fabs(s.rpm - 0.5f) < 1e-6f);

    g_playerVehicle = reinterpret_cast<FakeVehicle*>(0x10);  // garbage, not a crash
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::OnFoot);

    b.inVehicleOffset = 0x28;  // the flag decides, the pointer may linger
    feed.Configure(b);
    g_playerVehicle = &car;
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::OnFoot);
    car.driving = 1;
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::Live);

    b.demoMode = vd::DemoMode::On;
    feed.Configure(b);
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::Demo && feed.InVehicle());

    vd::TelemetryBinding none;  // demo_mode=auto with nothing configured: demo
    feed.Configure(none);
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::Demo);
    none.demoMode = vd::DemoMode::Off;  // never demo: nothing bound reads as no signal
    feed.Configure(none);
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::NoSignal && !feed.InVehicle());

    b.demoMode = vd::DemoMode::Auto;
    b.baseModule = "no_such_module.dll";
    feed.Configure(b);
    feed.Step(0.016f);
    CHECK(feed.State() == vd::FeedState::NoSignal);

    b.baseModule = "@game";  // the chain starts at the launcher-mapped image the native bridge found
    feed.Configure(b);
    vd::NativeReading game;
    game.gamePresent = true;
    game.imageBase = base;
    car.driving = 1;
    g_playerVehicle = &car;
    s = feed.Step(0.016f, game);
    CHECK(feed.State() == vd::FeedState::Live && s.gear == 3);
    g_playerVehicle = nullptr;
}

void TestNativeFeed() {
    vd::TelemetryBinding none;  // demo_mode=auto, no chain
    vd::VehicleFeed feed;
    feed.Configure(none);
    vd::NativeReading r;
    feed.Step(0.016f, r);
    CHECK(feed.State() == vd::FeedState::Demo);  // a test host: no game image in the process
    r.gamePresent = true;
    feed.Step(0.016f, r);
    CHECK(feed.State() == vd::FeedState::NoSignal);  // the game, hook not ticking yet: never fake data in-game
    r.attached = true;
    feed.Step(0.016f, r);
    CHECK(feed.State() == vd::FeedState::OnFoot && !feed.InVehicle());
    r.inVehicle = true;
    r.speedMps = 25.0f;  // 90 km/h
    r.forwardMps = 25.0f;
    r.latG = 0.4f;
    vd::DriveSample s = feed.Step(0.016f, r);
    CHECK(feed.State() == vd::FeedState::Live && feed.InVehicle());
    CHECK(std::fabs(s.speedKmh - 90.0f) < 1e-3f && s.gear == 3 && s.rpm > 0.5f && s.rpm <= 1.0f);
    CHECK(std::fabs(s.latG - 0.4f) < 1e-6f);
    r.forwardMps = -2.0f;
    r.speedMps = 2.0f;
    s = feed.Step(0.016f, r);
    CHECK(s.gear == -1);
    none.speedScale = 2.237f;  // speed_scale still applies (m/s -> mph)
    feed.Configure(none);
    r.forwardMps = r.speedMps = 10.0f;
    s = feed.Step(0.016f, r);
    CHECK(std::fabs(s.speedKmh - 22.37f) < 1e-3f);
    none.demoMode = vd::DemoMode::On;  // demo_mode=1 wins even in-game
    feed.Configure(none);
    feed.Step(0.016f, r);
    CHECK(feed.State() == vd::FeedState::Demo);
}

void TestGearEstimate() {
    vd::GearEstimate g;
    vd::DriveSample s;
    g.Update(0.0f, 0.0f, s);
    CHECK(s.gear == 0);
    for (float kmh = 1.0f; kmh <= 200.0f; kmh += 1.0f) {  // climbs through the gears, never down
        const int before = s.gear;
        g.Update(kmh, kmh / 3.6f, s);
        CHECK(s.gear >= before && s.rpm >= 0.0f && s.rpm <= 1.0f);
    }
    CHECK(s.gear == vd::kTopGear);
    g.Update(150.0f, 150.0f / 3.6f, s);  // hysteresis: a small drop keeps the gear
    CHECK(s.gear == vd::kTopGear);
    g.Update(30.0f, 30.0f / 3.6f, s);
    CHECK(s.gear == 1 || s.gear == 2);
}

void TestLateralG() {
    const float fwd[3] = { 0.0f, 1.0f, 0.0f };  // facing +y: right is +x
    const float v0[3] = { 0.0f, 20.0f, 0.0f };
    const float v1[3] = { 0.981f, 20.0f, 0.0f };  // +0.981 m/s sideways in 0.1 s = 1 G
    CHECK(std::fabs(vd::LateralG(v0, v1, fwd, 0.1f) - 1.0f) < 1e-3f);
    const float v2[3] = { 0.0f, 21.0f, 0.0f };  // pure acceleration along the car: no lateral G
    CHECK(std::fabs(vd::LateralG(v0, v2, fwd, 0.1f)) < 1e-6f);
    const float up[3] = { 0.0f, 0.0f, 1.0f };
    CHECK(vd::LateralG(v0, v1, up, 0.1f) == 0.0f && vd::LateralG(v0, v1, fwd, 0.0f) == 0.0f);
}

void TestCarSync() {
    using A = vd::CarSync::Action;
    vd::CarSync cs;
    CHECK(cs.Update(false, true, true, true) == A::None);  // disabled: never touches Spotify
    CHECK(cs.Update(true, true, false, true) == A::None);  // on foot from the start: nothing to undo
    CHECK(cs.Update(true, true, true, true) == A::Resume); // enter the car
    CHECK(cs.Update(true, true, true, true) == A::None);   // edge-triggered
    CHECK(cs.Update(true, true, false, true) == A::Pause); // step out
    CHECK(cs.Update(true, true, true, true) == A::Resume);
    CHECK(cs.Update(true, true, true, false) == A::Pause); // alt-tab
    CHECK(cs.Update(true, true, true, true) == A::Resume); // back
    CHECK(cs.Update(true, false, true, true) == A::Pause); // tuned away from Spotify
    CHECK(cs.Update(true, true, true, true) == A::Resume);
    CHECK(cs.Update(false, true, true, true) == A::None);  // turning the option off leaves Spotify alone
    CHECK(cs.Update(true, true, true, true) == A::Resume);
}

void TestFormatTrack() {
    CHECK(vd::FormatTrack("Artist", "Title") == "Artist \xE2\x80\x94 Title");
    CHECK(vd::FormatTrack("  Artist ", "\tTitle  ") == "Artist \xE2\x80\x94 Title");
    CHECK(vd::FormatTrack("", "Title") == "Title");
    CHECK(vd::FormatTrack("Artist", " ") == "Artist");
    CHECK(vd::FormatTrack("", "").empty());
    CHECK(vd::FormatTrack("Sigur R\xC3\xB3s", "Hopp\xC3\xADpolla") == "Sigur R\xC3\xB3s \xE2\x80\x94 Hopp\xC3\xADpolla");
}

void TestLowPass() {
    vd::LowPass lp;
    lp.Set(120.0f, 48000.0f);
    float y = 0.0f;
    for (int i = 0; i < 48000; ++i) {
        y = lp.Process(1.0f);
    }
    CHECK(std::fabs(y - 1.0f) < 1e-3f);  // DC passes
    float peak = 0.0f;
    for (int i = 0; i < 4800; ++i) {
        const float out = std::fabs(lp.Process((i & 1) ? 1.0f : -1.0f));
        peak = i > 2400 ? std::max(peak, out) : 0.0f;  // after the step settles
    }
    CHECK(peak < 1e-3f);  // Nyquist is gone
}

} // namespace

int main() {
    TestIni();
    TestStations();
    TestLaunchTimer();
    TestDemoDrive();
    TestPatterns();
    TestPlaylists();
    TestSpectrum();
    TestChain();
    TestSafeRead();
    TestVehicleFeed();
    TestNativeFeed();
    TestGearEstimate();
    TestLateralG();
    TestCarSync();
    TestFormatTrack();
    TestLowPass();
    if (g_failures == 0) {
        std::printf("all vicedrive tests passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
