// SPDX-License-Identifier: GPL-3.0-or-later
#include "radio.h"
#include "spotify.h"

#include <Windows.h>
#include <audioclient.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <mutex>
#include <sstream>
#include <vector>

namespace vd::radio {

namespace {

using Microsoft::WRL::ComPtr;

// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, spelled out so we don't need ksuser.lib.
constexpr GUID kSubtypeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
constexpr REFERENCE_TIME kBufferDuration = 2000000;  // 200 ms

struct Source {
    bool isStream = true;
    std::string name, detail;
    std::wstring url;                            // stream
    std::vector<std::filesystem::path> tracks;   // playlist
    bool isSpotify = false;
};

std::mutex g_mutex;              // guards g_status and the requests below
Status g_status;
std::vector<Source> g_sources;
int g_wantIndex = 0;
bool g_wantPower = false;
bool g_focusPaused = false;
std::atomic<bool> g_quit{ false };
std::atomic<float> g_volume{ 0.6f };
std::atomic<bool> g_muted{ false };
HANDLE g_wake = nullptr;
std::once_flag g_startOnce;

std::string Utf8(const std::wstring& w) {
    if (w.empty()) {
        return {};
    }
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(std::max(n, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(std::max(n, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

void LoadSources(const std::filesystem::path& dataDir) {
    const std::filesystem::path stationsPath = dataDir / L"stations.json";
    std::error_code ec;
    if (!std::filesystem::exists(stationsPath, ec)) {
        std::ofstream(stationsPath, std::ios::binary) << DefaultStationsJson();
    }
    std::ostringstream text;
    text << std::ifstream(stationsPath, std::ios::binary).rdbuf();
    std::vector<Station> stations;
    if (!ParseStations(text.str(), stations)) {
        ParseStations(DefaultStationsJson(), stations);  // a broken edit still leaves a working radio
    }
    std::filesystem::create_directories(dataDir / L"playlists", ec);

    g_sources.clear();
    for (const Station& s : stations) {
        g_sources.push_back({ true, s.name, s.genre, Wide(s.url), {} });
    }
    for (Playlist& p : ScanPlaylists(dataDir / L"playlists")) {
        g_sources.push_back({ false, p.name, "Playlist", {}, std::move(p.tracks) });
    }
    g_sources.push_back({ false, "Spotify", "Spotify", {}, {}, true });
}

void SetState(State st, const std::string& error = {}) {
    std::lock_guard lock(g_mutex);
    g_status.state = st;
    g_status.error = error;
    if (st != State::Playing) {
        g_status.bands = {};
    }
}

// Everything the playback thread owns.
struct Player {
    ComPtr<IMFSourceReader> reader;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    UINT32 channels = 0, rate = 0, bufferFrames = 0;
    std::vector<float> pending;
    size_t pendingPos = 0;
    std::array<float, kFftSize> ring{};
    size_t ringPos = 0;
    ULONGLONG lastBands = 0;
    int index = -1;
    size_t track = 0;
    bool started = false;

    void CloseOutput() {
        if (client && started) {
            client->Stop();
        }
        started = false;
        render.Reset();
        client.Reset();
    }
    void CloseAll() {
        CloseOutput();
        reader.Reset();
        pending.clear();
        pendingPos = 0;
    }

    bool Open(const Source& src) {
        CloseAll();
        const std::wstring url = src.isStream ? src.url : src.tracks[track].wstring();
        if (FAILED(MFCreateSourceReaderFromURL(url.c_str(), nullptr, &reader))) {
            return false;
        }
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
        ComPtr<IMFMediaType> want;
        MFCreateMediaType(&want);
        want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        if (FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, want.Get()))) {
            reader.Reset();
            return false;
        }
        return ReadFormat();
    }

    bool ReadFormat() {
        ComPtr<IMFMediaType> cur;
        if (FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &cur))) {
            return false;
        }
        const UINT32 ch = MFGetAttributeUINT32(cur.Get(), MF_MT_AUDIO_NUM_CHANNELS, 2);
        const UINT32 sr = MFGetAttributeUINT32(cur.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
        if (ch == 0 || sr == 0) {
            return false;
        }
        if (ch != channels || sr != rate) {
            CloseOutput();
            channels = ch;
            rate = sr;
        }
        return true;
    }

    HRESULT OpenOutput() {
        ComPtr<IMMDeviceEnumerator> en;
        ComPtr<IMMDevice> dev;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en));
        if (SUCCEEDED(hr)) hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
        if (SUCCEEDED(hr)) hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.ReleaseAndGetAddressOf()));
        if (FAILED(hr)) {
            client.Reset();
            return hr;
        }
        WAVEFORMATEXTENSIBLE wf{};
        wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wf.Format.nChannels = static_cast<WORD>(channels);
        wf.Format.nSamplesPerSec = rate;
        wf.Format.wBitsPerSample = 32;
        wf.Format.nBlockAlign = static_cast<WORD>(4 * channels);
        wf.Format.nAvgBytesPerSec = rate * wf.Format.nBlockAlign;
        wf.Format.cbSize = sizeof(wf) - sizeof(WAVEFORMATEX);
        wf.Samples.wValidBitsPerSample = 32;
        wf.dwChannelMask = channels == 1 ? SPEAKER_FRONT_CENTER : channels == 2 ? (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT) : 0;
        wf.SubFormat = kSubtypeFloat;
        // The engine converts our rate / layout to the mix format.
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                kBufferDuration, 0, &wf.Format, nullptr);
        if (SUCCEEDED(hr)) hr = client->GetBufferSize(&bufferFrames);
        if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
        if (FAILED(hr)) {
            render.Reset();
            client.Reset();
        }
        return hr;
    }

    // Decodes one more chunk into pending. S_FALSE at end of stream.
    HRESULT Decode() {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
            return FAILED(hr) ? hr : E_FAIL;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            return S_FALSE;
        }
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !ReadFormat()) {
            return E_FAIL;
        }
        if (!sample) {
            return S_OK;  // a gap; read again
        }
        ComPtr<IMFMediaBuffer> buf;
        if (FAILED(sample->ConvertToContiguousBuffer(&buf))) {
            return S_OK;
        }
        BYTE* p = nullptr;
        DWORD len = 0;
        if (SUCCEEDED(buf->Lock(&p, nullptr, &len))) {
            if (pendingPos > 0) {
                pending.erase(pending.begin(), pending.begin() + static_cast<ptrdiff_t>(pendingPos));
                pendingPos = 0;
            }
            const float* f = reinterpret_cast<const float*>(p);
            pending.insert(pending.end(), f, f + len / sizeof(float));
            buf->Unlock();
        }
        return S_OK;
    }

    // Fills the device buffer. S_FALSE at end of stream, failure on a decode or device error.
    HRESULT Pump() {
        if (!client) {
            const HRESULT hr = OpenOutput();
            if (FAILED(hr)) {
                return hr;
            }
        }
        UINT32 padding = 0;
        HRESULT hr = client->GetCurrentPadding(&padding);
        if (FAILED(hr)) {
            return hr;
        }
        UINT32 room = bufferFrames - padding;
        while (room > 0) {
            if (pending.size() - pendingPos < channels) {
                hr = Decode();
                if (hr != S_OK) {
                    return hr;
                }
                continue;
            }
            const UINT32 frames = std::min<UINT32>(room, static_cast<UINT32>((pending.size() - pendingPos) / channels));
            BYTE* out = nullptr;
            hr = render->GetBuffer(frames, &out);
            if (FAILED(hr)) {
                return hr;
            }
            const float gain = g_muted.load() ? 0.0f : g_volume.load();
            float* dst = reinterpret_cast<float*>(out);
            const float* src = pending.data() + pendingPos;
            for (UINT32 i = 0; i < frames; ++i) {
                float mono = 0.0f;
                for (UINT32 c = 0; c < channels; ++c) {
                    const float v = src[i * channels + c];
                    dst[i * channels + c] = v * gain;
                    mono += v;
                }
                ring[ringPos] = mono / static_cast<float>(channels);
                ringPos = (ringPos + 1) % kFftSize;
            }
            render->ReleaseBuffer(frames, 0);
            pendingPos += static_cast<size_t>(frames) * channels;
            room -= frames;
            if (!started && SUCCEEDED(client->Start())) {
                started = true;
            }
        }
        const ULONGLONG now = GetTickCount64();
        if (now - lastBands >= 33) {
            lastBands = now;
            std::array<float, kFftSize> ordered{};
            for (size_t i = 0; i < kFftSize; ++i) {
                ordered[i] = ring[(ringPos + i) % kFftSize];
            }
            const std::array<float, kBands> fresh = ComputeBands(ordered.data(), static_cast<float>(rate));
            std::lock_guard lock(g_mutex);
            for (size_t b = 0; b < kBands; ++b) {
                // Fast attack, slow fall: readable bars at 30 Hz updates.
                g_status.bands[b] = std::max(fresh[b], g_status.bands[b] * 0.82f);
            }
        }
        return S_OK;
    }
};

