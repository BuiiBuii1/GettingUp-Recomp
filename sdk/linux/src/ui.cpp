// ImGui over SDL: events in, and for the setup window and the launcher SDL's renderer out. The game draws its own with
// the Vulkan renderer.
#include <SDL3/SDL.h>
#include <imgui.h>

#include <atomic>
#include <chrono>
#include <vector>
#include <windows.h>

#include "host.h"

namespace host {

namespace {
std::atomic<int> g_w{1}, g_h{1};
SDL_Texture* g_font = nullptr;

ImGuiKey UiKey(int vk) {
    if (vk >= 'A' && vk <= 'Z') return ImGuiKey(ImGuiKey_A + (vk - 'A'));
    if (vk >= '0' && vk <= '9') return ImGuiKey(ImGuiKey_0 + (vk - '0'));
    if (vk >= VK_F1 && vk <= VK_F12) return ImGuiKey(ImGuiKey_F1 + (vk - VK_F1));
    switch (vk) {
        case VK_BACK: return ImGuiKey_Backspace;
        case VK_TAB: return ImGuiKey_Tab;
        case VK_RETURN: return ImGuiKey_Enter;
        case VK_ESCAPE: return ImGuiKey_Escape;
        case VK_SPACE: return ImGuiKey_Space;
        case VK_LEFT: return ImGuiKey_LeftArrow;
        case VK_UP: return ImGuiKey_UpArrow;
        case VK_RIGHT: return ImGuiKey_RightArrow;
        case VK_DOWN: return ImGuiKey_DownArrow;
        default: return ImGuiKey_None;
    }
}
}  // namespace

int VirtualKey(const SDL_KeyboardEvent& e) {
    // the letter on the key where the layout has one there, else its place on the board
    SDL_Keycode key = e.key;
    if (key >= 'a' && key <= 'z') return int(key - 'a' + 'A');
    if (e.scancode >= SDL_SCANCODE_1 && e.scancode <= SDL_SCANCODE_9) return '1' + (e.scancode - SDL_SCANCODE_1);
    if (e.scancode == SDL_SCANCODE_0) return '0';
    if (e.scancode >= SDL_SCANCODE_F1 && e.scancode <= SDL_SCANCODE_F12) return VK_F1 + (e.scancode - SDL_SCANCODE_F1);
    switch (e.scancode) {
        case SDL_SCANCODE_BACKSPACE: return VK_BACK;
        case SDL_SCANCODE_TAB: return VK_TAB;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: return VK_RETURN;
        case SDL_SCANCODE_LSHIFT:
        case SDL_SCANCODE_RSHIFT: return VK_SHIFT;
        case SDL_SCANCODE_LCTRL:
        case SDL_SCANCODE_RCTRL: return VK_CONTROL;
        case SDL_SCANCODE_LALT:
        case SDL_SCANCODE_RALT: return VK_MENU;
        case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
        case SDL_SCANCODE_SPACE: return VK_SPACE;
        case SDL_SCANCODE_LEFT: return VK_LEFT;
        case SDL_SCANCODE_UP: return VK_UP;
        case SDL_SCANCODE_RIGHT: return VK_RIGHT;
        case SDL_SCANCODE_DOWN: return VK_DOWN;
        default: break;
    }
    bool ascii = key > 0x20 && key < 0x7F;
    if (!ascii && e.scancode >= SDL_SCANCODE_A && e.scancode <= SDL_SCANCODE_Z) return 'A' + (e.scancode - SDL_SCANCODE_A);
    return 0;
}

void UiEvent(const SDL_Event& e) {
    if (!ImGui::GetCurrentContext()) return;
    ImGuiIO& io = ImGui::GetIO();
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION: {
            float density = SDL_GetWindowPixelDensity(SDL_GetWindowFromID(e.motion.windowID));
            if (density <= 0) density = 1;
            io.AddMousePosEvent(e.motion.x * density, e.motion.y * density);
            break;
        }
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
            if (b >= 0) io.AddMouseButtonEvent(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: io.AddMouseWheelEvent(e.wheel.x, e.wheel.y); break;
        case SDL_EVENT_TEXT_INPUT: io.AddInputCharactersUTF8(e.text.text); break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            io.AddKeyEvent(ImGuiMod_Ctrl, (e.key.mod & SDL_KMOD_CTRL) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (e.key.mod & SDL_KMOD_SHIFT) != 0);
            io.AddKeyEvent(ImGuiMod_Alt, (e.key.mod & SDL_KMOD_ALT) != 0);
            ImGuiKey key = UiKey(VirtualKey(e.key));
            if (e.key.scancode == SDL_SCANCODE_DELETE) key = ImGuiKey_Delete;
            if (e.key.scancode == SDL_SCANCODE_HOME) key = ImGuiKey_Home;
            if (e.key.scancode == SDL_SCANCODE_END) key = ImGuiKey_End;
            if (e.key.scancode == SDL_SCANCODE_PAGEUP) key = ImGuiKey_PageUp;
            if (e.key.scancode == SDL_SCANCODE_PAGEDOWN) key = ImGuiKey_PageDown;
            if (key != ImGuiKey_None) io.AddKeyEvent(key, e.type == SDL_EVENT_KEY_DOWN);
            break;
        }
        case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(true); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: io.AddFocusEvent(false); break;
        default: break;
    }
}

