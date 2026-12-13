// SPDX-License-Identifier: GPL-3.0-or-later
#include "spotify.h"
#include "media.h"

#include <Windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#undef GetCurrentTime
#pragma warning(push, 0)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <atomic>
#include <cwctype>
#include <mutex>

namespace vd::spotify {

namespace {

using Microsoft::WRL::ComPtr;
using namespace winrt::Windows::Media::Control;

constexpr int kCmdNext = 1, kCmdPrev = 2, kCmdPlay = 4, kCmdPause = 8;
constexpr float kCabinCutoffHz = 120.0f;
constexpr float kCabinBoost = 1.0f;  // + 1x the low band: about +6 dB below the cutoff
constexpr UINT32 kRate = 48000, kChannels = 2;

std::mutex g_mutex;          // guards g_snap
Snapshot g_snap;
std::atomic<int> g_cmd{ 0 };
std::atomic<bool> g_quit{ false };
std::atomic<bool> g_cabinWant{ false };
std::atomic<bool> g_cabinOn{ false };
std::atomic<bool> g_playing{ false };
bool g_weMuted = false;      // worker thread only
HANDLE g_wake = nullptr;    // wakes the worker for a command
std::once_flag g_startOnce;

bool IsSpotify(const winrt::hstring& aumid) {
    std::wstring s(aumid);
    std::transform(s.begin(), s.end(), s.begin(), towlower);
    return s.find(L"spotify") != std::wstring::npos;  // Spotify.exe and the Store package both carry the name
}

// Calls fn(volume, pid) for each audio session of Spotify.exe on the default output.
template <typename Fn>
void ForEachSpotifySession(Fn fn) {
    ComPtr<IMMDeviceEnumerator> en;
    ComPtr<IMMDevice> dev;
    ComPtr<IAudioSessionManager2> mgr;
    ComPtr<IAudioSessionEnumerator> list;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
        FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) ||
        FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, &mgr)) ||
        FAILED(mgr->GetSessionEnumerator(&list))) {
        return;
    }
    int n = 0;
    list->GetCount(&n);
    for (int i = 0; i < n; ++i) {
        ComPtr<IAudioSessionControl> ctl;
        ComPtr<IAudioSessionControl2> ctl2;
        ComPtr<ISimpleAudioVolume> vol;
        DWORD pid = 0;
        if (FAILED(list->GetSession(i, &ctl)) || FAILED(ctl.As(&ctl2)) || FAILED(ctl2->GetProcessId(&pid)) || pid == 0 ||
            FAILED(ctl.As(&vol))) {
            continue;
        }
        wchar_t path[MAX_PATH]{};
        DWORD len = MAX_PATH;
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        const bool named = proc && QueryFullProcessImageNameW(proc, 0, path, &len);
        if (proc) {
            CloseHandle(proc);
        }
        const wchar_t* slash = wcsrchr(path, L'\\');
        if (named && _wcsicmp(slash ? slash + 1 : path, L"Spotify.exe") == 0) {
            fn(vol.Get(), pid);
        }
    }
}

void SetSessionMute(bool mute) {
    ForEachSpotifySession([&](ISimpleAudioVolume* v, DWORD) { v->SetMute(mute, nullptr); });
}

DWORD FindSpotifyPid() {
    DWORD found = 0;
    ForEachSpotifySession([&](ISimpleAudioVolume*, DWORD pid) { found = found ? found : pid; });
    return found;
}

void Publish(const Snapshot& s) {
    std::lock_guard lock(g_mutex);
    if (s.artist != g_snap.artist || s.title != g_snap.title) {
        g_snap.changeTick = s.running ? GetTickCount64() : 0;
    }
    g_snap.running = s.running;
    g_snap.playing = s.playing;
    g_snap.artist = s.artist;
    g_snap.title = s.title;
    g_playing = s.running && s.playing;
}

