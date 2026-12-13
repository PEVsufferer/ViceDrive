// SPDX-License-Identifier: GPL-3.0-or-later
#include "config.h"

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <fstream>

namespace vd {

namespace {

constexpr wchar_t kMain[] = L"ViceDrive";
constexpr wchar_t kRadio[] = L"radio";
constexpr wchar_t kTel[] = L"telemetry";

std::wstring ReadStr(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, const wchar_t* def = L"") {
    wchar_t buf[512]{};
    GetPrivateProfileStringW(sec, key, def, buf, static_cast<DWORD>(std::size(buf)), ini.c_str());
    std::wstring s(buf);
    // Inline "; comment" after a value.
    if (const size_t c = s.find(L';'); c != std::wstring::npos) {
        s.resize(c);
    }
    while (!s.empty() && iswspace(s.back())) {
        s.pop_back();
    }
    while (!s.empty() && iswspace(s.front())) {
        s.erase(s.begin());
    }
    return s;
}

std::string Narrow(const std::wstring& w) {
    std::string out;
    for (wchar_t c : w) {
        out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    }
    return out;
}

long long ReadInt(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, long long def) {
    const std::wstring s = ReadStr(ini, sec, key);
    if (s.empty()) {
        return def;
    }
    wchar_t* end = nullptr;
    const long long v = std::wcstoll(s.c_str(), &end, 0);
    return end == s.c_str() ? def : v;
}

float ReadFloat(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, float def) {
    const std::wstring s = ReadStr(ini, sec, key);
    if (s.empty()) {
        return def;
    }
    wchar_t* end = nullptr;
    const float v = std::wcstof(s.c_str(), &end);
    return end == s.c_str() ? def : v;
}

bool ReadBool(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, bool def) {
    return ReadInt(ini, sec, key, def ? 1 : 0) != 0;
}

uint32_t ParseKey(const std::wstring& s, uint32_t def) {
    if (s.size() >= 2 && (s[0] == L'F' || s[0] == L'f') && iswdigit(s[1])) {
        const int n = _wtoi(s.c_str() + 1);
        if (n >= 1 && n <= 24) {
            return static_cast<uint32_t>(VK_F1 + n - 1);
        }
    }
    if (!s.empty()) {
        wchar_t* end = nullptr;
        const unsigned long v = std::wcstoul(s.c_str(), &end, 0);
        if (end != s.c_str() && v > 0 && v < 256) {
            return static_cast<uint32_t>(v);
        }
    }
    return def;
}

void WriteDefault(const std::filesystem::path& iniPath) {
    std::ofstream f(iniPath, std::ios::binary);
    f << "; ViceDrive settings (hot-reloaded). Data lives in %LOCALAPPDATA%\\ViceSuite\\ViceDrive\\\r\n"
         "[ViceDrive]\r\n"
         "radio_key=F8          ; F8 radio panel, Shift+F8 show/hide the dash\r\n"
         "units=kmh             ; kmh or mph\r\n"
         "show_dash=1\r\n"
         "opacity=0.88\r\n"
         "\r\n"
         "[radio]\r\n"
         "volume=0.60\r\n"
         "muted=0\r\n"
         "station=0             ; 0-based: 0 = first station, then playlists\r\n"
         "autoplay=0            ; 1 = start playing at launch\r\n"
         "pause_on_focus_loss=1\r\n"
         "spotify_car_sync=0    ; 1 = with the Spotify station selected: play in a vehicle, pause on foot\r\n"
         "spotify_cabin_eq=0    ; 1 = add low-end warmth to Spotify through ViceDrive's output\r\n"
         "\r\n"
         "; Bind the dash to live vehicle data. Leave it empty in the supported game: the native bridge reads it automatically.\r\n"
         "[telemetry]\r\n"
         "demo_mode=auto        ; auto = your chain, else the game's natives, demo only outside the game; 1 = always demo, 0 = never\r\n"
         "base_module=          ; module the chain starts from, empty = the host exe, @game = the mapped game image\r\n"
         "vehicle_ptr_chain=    ; e.g. 0x3A1B2C8, 0x10: *(module + 0x3A1B2C8), then *(that + 0x10) = vehicle\r\n"
         "in_vehicle_offset=-1  ; byte in the vehicle, != 0 = driving; -1 = a non-null vehicle is enough\r\n"
         "speed_is_vec3=0       ; 1 = speed_offset holds a float3 velocity\r\n"
         "; v1.0 alternative to vehicle_ptr_chain: find the global by signature.\r\n"
         "pattern=\r\n"
         "rip_offset=-1         ; offset of a RIP-relative disp32 inside the match, -1 = use the match address\r\n"
         "instr_len=0\r\n"
         "chain=                ; pointer offsets, e.g. 0x0, 0x28\r\n"
         "speed_offset=-1       ; float m/s\r\n"
         "speed_scale=3.6       ; m/s -> km/h\r\n"
         "rpm_offset=-1         ; float 0..1\r\n"
         "gear_offset=-1        ; int8\r\n"
         "gear_bias=0           ; added to the gear byte: -1 = R, 0 = N\r\n"
         "latg_offset=-1        ; float, g\r\n";
}

} // namespace

std::vector<int64_t> ParseOffsetList(const std::string& text) {
    std::vector<int64_t> out;
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ',' || text[i] == ' ' || text[i] == '\t')) {
            ++i;
        }
        size_t j = i;
        while (j < text.size() && text[j] != ',' && text[j] != ' ' && text[j] != '\t') {
            ++j;
        }
        if (j > i) {
            const std::string tok = text.substr(i, j - i);
            char* end = nullptr;
            const long long v = std::strtoll(tok.c_str(), &end, 0);
            if (end && *end == '\0') {
                out.push_back(v);
            }
        }
        i = j;
    }
    return out;
}

