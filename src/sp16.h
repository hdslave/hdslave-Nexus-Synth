// The SP-16 edition's page (org.sixteen.screen, 780 x 285): the MPC page's look and its seven tabs, laid out for a
// touch screen and six encoders. Built only with NEXUS_SP16. Everything here runs on the host's main thread; it reads
// the parameter values and the engine's telemetry, and leaves editing to sp16_clap.h.
//
//   0..43    the wordmark, and the seven tabs (MODEL VOICE ENV LFO CYCLE MOD ASSIGN)
//   44..81   the tab's banks (each one a remote-controls page: the six encoders), the model and the eight voices
//   82..183  the tab's picture: the models, the output, voices and filter, envelopes, LFOs, cycle and random, a matrix
//   184..284 six cards, one above each encoder: the bank's controls, each dragged or tapped
//
// The canvas is painted by regions. A region is repainted only when what it would draw differs from what it drew
// (sp16_canvas.h hashes the drawing), so render() reports exactly the regions whose pixels change, and stale() says
// whether a redraw is due at all.
#pragma once

#include "engine.h"
#include "params.h"
#include "ui/sp16_canvas.h"
#include "ui/wordmark.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace nexus::sp16
{
constexpr int width = 780, height = 285;
constexpr uint32_t none = 0xffffffffu; // CLAP_INVALID_ID

// The MPC page's inks: chrome over black vinyl, acid yellow, violet and rose.
namespace ink
{
constexpr Ink bg = 0xff09070f, field = 0xff100c1d, card = 0xff191524, selected = 0xff292537;
constexpr Ink rule = 0xff51485e, grid = 0xff332a43, faint = 0xff20172f;
constexpr Ink muted = 0xffb4a9c6, soft = 0xffe2dceb, paper = 0xfffaf7ff;
constexpr Ink acid = 0xffd5ff28, lilac = 0xffb79aff, pink = 0xffff67c9, gold = 0xffffc46b, orange = 0xffff965d, ice = 0xffdeddfc;
constexpr Ink deep = 0xff77703c, metal = 0xff42374e, chrome = 0xff9e89ae;
} // namespace ink

enum Group : int { gModel, gVoice, gEnv, gLfo, gCycle, gMod, gAssign, groupCount };
static_assert (groupCount == pageNameCount, "the MPC page's tabs");
constexpr Ink groupInk[groupCount] = { ink::acid, ink::lilac, ink::pink, ink::acid, ink::gold, ink::orange, ink::ice };

// The banks: what the six encoders turn, a remote-controls page each (slots 7 and 8 stay empty). Together they hold
// every parameter; the four MOD amount banks also hold their source's two main controls.
struct Bank
{
    int group;
    const char* tab;   // on the page
    const char* title; // the remote-controls page's name
    uint32_t ids[6];
};
namespace detail
{
using namespace ParamId;
constexpr uint32_t r (int s, int t) { return route (s, t); }
constexpr uint32_t a (int s, int t) { return assign (s, t); }
} // namespace detail
inline constexpr Bank banks[] = {
    // clang-format off
    { gModel, "MODEL", "MODEL", { ParamId::model, ParamId::frequency, ParamId::harmonics, ParamId::timbre, ParamId::morph, ParamId::auxMix } },
    { gModel, "LPG", "LPG", { ParamId::timbreAtt, ParamId::fmAtt, ParamId::morphAtt, ParamId::ampMode, ParamId::lpgColor, ParamId::lpgDecay } },
    { gVoice, "VOICE", "VOICE", { ParamId::voiceMode, ParamId::notes, ParamId::unison, ParamId::detune, ParamId::spread, ParamId::glide } },
    { gVoice, "PLAY", "PLAY", { ParamId::bendRange, ParamId::velCurve, ParamId::atCurve, ParamId::velTimbre, ParamId::pan, none } },
    { gVoice, "FILTER", "FILTER", { ParamId::filterMode, ParamId::cutoff, ParamId::resonance, none, none, none } },
    { gEnv, "ENV 1", "ENV 1", { ParamId::env1Attack, ParamId::env1Decay, ParamId::env1Sustain, ParamId::env1Release, ParamId::env1Retrig, ParamId::volume } },
    { gEnv, "ENV 2", "ENV 2", { ParamId::env2Attack, ParamId::env2Decay, ParamId::env2Sustain, ParamId::env2Release, ParamId::env2Retrig, ParamId::trigRate } },
    { gLfo, "LFO 1", "LFO 1", { ParamId::lfo1Shape, ParamId::lfo1Rate, ParamId::lfo1Sync, ParamId::lfo1Div, ParamId::lfo1Phase, ParamId::lfo1Retrig } },
    { gLfo, "LFO 2", "LFO 2", { ParamId::lfo2Shape, ParamId::lfo2Rate, ParamId::lfo2Sync, ParamId::lfo2Div, ParamId::lfo2Phase, ParamId::lfo2Retrig } },
    { gLfo, "PER VOICE", "LFO PER VOICE", { ParamId::lfo1PerVoice, ParamId::lfo2PerVoice, none, none, none, none } },
    { gCycle, "CYCLE", "CYCLE", { ParamId::cycRise, ParamId::cycFall, ParamId::cycShape, ParamId::cycBipolar, ParamId::cycRetrig, none } },
    { gCycle, "RANDOM", "RANDOM", { ParamId::rndMode, ParamId::rndRate, ParamId::rndSync, ParamId::rndDiv, ParamId::rndSlew, ParamId::rndRetrig } },
    { gMod, "LFO 1", "MOD LFO 1", { detail::r (0, 0), detail::r (0, 1), detail::r (0, 2), detail::r (0, 3), ParamId::lfo1Rate, ParamId::lfo1Shape } },
    { gMod, "ENV 2", "MOD ENV 2", { detail::r (1, 0), detail::r (1, 1), detail::r (1, 2), detail::r (1, 3), ParamId::env2Attack, ParamId::env2Decay } },
    { gMod, "CYCLE", "MOD CYCLE", { detail::r (2, 0), detail::r (2, 1), detail::r (2, 2), detail::r (2, 3), ParamId::cycRise, ParamId::cycFall } },
    { gMod, "RANDOM", "MOD RANDOM", { detail::r (3, 0), detail::r (3, 1), detail::r (3, 2), detail::r (3, 3), ParamId::rndRate, ParamId::rndMode } },
    { gMod, "LFO 1 ON", "MOD LFO 1 ON", { detail::r (0, 0) + 1, detail::r (0, 1) + 1, detail::r (0, 2) + 1, detail::r (0, 3) + 1, none, none } },
    { gMod, "ENV 2 ON", "MOD ENV 2 ON", { detail::r (1, 0) + 1, detail::r (1, 1) + 1, detail::r (1, 2) + 1, detail::r (1, 3) + 1, none, none } },
    { gMod, "CYCLE ON", "MOD CYCLE ON", { detail::r (2, 0) + 1, detail::r (2, 1) + 1, detail::r (2, 2) + 1, detail::r (2, 3) + 1, none, none } },
    { gMod, "RND ON", "MOD RANDOM ON", { detail::r (3, 0) + 1, detail::r (3, 1) + 1, detail::r (3, 2) + 1, detail::r (3, 3) + 1, none, none } },
    { gAssign, "SRC 1", "ASSIGN SRC 1", { ParamId::assignSource0 + 0, detail::a (0, 0), detail::a (0, 1), detail::a (0, 2), detail::a (0, 3), none } },
    { gAssign, "SRC 2", "ASSIGN SRC 2", { ParamId::assignSource0 + 1, detail::a (1, 0), detail::a (1, 1), detail::a (1, 2), detail::a (1, 3), none } },
    { gAssign, "SRC 3", "ASSIGN SRC 3", { ParamId::assignSource0 + 2, detail::a (2, 0), detail::a (2, 1), detail::a (2, 2), detail::a (2, 3), none } },
    { gAssign, "SRC 4", "ASSIGN SRC 4", { ParamId::assignSource0 + 3, detail::a (3, 0), detail::a (3, 1), detail::a (3, 2), detail::a (3, 3), none } },
    { gAssign, "DEST", "ASSIGN DESTS", { ParamId::assignTarget0 + 0, ParamId::assignTarget0 + 1, ParamId::assignTarget0 + 2, ParamId::assignTarget0 + 3, none, none } },
    { gAssign, "SRC 1 ON", "ASSIGN SRC 1 ON", { detail::a (0, 0) + 1, detail::a (0, 1) + 1, detail::a (0, 2) + 1, detail::a (0, 3) + 1, none, none } },
    { gAssign, "SRC 2 ON", "ASSIGN SRC 2 ON", { detail::a (1, 0) + 1, detail::a (1, 1) + 1, detail::a (1, 2) + 1, detail::a (1, 3) + 1, none, none } },
    { gAssign, "SRC 3 ON", "ASSIGN SRC 3 ON", { detail::a (2, 0) + 1, detail::a (2, 1) + 1, detail::a (2, 2) + 1, detail::a (2, 3) + 1, none, none } },
    { gAssign, "SRC 4 ON", "ASSIGN SRC 4 ON", { detail::a (3, 0) + 1, detail::a (3, 1) + 1, detail::a (3, 2) + 1, detail::a (3, 3) + 1, none, none } },
    // clang-format on
};
constexpr int bankCount = (int) (sizeof (banks) / sizeof (banks[0]));
// A remote-controls page id a bank: stable, and never 0 (so a zeroed page id means "none").
constexpr uint32_t pageIdOf (int bank) { return 0x4e580100u + (uint32_t) bank; }

constexpr int firstBank (int group)
{
    for (int b = 0; b < bankCount; ++b)
        if (banks[b].group == group) return b;
    return 0;
}
constexpr int banksIn (int group)
{
    int n = 0;
    for (const auto& b : banks) n += b.group == group;
    return n;
}

// --- Layout ---------------------------------------------------------------------------------------------------------
struct Rect
{
    int x, y, w, h;
    constexpr bool contains (int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
constexpr int tabX = 180, tabW = 83, tabStep = 85, tabY = 6, tabH = 32;
constexpr int bankX = 4, bankRowW = 596, bankY = 48, bankH = 30, bankGap = 3;
constexpr int picX = 4, picY = 84, picW = 772, picH = 98;
constexpr int cardY = 186, cardH = 97, cardStep = 130, cardInset = 3, cardW = 124;
// The regions, painted and reported one by one; together they tile the canvas.
enum Region : int { rWordmark, rTabs, rBanks, rModel, rPicture, rCard0, regionCount = rCard0 + 6 };
constexpr Rect regionRect (int r)
{
    switch (r)
    {
        case rWordmark: return { 0, 0, 176, 44 };
        case rTabs: return { 176, 0, width - 176, 44 };
        case rBanks: return { 0, 44, 604, 38 };
        case rModel: return { 604, 44, width - 604, 38 };
        case rPicture: return { 0, 82, width, 102 };
        default: return { cardStep * (r - rCard0), 184, cardStep, height - 184 };
    }
}
constexpr Rect bankTab (int i, int n)
{
    const int w = (bankRowW - (n - 1) * bankGap) / n;
    return { bankX + i * (w + bankGap), bankY, w, bankH };
}
constexpr Rect cardRect (int slot) { return { cardStep * slot + cardInset, cardY, cardW, cardH }; }
constexpr Rect modelTile (int m) { return { picX + (m % 8) * 97, picY + (m / 8) * 34, 93, 30 }; }
// Two pictures side by side (VOICE, ENV, LFO, CYCLE).
constexpr Rect halfRect (int side) { return side == 0 ? Rect { picX, picY, 383, picH } : Rect { picX + 389, picY, 383, picH }; }
// The matrices (MOD, ASSIGN): a column of row names, a row of column names, four by four cells.
constexpr int matrixLabelW = 110, matrixColX = 118, matrixColStep = 165, matrixColW = 161, matrixHeadH = 18, matrixRowY = 104, matrixRowStep = 20,
              matrixRowH = 18;
constexpr Rect matrixCell (int row, int col) { return { matrixColX + col * matrixColStep, matrixRowY + row * matrixRowStep, matrixColW, matrixRowH }; }
constexpr Rect matrixRowLabel (int row) { return { picX, matrixRowY + row * matrixRowStep, matrixLabelW, matrixRowH }; }
constexpr Rect matrixColLabel (int col) { return { matrixColX + col * matrixColStep, picY, matrixColW, matrixHeadH }; }

// What a touch lands on.
struct Hit
{
    enum Kind { nothing, groupTab, bankTab, card, modelTile, cell, rowLabel, colLabel, picture } kind = nothing;
    int index = 0;      // the tab, bank, card slot, model, cell (4 row + column), row or column
    uint32_t id = none; // the parameter it edits, if any (a cell: its amount; its switch is the next id)
};

// The engine's telemetry as last sampled, for the pictures.
struct Snapshot
{
    static constexpr int scopeSamples = 512, trailLength = 190;
    uint32_t sounding = 0, gated = 0;
    int keys[maxVoices] {};
    float levels[maxVoices] {};
    float lfo[2] {}, cycle = 0, random = 0, env1 = 0, env2 = 0, cutoff = 1, wheel = 0, pressure = 0;
    float scope[scopeSamples] {}, scopeGain = 0.05f;
    float trail[trailLength] {};
};

class Panel
{
public:
    Panel (const std::atomic<float>* values, const Telemetry& telemetry) : live (values), tel (telemetry)
    {
        for (int g = 0; g < groupCount; ++g) chosen[g] = firstBank (g);
        for (auto& k : snap.keys) k = -1;
    }

    int group = gModel;
    int chosen[groupCount] {};
    int dragSlot = -1, dragCell = -1, dragLabel = -1; // what a finger holds, drawn lit
    int bank() const { return chosen[group]; }
    const Bank& bankNow() const { return banks[bank()]; }
    void selectGroup (int g) { group = std::clamp (g, 0, groupCount - 1); }
    void selectBank (int b)
    {
        b = std::clamp (b, 0, bankCount - 1);
        group = banks[b].group, chosen[group] = b;
    }
    // A new canvas: everything is painted at the next render.
    void invalidate() { for (auto& h : drawn) h = 0; }

    // The telemetry now: the timer calls it while the page is open (the scope, the random trail and the live marks).
    void sample()
    {
        snap.sounding = tel.sounding.load (std::memory_order_relaxed);
        snap.gated = tel.gated.load (std::memory_order_relaxed);
        for (int i = 0; i < maxVoices; ++i)
            snap.keys[i] = tel.keys[i].load (std::memory_order_relaxed), snap.levels[i] = tel.levels[i].load (std::memory_order_relaxed);
        snap.lfo[0] = tel.lfo[0].load (std::memory_order_relaxed), snap.lfo[1] = tel.lfo[1].load (std::memory_order_relaxed);
        snap.cycle = tel.cycle.load (std::memory_order_relaxed), snap.random = tel.random.load (std::memory_order_relaxed);
        snap.env1 = tel.env1.load (std::memory_order_relaxed), snap.env2 = tel.env2.load (std::memory_order_relaxed);
        snap.cutoff = tel.cutoff.load (std::memory_order_relaxed);
        snap.wheel = tel.wheel.load (std::memory_order_relaxed), snap.pressure = tel.pressure.load (std::memory_order_relaxed);
        if (snap.sounding == 0) return; // silent: the pictures hold still
        std::memmove (snap.trail, snap.trail + 1, sizeof (snap.trail) - sizeof (snap.trail[0]));
        snap.trail[Snapshot::trailLength - 1] = snap.random;
        // The scope: the newest samples from a rising zero crossing.
        const uint32_t end = tel.scopeAt.load (std::memory_order_acquire);
        constexpr int span = 1024;
        static_assert (span <= Telemetry::scopeSize, "the scope ring");
        float x[span];
        for (int i = 0; i < span; ++i)
            x[i] = tel.scope[(end - (uint32_t) span + (uint32_t) i) % Telemetry::scopeSize].load (std::memory_order_relaxed);
        int start = 0;
        for (int i = 1; i < span - Snapshot::scopeSamples; ++i)
            if (x[i - 1] <= 0.0f && x[i] > 0.0f) { start = i; break; }
        float peak = 1e-4f;
        for (int i = 0; i < Snapshot::scopeSamples; ++i)
            snap.scope[i] = x[start + i], peak = std::max (peak, std::fabs (x[start + i]));
        snap.scopeGain = std::max (peak, snap.scopeGain * 0.9f);
    }

    // Whether any region would paint other pixels than it shows.
    bool stale()
    {
        capture();
        for (int r = 0; r < regionCount; ++r)
            if (hashOf (r) != drawn[r]) return true;
        return false;
    }

    // Paints the regions that change (all of them when full) into pixels (width x height, rows stride apart) and lists
    // them in rects; more than maxRects: one rectangle around them all. Returns how many rectangles.
    uint32_t render (Ink* pixels, int stride, bool full, Rect* rects, uint32_t maxRects)
    {
        if (maxRects == 0) return 0;
        capture();
        Canvas c (pixels, width, height, stride);
        uint32_t n = 0;
        Rect all { width, height, 0, 0 }; // left, top, right, bottom
        for (int r = 0; r < regionCount; ++r)
        {
            const uint64_t h = hashOf (r);
            if (! full && h == drawn[r]) continue;
            const Rect a = regionRect (r);
            c.setClip (a.x, a.y, a.w, a.h);
            draw (c, r);
            drawn[r] = h;
            if (n < maxRects) rects[n] = a;
            ++n;
            all = { std::min (all.x, a.x), std::min (all.y, a.y), std::max (all.w, a.x + a.w), std::max (all.h, a.y + a.h) };
        }
        if (full) return rects[0] = { 0, 0, width, height }, 1;
        if (n > maxRects) return rects[0] = { all.x, all.y, all.w - all.x, all.h - all.y }, 1;
        return n;
    }

    Hit hit (int x, int y) const
    {
        Hit h;
        if (y < 44)
        {
            if (x >= tabX && x < tabX + 7 * tabStep) h.kind = Hit::groupTab, h.index = std::min ((x - tabX) / tabStep, groupCount - 1);
            return h;
        }
        if (y < 82)
        {
            const int n = banksIn (group);
            if (x >= bankX + bankRowW) return h;
            for (int i = 0; i < n; ++i)
                if (x < bankTab (i, n).x + bankTab (i, n).w + bankGap) return h.kind = Hit::bankTab, h.index = firstBank (group) + i, h;
            return h;
        }
        if (y >= 184)
        {
            const int slot = std::clamp (x / cardStep, 0, 5);
            const uint32_t id = bankNow().ids[slot];
            if (id != none) h.kind = Hit::card, h.index = slot, h.id = id;
            return h;
        }
        switch (group)
        {
            case gModel:
                if (bank() == firstBank (gModel))
                {
                    const int col = std::clamp ((x - picX) / 97, 0, 7), row = std::clamp ((y - picY) / 34, 0, 2);
                    h.kind = Hit::modelTile, h.index = row * 8 + col, h.id = ParamId::model;
                }
                return h;
            case gVoice: return h.kind = Hit::picture, h.index = x < picX + 386 ? firstBank (gVoice) : firstBank (gVoice) + 2, h;
            case gEnv: case gLfo: case gCycle: return h.kind = Hit::picture, h.index = firstBank (group) + (x < picX + 386 ? 0 : 1), h;
            default: break;
        }
        // The matrices.
        const bool mod = group == gMod;
        if (y < matrixRowY - 1)
        {
            if (x < matrixColX - 2) return h;
            const int col = std::clamp ((x - matrixColX) / matrixColStep, 0, 3);
            if (! mod) h.kind = Hit::colLabel, h.index = col, h.id = ParamId::assignTarget0 + (uint32_t) col;
            return h;
        }
        const int row = std::clamp ((y - matrixRowY + 1) / matrixRowStep, 0, 3);
        if (x < matrixColX - 2)
        {
            h.kind = Hit::rowLabel, h.index = row;
            if (! mod) h.id = ParamId::assignSource0 + (uint32_t) row;
            return h;
        }
        const int col = std::clamp ((x - matrixColX) / matrixColStep, 0, 3);
        h.kind = Hit::cell, h.index = row * 4 + col, h.id = mod ? ParamId::route (row, col) : ParamId::assign (row, col);
        return h;
    }

    // The value a parameter shows (as last captured).
    float val (uint32_t id) const { return v[id]; }
    int ival (uint32_t id) const { return (int) v[id]; }

private:
    const std::atomic<float>* live;
    const Telemetry& tel;
    Snapshot snap;
    float v[paramCount] {};
    uint64_t drawn[regionCount] {};

    void capture()
    {
        for (int i = 0; i < paramCount; ++i) v[i] = live[i].load (std::memory_order_relaxed);
    }
    uint64_t hashOf (int r)
    {
        Canvas c = Canvas::hasher (width, height);
        const Rect a = regionRect (r);
        c.setClip (a.x, a.y, a.w, a.h);
        c.note (r);
        draw (c, r);
        return c.hash | 1u; // never 0, the mark of a region not yet drawn
    }
    bool animated() const { return snap.sounding != 0; }

    void draw (Canvas& c, int r)
    {
        const Rect a = regionRect (r);
        c.box (a.x, a.y, a.w, a.h, ink::bg);
        switch (r)
        {
            case rWordmark: wordmark (c); break;
            case rTabs: tabs (c); break;
            case rBanks: bankRow (c); break;
            case rModel: modelBlock (c); break;
            case rPicture: picture (c); break;
            default: card (c, r - rCard0); break;
        }
    }

    // --- Header -------------------------------------------------------------------------------------------------------
    static void wordmark (Canvas& c)
    {
        if (! c.painting()) { c.note ('w', hdui::wordmark::width); return; }
        for (int y = 0; y < hdui::wordmark::height; ++y)
            for (int x = 0; x < hdui::wordmark::width; ++x)
                c.box (5 + x, 2 + y, 1, 1, hdui::wordmark::palette[hdui::wordmark::rows[y][x] - ' ']);
    }

    void tabs (Canvas& c) const
    {
        for (int g = 0; g < groupCount; ++g)
        {
            const int x = tabX + g * tabStep;
            const bool on = g == group;
            c.rounded (x, tabY, tabW, tabH, 6, on ? groupInk[g] : ink::card);
            if (! on) c.box (x + 8, tabY + tabH - 3, tabW - 16, 2, mixInk (groupInk[g], ink::card, 170));
            c.center (x, tabY + 11, tabW, pageNames[g], on ? ink::bg : ink::muted, Control);
        }
    }

    void bankRow (Canvas& c) const
    {
        const int n = banksIn (group), first = firstBank (group);
        const Ink accent = groupInk[group];
        for (int i = 0; i < n; ++i)
        {
            const Rect t = bankTab (i, n);
            const bool on = first + i == bank();
            c.rounded (t.x, t.y, t.w, t.h, 5, on ? ink::selected : ink::field);
            if (on) c.box (t.x + 6, t.y + t.h - 3, t.w - 12, 3, accent);
            c.center (t.x, t.y + 9, t.w, banks[first + i].tab, on ? ink::paper : ink::muted, Label);
        }
    }

    void modelBlock (Canvas& c) const
    {
        const int m = std::clamp (ival (ParamId::model), 0, modelCount - 1);
        char s[16];
        std::snprintf (s, sizeof (s), "%02d", m + 1);
        c.text (612, 57, s, ink::acid, Control);
        c.text (636, 57, modelChoices[m], ink::paper, Control);
        for (int i = 0; i < maxVoices; ++i)
        {
            const bool on = (snap.sounding >> i) & 1u, held = (snap.gated >> i) & 1u;
            c.box (744 + i * 4, 52, 3, 22, held ? ink::acid : (on ? ink::lilac : ink::grid));
        }
    }

    // --- The picture --------------------------------------------------------------------------------------------------
    void picture (Canvas& c) const
    {
        switch (group)
        {
            case gModel: bank() == firstBank (gModel) ? models (c) : scope (c); break;
            case gVoice: voices (c, halfRect (0), bank() != firstBank (gVoice) + 2), filterCurve (c, halfRect (1), bank() == firstBank (gVoice) + 2); break;
            case gEnv: envCurve (c, halfRect (0), 0), envCurve (c, halfRect (1), 1); break;
            case gLfo: lfoWave (c, halfRect (0), 0), lfoWave (c, halfRect (1), 1); break;
            case gCycle: cycleWave (c, halfRect (0)), randomTrace (c, halfRect (1)); break;
            default: matrix (c); break;
        }
    }

    void panel (Canvas& c, const Rect& r, const char* title, bool lit) const
    {
        const Ink accent = groupInk[group];
        c.rounded (r.x, r.y, r.w, r.h, 7, lit ? accent : ink::field);
        c.rounded (r.x + 1, r.y + 1, r.w - 2, r.h - 2, 6, ink::field);
        if (title) c.text (r.x + 10, r.y + 8, title, lit ? accent : ink::muted);
    }

    void models (Canvas& c) const
    {
        const int now = std::clamp (ival (ParamId::model), 0, modelCount - 1);
        for (int m = 0; m < modelCount; ++m)
        {
            const Rect t = modelTile (m);
            const bool on = m == now;
            c.rounded (t.x, t.y, t.w, t.h, 5, on ? ink::acid : ink::card);
            if (! on) c.box (t.x + 6, t.y + t.h - 3, 10, 2, m < 8 ? ink::acid : (m < 16 ? ink::lilac : ink::pink));
            c.center (t.x, t.y + 11, t.w, modelChoices[m], on ? ink::bg : ink::soft);
        }
    }

    void scope (Canvas& c) const
    {
        const Rect r { picX, picY, picW, picH };
        panel (c, r, "OUTPUT", false);
        const int m = std::clamp (ival (ParamId::model), 0, modelCount - 1);
        char s[48];
        std::snprintf (s, sizeof (s), "%s  /  %s", modelChoices[m], ampChoices[std::clamp (ival (ParamId::ampMode), 0, 3)]);
        c.right (r.x + r.w - 10, r.y + 8, s, ink::muted);
        const int top = r.y + 24, high = r.h - 30, mid = top + high / 2;
        for (int x = r.x + 10; x < r.x + r.w - 10; x += 6) c.box (x, mid, 2, 1, ink::rule);
        if (! animated()) return;
        const float scale = (float) (high / 2 - 1) / std::max (snap.scopeGain, 0.02f);
        const int cols = r.w - 20;
        int last = mid;
        for (int i = 0; i < cols; ++i)
        {
            const int k = i * Snapshot::scopeSamples / cols;
            const int py = std::clamp (mid - (int) std::lround (snap.scope[k] * scale), top, top + high - 1);
            if (i) c.line ((float) (r.x + 10 + i - 1), (float) last, (float) (r.x + 10 + i), (float) py, 1.5f, ink::acid);
            last = py;
        }
    }

    void voices (Canvas& c, const Rect& r, bool lit) const
    {
        panel (c, r, "VOICES", lit);
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int by = r.y + 26, bh = r.h - 34;
        int shown = 0;
        for (int i = 0; i < maxVoices; ++i)
        {
            const bool on = (snap.sounding >> i) & 1u, g = (snap.gated >> i) & 1u;
            const int bx = r.x + 12 + i * 14;
            c.box (bx, by, 10, bh, ink::grid);
            if (on)
            {
                const float level = std::sqrt (std::clamp (snap.levels[i] / 0.4f, 0.0f, 1.0f));
                const int fill = std::max (1, (int) std::lround (level * (float) bh));
                c.box (bx, by + bh - fill, 10, fill, g ? ink::acid : ink::deep);
            }
            const int key = snap.keys[i];
            if (! g || key < 0) continue;
            bool dup = false;
            for (int j = 0; j < i; ++j) dup |= ((snap.gated >> j) & 1u) && snap.keys[j] == key;
            if (dup || shown >= 12) continue;
            char s[8];
            std::snprintf (s, sizeof (s), "%s%d", names[std::clamp (key, 0, 127) % 12], std::clamp (key, 0, 127) / 12 - 2);
            c.text (r.x + 134 + (shown % 4) * 60, by + 4 + (shown / 4) * 20, s, ink::soft, Control);
            ++shown;
        }
        if (shown == 0) c.text (r.x + 134, by + 4, "-", ink::muted, Control);
    }

    void filterCurve (Canvas& c, const Rect& r, bool lit) const
    {
        panel (c, r, "FILTER", lit);
        const int mode = std::clamp (ival (ParamId::filterMode), 0, 2);
        c.right (r.x + r.w - 10, r.y + 8, filterChoices[mode], ink::muted);
        const int x0 = r.x + 10, w = r.w - 20, top = r.y + 24, high = r.h - 30;
        auto dbToY = [&] (float db) { return (float) top + (18.0f - std::clamp (db, -30.0f, 18.0f)) / 48.0f * (float) (high - 1); };
        c.box (x0, (int) dbToY (0.0f), w, 1, ink::grid);
        if (c.painting())
        {
            const float fc = cutoffHz (val (ParamId::cutoff)), q = resonanceQ (val (ParamId::resonance));
            float last = 0.0f;
            for (int i = 0; i < w; i += 2)
            {
                const float hz = 20.0f * std::pow (1000.0f, (float) i / (float) (w - 1));
                const float u = hz / fc;
                const float d = std::sqrt ((1.0f - u * u) * (1.0f - u * u) + (u / q) * (u / q));
                const float g = mode == 0 ? 1.0f / d : (mode == 1 ? (u / q) / d : u * u / d);
                const float py = dbToY (20.0f * std::log10 (std::max (g, 1e-4f)));
                if (i) c.line ((float) (x0 + i - 2), last, (float) (x0 + i), py, 2.0f, ink::lilac);
                last = py;
            }
        }
        else
            c.note ('f', mode, val (ParamId::cutoff), val (ParamId::resonance));
        if (animated())
        {
            const int cx = x0 + (int) std::lround (std::clamp (snap.cutoff, 0.0f, 1.0f) * (float) (w - 1));
            c.box (cx, top, 1, high, mixInk (ink::lilac, ink::paper, 128));
        }
    }

    void envCurve (Canvas& c, const Rect& r, int which) const
    {
        using namespace ParamId;
        const uint32_t o = which == 0 ? env1Attack : env2Attack;
        panel (c, r, which == 0 ? "ENV 1  AMP" : "ENV 2  MOD", bank() == firstBank (gEnv) + which);
        const Ink col = which == 0 ? ink::acid : ink::pink;
        const float a = val (o), d = val (o + 1), s = val (o + 2), rel = val (o + 3);
        const int x0 = r.x + 12, top = r.y + 24, high = r.h - 32, base = top + high;
        auto yOf = [&] (float level) { return (float) base - std::clamp (level, 0.0f, 1.0f) * (float) high; };
        if (c.painting())
        {
            const float room = (float) (r.w - 80);
            const float total = std::max (a + d + rel, 0.05f);
            const float scale = std::min (room / total, room / 1.2f);
            const int wa = std::max (1, (int) std::lround (a * scale)), wd = std::max (1, (int) std::lround (d * scale)),
                      wr = std::max (1, (int) std::lround (rel * scale)), ws = 50;
            float px = (float) x0, py = (float) base;
            auto to = [&] (float nx, float ny) { c.line (px, py, nx, ny, 2.0f, col); px = nx, py = ny; };
            for (int i = 1; i <= wa; i += 2)
                to ((float) (x0 + i), yOf (std::min (1.0f, 1.5f * (1.0f - std::pow (1.0f / 3.0f, (float) i / (float) wa)))));
            to ((float) (x0 + wa), yOf (1.0f));
            const float dx = px;
            for (int i = 1; i <= wd; i += 2) to (dx + (float) i, yOf (s + (1.0f - s) * std::exp (-3.0f * (float) i / (float) wd)));
            to (dx + (float) wd, yOf (s + (1.0f - s) * std::exp (-3.0f)));
            to (px + (float) ws, yOf (s));
            const float rx = px;
            for (int i = 1; i <= wr; i += 2) to (rx + (float) i, yOf (s * std::exp (-3.0f * (float) i / (float) wr)));
        }
        else
            c.note ('e', which, a, d, s, rel);
        const float now = which == 0 ? snap.env1 : snap.env2;
        if (animated() && now > 0.0f)
        {
            const int ny = (int) std::lround (yOf (now));
            c.box (r.x + 6, ny, r.w - 12, 1, mixInk (col, ink::field, 150));
            c.disc ((float) (r.x + r.w - 14), (float) ny, 3.5f, ink::paper);
        }
    }

    void lfoWave (Canvas& c, const Rect& r, int which) const
    {
        using namespace ParamId;
        const uint32_t o = which == 0 ? lfo1Shape : lfo2Shape;
        panel (c, r, which == 0 ? "LFO 1" : "LFO 2", bank() == firstBank (gLfo) + which);
        const Ink col = which == 0 ? ink::acid : ink::pink;
        char rate[32];
        if (val (o + 2) >= 0.5f) std::snprintf (rate, sizeof (rate), "%s", divChoices[std::clamp (ival (o + 3), 0, 10)]);
        else formatParam (paramTable[o + 1], val (o + 1), rate, sizeof (rate));
        char head[48];
        std::snprintf (head, sizeof (head), "%s%s", val (o + 5) >= 0.5f ? "PER VOICE  " : "", rate);
        c.right (r.x + r.w - 10, r.y + 8, head, ink::muted);
        const int s = std::clamp (ival (o), 0, 5), x0 = r.x + 12, w = r.w - 24, top = r.y + 26, high = r.h - 34, mid = top + high / 2;
        c.box (x0, mid, w, 1, ink::grid);
        if (c.painting())
        {
            LfoState shape;
            static const float rnd[] = { 0.55f, -0.35f, 0.85f, -0.75f, 0.15f };
            float last = 0.0f;
            for (int i = 0; i < w; i += 2)
            {
                const float t = (float) i / (float) (w - 1);
                float y;
                if (s == LfoShape::random) y = rnd[std::min (4, (int) (t * 5.0f))];
                else if (s == LfoShape::smooth)
                {
                    const float u = t * 4.0f;
                    const int k = std::min (3, (int) u);
                    y = rnd[k] + (rnd[k + 1] - rnd[k]) * (u - (float) k);
                }
                else
                {
                    shape.phase = t;
                    y = shape.value (s, val (o + 6));
                }
                const float py = (float) mid - y * (float) (high / 2);
                if (i) c.line ((float) (x0 + i - 2), last, (float) (x0 + i), py, 2.0f, col);
                last = py;
            }
        }
        else
            c.note ('o', s, val (o + 6));
        if (animated())
        {
            const int py = mid - (int) std::lround (std::clamp (snap.lfo[which], -1.0f, 1.0f) * (float) (high / 2));
            c.box (r.x + 6, py, r.w - 12, 1, mixInk (col, ink::field, 160));
            c.disc ((float) (r.x + r.w - 14), (float) py, 3.5f, ink::paper);
        }
    }

    void cycleWave (Canvas& c, const Rect& r) const
    {
        using namespace ParamId;
        panel (c, r, "CYCLE", bank() == firstBank (gCycle));
        const float rise = cycleMs (val (cycRise)), fall = cycleMs (val (cycFall));
        char s[32];
        std::snprintf (s, sizeof (s), "%.2f Hz", 1000.0f / (rise + fall));
        c.right (r.x + r.w - 10, r.y + 8, s, ink::muted);
        const bool bipolar = val (cycBipolar) >= 0.5f;
        const int shape = std::clamp (ival (cycShape), 0, 2), x0 = r.x + 12, w = r.w - 24, top = r.y + 26, high = r.h - 34;
        if (bipolar) c.box (x0, top + high / 2, w, 1, ink::grid);
        if (c.painting())
        {
            const float split = rise / (rise + fall);
            float last = 0.0f;
            for (int i = 0; i < w; i += 2)
            {
                const float t = (float) i / (float) (w - 1);
                const bool falling = t >= split;
                const float p = falling ? (t - split) / std::max (1e-4f, 1.0f - split) : t / std::max (1e-4f, split);
                float u = falling ? 1.0f - p : p;
                if (shape == 1) u = falling ? (1.0f - p) * (1.0f - p) : p * p;
                if (shape == 2) u = falling ? 1.0f - p * p : 1.0f - (1.0f - p) * (1.0f - p);
                const float py = (float) (top + high - 1) - u * (float) (high - 1);
                if (i) c.line ((float) (x0 + i - 2), last, (float) (x0 + i), py, 2.0f, ink::gold);
                last = py;
            }
        }
        else
            c.note ('c', shape, rise, fall);
        if (animated())
        {
            const float u = bipolar ? (snap.cycle + 1.0f) * 0.5f : snap.cycle;
            const int py = top + high - 1 - (int) std::lround (std::clamp (u, 0.0f, 1.0f) * (float) (high - 1));
            c.box (r.x + 6, py, r.w - 12, 1, mixInk (ink::gold, ink::field, 160));
            c.disc ((float) (r.x + r.w - 14), (float) py, 3.5f, ink::paper);
        }
    }

    void randomTrace (Canvas& c, const Rect& r) const
    {
        using namespace ParamId;
        panel (c, r, "RANDOM", bank() == firstBank (gCycle) + 1);
        char s[48], rate[32];
        if (val (rndSync) >= 0.5f) std::snprintf (rate, sizeof (rate), "%s", divChoices[std::clamp (ival (rndDiv), 0, 10)]);
        else formatParam (paramTable[rndRate], val (rndRate), rate, sizeof (rate));
        std::snprintf (s, sizeof (s), "%s  %s", rndModeChoices[std::clamp (ival (rndMode), 0, 2)], rate);
        c.right (r.x + r.w - 10, r.y + 8, s, ink::muted);
        const int x0 = r.x + 12, w = r.w - 24, top = r.y + 26, high = r.h - 34, mid = top + high / 2;
        c.box (x0, mid, w, 1, ink::grid);
        constexpr int n = Snapshot::trailLength;
        int last = mid;
        for (int i = 0; i < n; ++i)
        {
            const int py = mid - (int) std::lround (std::clamp (snap.trail[i], -1.0f, 1.0f) * (float) (high / 2));
            const int x = x0 + i * (w - 1) / (n - 1);
            if (i) c.line ((float) (x0 + (i - 1) * (w - 1) / (n - 1)), (float) last, (float) x, (float) py, 2.0f, ink::acid);
            last = py;
        }
    }

    static const char* sourceShort (int s)
    {
        static const char* const n[] = { "OFF", "LFO 1", "LFO 2", "ENV 1", "ENV 2", "CYCLE", "RANDOM", "VELO", "AFTER", "WHEEL" };
        return n[std::clamp (s, 0, Source::count - 1)];
    }
    static const char* targetShort (int t)
    {
        static const char* const n[] = { "OFF", "PITCH", "HARM", "TIMBRE", "MORPH", "FM", "DECAY", "COLOR", "CUTOFF", "RESO",
                                         "VOLUME", "PAN", "AUX" };
        return n[std::clamp (t, 0, Target::count - 1)];
    }
    float routeSourceLevel (int s) const
    {
        switch (s)
        {
            case 0: return snap.lfo[0];
            case 1: return snap.env2;
            case 2: return snap.cycle;
            default: return snap.random;
        }
    }

    // MOD: the four sources by the four targets; ASSIGN: the four slots' sources by their four targets.
    void matrix (Canvas& c) const
    {
        const bool mod = group == gMod;
        const Ink accent = groupInk[group];
        const int b = bank() - firstBank (group); // MOD: 0..3 amounts, 4..7 switches; ASSIGN: 0..3 rows, 4 the targets, 5..8 switches
        const int litRow = mod ? b % 4 : (b < 4 ? b : (b > 4 ? b - 5 : -1));
        static const char* const routeCols[] = { "PITCH", "HARM", "TIMBRE", "MORPH" };
        for (int col = 0; col < 4; ++col)
        {
            const Rect t = matrixColLabel (col);
            const bool held = ! mod && dragLabel == 4 + col;
            if (! mod) c.rounded (t.x, t.y, t.w, t.h, 4, held ? ink::selected : (b == 4 ? mixInk (accent, ink::bg, 200) : ink::field));
            char s[32];
            if (mod) std::snprintf (s, sizeof (s), "%s", routeCols[col]);
            else std::snprintf (s, sizeof (s), "D%d  %s", col + 1, targetShort (ival (ParamId::assignTarget0 + (uint32_t) col)));
            c.center (t.x, t.y + 5, t.w, s, ink::muted);
        }
        for (int row = 0; row < 4; ++row)
        {
            const Rect l = matrixRowLabel (row);
            const bool lit = row == litRow, held = ! mod && dragLabel == row;
            c.rounded (l.x, l.y, l.w, l.h, 4, held ? ink::selected : (lit ? mixInk (accent, ink::bg, 200) : ink::field));
            char s[32];
            if (mod) std::snprintf (s, sizeof (s), "%s", routeSourceNames[row]);
            else std::snprintf (s, sizeof (s), "S%d  %s", row + 1, sourceShort (ival (ParamId::assignSource0 + (uint32_t) row)));
            c.text (l.x + 8, l.y + 5, s, lit ? accent : ink::soft);
            if (mod && animated())
            {
                const int w = (int) std::lround (std::clamp (std::fabs (routeSourceLevel (row)), 0.0f, 1.0f) * 30.0f);
                c.box (l.x + l.w - 36, l.y + 8, 30, 2, ink::grid);
                c.box (l.x + l.w - 36, l.y + 8, w, 2, accent);
            }
            for (int col = 0; col < 4; ++col)
            {
                const uint32_t id = mod ? ParamId::route (row, col) : ParamId::assign (row, col);
                const Rect t = matrixCell (row, col);
                const bool on = val (id + 1) >= 0.5f, held = dragCell == row * 4 + col;
                c.rounded (t.x, t.y, t.w, t.h, 4, held ? ink::selected : (lit ? ink::card : ink::field));
                const float amount = std::clamp (val (id), -1.0f, 1.0f);
                const int mid = t.x + 96, half = 56;
                c.box (t.x + 40, t.y + 8, 2 * half, 2, ink::grid);
                c.box (mid, t.y + 5, 1, 8, ink::rule);
                const int at = mid + (int) std::lround (amount * (float) half);
                c.box (std::min (mid, at), t.y + 7, std::abs (at - mid) + 1, 4, on ? accent : ink::rule);
                char s[16];
                formatParam (paramTable[id], amount, s, sizeof (s));
                c.text (t.x + 6, t.y + 5, on ? s : "OFF", on ? ink::paper : ink::rule);
            }
        }
    }

    // --- The cards ----------------------------------------------------------------------------------------------------
    void cardText (uint32_t id, char* title, size_t tn, char* sub, size_t sn) const
    {
        using namespace ParamId;
        const Param& p = paramTable[id];
        std::snprintf (title, tn, "%s", p.label);
        std::snprintf (sub, sn, "%s", p.name);
        static const char* const routeCols[] = { "PITCH", "HARM", "TIMBRE", "MORPH" };
        if (id >= route0 && id < assignSource0)
        {
            const int k = (int) (id - route0) / 2;
            std::snprintf (title, tn, "%s", routeCols[k % 4]);
            std::snprintf (sub, sn, "from %s", routeSourceNames[k / 4]);
        }
        else if (id >= assign0 && id < velTimbre)
        {
            const int k = (int) (id - assign0) / 2;
            std::snprintf (title, tn, "D%d %s", k % 4 + 1, targetShort (ival (assignTarget0 + (uint32_t) (k % 4))));
            std::snprintf (sub, sn, "from S%d %s", k / 4 + 1, sourceShort (ival (assignSource0 + (uint32_t) (k / 4))));
        }
        else if (bank() == firstBank (gModel))
        {
            const ModelRole& role = modelRoles[std::clamp (ival (model), 0, modelCount - 1)];
            switch (id)
            {
                case model: std::snprintf (sub, sn, "%d of %d", ival (model) + 1, modelCount); break;
                case frequency: std::snprintf (sub, sn, "Pitch"); break;
                case harmonics: std::snprintf (sub, sn, "%s", role.harmonics); break;
                case timbre: std::snprintf (sub, sn, "%s", role.timbre); break;
                case morph: std::snprintf (sub, sn, "%s", role.morph); break;
                case auxMix: std::snprintf (sub, sn, "Aux: %s", role.aux); break;
                default: break;
            }
        }
    }

    void card (Canvas& c, int slot) const
    {
        const Rect r = cardRect (slot);
        const uint32_t id = bankNow().ids[slot];
        const Ink accent = groupInk[group];
        if (id == none)
        {
            // An empty place: a plain outline.
            c.rounded (r.x, r.y, r.w, r.h, 8, ink::grid);
            c.rounded (r.x + 1, r.y + 1, r.w - 2, r.h - 2, 7, ink::bg);
            return;
        }
        const bool held = dragSlot == slot;
        c.rounded (r.x, r.y, r.w, r.h, 8, held ? accent : ink::card);
        if (held) c.rounded (r.x + 2, r.y + 2, r.w - 4, r.h - 4, 6, ink::selected);
        c.rounded (r.x + 7, r.y + 7, 22, 15, 4, accent);
        const char badge[] = { 'K', (char) ('1' + slot), 0 };
        c.center (r.x + 7, r.y + 10, 22, badge, ink::bg);
        char title[24], sub[40], value[40];
        cardText (id, title, sizeof (title), sub, sizeof (sub));
        c.text (r.x + 35, r.y + 10, title, ink::paper);
        c.text (r.x + 8, r.y + 31, sub, ink::muted);
        const Param& p = paramTable[id];
        const float v = std::clamp (val (id), p.min, p.max);
        formatParam (p, v, value, sizeof (value));
        if (p.unit == Unit::onOff)
        {
            const bool on = v >= 0.5f;
            c.text (r.x + 8, r.y + 70, value, on ? ink::paper : ink::muted, Control);
            const int sx = r.x + r.w - 52, sy = r.y + 64;
            c.rounded (sx, sy, 42, 22, 11, on ? accent : ink::grid);
            c.disc ((float) (on ? sx + 31 : sx + 11), (float) sy + 10.5f, 8.0f, on ? ink::bg : ink::muted);
        }
        else if (p.kind == Kind::choice)
        {
            c.text (r.x + 8, r.y + 54, value, ink::paper, Control);
            const int n = (int) (p.max - p.min) + 1, gap = n > 12 ? 1 : 2, room = r.w - 16;
            const int pw = std::max (2, (room - (n - 1) * gap) / n);
            const int at = (int) std::lround (v - p.min);
            for (int i = 0; i < n; ++i) c.box (r.x + 8 + i * (pw + gap), r.y + 80, pw, 6, i == at ? accent : ink::grid);
        }
        else
        {
            c.text (r.x + 8, r.y + 70, value, ink::paper, Control);
            const float unit = (v - p.min) / (p.max - p.min);
            const bool bipolar = p.min < 0.0f;
            constexpr float sweep = 2.35619449f; // 135 degrees each side of 12 o'clock
            const float cx = (float) (r.x + r.w - 30), cy = (float) (r.y + 64), at = -sweep + 2.0f * sweep * unit;
            c.arc (cx, cy, 19.0f, 4.0f, -sweep, sweep, ink::grid);
            c.arc (cx, cy, 19.0f, 4.0f, bipolar ? 0.0f : -sweep, at, accent);
            c.disc (cx, cy, 11.0f, ink::metal);
            c.line (cx, cy, cx + 9.0f * std::sin (at), cy - 9.0f * std::cos (at), 2.5f, ink::paper);
        }
    }
};
} // namespace nexus::sp16
