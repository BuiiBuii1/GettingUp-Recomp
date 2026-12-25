// Hooks for default.xbe. A strong definition replaces the recompiled function at that address.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

#include "app/app.h"
#include "common/exit_menu.h"
#include "common/keyboard.h"
#include "common/options.h"
#include "core/log.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr float kConsoleAspect = 4.0f / 3.0f;

float ReadFloat(uint32_t va) {
    float f;
    std::memcpy(&f, HostPtr(va), 4);
    return f;
}
void WriteFloat(uint32_t va, float f) { std::memcpy(HostPtr(va), &f, 4); }

}  // namespace

// The engine's vertical field of view, degrees halved into radians at 0x75F894; the horizontal one at 0x75F890 follows
// from the viewport's shape, which feeds the projection and the culling alike. The frame buffer is 640x480 whatever the
// screen, so a view as wide as the frame gets the screen's shape instead. Render targets keep their own.
X86_EXTERN_FUNC(__imp__sub_00203580);
X86_EXTERN_FUNC(sub_00202A60);
X86_FUNC(sub_00203580) {
    constexpr uint32_t kHalfHorizontal = 0x75F890;
    constexpr uint32_t kHalfVertical = 0x75F894;
    constexpr uint32_t kViewWidth = 0x75F8A4;
    constexpr uint32_t kViewHeight = 0x75F8A8;
    constexpr uint32_t kFrameWidth = 0x7DE8E0;
    uint32_t width = R32(kViewWidth);
    uint32_t height = R32(kViewHeight);
    if (!options::widescreen || !width || !height || width != R32(kFrameWidth)) {
        __imp__sub_00203580(ctx, base);
        return;
    }
    float half = ReadFloat(ctx.esp + 4) * 0.5f;
    float shape = float(int32_t(width)) / float(int32_t(height)) * (options::FrameAspect() / kConsoleAspect);
    WriteFloat(kHalfVertical, half);
    WriteFloat(kHalfHorizontal, std::atan(std::tan(half) * shape));
    CallGuest(ctx, 0x202A60, {0, 1});
    Return(ctx, 1, 1);
}

// the clips before the title screen
X86_EXTERN_FUNC(__imp__sub_0020C2F0);
X86_FUNC(sub_0020C2F0) {
    if (options::skip_intros) {
        Return(ctx, 0, 1);
        return;
    }
    __imp__sub_0020C2F0(ctx, base);
}

