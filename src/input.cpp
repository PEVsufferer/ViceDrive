// SPDX-License-Identifier: GPL-3.0-or-later
#include "input.h"

#include "vicesuite.h"

#include <atomic>

namespace vd::input {

namespace {

std::atomic<WNDPROC> g_origWndProc{ nullptr };
bool g_unicodeWnd = true;
HWND g_subclassedHwnd = nullptr;
std::atomic<bool> g_shutdown{ false };
std::atomic<bool> g_panelOpen{ false };
std::atomic<UINT> g_radioVk{ VK_F8 };
std::atomic<int> g_wheel{ 0 };

LRESULT CallOriginal(HWND h, UINT msg, WPARAM w, LPARAM l) {
    const WNDPROC orig = g_origWndProc.load();
    return g_unicodeWnd ? CallWindowProcW(orig, h, msg, w, l) : CallWindowProcA(orig, h, msg, w, l);
}

bool IsPanelChar(WPARAM c) {
    return c == '[' || c == ']' || c == '{' || c == '}' || c == ',' || c == '.' || c == '<' || c == '>' ||
           c == '\\' || c == '|' || c == '\'' || c == '"';
}

LRESULT CALLBACK hkWndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (g_shutdown.load(std::memory_order_relaxed)) {
        return CallOriginal(h, msg, w, l);
    }
    // The radio key (with or without Shift) never reaches the game. Key-ups always do, so nothing sticks.
    if (msg == WM_KEYDOWN && static_cast<UINT>(w) == g_radioVk.load(std::memory_order_relaxed)) {
        return 0;
    }
    if (g_panelOpen.load(std::memory_order_relaxed)) {
        if (msg == WM_KEYDOWN && IsPanelKey(static_cast<UINT>(w))) {
            return 0;
        }
        if (msg == WM_CHAR && IsPanelChar(w)) {
            return 0;
        }
        if (msg == WM_MOUSEWHEEL) {
            g_wheel.fetch_add(GET_WHEEL_DELTA_WPARAM(w), std::memory_order_relaxed);
            return 0;
        }
    }
    return CallOriginal(h, msg, w, l);
}

} // namespace

bool IsPanelKey(UINT vk) {
    return vk == VK_OEM_4 || vk == VK_OEM_6 || vk == VK_OEM_COMMA || vk == VK_OEM_PERIOD || vk == VK_OEM_5 ||
           vk == VK_OEM_7;
}

bool Install(HWND gameHwnd) {
    // Other ViceSuite overlays subclass the same window.
    const vicesuite::ScopedLock installLock(vicesuite::kWndProcLock);
    g_unicodeWnd = IsWindowUnicode(gameHwnd) != FALSE;
    // Publish the original before swapping, so a message racing the swap still chains.
    g_origWndProc.store(reinterpret_cast<WNDPROC>(
        g_unicodeWnd ? GetWindowLongPtrW(gameHwnd, GWLP_WNDPROC) : GetWindowLongPtrA(gameHwnd, GWLP_WNDPROC)));
    const LONG_PTR prev = g_unicodeWnd
        ? SetWindowLongPtrW(gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&hkWndProc))
        : SetWindowLongPtrA(gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&hkWndProc));
    if (prev == 0) {
        return false;
    }
    g_origWndProc.store(reinterpret_cast<WNDPROC>(prev));
    g_subclassedHwnd = gameHwnd;
    return true;
}

void Shutdown() {
    g_shutdown.store(true);
    // Unlink only while we are the top of the chain; otherwise stay as a pass-through so a later subclass survives.
    const HWND h = g_subclassedHwnd;
    if (h && IsWindow(h)) {
        const LONG_PTR self = reinterpret_cast<LONG_PTR>(&hkWndProc);
        const LONG_PTR orig = reinterpret_cast<LONG_PTR>(g_origWndProc.load());
        const LONG_PTR top = g_unicodeWnd ? GetWindowLongPtrW(h, GWLP_WNDPROC) : GetWindowLongPtrA(h, GWLP_WNDPROC);
        if (top == self && orig) {
            g_unicodeWnd ? SetWindowLongPtrW(h, GWLP_WNDPROC, orig) : SetWindowLongPtrA(h, GWLP_WNDPROC, orig);
        }
    }
    g_subclassedHwnd = nullptr;
}

void SetRadioKey(UINT vk) {
    g_radioVk.store(vk);
}

void SetPanelOpen(bool open) {
    if (!open) {
        g_wheel.store(0);
    }
    g_panelOpen.store(open);
}

int TakeWheelNotches() {
    // Keep the remainder so a high-resolution wheel still adds up to whole notches.
    int delta = g_wheel.load(std::memory_order_relaxed);
    int notches;
    do {
        notches = delta / WHEEL_DELTA;
    } while (notches != 0 &&
             !g_wheel.compare_exchange_weak(delta, delta - notches * WHEEL_DELTA, std::memory_order_relaxed));
    return notches;
}

} // namespace vd::input
