#pragma once
// The few drawing calls key_prompts.cpp makes, in software for the Linux build: rounded boxes and one line of text, with
// smooth edges, on a transparent picture. Coordinates are the game's 32 x 32 grid.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <imstb_truetype.h>

#include "app/app.h"
#include "png.h"

namespace canvas {

using REAL = float;
struct Color {
    int a, r, g, b;
    Color(int alpha, int red, int green, int blue) : a(alpha), r(red), g(green), b(blue) {}
};
struct RectF {
    float X, Y, Width, Height;
};

class Graphics {
public:
    Graphics(int size, int grid) : size_(size), k_(float(size) / float(grid)), px_(size_t(size) * size_t(size) * 4) {}

    // the part of the box x y w h, corners r, that is inside the clip box
    void Fill(const Color& c, RectF box, float r, RectF clip, float clip_r) {
        for (int y = 0; y < size_; y++)
            for (int x = 0; x < size_; x++) Blend(x, y, c, std::min(Cover(x, y, box, r), Cover(x, y, clip, clip_r)));
    }

    // centred on what is drawn, as large as fits
    void Text(const std::wstring& text, const Color& c, float cx, float cy, float w, float h) {
        stbtt_fontinfo font;
        const std::vector<uint8_t>& file = Font();
        if (file.empty() || !stbtt_InitFont(&font, file.data(), 0)) return;
        // bounds in the font's units, up is positive there
        int pen = 0, l = 1 << 30, t = -(1 << 30), r = -(1 << 30), b = 1 << 30;
        for (wchar_t ch : text) {
            int x0, y0, x1, y1, advance, bearing;
            if (stbtt_GetCodepointBox(&font, int(ch), &x0, &y0, &x1, &y1)) {
                l = std::min(l, pen + x0);
                r = std::max(r, pen + x1);
                b = std::min(b, y0);
                t = std::max(t, y1);
            }
            stbtt_GetCodepointHMetrics(&font, int(ch), &advance, &bearing);
            pen += advance;
        }
        if (r <= l || t <= b) return;
        float s = std::min(w / float(r - l), h / float(t - b)) * k_;
        float ox = cx * k_ - float(l + r) / 2 * s, oy = cy * k_ + float(t + b) / 2 * s;
        for (wchar_t ch : text) {
            int x0, y0, x1, y1, advance, bearing;
            int left = int(std::floor(ox)), top = int(std::floor(oy));
            float fx = ox - float(left), fy = oy - float(top);
            stbtt_GetCodepointBitmapBoxSubpixel(&font, int(ch), s, s, fx, fy, &x0, &y0, &x1, &y1);
            int gw = x1 - x0, gh = y1 - y0;
            if (gw > 0 && gh > 0) {
                std::vector<uint8_t> glyph(size_t(gw) * size_t(gh));
                stbtt_MakeCodepointBitmapSubpixel(&font, glyph.data(), gw, gh, gw, s, s, fx, fy, int(ch));
                for (int y = 0; y < gh; y++)
                    for (int x = 0; x < gw; x++) Blend(left + x0 + x, top + y0 + y, c, float(glyph[size_t(y * gw + x)]) / 255);
            }
            stbtt_GetCodepointHMetrics(&font, int(ch), &advance, &bearing);
            ox += float(advance) * s;
        }
    }

    bool Save(const std::filesystem::path& to) const { return host::WritePng(to, uint32_t(size_), uint32_t(size_), px_.data(), uint32_t(size_) * 4); }

private:
    static const std::vector<uint8_t>& Font() {
        static const std::vector<uint8_t> file = [] {
            std::ifstream f(app::ExeDir() / "fonts" / "DejaVuSans-Bold.ttf", std::ios::binary);
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
        }();
        return file;
    }

    // how much of the pixel the box covers, from the distance to its edge
    float Cover(int x, int y, const RectF& b, float r) const {
        float hw = b.Width / 2, hh = b.Height / 2;
        r = std::min({r, hw, hh});
        float dx = std::fabs((float(x) + 0.5f) / k_ - b.X - hw) - hw + r, dy = std::fabs((float(y) + 0.5f) / k_ - b.Y - hh) - hh + r;
        float outside = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - r;
        return std::clamp(0.5f - outside * k_, 0.0f, 1.0f);
    }

    void Blend(int x, int y, const Color& c, float cover) {
        if (x < 0 || y < 0 || x >= size_ || y >= size_ || cover <= 0) return;
        uint8_t* p = &px_[size_t(y * size_ + x) * 4];
        float a = cover * float(c.a) / 255, under = float(p[3]) / 255 * (1 - a), all = a + under;
        const int own[3] = {c.b, c.g, c.r};
        for (int i = 0; i < 3; i++) p[i] = uint8_t(std::lround((float(own[i]) * a + float(p[i]) * under) / all));
        p[3] = uint8_t(std::lround(all * 255));
    }

    int size_;
    float k_;
    std::vector<uint8_t> px_;
};

}  // namespace canvas
