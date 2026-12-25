#include "common/key_prompts.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <objidl.h>
namespace Gdiplus {  // its headers want these as macros
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>
#else
#include "linux/canvas.h"
#endif

#include "app/app.h"
#include "common/keys.h"
#include "core/log.h"

namespace key_prompts {

namespace {

namespace fs = std::filesystem;
#ifdef _WIN32
using namespace Gdiplus;
#else
using namespace canvas;
#endif

constexpr int kSize = 256, kGrid = 32;  // pixels, and the game's own
const Color kInk(255, 10, 10, 12), kCap(255, 237, 238, 241), kText(255, 23, 24, 27), kOrange(255, 240, 130, 24);

// what the picture's button is called in its file name -> the key that does it
std::string KeyFor(const std::string& glyph, bool menu) {
    static const std::map<std::string, keys::Action> kActions = {
        {"south", keys::kJump}, {"east", keys::kUse},      {"west", keys::kPunch},     {"north", keys::kKick},    {"lt", keys::kBlock},
        {"rt", keys::kGraffiti}, {"lb", keys::kInventory}, {"rb", keys::kIntuition},   {"ls", keys::kLeftStick},  {"rs", keys::kCamera},
        {"up", keys::kOne},      {"left", keys::kTwo},     {"down", keys::kThree},     {"right", keys::kFour}};
    // the menus have pictures of their own, and keys that stay (keyboard.cpp)
    if (menu) return glyph == "south" ? "Return" : glyph == "east" ? "Backspace" : glyph == "west" ? "X" : "Y";
    if (glyph == "ls") return "WASD";    // it stands for moving, not for pressing the stick
    if (glyph == "rs") return "Mouse";
    auto it = kActions.find(glyph);
    if (it == kActions.end() || keys::Bound(it->second).empty()) return "?";
    return keys::Name(keys::Bound(it->second)[0]);
}

#ifdef _WIN32
void Box(GraphicsPath& path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    REAL d = 2 * r;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
}
void Fill(Graphics& g, const Color& c, REAL x, REAL y, REAL w, REAL h, REAL r) {
    GraphicsPath path;
    Box(path, x, y, w, h, r);
    SolidBrush brush(c);
    g.FillPath(&brush, &path);
}

// centred on what is drawn, as large as fits
void Label(Graphics& g, const std::wstring& text, REAL cx, REAL cy, REAL w, REAL h) {
    GraphicsPath path;
    FontFamily segoe(L"Segoe UI"), other(L"Arial");
    const FontFamily* family = segoe.IsAvailable() ? &segoe : other.IsAvailable() ? &other : FontFamily::GenericSansSerif();
    path.AddString(text.c_str(), -1, family, FontStyleBold, 100, PointF(0, 0), StringFormat::GenericTypographic());
    RectF b;
    path.GetBounds(&b);
    if (b.Width <= 0 || b.Height <= 0) return;
    REAL k = std::min(w / b.Width, h / b.Height);
    Matrix m;
    m.Translate(cx, cy);
    m.Scale(k, k);
    m.Translate(-b.X - b.Width / 2, -b.Y - b.Height / 2);
    path.Transform(&m);
    SolidBrush brush(kText);
    g.FillPath(&brush, &path);
}

// the part of a plain box that is inside the rounded one
void Part(Graphics& g, const Color& c, const RectF& part, const RectF& body, REAL r) {
    GraphicsPath path;
    Box(path, body.X, body.Y, body.Width, body.Height, r);
    SolidBrush brush(c);
    g.SetClip(&path);
    g.FillRectangle(&brush, part);
    g.ResetClip();
}
#else
void Fill(Graphics& g, const Color& c, REAL x, REAL y, REAL w, REAL h, REAL r) { g.Fill(c, {x, y, w, h}, r, {x, y, w, h}, r); }
void Part(Graphics& g, const Color& c, const RectF& part, const RectF& body, REAL r) { g.Fill(c, part, 0, body, r); }
void Label(Graphics& g, const std::wstring& text, REAL cx, REAL cy, REAL w, REAL h) { g.Text(text, kText, cx, cy, w, h); }
#endif

// a mouse with the part that is meant in orange
void Mouse(Graphics& g, const std::string& key, const RectF& box) {
    REAL h = box.Height, w = h * 0.72f, x = box.X + (box.Width - w) / 2, y = box.Y;
    Fill(g, kInk, x, y, w, h, w / 2 - 0.1f);
    Fill(g, kCap, x + 1, y + 1, w - 2, h - 2, w / 2 - 1.1f);
    RectF body{x + 1, y + 1, w - 2, h - 2};
    auto part = [&](const Color& c, REAL px, REAL py, REAL pw, REAL ph) { Part(g, c, {px, py, pw, ph}, body, w / 2 - 1.1f); };
    REAL half = x + w / 2, top = h * 0.46f;
    if (key == "Mouse Left") part(kOrange, x, y, w / 2, top);
    if (key == "Mouse Right") part(kOrange, half, y, w / 2, top);
    if (key == "Mouse") part(kOrange, x, y + top, w, h - top);
    part(kInk, x, y + top - 0.4f, w, 0.8f);
    part(kInk, half - 0.4f, y, 0.8f, top);
    bool wheel = key == "Mouse Middle" || key == "Wheel Up" || key == "Wheel Down";
    Fill(g, kInk, half - 1.9f, y + 3.2f, 3.8f, 6.2f, 1.8f);
    if (wheel) Fill(g, kOrange, half - 1.2f, y + 3.9f, 2.4f, 4.8f, 1.1f);
}

void Cap(Graphics& g, const std::string& key, const RectF& b) {
    static const std::map<std::string, std::wstring> kShort = {
        {"Return", L"Enter"}, {"Backspace", L"Bksp"}, {"Up", L"\u2191"}, {"Down", L"\u2193"}, {"Left", L"\u2190"}, {"Right", L"\u2192"}, {"Mouse 4", L"M4"}, {"Mouse 5", L"M5"}};
    auto it = kShort.find(key);
    std::wstring text = it != kShort.end() ? it->second : std::wstring(key.begin(), key.end());
    REAL w = text.size() == 1 ? std::min(b.Width, b.Height) : b.Width, h = std::min(b.Height, text.size() == 1 ? b.Height : b.Height * 0.86f);
    REAL x = b.X + (b.Width - w) / 2, y = b.Y + (b.Height - h) / 2;
    Fill(g, kInk, x, y, w, h, 4.5f);
    Fill(g, Color(255, 168, 171, 180), x + 1, y + 1, w - 2, h - 2, 3.6f);
    Fill(g, kCap, x + 1, y + 1, w - 2, h - 4.2f, 3.4f);
    Label(g, text, x + w / 2, y + (h - 2.2f) / 2, w - 5, text.size() == 1 ? h * 0.46f : h * 0.42f);
}

// where the game's picture has its button
RectF BoxFor(const std::string& name, const std::string& glyph) {
    if (name.find("_s-c-") != std::string::npos) return {5, 5, 22, 22};
    if (glyph == "lt" || glyph == "rt") return {0, 0, 26, 23};
    if (glyph == "lb" || glyph == "rb") return {0, 2, 26, 21};
    if (glyph == "ls" || glyph == "rs") return {0, 0, 22, 22};
    if (glyph.size() > 2 && (glyph == "south" || glyph == "east" || glyph == "west" || glyph == "north")) return {1, 1, 24, 24};
    return {0, 0, 22, 22};
}

void Picture(Graphics& g, const std::string& key, const RectF& box) {
    if (key.rfind("Mouse", 0) == 0 && key != "Mouse 4" && key != "Mouse 5") Mouse(g, key, box);
    else if (key.rfind("Wheel", 0) == 0) Mouse(g, key, box);
    else Cap(g, key, box);
}

#ifdef _WIN32
class Drawing {
public:
    Drawing() {
        GdiplusStartupInput input;
        ok_ = GdiplusStartup(&token_, &input, nullptr) == Ok;
        CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png_);
    }
    ~Drawing() {
        if (ok_) GdiplusShutdown(token_);
    }
    bool Draw(const fs::path& to, const std::string& key, const RectF& box) {
        if (!ok_) return false;
        Bitmap bitmap(kSize, kSize, PixelFormat32bppARGB);
        {
            Graphics g(&bitmap);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
            g.ScaleTransform(REAL(kSize) / kGrid, REAL(kSize) / kGrid);
            Picture(g, key, box);
        }
        return bitmap.Save(to.c_str(), &png_) == Ok;
    }

private:
    ULONG_PTR token_ = 0;
    bool ok_ = false;
    CLSID png_{};
};
#else
struct Drawing {
    bool Draw(const fs::path& to, const std::string& key, const RectF& box) {
        Graphics g(kSize, kGrid);
        Picture(g, key, box);
        return g.Save(to);
    }
};
#endif

}  // namespace

fs::path Make() {
    fs::path dir = app::CacheDir(L"keyprompts"), stamp = dir / "keys.txt";
    std::string want = "1\n";  // the look of the pictures
    for (int i = 0; i < keys::kActions; i++) want += keys::Text(keys::Action(i)) + "\n";
    std::ifstream f(stamp, std::ios::binary);
    if (f && std::string(std::istreambuf_iterator<char>(f), {}) == want) return dir;
    f.close();
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::remove(stamp, ec);
    Drawing drawing;
    int drawn = 0;
    for (auto& e : fs::directory_iterator(app::ExeDir() / "prompts" / "xbox", ec)) {
        std::string name = e.path().filename().string(), glyph = name.substr(0, name.find('_'));
        bool menu = name.find("_s-c-") != std::string::npos;
        drawn += drawing.Draw(dir / name, KeyFor(glyph, menu), BoxFor(name, glyph));
    }
    if (!drawn) return {};
    std::ofstream(stamp, std::ios::binary) << want;
    LOGR("key prompts: %d pictures in %ls", drawn, dir.wstring().c_str());
    return dir;
}

}  // namespace key_prompts