// Test hook for the headless overlay host: VICEDRIVE_SPOTIFY_FAKE="Artist|Title" stands in for a
// session, so no real player is queried or controlled.
bool FakeSession() {
    wchar_t buf[512]{};
    if (!GetEnvironmentVariableW(L"VICEDRIVE_SPOTIFY_FAKE", buf, static_cast<DWORD>(std::size(buf)))) {
        return false;
    }
    const std::wstring v(buf);
    const size_t bar = v.find(L'|');
    Snapshot s;
    s.running = s.playing = true;
    s.artist = winrt::to_string(v.substr(0, bar));
    s.title = bar == std::wstring::npos ? std::string() : winrt::to_string(v.substr(bar + 1));
    Publish(s);
    return true;
}

DWORD WINAPI WorkerProc(LPVOID) {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {
        return 0;
    }
    if (FakeSession()) {
        return 0;
    }
    GlobalSystemMediaTransportControlsSessionManager mgr{ nullptr };
    while (!g_quit.load()) {
        Snapshot s;
        const int cmd = g_cmd.exchange(0);
        try {
            if (!mgr) {
                mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            }
            GlobalSystemMediaTransportControlsSession session{ nullptr };
            for (const auto& candidate : mgr.GetSessions()) {
                if (IsSpotify(candidate.SourceAppUserModelId())) {
                    session = candidate;
                    break;
                }
            }
            if ((cmd & kCmdPlay) && g_weMuted) {
                SetSessionMute(false);
                g_weMuted = false;
            }
            if (session) {
                if (cmd & kCmdNext) session.TrySkipNextAsync().get();
                if (cmd & kCmdPrev) session.TrySkipPreviousAsync().get();
                if (cmd & kCmdPlay) session.TryPlayAsync().get();
            }
            if ((cmd & kCmdPause) && !(session && session.TryPauseAsync().get())) {
                SetSessionMute(true);  // no transport control: silence it at the mixer instead
                g_weMuted = true;
            }
            if (session) {
                const auto props = session.TryGetMediaPropertiesAsync().get();
                s.running = true;
                s.artist = winrt::to_string(props.Artist());
                s.title = winrt::to_string(props.Title());
                s.playing = session.GetPlaybackInfo().PlaybackStatus() ==
                            GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            }
        } catch (...) {
            mgr = nullptr;  // the media service restarted or a call was refused: start over next poll
        }
        Publish(s);
        WaitForSingleObject(g_wake, 500);
    }
    return 0;
}

class ActivateDone : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                          Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler> {
public:
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~ActivateDone() override {
        if (event) {
            CloseHandle(event);
        }
    }
    STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation*) override {
        SetEvent(event);
        return S_OK;
    }
};

WAVEFORMATEX FloatStereo() {
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    wf.nChannels = kChannels;
    wf.nSamplesPerSec = kRate;
    wf.wBitsPerSample = 32;
    wf.nBlockAlign = static_cast<WORD>(4 * kChannels);
    wf.nAvgBytesPerSec = kRate * wf.nBlockAlign;
    return wf;
}

// Spotify's process tree, captured before it reaches the speakers (it keeps playing directly too).
HRESULT OpenCapture(DWORD pid, ComPtr<IAudioClient>& client, ComPtr<IAudioCaptureClient>& capture) {
    AUDIOCLIENT_ACTIVATION_PARAMS ap{};
    ap.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    ap.ProcessLoopbackParams.TargetProcessId = pid;
    ap.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT pv{};
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(ap);
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&ap);
    auto done = Microsoft::WRL::Make<ActivateDone>();
    ComPtr<IActivateAudioInterfaceAsyncOperation> op;
    HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, done.Get(), &op);
    if (FAILED(hr)) {
        return hr;  // before Windows 10 2004 there is no process loopback
    }
    if (WaitForSingleObject(done->event, 3000) != WAIT_OBJECT_0) {
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    HRESULT result = E_FAIL;
    ComPtr<IUnknown> unk;
    if (FAILED(op->GetActivateResult(&result, &unk)) || FAILED(result) || FAILED(unk.As(&client))) {
        return FAILED(result) ? result : E_NOINTERFACE;
    }
    WAVEFORMATEX wf = FloatStereo();
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000, 0, &wf, nullptr);
    if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&capture));
    if (SUCCEEDED(hr)) hr = client->Start();
    return hr;
}

