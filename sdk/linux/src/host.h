#pragma once
// what the Linux host's files share: the one window, and ImGui over SDL events
#include <functional>
#include <string>

union SDL_Event;
struct SDL_Window;
struct SDL_Renderer;
struct SDL_KeyboardEvent;
struct SDL_Texture;

namespace host {

std::string Utf8(const std::wstring& w);
std::wstring Wide(const std::string& s);

SDL_Window* Window();
void OnMain(std::function<void()> fn);  // runs on the thread with the window, returns once it has
void CaptureMouse(bool on);             // any thread: the pointer hidden and held, its movement reported alone
void NameThread(const char* name);
bool VulkanExtensions(const char* const*& names, uint32_t& count);
bool VulkanSurface(void* instance, void* surface);  // VkInstance, VkSurfaceKHR*

int VirtualKey(const SDL_KeyboardEvent& e);  // Windows' number for the key, 0 for one it has none for

// ImGui
void UiEvent(const SDL_Event& e);
void UiSize(int w, int h);
void UiNewFrame();  // before ImGui::NewFrame, with the size of the last UiSize
// drawn with SDL's renderer, for the setup window and the launcher
bool UiRendererInit(SDL_Renderer* r);
void UiRendererDraw(SDL_Renderer* r);
void UiRendererShutdown();

}  // namespace host
