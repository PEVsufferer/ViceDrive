// SPDX-License-Identifier: GPL-3.0-or-later
#include "overlay.h"
#include "pev_identity.hpp"
#include "version.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace vd {

namespace {

ImFont* g_fontRegular = nullptr;
ImFont* g_fontBold = nullptr;
ImFont* g_fontBig = nullptr;
constexpr float kFontRegularSize = 15.0f;
constexpr float kFontBoldSize = 17.0f;
constexpr float kFontBigSize = 44.0f;
constexpr ULONGLONG kBannerMs = 5000;

// ViceSuite palette (sky #29C2FF, magenta #FF2A85, gold #FFB02E, navy #0A0D18)
constexpr ImU32 kColSky = IM_COL32(41, 194, 255, 255);
constexpr ImU32 kColMagenta = IM_COL32(255, 42, 133, 255);
constexpr ImU32 kColMagentaLine = IM_COL32(255, 42, 133, 235);
constexpr ImU32 kColMagentaGlow = IM_COL32(255, 42, 133, 55);
constexpr ImU32 kColGold = IM_COL32(255, 176, 46, 255);
constexpr ImU32 kColCrimson = IM_COL32(255, 46, 99, 255);
constexpr ImU32 kColLavender = IM_COL32(167, 155, 184, 255);
constexpr ImU32 kColTitleWhite = IM_COL32(255, 240, 248, 255);
constexpr ImU32 kColSubtitle = IM_COL32(213, 180, 224, 255);
constexpr ImU32 kColTrack = IM_COL32(34, 22, 52, 200);
constexpr ImU32 kColFooter = IM_COL32(18, 12, 32, 235);

ImU32 Lerp(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const auto ch = [&](int shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF);
        const float y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(std::lround(x + (y - x) * t)) << shift;
    };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
}

ImVec2 TextSize(ImFont* f, float size, const char* text) {
    return f->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
}

// Largest size <= start (down to min) at which text fits width.
float FitSize(ImFont* f, float start, float min, float width, const char* text) {
    float s = start;
    while (s > min && TextSize(f, s, text).x > width) {
        s -= 0.5f;
    }
    return s;
}

// Cuts text with "..." to fit width.
std::string Ellipsize(ImFont* f, float size, float width, std::string text) {
    if (TextSize(f, size, text.c_str()).x <= width) {
        return text;
    }
    while (!text.empty() && TextSize(f, size, (text + "...").c_str()).x > width) {
        text.pop_back();
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) {
            text.pop_back();  // never split a UTF-8 sequence
        }
        if (!text.empty() && static_cast<unsigned char>(text.back()) >= 0xC0) {
            text.pop_back();
        }
    }
    return text + "...";
}

struct Panel {
    ImDrawList* dl;
    ImVec2 pos;
    float w, h, x0, x1, bodyTop, footerTop;
    float s;  // ui scale
    float S(float v) const { return v * s; }
};

constexpr ImGuiWindowFlags kPanelFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                         ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs;

float PillWidth(const Panel& p, const char* label) {
    return TextSize(g_fontBold, p.S(12.5f), label).x + p.S(14.0f);
}

// A [ LABEL ] pill whose right edge is at rightX, vertically centred on cy. fill 0 = a tint of col.
void Pill(const Panel& p, float rightX, float cy, const char* label, ImU32 col, ImU32 fill = 0) {
    const float fs = p.S(12.5f);
    const ImVec2 ts = TextSize(g_fontBold, fs, label);
    const ImVec2 mn(rightX - ts.x - p.S(14.0f), cy - ts.y * 0.5f - p.S(3.0f));
    const ImVec2 mx(rightX, cy + ts.y * 0.5f + p.S(3.0f));
    p.dl->AddRectFilled(mn, mx, fill ? fill : (col & 0x00FFFFFF) | (48u << IM_COL32_A_SHIFT), p.S(3.0f));
    p.dl->AddRect(mn, mx, col, p.S(3.0f), 0, p.S(1.0f));
    p.dl->AddText(g_fontBold, fs, ImVec2(mn.x + p.S(7.0f), mn.y + p.S(3.0f)), col, label);
}

