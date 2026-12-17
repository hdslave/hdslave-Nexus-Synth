// Drawing for the SP-16 page (780 x 285, physical pixels, 0xAARRGGBB). Every primitive stays inside the canvas's clip
// rectangle, so a region painted with its own clip never touches a pixel outside it. A canvas built without pixels only
// hashes what it would draw (the primitives and their arguments): the page compares those hashes to know, without
// painting, whether a region's pixels would change.
#pragma once

#include "sp16_font.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace nexus::sp16
{
using Ink = uint32_t;
enum Type { Label, Control, Value }; // 13, 16 and 22 px Barlow (its caps 9, 11 and 16 px high)
constexpr int capHeight[] = { 9, 11, 16 };

// a toward b by t / 256 (0..256), opaque.
inline Ink mixInk (Ink a, Ink b, unsigned t)
{
    t = std::min (t, 256u);
    auto ch = [&] (int s) {
        const int x = (int) ((a >> s) & 255u), y = (int) ((b >> s) & 255u);
        return (uint32_t) (x + (((y - x) * (int) t) >> 8)) << s;
    };
    return 0xff000000u | ch (16) | ch (8) | ch (0);
}

struct Clip { int x0, y0, x1, y1; };

struct Canvas
{
    Ink* px = nullptr; // null: hash only
    int w = 0, h = 0, stride = 0;
    Clip clip { 0, 0, 0, 0 };
    uint64_t hash = 0xcbf29ce484222325ull;

    Canvas (Ink* pixels, int width, int height, int rowStride) : px (pixels), w (width), h (height), stride (rowStride), clip { 0, 0, width, height } {}
    static Canvas hasher (int width, int height) { return Canvas (nullptr, width, height, width); }
    bool painting() const { return px != nullptr; }
    void setClip (int x, int y, int wide, int high) { clip = { std::max (0, x), std::max (0, y), std::min (w, x + wide), std::min (h, y + high) }; }

    void mixIn (const void* data, size_t n)
    {
        const auto* p = static_cast<const uint8_t*> (data);
        for (size_t i = 0; i < n; ++i) hash = (hash ^ p[i]) * 0x100000001b3ull;
    }
    template <typename... T> void note (T... values) { (mixIn (&values, sizeof (values)), ...); }

    void blend (int x, int y, Ink c, unsigned weight)
    {
        if (x < clip.x0 || y < clip.y0 || x >= clip.x1 || y >= clip.y1) return;
        Ink& d = px[y * stride + x];
        d = weight >= 256 ? c : mixInk (d, c, weight);
    }

    void box (int x, int y, int wide, int high, Ink c)
    {
        if (! painting()) { note ('b', x, y, wide, high, c); return; }
        const int left = std::max (clip.x0, x), right = std::min (clip.x1, x + wide);
        if (right <= left) return;
        for (int row = std::max (clip.y0, y); row < std::min (clip.y1, y + high); ++row)
            std::fill (px + row * stride + left, px + row * stride + right, c);
    }

    void frame (int x, int y, int wide, int high, Ink c)
    {
        box (x, y, wide, 1, c), box (x, y + high - 1, wide, 1, c);
        box (x, y + 1, 1, high - 2, c), box (x + wide - 1, y + 1, 1, high - 2, c);
    }

    // A box with rounded corners, antialiased.
    void rounded (int x, int y, int wide, int high, int radius, Ink c)
    {
        if (! painting()) { note ('r', x, y, wide, high, radius, c); return; }
        const int r = std::min ({ radius, wide / 2, high / 2 });
        box (x, y + r, wide, high - 2 * r, c);
        for (int j = 0; j < r; ++j)
        {
            const float dy = (float) r - (float) j - 0.5f;
            const float edge = (float) r - std::sqrt ((float) (r * r) - dy * dy);
            const int inset = (int) std::ceil (edge);
            const unsigned coverage = (unsigned) (((float) inset - edge) * 256.0f);
            for (const int row : { y + j, y + high - 1 - j })
            {
                box (x + inset, row, wide - 2 * inset, 1, c);
                blend (x + inset - 1, row, c, coverage);
                blend (x + wide - inset, row, c, coverage);
            }
        }
    }

    // An antialiased stroke with round ends.
    void line (float ax, float ay, float bx, float by, float thick, Ink c)
    {
        if (! painting()) { note ('l', ax, ay, bx, by, thick, c); return; }
        const float dx = bx - ax, dy = by - ay, length2 = dx * dx + dy * dy;
        const float outer = (thick + 1.0f) * 0.5f, inner = std::max (0.0f, outer - 1.0f);
        const int left = std::max (clip.x0, (int) std::floor (std::min (ax, bx) - outer));
        const int right = std::min (clip.x1 - 1, (int) std::ceil (std::max (ax, bx) + outer));
        const int top = std::max (clip.y0, (int) std::floor (std::min (ay, by) - outer));
        const int bottom = std::min (clip.y1 - 1, (int) std::ceil (std::max (ay, by) + outer));
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x)
            {
                const float t = length2 > 0.0f ? std::clamp (((float) x - ax) * dx / length2 + ((float) y - ay) * dy / length2, 0.0f, 1.0f) : 0.0f;
                const float ex = (float) x - (ax + t * dx), ey = (float) y - (ay + t * dy), d2 = ex * ex + ey * ey;
                if (d2 < outer * outer)
                    blend (x, y, c, d2 <= inner * inner ? 256u : (unsigned) ((outer - std::sqrt (d2)) * 256.0f));
            }
    }

    // A filled disc, antialiased.
    void disc (float cx, float cy, float radius, Ink c)
    {
        if (! painting()) { note ('d', cx, cy, radius, c); return; }
        const int left = std::max (clip.x0, (int) std::floor (cx - radius - 1)), right = std::min (clip.x1 - 1, (int) std::ceil (cx + radius + 1));
        const int top = std::max (clip.y0, (int) std::floor (cy - radius - 1)), bottom = std::min (clip.y1 - 1, (int) std::ceil (cy + radius + 1));
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x)
            {
                const float d = std::sqrt (((float) x - cx) * ((float) x - cx) + ((float) y - cy) * ((float) y - cy));
                const float cover = std::clamp (radius + 0.5f - d, 0.0f, 1.0f);
                if (cover > 0.0f) blend (x, y, c, (unsigned) (cover * 256.0f));
            }
    }

    // An arc of a ring from angle a0 to a1 (radians, clockwise from 12 o'clock), antialiased.
    void arc (float cx, float cy, float radius, float thick, float a0, float a1, Ink c)
    {
        if (! painting()) { note ('a', cx, cy, radius, thick, a0, a1, c); return; }
        if (a1 < a0) std::swap (a0, a1);
        const float outer = radius + thick * 0.5f, inner = radius - thick * 0.5f;
        const int left = std::max (clip.x0, (int) std::floor (cx - outer - 1)), right = std::min (clip.x1 - 1, (int) std::ceil (cx + outer + 1));
        const int top = std::max (clip.y0, (int) std::floor (cy - outer - 1)), bottom = std::min (clip.y1 - 1, (int) std::ceil (cy + outer + 1));
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x)
            {
                const float ex = (float) x - cx, ey = (float) y - cy, d = std::sqrt (ex * ex + ey * ey);
                const float cover = std::min (std::clamp (outer + 0.5f - d, 0.0f, 1.0f), std::clamp (d - inner + 0.5f, 0.0f, 1.0f));
                if (cover <= 0.0f) continue;
                const float a = std::atan2 (ex, -ey); // 0 at 12 o'clock, clockwise positive
                // Soft ends: a pixel's angular distance outside the arc, in pixels along the ring.
                const float outside = std::max (a0 - a, a - a1) * d;
                const float end = std::clamp (0.5f - outside, 0.0f, 1.0f);
                if (end > 0.0f) blend (x, y, c, (unsigned) (cover * end * 256.0f));
            }
    }

    static const font::Glyph& glyph (char ch, Type size)
    {
        const unsigned code = (unsigned char) ch;
        return font::glyphs[size][(code >= 32 && code < 127 ? code : '?') - 32];
    }

    static int measure (const char* s, Type size)
    {
        int width = 0;
        while (*s) width += glyph (*s++, size).advance;
        return width;
    }

    // Text with its caps' top at y.
    void text (int x, int y, const char* s, Ink c, Type size = Label)
    {
        if (! painting())
        {
            note ('t', x, y, c, size);
            mixIn (s, std::strlen (s));
            return;
        }
        for (; *s; ++s)
        {
            const auto& g = glyph (*s, size);
            const auto* mask = font::masks + g.offset;
            for (int j = 0; j < g.h; ++j)
                for (int i = 0; i < g.w; ++i)
                {
                    const int index = j * g.w + i;
                    const unsigned a = (index & 1) ? mask[index / 2] & 15u : mask[index / 2] >> 4;
                    if (a) blend (x + g.x + i, y + g.y + j, c, a == 15 ? 256u : a * 17u);
                }
            x += g.advance;
        }
    }
    void right (int end, int y, const char* s, Ink c, Type size = Label) { text (end - measure (s, size), y, s, c, size); }
    void center (int x, int y, int width, const char* s, Ink c, Type size = Label) { text (x + (width - measure (s, size)) / 2, y, s, c, size); }
};
} // namespace nexus::sp16