HRESULT OpenRender(ComPtr<IAudioClient>& client, ComPtr<IAudioRenderClient>& render, UINT32& frames) {
    ComPtr<IMMDeviceEnumerator> en;
    ComPtr<IMMDevice> dev;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en));
    if (SUCCEEDED(hr)) hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (SUCCEEDED(hr)) hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.ReleaseAndGetAddressOf()));
    WAVEFORMATEX wf = FloatStereo();
    if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                               400000, 0, &wf, nullptr);
    if (SUCCEEDED(hr)) hr = client->GetBufferSize(&frames);
    if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
    if (SUCCEEDED(hr)) hr = client->Start();
    return hr;
}

DWORD WINAPI CabinProc(LPVOID) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return 0;
    }
    ComPtr<IAudioClient> capClient, outClient;
    ComPtr<IAudioCaptureClient> capture;
    ComPtr<IAudioRenderClient> render;
    UINT32 outFrames = 0;
    std::array<LowPass, kChannels> lp{};
    ULONGLONG retryAt = 0;
    const auto close = [&] {
        if (capClient) capClient->Stop();
        if (outClient) outClient->Stop();
        capture.Reset();
        render.Reset();
        capClient.Reset();
        outClient.Reset();
        g_cabinOn = false;
    };
    while (!g_quit.load()) {
        if (!g_cabinWant.load() || !g_playing.load()) {
            close();
            Sleep(250);
            continue;
        }
        if (!capture) {
            const DWORD pid = GetTickCount64() >= retryAt ? FindSpotifyPid() : 0;
            if (!pid || FAILED(OpenCapture(pid, capClient, capture)) || FAILED(OpenRender(outClient, render, outFrames))) {
                close();  // unavailable: Spotify keeps playing directly, transport and mute still work
                retryAt = GetTickCount64() + 5000;
                Sleep(250);
                continue;
            }
            for (LowPass& f : lp) {
                f.Set(kCabinCutoffHz, static_cast<float>(kRate));
            }
            g_cabinOn = true;
        }
        UINT32 packet = 0;
        bool failed = false;
        while (SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                failed = true;
                break;
            }
            UINT32 padding = 0;
            BYTE* out = nullptr;
            const UINT32 room = SUCCEEDED(outClient->GetCurrentPadding(&padding)) ? outFrames - padding : 0;
            const UINT32 n = std::min(frames, room);  // shortcut: drops what doesn't fit, add a ring buffer if it ever glitches
            if (n > 0 && SUCCEEDED(render->GetBuffer(n, &out))) {
                const auto* in = reinterpret_cast<const float*>(data);
                auto* dst = reinterpret_cast<float*>(out);
                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                for (UINT32 i = 0; i < n * kChannels; ++i) {
                    dst[i] = kCabinBoost * lp[i % kChannels].Process(silent ? 0.0f : in[i]);
                }
                render->ReleaseBuffer(n, 0);
            }
            capture->ReleaseBuffer(frames);
        }
        if (failed) {
            close();
            retryAt = GetTickCount64() + 2000;
        }
        Sleep(5);
    }
    close();
    return 0;
}

void Command(int bit) {
    if (bit == kCmdPlay || bit == kCmdPause) {
        g_cmd.fetch_and(~(kCmdPlay | kCmdPause));  // the latest of play / pause wins
        g_cmd.fetch_or(bit);
    } else {
        g_cmd |= bit;
    }
    if (g_wake) {
        SetEvent(g_wake);
    }
}

void Spawn(LPTHREAD_START_ROUTINE fn) {
    if (HANDLE t = CreateThread(nullptr, 0, fn, nullptr, 0, nullptr)) {
        CloseHandle(t);
    }
}

} // namespace

void Start() {
    std::call_once(g_startOnce, [] {
        g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Spawn(WorkerProc);
        Spawn(CabinProc);
    });
}

Snapshot Get() {
    std::lock_guard lock(g_mutex);
    Snapshot s = g_snap;
    s.cabinEq = g_cabinOn.load();
    return s;
}

void Next() { Command(kCmdNext); }
void Previous() { Command(kCmdPrev); }
void Resume() { Command(kCmdPlay); }
void Pause() { Command(kCmdPause); }

void SetCabinEq(bool on) {
    g_cabinWant = on;
}

void ShutdownForProcessExit() {
    g_quit = true;
}

} // namespace vd::spotify