// Window + header strip + full-width footer bar + glow border, in the ViceMon panel style.
// Returns false if the window is collapsed / clipped.
bool BeginPanel(const char* id, const char* title, const char* subtitle, float width, float bodyH, float footerH,
                float uiScale, float opacity, Panel& p) {
    p.s = uiScale;
    p.w = p.S(width);
    const float headerH = p.S(26.0f);
    p.h = headerH + p.S(bodyH) + p.S(footerH);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(10.0f / 255.0f, 13.0f / 255.0f, 24.0f / 255.0f, opacity));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, p.S(4.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (!ImGui::Begin(id, nullptr, kPanelFlags)) {
        return false;
    }
    p.pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(p.w, p.h));
    p.dl = ImGui::GetWindowDrawList();
    p.x0 = p.pos.x + p.S(14.0f);
    p.x1 = p.pos.x + p.w - p.S(14.0f);
    p.bodyTop = p.pos.y + headerH;
    p.footerTop = p.pos.y + p.h - p.S(footerH);

    p.dl->AddRectFilledMultiColor(p.pos, ImVec2(p.pos.x + p.w, p.pos.y + headerH), IM_COL32(110, 18, 62, 190),
                                  IM_COL32(14, 18, 34, 160), IM_COL32(10, 13, 24, 160), IM_COL32(86, 16, 52, 190));
    p.dl->AddLine(ImVec2(p.pos.x, p.pos.y + headerH), ImVec2(p.pos.x + p.w, p.pos.y + headerH),
                  IM_COL32(255, 42, 133, 175), p.S(1.0f));
    // Sky chevron emblem, then BRAND // subtitle.
    const float cy = p.pos.y + headerH * 0.5f;
    p.dl->AddTriangleFilled(ImVec2(p.x0, cy - p.S(6.0f)), ImVec2(p.x0 + p.S(10.0f), cy), ImVec2(p.x0, cy + p.S(6.0f)), kColSky);
    p.dl->AddTriangleFilled(ImVec2(p.x0 + p.S(5.0f), cy - p.S(6.0f)), ImVec2(p.x0 + p.S(15.0f), cy),
                            ImVec2(p.x0 + p.S(5.0f), cy + p.S(6.0f)), kColMagenta);
    const float tx = p.x0 + p.S(22.0f);
    const float bs = p.S(kFontBoldSize);
    p.dl->AddText(g_fontBold, bs, ImVec2(tx, cy - TextSize(g_fontBold, bs, title).y * 0.5f), kColTitleWhite, title);
    const float rs = p.S(14.0f);
    p.dl->AddText(g_fontRegular, rs,
                  ImVec2(tx + TextSize(g_fontBold, bs, title).x + p.S(5.0f), cy - TextSize(g_fontRegular, rs, subtitle).y * 0.5f),
                  kColSubtitle, subtitle);

    if (footerH > 0.0f) {
        p.dl->AddRectFilled(ImVec2(p.pos.x, p.footerTop), ImVec2(p.pos.x + p.w, p.pos.y + p.h), kColFooter, p.S(4.0f),
                            ImDrawFlags_RoundCornersBottom);
        p.dl->AddLine(ImVec2(p.pos.x, p.footerTop), ImVec2(p.pos.x + p.w, p.footerTop), IM_COL32(255, 46, 147, 90), p.S(1.0f));
    }
    return true;
}