void Announce(const Source& src, int index, size_t track) {
    std::lock_guard lock(g_mutex);
    g_status.source = src.name;
    g_status.isStream = src.isStream;
    g_status.isSpotify = src.isSpotify;
    g_status.index = index;
    g_status.count = static_cast<int>(g_sources.size());
    if (src.isSpotify) {
        g_status.detail = "SPOTIFY";
        g_status.title.clear();
    } else if (src.isStream) {
        g_status.detail = src.detail;
        g_status.title = "LIVE STREAM";  // shortcut: ICY stream titles aren't parsed, add a metadata reader when wanted
    } else {
        g_status.detail = "TRACK " + std::to_string(track + 1) + "/" + std::to_string(src.tracks.size());
        g_status.title = PathToUtf8(src.tracks[track].stem());
    }
    g_status.changeTick = GetTickCount64();
}

DWORD WINAPI ThreadProc(LPVOID) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || FAILED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) {
        SetState(State::Error, "MEDIA FOUNDATION UNAVAILABLE");
        return 0;
    }
    Player pl;
    ULONGLONG retryAt = 0;
    int trackFailures = 0;
    while (!g_quit.load()) {
        int want;
        bool power, paused;
        {
            std::lock_guard lock(g_mutex);
            want = g_wantIndex;
            power = g_wantPower && !g_sources.empty();
            paused = g_focusPaused;
        }
        if (!power) {
            pl.CloseAll();
            pl.index = -1;
            SetState(State::Off);
            WaitForSingleObject(g_wake, 250);
            continue;
        }
        const Source& src = g_sources[static_cast<size_t>(want)];
        if (want != pl.index) {
            pl.CloseAll();
            pl.index = want;
            pl.track = 0;
            trackFailures = 0;
            retryAt = 0;
            Announce(src, want, 0);
        }
        if (src.isSpotify) {
            pl.CloseAll();  // Spotify plays through its own process; car sync handles focus and vehicles
            const spotify::Snapshot sp = spotify::Get();
            {
                std::lock_guard lock(g_mutex);
                g_status.state = !sp.running ? State::Error : sp.playing ? State::Playing : State::Paused;
                g_status.error = sp.running ? "" : "SPOTIFY NOT RUNNING";
                g_status.title = FormatTrack(sp.artist, sp.title);
                if (g_status.title.empty()) {
                    g_status.title = "NOTHING PLAYING";
                }
                g_status.detail = !sp.running ? "" : !sp.playing ? "PAUSED" : sp.cabinEq ? "CABIN EQ" : "PLAYING";
                g_status.bands = {};
                g_status.changeTick = std::max(g_status.changeTick, sp.changeTick);  // a new track brings the banner up
            }
            WaitForSingleObject(g_wake, 200);
            continue;
        }
        if (paused) {
            // A live stream can't wait: drop it and reconnect on resume. A file keeps its place.
            if (src.isStream) {
                pl.CloseAll();
            } else if (pl.client && pl.started) {
                pl.client->Stop();
                pl.started = false;
            }
            SetState(State::Paused);
            WaitForSingleObject(g_wake, 100);
            continue;
        }
        if (!pl.reader) {
            if (GetTickCount64() < retryAt) {
                WaitForSingleObject(g_wake, 100);
                continue;
            }
            SetState(State::Connecting);
            if (!pl.Open(src)) {
                if (src.isStream) {
                    SetState(State::Error, "STREAM UNAVAILABLE - RETRYING");
                    retryAt = GetTickCount64() + 3000;
                } else if (++trackFailures >= static_cast<int>(src.tracks.size())) {
                    SetState(State::Error, "NO PLAYABLE TRACKS");
                    retryAt = GetTickCount64() + 5000;
                    trackFailures = 0;
                } else {
                    pl.track = (pl.track + 1) % src.tracks.size();
                    Announce(src, want, pl.track);
                }
                continue;
            }
            trackFailures = 0;
        }
        const HRESULT hr = pl.Pump();
        if (hr == S_OK) {
            if (pl.started) {
                SetState(State::Playing);
            } else if (pl.client) {
                pl.client->Start();
                pl.started = true;
            }
            Sleep(10);
        } else if (hr == S_FALSE && !src.isStream) {
            pl.reader.Reset();  // next track; the output keeps running if the format matches
            pl.track = (pl.track + 1) % src.tracks.size();
            Announce(src, want, pl.track);
        } else {
            pl.CloseAll();  // stream ended or dropped, device lost: reopen after a pause
            SetState(State::Error, hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == E_NOTFOUND ? "NO AUDIO DEVICE" : "SIGNAL LOST - RECONNECTING");
            retryAt = GetTickCount64() + 2000;
        }
    }
    pl.CloseAll();
    return 0;
}