void UiSize(int w, int h) {
    g_w = w;
    g_h = h;
}

void UiNewFrame() {
    using clock = std::chrono::steady_clock;
    static clock::time_point last = clock::now();
    clock::time_point now = clock::now();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(g_w), float(g_h));
    io.DeltaTime = std::max(std::chrono::duration<float>(now - last).count(), 1e-5f);
    last = now;
}

bool UiRendererInit(SDL_Renderer* r) {
    ImGuiIO& io = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    unsigned char* px = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
    g_font = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!g_font) return false;
    SDL_UpdateTexture(g_font, nullptr, px, w * 4);
    SDL_SetTextureBlendMode(g_font, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(g_font, SDL_SCALEMODE_LINEAR);
    io.Fonts->SetTexID(ImTextureID(g_font));
    return true;
}

void UiRendererDraw(SDL_Renderer* r) {
    ImDrawData* data = ImGui::GetDrawData();
    std::vector<SDL_FColor> colours;
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        colours.resize(size_t(list->VtxBuffer.Size));
        for (int i = 0; i < list->VtxBuffer.Size; i++) {
            ImU32 c = list->VtxBuffer[i].col;
            colours[size_t(i)] = {float(c & 255) / 255, float((c >> 8) & 255) / 255, float((c >> 16) & 255) / 255, float(c >> 24) / 255};
        }
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback) continue;
            SDL_Rect clip{int(cmd.ClipRect.x), int(cmd.ClipRect.y), int(cmd.ClipRect.z - cmd.ClipRect.x), int(cmd.ClipRect.w - cmd.ClipRect.y)};
            if (clip.w <= 0 || clip.h <= 0) continue;
            SDL_SetRenderClipRect(r, &clip);
            const ImDrawVert* v = list->VtxBuffer.Data + cmd.VtxOffset;
            SDL_RenderGeometryRaw(r, static_cast<SDL_Texture*>(cmd.GetTexID()), &v->pos.x, sizeof(ImDrawVert), &colours[cmd.VtxOffset],
                                  sizeof(SDL_FColor), &v->uv.x, sizeof(ImDrawVert), list->VtxBuffer.Size - int(cmd.VtxOffset),
                                  list->IdxBuffer.Data + cmd.IdxOffset, int(cmd.ElemCount), sizeof(ImDrawIdx));
        }
    }
    SDL_SetRenderClipRect(r, nullptr);
}

void UiRendererShutdown() {
    if (g_font) SDL_DestroyTexture(g_font);
    g_font = nullptr;
}

}  // namespace host