// Engine variables: 0x247DE0 registers them as members of one object, 0x2B2B0 reads vars_xbox.cfg into them
namespace {
std::atomic<uint32_t> g_engine_vars{0};
}
X86_EXTERN_FUNC(__imp__sub_00247DE0);
X86_FUNC(sub_00247DE0) {
    g_engine_vars = ctx.ecx;
    __imp__sub_00247DE0(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_0002B2B0);
X86_FUNC(sub_0002B2B0) {
    constexpr uint32_t kFpsLimit = 0xB8;
    constexpr uint32_t kMaxFpsLimit = 0xBC;
    constexpr uint32_t kDefaultFov = 0xE8;
    constexpr uint32_t kCameraDistance = 0x164;
    __imp__sub_0002B2B0(ctx, base);
    uint32_t vars = g_engine_vars;
    if (!vars) return;
    LOGI("game: vars at %08X: fps %u max %u, fov %.1f, camera %.1f", vars, R32(vars + kFpsLimit), R32(vars + kMaxFpsLimit),
         double(ReadFloat(vars + kDefaultFov)), double(ReadFloat(vars + kCameraDistance)));
    uint32_t cap = app::Get().fps_cap;
    if (cap <= app::kFpsCapRefresh) cap = 1000;  // the runtime paces the frames
    W32(vars + kFpsLimit, cap);
    W32(vars + kMaxFpsLimit, cap);
    WriteFloat(vars + kDefaultFov, float(std::clamp(options::fov, 50u, 110u)));
    WriteFloat(vars + kCameraDistance, float(std::clamp(options::camera_distance, 50u, 250u)));
}

// Movies are 640x480 pictures for a 4:3 screen, most with 16:9 film between black bars. 0x242720 copies the decoded
// picture into the frame buffer, which is shown at the screen's shape: here it is resampled first, the bars cropped and
// what is left of the width kept black.
namespace {
std::atomic<bool> g_full_picture{false};  // this movie has something where the bars would be
constexpr float kFilmHeight = 0.75f;      // 16:9 film in a 4:3 picture

bool BarsAreBlack(const uint32_t* px, uint32_t w, uint32_t h) {
    constexpr uint32_t kBlack = 40;
    uint32_t bar = uint32_t(float(h) * (1 - kFilmHeight) / 2);
    bar = bar > 4 ? bar - 4 : 0;  // the film's edge is soft
    uint32_t lit = 0;
    for (uint32_t y = 0; y < bar; y++) {
        for (const uint32_t* row : {px + size_t(y) * w, px + size_t(h - 1 - y) * w}) {
            for (uint32_t x = 0; x < w; x += 2) {
                uint32_t c = row[x];
                lit += std::max({c >> 16 & 255, c >> 8 & 255, c & 255}) > kBlack;
            }
        }
    }
    return lit < 24;
}

uint32_t Mix(uint32_t a, uint32_t b, uint32_t t) {  // t of 256
    uint32_t rb = ((a & 0xFF00FF) * (256 - t) + (b & 0xFF00FF) * t) >> 8 & 0xFF00FF;
    uint32_t g = ((a & 0xFF00) * (256 - t) + (b & 0xFF00) * t) >> 8 & 0xFF00;
    return rb | g | 0xFF000000;
}

void Reshape(const uint32_t* src, uint32_t* dst, uint32_t w, uint32_t h, float shape, float film) {
    float across = std::min(kConsoleAspect / film / shape, 1.0f);
    uint32_t used = std::min(uint32_t(float(w) * across + 0.5f), w);
    uint32_t left = (w - used) / 2;
    std::fill(dst, dst + size_t(w) * h, 0xFF000000u);
    for (uint32_t y = 0; y < h; y++) {
        float sy = std::clamp((0.5f + ((float(y) + 0.5f) / float(h) - 0.5f) * film) * float(h) - 0.5f, 0.0f, float(h - 1));
        uint32_t y0 = uint32_t(sy), y1 = std::min(y0 + 1, h - 1), ty = uint32_t((sy - float(y0)) * 256);
        const uint32_t* a = src + size_t(y0) * w;
        const uint32_t* b = src + size_t(y1) * w;
        uint32_t* out = dst + size_t(y) * w + left;
        for (uint32_t x = 0; x < used; x++) {
            float sx = std::clamp((float(x) + 0.5f) * float(w) / float(used) - 0.5f, 0.0f, float(w - 1));
            uint32_t x0 = uint32_t(sx), x1 = std::min(x0 + 1, w - 1), tx = uint32_t((sx - float(x0)) * 256);
            out[x] = Mix(Mix(a[x0], a[x1], tx), Mix(b[x0], b[x1], tx), ty);
        }
    }
}
}  // namespace

X86_EXTERN_FUNC(__imp__sub_00242FE0);
X86_FUNC(sub_00242FE0) {  // opens a movie
    g_full_picture = false;
    __imp__sub_00242FE0(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_00242720);
X86_FUNC(sub_00242720) {  // (picture, x, y, width, height), the caller pops
    exit_menu::MovieFrame();
    uint32_t at = R32(ctx.esp + 4), w = R32(ctx.esp + 16), h = R32(ctx.esp + 20);
    float shape = options::FrameAspect();
    if (!options::movie_fix || !at || w != R32(0x7DE8E0) || h < 400 || h > 1024 || shape <= kConsoleAspect + 0.01f) {
        __imp__sub_00242720(ctx, base);
        return;
    }
    auto* picture = static_cast<uint32_t*>(HostPtr(at));
    size_t pixels = size_t(w) * h;
    // the decoder updates only the blocks that change: it gets its own picture back
    static thread_local std::vector<uint32_t> kept;
    kept.assign(picture, picture + pixels);
    if (!g_full_picture && !BarsAreBlack(kept.data(), w, h)) g_full_picture = true;
    Reshape(kept.data(), picture, w, h, shape, g_full_picture ? 1.0f : kFilmHeight);
    __imp__sub_00242720(ctx, base);
    std::memcpy(picture, kept.data(), pixels * 4);
}

// The camera behind Trane: 0xF12C0 asks 0xEE450 (from a mouse, move, look, ...) for the player's input, turns it into a
// turning speed that fades out and adds that to the angles. A mouse is no speed: it sets what 0xF12C0 will turn by this
// frame, and leaves nothing for the next. The PC version's own way for a mouse is still in there, with its larger limits.
X86_EXTERN_FUNC(__imp__sub_000EE450);
X86_FUNC(sub_000EE450) {
    constexpr uint32_t kFromThirdPerson = 0xF1335;
    constexpr uint32_t kFromMouse = 0x208, kTicks = 0x9C, kYaw = 0xA0, kPitch = 0xA4;  // in the camera
    constexpr uint32_t kInvertPitch = 0x171, kInvertYaw = 0x172;                       // in the engine's variables
    uint32_t caller = R32(ctx.esp), flag = R32(ctx.esp + 4), look = R32(ctx.esp + 12);
    __imp__sub_000EE450(ctx, base);
    if (caller != kFromThirdPerson) return;
    static float owed_yaw = 0, owed_pitch = 0;  // more than the game turns in a frame waits for the next ones
    float yaw, pitch;
    if (!keyboard::Look(yaw, pitch)) {
        owed_yaw = owed_pitch = 0;
        return;
    }
    uint32_t camera = flag - kFromMouse, vars = g_engine_vars;
    if (vars && G<uint8_t>(vars + kInvertYaw)) yaw = -yaw;
    if (vars && G<uint8_t>(vars + kInvertPitch)) pitch = -pitch;
    float ticks = ReadFloat(camera + kTicks);
    float kept = 1.0f - std::min(ticks * 0.25f, 0.5f);  // what the fading leaves of it
    float most = std::min(ticks * 0.4f, 0.5f) * kept;   // and the game's limits, before it
    owed_yaw += yaw;
    owed_pitch += pitch;
    yaw = std::clamp(owed_yaw, -0.69f * most, 0.69f * most);
    pitch = std::clamp(owed_pitch, -0.41f * most, 0.41f * most);
    owed_yaw -= yaw;
    owed_pitch -= pitch;
    WriteFloat(camera + kYaw, yaw / kept);
    WriteFloat(camera + kPitch, pitch / kept);
    G<uint8_t>(flag) = 1;
    constexpr float kTouched = 1e-6f;  // the game waits before it moves the camera back by itself
    WriteFloat(look, yaw ? kTouched : 0.0f);
    WriteFloat(look + 4, pitch ? kTouched : 0.0f);
}

// The game's logic runs at 60 ticks a second whatever the frame rate, and a button press counts only in the pad sample
// it starts in. 0xAEF70 gets the ticks due this frame and plans as many samples, but never less than one: above 60 fps
// a press mostly started in a frame without a tick and was old by the next one. A frame without a tick takes no sample.
X86_EXTERN_FUNC(__imp__sub_000AEF70);
X86_FUNC(sub_000AEF70) {
    constexpr uint32_t kSamplesDue = 0x204;
    uint32_t pad = ctx.ecx;
    uint32_t ticks = R32(ctx.esp + 4);
    __imp__sub_000AEF70(ctx, base);
    if (!ticks) W32(pad + kSamplesDue, 0);
}

// The 2D layer: 0x1F7060 draws the tiles and letters gathered so far, screen positions in the 640x480 frame, which a
// wide screen stretches. Those of the widget tree (0x1AE1C0 draws one tree: the HUD, a menu, a message) are narrowed
// back to their own shape. The spray can and the item wheel are a tree of another kind, drawn by 0x522A10. Fades and the letterbox bars come from elsewhere and still cover the frame, and so do the
// trees that paint a whole page.
namespace {
constexpr float kFrameWidth = 640;

struct WidgetTree {
    uint32_t root = 0;
    float left = 0, right = 0;            // what it covered the last time it was drawn
    float next_left = 0, next_right = 0;  // this time so far
    bool hud = false;                     // it holds the health bar
};
WidgetTree* g_tree = nullptr;  // being drawn; the title's thread alone draws

WidgetTree& TreeOf(uint32_t root) {
    static WidgetTree trees[16];
    static uint32_t next = 0;
    for (WidgetTree& t : trees)
        if (t.root == root) return t;
    WidgetTree& t = trees[next++ % std::size(trees)];
    t = {root};
    return t;
}

// the health bars keep to the left edge and the spray can to the right, all else to the middle
float AnchorOf(const WidgetTree& t, float left, float right, float bottom) {
    constexpr float kCornerBottom = 150, kHealthLeft = 200, kHealthRight = 340, kCanLeft = 480;
    if (t.hud && bottom <= kCornerBottom) {
        if (left <= kHealthLeft && right <= kHealthRight) return 0;
        if (left >= kCanLeft) return kFrameWidth;
    }
    return kFrameWidth / 2;
}

void NarrowTiles(WidgetTree& t, float scale) {
    constexpr uint32_t kVertexBytes = 28;  // x, y, z, 1/w, colour, u, v
    constexpr uint32_t kMaxVertices = 8192;
    constexpr float kEdge = 4;
    uint32_t count = R32(0x7DA75C) & 0xFFFF;
    uint32_t stream = R32(0x710988);
    uint32_t buffer = stream ? R32(stream + 4) : 0;
    if (!buffer || !count || count > kMaxVertices) return;
    uint32_t at = ((R32(buffer + 4) & 0x0FFFFFFF) | 0x80000000) + R32(stream);
    float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
    for (uint32_t i = 0; i < count; i++) {
        float x = ReadFloat(at + i * kVertexBytes), y = ReadFloat(at + i * kVertexBytes + 4);
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    t.next_left = std::min(t.next_left, left);
    t.next_right = std::max(t.next_right, right);
    // the health icon, wherever it slides in from
    if (left > 24 && right < 104 && top > 16 && bottom < 96) t.hud = true;
    bool page = (t.left <= kEdge && t.right >= kFrameWidth - kEdge) || (left <= kEdge && right >= kFrameWidth - kEdge);
    if (page) return;
    float anchor = AnchorOf(t, left, right, bottom);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t x = at + i * kVertexBytes;
        WriteFloat(x, anchor + (ReadFloat(x) - anchor) * scale);
    }
}
}  // namespace

namespace {
template <class Draw>
void DrawTree(uint32_t root, bool hud, Draw draw) {
    if (g_tree) return draw();  // a tree inside a tree goes with it
    WidgetTree& t = TreeOf(root);
    t.hud |= hud;
    t.next_left = kFrameWidth;
    t.next_right = 0;
    g_tree = &t;
    draw();
    t.left = t.next_left;
    t.right = t.next_right;
    g_tree = nullptr;
}
}  // namespace

X86_EXTERN_FUNC(__imp__sub_001AE1C0);
X86_FUNC(sub_001AE1C0) {
    DrawTree(ctx.ecx, false, [&] { __imp__sub_001AE1C0(ctx, base); });
}
X86_EXTERN_FUNC(__imp__sub_00522A10);
X86_FUNC(sub_00522A10) {
    DrawTree(ctx.ecx, true, [&] { __imp__sub_00522A10(ctx, base); });
}
X86_EXTERN_FUNC(__imp__sub_001F7060);
X86_FUNC(sub_001F7060) {
    float scale = kConsoleAspect / options::FrameAspect();
    if (g_tree && options::hud_fix && scale < 0.99f) NarrowTiles(*g_tree, scale);
    __imp__sub_001F7060(ctx, base);
}