void Kick() {
    if (g_wake) {
        SetEvent(g_wake);
    }
}

} // namespace

void Start(const std::filesystem::path& dataDir, float volume, bool muted, int index, bool autoplay) {
    std::call_once(g_startOnce, [&] {
        {
            std::lock_guard lock(g_mutex);
            LoadSources(dataDir);
            const int n = static_cast<int>(g_sources.size());
            g_wantIndex = n > 0 ? std::clamp(index, 0, n - 1) : 0;
            g_wantPower = autoplay;
            g_status.count = n;
            g_status.index = g_wantIndex;
            if (n > 0) {
                g_status.source = g_sources[static_cast<size_t>(g_wantIndex)].name;
                g_status.detail = g_sources[static_cast<size_t>(g_wantIndex)].detail;
                g_status.isSpotify = g_sources[static_cast<size_t>(g_wantIndex)].isSpotify;
            }
        }
        g_volume = std::clamp(volume, 0.0f, 1.0f);
        g_muted = muted;
        g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (HANDLE t = CreateThread(nullptr, 0, ThreadProc, nullptr, 0, nullptr)) {
            CloseHandle(t);
        }
    });
}

void SetPower(bool on) {
    {
        std::lock_guard lock(g_mutex);
        g_wantPower = on;
    }
    Kick();
}

