#include "png.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>

namespace host {

bool ReadPng(const std::filesystem::path& path, Picture& out) {
    SDL_Surface* file = SDL_LoadPNG(path.c_str());
    if (!file) return false;
    SDL_Surface* s = SDL_ConvertSurface(file, SDL_PIXELFORMAT_BGRA32);
    SDL_DestroySurface(file);
    if (!s) return false;
    out.width = uint32_t(s->w);
    out.height = uint32_t(s->h);
    out.bgra.resize(size_t(s->w) * size_t(s->h) * 4);
    for (int y = 0; y < s->h; y++) std::memcpy(&out.bgra[size_t(y) * size_t(s->w) * 4], static_cast<uint8_t*>(s->pixels) + y * s->pitch, size_t(s->w) * 4);
    SDL_DestroySurface(s);
    return true;
}

bool WritePng(const std::filesystem::path& path, uint32_t width, uint32_t height, const uint8_t* bgra, uint32_t pitch) {
    SDL_Surface* s = SDL_CreateSurfaceFrom(int(width), int(height), SDL_PIXELFORMAT_BGRA32, const_cast<uint8_t*>(bgra), int(pitch));
    if (!s) return false;
    SDL_Surface* rgba = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(s);
    bool ok = rgba && SDL_SavePNG(rgba, path.c_str());
    if (rgba) SDL_DestroySurface(rgba);
    return ok;
}

Picture DecodeBlocks(int kind, uint32_t width, uint32_t height, const uint8_t* b) {
    Picture p{width, height, std::vector<uint8_t>(size_t(width) * height * 4)};
    uint32_t step = kind == 1 ? 8 : 16;
    for (uint32_t by = 0; by < (height + 3) / 4; by++) {
        for (uint32_t bx = 0; bx < (width + 3) / 4; bx++, b += step) {
            const uint8_t* c = kind == 1 ? b : b + 8;
            uint32_t ends[2] = {uint32_t(c[0] | c[1] << 8), uint32_t(c[2] | c[3] << 8)};
            uint8_t colour[4][4];
            for (int i = 0; i < 2; i++) {
                uint32_t r = ends[i] >> 11, g = (ends[i] >> 5) & 63, bl = ends[i] & 31;
                uint8_t own[4] = {uint8_t(bl << 3 | bl >> 2), uint8_t(g << 2 | g >> 4), uint8_t(r << 3 | r >> 2), 255};
                std::memcpy(colour[i], own, 4);
            }
            bool four = kind != 1 || ends[0] > ends[1];
            for (int k = 0; k < 4; k++) {
                int x = colour[0][k], y = colour[1][k];
                colour[2][k] = uint8_t(four ? (2 * x + y) / 3 : (x + y) / 2);
                colour[3][k] = uint8_t(four ? (x + 2 * y) / 3 : 0);
            }
            uint8_t alpha[8] = {b[0], b[1]};
            for (int i = 2; i < 8; i++) {
                if (b[0] > b[1]) alpha[i] = uint8_t(((8 - i) * b[0] + (i - 1) * b[1]) / 7);
                else alpha[i] = i < 6 ? uint8_t(((6 - i) * b[0] + (i - 1) * b[1]) / 5) : i == 6 ? 0 : 255;
            }
            uint64_t bits = 0;
            std::memcpy(&bits, b + 2, 6);
            uint32_t picks;
            std::memcpy(&picks, c + 4, 4);
            for (uint32_t i = 0; i < 16; i++) {
                uint32_t x = bx * 4 + i % 4, y = by * 4 + i / 4;
                if (x >= width || y >= height) continue;
                uint8_t* out = &p.bgra[(size_t(y) * width + x) * 4];
                std::memcpy(out, colour[(picks >> (i * 2)) & 3], 4);
                if (kind == 2) out[3] = uint8_t(((b[i / 2] >> (i % 2 * 4)) & 15) * 17);
                if (kind == 3) out[3] = alpha[(bits >> (i * 3)) & 7];
            }
        }
    }
    return p;
}

}  // namespace host