void EndPanel(const Panel& p, const char* legend) {
    if (legend && p.dl) {
        const float innerW = p.x1 - p.x0;
        const float ls = FitSize(g_fontRegular, p.S(12.5f), p.S(9.0f), innerW, legend);
        p.dl->AddText(g_fontRegular, ls, ImVec2(p.x0, p.footerTop + p.S(4.0f)), kColLavender, legend);
        const float cs = FitSize(g_fontRegular, p.S(11.0f), p.S(8.0f), innerW, pev::kBanner);
        p.dl->AddText(g_fontRegular, cs, ImVec2(p.x0, p.footerTop + p.S(20.0f)), IM_COL32(167, 155, 184, 190), pev::kBanner);
    }
    if (p.dl) {
        const ImVec2 mn = ImGui::GetWindowPos();
        const ImVec2 mx(mn.x + ImGui::GetWindowSize().x, mn.y + ImGui::GetWindowSize().y);
        p.dl->PushClipRectFullScreen();
        p.dl->AddRect(ImVec2(mn.x - p.S(0.5f), mn.y - p.S(0.5f)), ImVec2(mx.x + p.S(0.5f), mx.y + p.S(0.5f)), kColMagentaGlow,
                      p.S(4.0f), 0, p.S(3.0f));
        p.dl->AddRect(mn, mx, kColMagentaLine, p.S(3.0f), 0, p.S(1.0f));
        p.dl->PopClipRect();
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

constexpr float kDashW = 372.0f;
constexpr float kDashBody = 112.0f;
constexpr float kDashSpotifyRow = 18.0f;  // small: the dash grows upward toward other mods' panels
constexpr ImU32 kColSpotifyFill = IM_COL32(255, 42, 133, 80);  // magenta under a sky label: the [ SPOTIFY ] pill
constexpr float kRadioW = 404.0f;
constexpr float kRadioBody = 118.0f;
constexpr float kFooterH = 36.0f;

struct FeedBadge {
    const char* text;
    ImU32 col;
};

FeedBadge DashBadge(FeedState s) {
    switch (s) {
        case FeedState::Live: return { "[ LIVE ]", kColSky };
        case FeedState::OnFoot: return { "[ ON FOOT ]", kColLavender };
        case FeedState::NoSignal: return { "[ NO SIGNAL ]", kColCrimson };
        case FeedState::Demo:
        default: return { "[ DEMO ]", kColGold };
    }
}

void RenderDash(const DashView& d, const radio::Status& r, const Config& cfg, float uiScale) {
    Panel p{};
    const bool spotifyRow = r.isSpotify && r.state != radio::State::Off;
    if (!BeginPanel("##ViceDriveDash", "VICEDRIVE", "// DIGITAL DASH", kDashW, kDashBody + (spotifyRow ? kDashSpotifyRow : 0.0f),
                    kFooterH, uiScale, cfg.opacity, p)) {
        EndPanel(p, nullptr);
        return;
    }
    ImDrawList* dl = p.dl;
    const bool mph = cfg.units == Units::Mph;
    const FeedBadge fb = DashBadge(d.feed);
    Pill(p, p.x1, p.pos.y + p.S(13.0f), fb.text, fb.col);

    // G meter on the right, spanning the speed row and the RPM bar.
    const float gr = p.S(31.0f);
    const ImVec2 gc(p.x1 - gr, p.bodyTop + p.S(8.0f) + gr);
    dl->AddCircleFilled(gc, gr, IM_COL32(20, 14, 38, 220), 40);
    dl->AddCircle(gc, gr, IM_COL32(41, 194, 255, 150), 40, p.S(1.2f));
    dl->AddCircle(gc, gr * 0.5f, IM_COL32(41, 194, 255, 70), 32, p.S(1.0f));
    dl->AddLine(ImVec2(gc.x - gr, gc.y), ImVec2(gc.x + gr, gc.y), IM_COL32(41, 194, 255, 60), p.S(1.0f));
    dl->AddLine(ImVec2(gc.x, gc.y - gr), ImVec2(gc.x, gc.y + gr), IM_COL32(41, 194, 255, 60), p.S(1.0f));
    constexpr float kFullScaleG = 1.5f;
    ImVec2 dot(d.sample.latG / kFullScaleG, d.sample.lonG / kFullScaleG);
    const float len = std::sqrt(dot.x * dot.x + dot.y * dot.y);
    if (len > 1.0f) {
        dot = ImVec2(dot.x / len, dot.y / len);
    }
    const ImVec2 dp(gc.x + dot.x * (gr - p.S(4.0f)), gc.y + dot.y * (gr - p.S(4.0f)));
    dl->AddCircleFilled(dp, p.S(7.0f), kColMagentaGlow, 20);
    dl->AddCircleFilled(dp, p.S(4.0f), kColMagenta, 20);
    char gbuf[16];
    std::snprintf(gbuf, sizeof(gbuf), "%.2fG", std::sqrt(d.sample.latG * d.sample.latG + d.sample.lonG * d.sample.lonG));
    const float gs = p.S(12.0f);
    dl->AddText(g_fontRegular, gs, ImVec2(gc.x - TextSize(g_fontRegular, gs, gbuf).x * 0.5f, gc.y + gr + p.S(3.0f)), kColLavender, gbuf);

    // Speed: big magenta digits, unit beneath.
    const float speed = mph ? d.sample.speedKmh / kKmhPerMph : d.sample.speedKmh;
    char sbuf[8];
    std::snprintf(sbuf, sizeof(sbuf), "%3d", static_cast<int>(std::lround(std::min(speed, 999.0f))));
    const float big = p.S(kFontBigSize);
    const float rowY = p.bodyTop + p.S(4.0f);
    dl->AddText(g_fontBig, big, ImVec2(p.x0 + p.S(1.5f), rowY + p.S(1.5f)), IM_COL32(0, 0, 0, 200), sbuf);
    dl->AddText(g_fontBig, big, ImVec2(p.x0, rowY), kColMagenta, sbuf);
    const float speedW = TextSize(g_fontBig, big, "000").x;
    dl->AddText(g_fontBold, p.S(13.0f), ImVec2(p.x0 + speedW + p.S(6.0f), rowY + p.S(10.0f)), kColSky, mph ? "MPH" : "KM/H");

    // Gear box.
    const float gbX = p.x0 + speedW + p.S(58.0f);
    const float gbS = p.S(46.0f);
    const ImVec2 gbMin(gbX, rowY + p.S(4.0f));
    const ImVec2 gbMax(gbX + gbS, rowY + p.S(4.0f) + gbS);
    dl->AddRectFilled(gbMin, gbMax, IM_COL32(20, 14, 38, 220), p.S(4.0f));
    dl->AddRect(gbMin, gbMax, kColSky, p.S(4.0f), 0, p.S(1.5f));
    char gear[4] = "N";
    if (d.sample.gear < 0) {
        gear[0] = 'R';
    } else if (d.sample.gear > 0) {
        std::snprintf(gear, sizeof(gear), "%d", std::min(d.sample.gear, 9));
    }
    const float gfs = p.S(36.0f);
    const ImVec2 gts = TextSize(g_fontBig, gfs, gear);
    dl->AddText(g_fontBig, gfs, ImVec2((gbMin.x + gbMax.x - gts.x) * 0.5f, (gbMin.y + gbMax.y - gts.y) * 0.5f),
                d.sample.gear < 0 ? kColMagenta : kColTitleWhite, gear);
    dl->AddText(g_fontRegular, p.S(11.0f), ImVec2(gbMin.x - p.S(30.0f), gbMin.y + p.S(30.0f)), kColLavender, "GEAR");

    // RPM bar: segmented, sky -> magenta, the redline blinks.
    const float barY = p.bodyTop + p.S(64.0f);
    const float barX1 = gc.x - gr - p.S(14.0f);
    dl->AddText(g_fontRegular, p.S(11.0f), ImVec2(p.x0, barY - p.S(1.0f)), kColLavender, "RPM");
    const float segX0 = p.x0 + p.S(28.0f);
    constexpr int kSegs = 24;
    const float pitch = (barX1 - segX0) / kSegs;
    const int lit = static_cast<int>(std::lround(std::clamp(d.sample.rpm, 0.0f, 1.0f) * kSegs));
    const bool blink = d.sample.rpm > 0.92f && std::fmod(d.now, 0.2) < 0.1;
    for (int i = 0; i < kSegs; ++i) {
        const float t = static_cast<float>(i) / (kSegs - 1);
        ImU32 col = kColTrack;
        if (i < lit) {
            col = blink ? kColTitleWhite : Lerp(kColSky, kColMagenta, t);
        } else if (t > 0.88f) {
            col = IM_COL32(110, 18, 62, 200);  // the unlit redline zone stays visible
        }
        const float sx = segX0 + pitch * static_cast<float>(i);
        dl->AddRectFilled(ImVec2(sx, barY), ImVec2(sx + pitch - p.S(2.0f), barY + p.S(12.0f)), col, p.S(1.0f));
    }

    // 0-100 timer.
    const float ty = p.bodyTop + p.S(86.0f);
    const float fs = p.S(14.0f);
    const char* label = mph ? "0-60 MPH" : "0-100 KM/H";
    dl->AddText(g_fontRegular, fs, ImVec2(p.x0, ty), kColLavender, label);
    char tbuf[48];
    ImU32 tcol = kColSky;
    switch (d.timer.GetState()) {
        case LaunchTimer::State::Running:
            std::snprintf(tbuf, sizeof(tbuf), "%.2f s", d.timer.Elapsed(d.now));
            tcol = kColMagenta;
            break;
        case LaunchTimer::State::Armed:
            std::snprintf(tbuf, sizeof(tbuf), "READY");
            break;
        default:
            if (d.timer.Last() > 0.0) {
                std::snprintf(tbuf, sizeof(tbuf), "%.2f s", d.timer.Last());
                tcol = kColTitleWhite;
            } else {
                std::snprintf(tbuf, sizeof(tbuf), "--");
                tcol = kColLavender;
            }
            break;
    }
    const float tx = p.x0 + TextSize(g_fontRegular, fs, label).x + p.S(10.0f);
    dl->AddText(g_fontBold, p.S(15.0f), ImVec2(tx, ty - p.S(1.0f)), tcol, tbuf);
    if (d.timer.Best() > 0.0) {
        char best[32];
        std::snprintf(best, sizeof(best), "BEST %.2f", d.timer.Best());
        dl->AddText(g_fontRegular, fs, ImVec2(barX1 - TextSize(g_fontRegular, fs, best).x, ty), kColGold, best);
    }

    // Spotify: what the car radio is playing, under the timer.
    if (spotifyRow) {
        const float ry = p.bodyTop + p.S(kDashBody - 4.0f);
        const char* tag = "[ SPOTIFY ]";
        const float pw = PillWidth(p, tag);
        Pill(p, p.x0 + pw, ry + p.S(8.0f), tag, kColSky, kColSpotifyFill);
        const bool err = r.state == radio::State::Error;
        const float ts = p.S(14.0f);
        const std::string text = Ellipsize(g_fontRegular, ts, p.x1 - p.x0 - pw - p.S(10.0f), err ? r.error : r.title);
        dl->AddText(g_fontRegular, ts, ImVec2(p.x0 + pw + p.S(10.0f), ry + p.S(8.0f) - TextSize(g_fontRegular, ts, "A").y * 0.5f),
                    err ? kColGold : r.state == radio::State::Paused ? kColLavender : kColTitleWhite, text.c_str());
    }

    char legend[96];
    std::snprintf(legend, sizeof(legend), "[F%u] RADIO   [SHIFT+F%u] DASH", cfg.radioVk - VK_F1 + 1, cfg.radioVk - VK_F1 + 1);
    EndPanel(p, cfg.radioVk >= VK_F1 && cfg.radioVk <= VK_F24 ? legend : "[SHIFT+KEY] DASH");
}

struct RadioBadge {
    const char* text;
    ImU32 col;
    ImU32 fill = 0;
};

RadioBadge Badge(const radio::Status& r) {
    if (r.isSpotify) {
        return { "[ SPOTIFY ]", kColSky, kColSpotifyFill };
    }
    switch (r.state) {
        case radio::State::Off: return { "[ OFF ]", kColLavender };
        case radio::State::Connecting: return { "[ TUNING ]", kColGold };
        case radio::State::Paused: return { "[ PAUSED ]", kColGold };
        case radio::State::Error: return { "[ NO SIGNAL ]", kColCrimson };
        case radio::State::Playing:
        default: return r.muted ? RadioBadge{ "[ MUTED ]", kColMagenta } : RadioBadge{ "[ ACTIVE ]", kColSky };
    }
}

void StationLine(const Panel& p, const radio::Status& r, float y, float maxW) {
    char idx[16];
    std::snprintf(idx, sizeof(idx), "%02d/%02d", r.count > 0 ? r.index + 1 : 0, r.count);
    const float is = p.S(12.5f);
    p.dl->AddText(g_fontRegular, is, ImVec2(p.x0, y + p.S(2.0f)), kColLavender, idx);
    const float nx = p.x0 + TextSize(g_fontRegular, is, idx).x + p.S(8.0f);
    const float bs = p.S(kFontBoldSize);
    const std::string name = Ellipsize(g_fontBold, bs, maxW - (nx - p.x0), r.count > 0 ? r.source : "NO STATIONS");
    p.dl->AddText(g_fontBold, bs, ImVec2(nx, y), kColMagenta, name.c_str());
}

void TitleLine(const Panel& p, const radio::Status& r, float y, float maxW) {
    const float fs = p.S(14.0f);
    std::string detail = r.detail;
    for (char& c : detail) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    const float dw = detail.empty() ? 0.0f : TextSize(g_fontRegular, p.S(12.0f), detail.c_str()).x;
    if (!detail.empty()) {
        p.dl->AddText(g_fontRegular, p.S(12.0f), ImVec2(p.x0 + maxW - dw, y + p.S(1.5f)), kColSky, detail.c_str());
    }
    const bool err = r.state == radio::State::Error;
    std::string text = err ? r.error : r.state == radio::State::Off ? "RADIO OFF" : r.title;
    text = Ellipsize(g_fontRegular, fs, maxW - dw - p.S(10.0f), text);
    p.dl->AddText(g_fontRegular, fs, ImVec2(p.x0, y), err ? kColGold : kColTitleWhite, text.c_str());
}

void RenderRadio(const radio::Status& r, const Config& cfg, float uiScale) {
    Panel p{};
    if (!BeginPanel("##ViceDriveRadio", "VICEDRIVE", "// CAR RADIO", kRadioW, kRadioBody, kFooterH, uiScale, cfg.opacity, p)) {
        EndPanel(p, nullptr);
        return;
    }
    ImDrawList* dl = p.dl;
    const RadioBadge b = Badge(r);
    Pill(p, p.x1, p.pos.y + p.S(13.0f), b.text, b.col, b.fill);
    const float innerW = p.x1 - p.x0;
    StationLine(p, r, p.bodyTop + p.S(7.0f), innerW);
    TitleLine(p, r, p.bodyTop + p.S(29.0f), innerW);

    // Spectrum.
    const float sTop = p.bodyTop + p.S(50.0f);
    const float sH = p.S(38.0f);
    const float gap = p.S(3.0f);
    const float bw = (innerW - gap * (kBands - 1)) / kBands;
    for (size_t i = 0; i < kBands; ++i) {
        const float x = p.x0 + static_cast<float>(i) * (bw + gap);
        dl->AddRectFilled(ImVec2(x, sTop), ImVec2(x + bw, sTop + sH), IM_COL32(20, 14, 38, 200), p.S(1.0f));
        const float v = std::clamp(r.bands[i], 0.0f, 1.0f);
        if (v > 0.01f) {
            const float top = sTop + sH * (1.0f - v);
            dl->AddRectFilledMultiColor(ImVec2(x, top), ImVec2(x + bw, sTop + sH), Lerp(kColSky, kColMagenta, v),
                                        Lerp(kColSky, kColMagenta, v), kColSky, kColSky);
        }
    }

    // Volume slider.
    const float vy = p.bodyTop + p.S(100.0f);
    const float fs = p.S(12.5f);
    dl->AddText(g_fontRegular, fs, ImVec2(p.x0, vy - p.S(7.0f)), kColLavender, "VOL");
    char pct[8];
    std::snprintf(pct, sizeof(pct), "%3d%%", static_cast<int>(std::lround(r.volume * 100.0f)));
    const float pw = TextSize(g_fontRegular, fs, "100%").x;
    dl->AddText(g_fontRegular, fs, ImVec2(p.x1 - pw, vy - p.S(7.0f)), r.muted ? kColMagenta : kColTitleWhite, pct);
    const float tx0 = p.x0 + p.S(34.0f);
    const float tx1 = p.x1 - pw - p.S(12.0f);
    dl->AddRectFilled(ImVec2(tx0, vy - p.S(3.0f)), ImVec2(tx1, vy + p.S(3.0f)), kColTrack, p.S(3.0f));
    const float kx = tx0 + (tx1 - tx0) * std::clamp(r.volume, 0.0f, 1.0f);
    dl->AddRectFilled(ImVec2(tx0, vy - p.S(3.0f)), ImVec2(kx, vy + p.S(3.0f)), r.muted ? IM_COL32(41, 194, 255, 80) : kColSky, p.S(3.0f));
    dl->AddCircleFilled(ImVec2(kx, vy), p.S(6.0f), r.muted ? kColLavender : kColTitleWhite, 16);
    dl->AddCircle(ImVec2(kx, vy), p.S(6.0f), kColSky, 16, p.S(1.2f));

    EndPanel(p, r.isSpotify ? "[ ] TRACK  SHIFT+[ ] STATION  ' POWER  F8 CLOSE"
                            : "[ ] STATION  , . VOL  \\ MUTE  ' POWER  F8 CLOSE");
}

void RenderBanner(const radio::Status& r, const Config& cfg, float uiScale) {
    Panel p{};
    if (!BeginPanel("##ViceDriveNowPlaying", "NOW PLAYING", "// VICEDRIVE RADIO", kRadioW, 48.0f, 0.0f, uiScale, cfg.opacity, p)) {
        EndPanel(p, nullptr);
        return;
    }
    const RadioBadge b = Badge(r);
    Pill(p, p.x1, p.pos.y + p.S(13.0f), b.text, b.col, b.fill);
    StationLine(p, r, p.bodyTop + p.S(6.0f), p.x1 - p.x0);
    TitleLine(p, r, p.bodyTop + p.S(27.0f), p.x1 - p.x0);
    EndPanel(p, nullptr);
}

} // namespace

void InitOverlayStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 3.0f;
    style.WindowBorderSize = 0.0f;
}

void LoadOverlayFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    std::error_code ec;
    constexpr char kRegular[] = "C:\\Windows\\Fonts\\consola.ttf";
    constexpr char kBold[] = "C:\\Windows\\Fonts\\consolab.ttf";
    const bool hasReg = std::filesystem::exists(kRegular, ec);
    const bool hasBold = std::filesystem::exists(kBold, ec);
    g_fontRegular = hasReg ? io.Fonts->AddFontFromFileTTF(kRegular, kFontRegularSize) : nullptr;
    if (!g_fontRegular) {
        g_fontRegular = io.Fonts->AddFontDefault();
    }
    const char* boldPath = hasBold ? kBold : hasReg ? kRegular : nullptr;
    g_fontBold = boldPath ? io.Fonts->AddFontFromFileTTF(boldPath, kFontBoldSize) : nullptr;
    g_fontBig = boldPath ? io.Fonts->AddFontFromFileTTF(boldPath, kFontBigSize) : nullptr;
    if (!g_fontBold) {
        g_fontBold = g_fontRegular;
    }
    if (!g_fontBig) {
        g_fontBig = g_fontBold;
    }
    io.FontDefault = g_fontRegular;
}

void ShutdownOverlay() {
    g_fontRegular = g_fontBold = g_fontBig = nullptr;
}

void RenderOverlay(const DashView& dash, const radio::Status& radio, bool radioOpen, const Config& config,
                   uint32_t backbufferWidth, uint32_t backbufferHeight) {
    if (backbufferWidth == 0 || backbufferHeight == 0) {
        return;
    }
    const float uiScale = std::max(1.0f, static_cast<float>(backbufferHeight) / 1080.0f);
    ImGui::GetStyle().FontScaleMain = uiScale;
    const float margin = 18.0f * uiScale;
    const float bottom = static_cast<float>(backbufferHeight) - margin;
    float x = margin;
    if (config.showDash) {
        ImGui::SetNextWindowPos(ImVec2(x, bottom), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
        RenderDash(dash, radio, config, uiScale);
        x += (kDashW + 12.0f) * uiScale;
    }
    const bool bannerDue = radio.state != radio::State::Off && radio.changeTick != 0 &&
                           GetTickCount64() - radio.changeTick < kBannerMs;
    if (radioOpen || bannerDue) {
        ImGui::SetNextWindowPos(ImVec2(x, bottom), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
        radioOpen ? RenderRadio(radio, config, uiScale) : RenderBanner(radio, config, uiScale);
    }
}

} // namespace vd