bool Power() {
    std::lock_guard lock(g_mutex);
    return g_wantPower;
}

void Step(int dir) {
    {
        std::lock_guard lock(g_mutex);
        const int n = static_cast<int>(g_sources.size());
        if (n == 0) {
            return;
        }
        g_wantIndex = ((g_wantIndex + dir) % n + n) % n;
        g_wantPower = true;
        // Show the new name at once, before the thread has connected.
        g_status.index = g_wantIndex;
        g_status.source = g_sources[static_cast<size_t>(g_wantIndex)].name;
        g_status.detail = g_sources[static_cast<size_t>(g_wantIndex)].detail;
        g_status.isSpotify = g_sources[static_cast<size_t>(g_wantIndex)].isSpotify;
        g_status.changeTick = GetTickCount64();
    }
    Kick();
}

void SetVolume(float volume) {
    g_volume = std::clamp(volume, 0.0f, 1.0f);
}

void ToggleMute() {
    g_muted = !g_muted.load();
}

void SetFocusPaused(bool paused) {
    {
        std::lock_guard lock(g_mutex);
        if (g_focusPaused == paused) {
            return;
        }
        g_focusPaused = paused;
    }
    Kick();
}

bool SpotifySelected() {
    std::lock_guard lock(g_mutex);
    return g_wantPower && !g_sources.empty() && g_sources[static_cast<size_t>(g_wantIndex)].isSpotify;
}

Status Snapshot() {
    std::lock_guard lock(g_mutex);
    Status s = g_status;
    s.volume = g_volume.load();
    s.muted = g_muted.load();
    s.index = g_wantIndex;
    s.count = static_cast<int>(g_sources.size());
    return s;
}

void ShutdownForProcessExit() {
    g_quit = true;  // the thread is torn down with the process; never wait under the loader lock
}

} // namespace vd::radio
