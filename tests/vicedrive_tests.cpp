// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for the pure parts of ViceDrive: INI, stations.json, the 0-100 timer, the demo drive,
// AOB patterns, playlists and the spectrum.
#include "config.h"
#include "drive.h"
#include "media.h"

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

} // namespace

int main() {
    TestIni();
    TestStations();
    TestLaunchTimer();
    TestDemoDrive();
    TestPatterns();
    TestPlaylists();
    TestSpectrum();
    if (g_failures == 0) {
        std::printf("all vicedrive tests passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