Config LoadOrCreateConfig(const std::filesystem::path& iniPath) {
    std::error_code ec;
    if (!std::filesystem::exists(iniPath, ec)) {
        WriteDefault(iniPath);
    }
    const std::wstring ini = iniPath.wstring();
    Config c;
    c.radioVk = ParseKey(ReadStr(ini, kMain, L"radio_key"), VK_F8);
    std::wstring units = ReadStr(ini, kMain, L"units", L"kmh");
    std::transform(units.begin(), units.end(), units.begin(), towlower);
    c.units = units == L"mph" ? Units::Mph : Units::Kmh;
    c.showDash = ReadBool(ini, kMain, L"show_dash", true);
    c.opacity = std::clamp(ReadFloat(ini, kMain, L"opacity", 0.88f), 0.2f, 1.0f);

    c.volume = std::clamp(ReadFloat(ini, kRadio, L"volume", 0.6f), 0.0f, 1.0f);
    c.muted = ReadBool(ini, kRadio, L"muted", false);
    c.station = static_cast<int>(std::max(0LL, ReadInt(ini, kRadio, L"station", 0)));
    c.autoplay = ReadBool(ini, kRadio, L"autoplay", false);
    c.pauseOnFocusLoss = ReadBool(ini, kRadio, L"pause_on_focus_loss", true);
    c.spotifyCarSync = ReadBool(ini, kRadio, L"spotify_car_sync", false);
    c.spotifyCabinEq = ReadBool(ini, kRadio, L"spotify_cabin_eq", false);

    TelemetryBinding& t = c.telemetry;
    t.baseModule = Narrow(ReadStr(ini, kTel, L"base_module"));
    t.vehicleChain = ParseOffsetList(Narrow(ReadStr(ini, kTel, L"vehicle_ptr_chain")));
    t.speedIsVec3 = ReadBool(ini, kTel, L"speed_is_vec3", false);
    t.inVehicleOffset = static_cast<int>(ReadInt(ini, kTel, L"in_vehicle_offset", -1));
    std::wstring demo = ReadStr(ini, kTel, L"demo_mode", L"auto");
    std::transform(demo.begin(), demo.end(), demo.begin(), towlower);
    t.demoMode = demo == L"1" || demo == L"on" ? DemoMode::On : demo == L"0" || demo == L"off" ? DemoMode::Off : DemoMode::Auto;
    t.pattern = Narrow(ReadStr(ini, kTel, L"pattern"));
    t.ripOffset = static_cast<int>(ReadInt(ini, kTel, L"rip_offset", -1));
    t.instrLen = static_cast<int>(ReadInt(ini, kTel, L"instr_len", 0));
    t.chain = ParseOffsetList(Narrow(ReadStr(ini, kTel, L"chain")));
    t.speedOffset = static_cast<int>(ReadInt(ini, kTel, L"speed_offset", -1));
    t.speedScale = ReadFloat(ini, kTel, L"speed_scale", 3.6f);
    t.rpmOffset = static_cast<int>(ReadInt(ini, kTel, L"rpm_offset", -1));
    t.gearOffset = static_cast<int>(ReadInt(ini, kTel, L"gear_offset", -1));
    t.gearBias = static_cast<int>(ReadInt(ini, kTel, L"gear_bias", 0));
    t.latGOffset = static_cast<int>(ReadInt(ini, kTel, L"latg_offset", -1));
    return c;
}

void SaveRadioState(const std::filesystem::path& iniPath, float volume, bool muted, int station) {
    const std::wstring ini = iniPath.wstring();
    wchar_t buf[32]{};
    swprintf_s(buf, L"%.2f", volume);
    WritePrivateProfileStringW(kRadio, L"volume", buf, ini.c_str());
    WritePrivateProfileStringW(kRadio, L"muted", muted ? L"1" : L"0", ini.c_str());
    swprintf_s(buf, L"%d", station);
    WritePrivateProfileStringW(kRadio, L"station", buf, ini.c_str());
}

void SaveShowDash(const std::filesystem::path& iniPath, bool show) {
    WritePrivateProfileStringW(kMain, L"show_dash", show ? L"1" : L"0", iniPath.wstring().c_str());
}

} // namespace vd
