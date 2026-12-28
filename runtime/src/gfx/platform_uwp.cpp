// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox / UWP platform layer (nxrt/platform.h): the app's CoreWindow as the one full-screen window, controllers through
// Windows.Gaming.Input. No keyboard, mouse or touch. Call everything from the view's thread.
#if defined(NXRT_UWP)
#define VK_USE_PLATFORM_WIN32_KHR
#include <volk.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#include "nxrt/input.h"
#include "nxrt/platform.h"

namespace nxrt::platform {
namespace {

namespace wgi = winrt::Windows::Gaming::Input;
using winrt::Windows::UI::Core::CoreProcessEventsOption;
using winrt::Windows::UI::Core::CoreWindow;

constexpr int kWidth = 1920, kHeight = 1080;   // the size the patched Vulkan driver gives its swapchain

struct Pad {
    uint32_t id = 0;
    wgi::Gamepad pad{nullptr};
    GamepadRaw last;
};

bool g_init = false, g_quit = false, g_pads_wanted = true;
CoreWindow g_window{nullptr};
std::vector<Pad> g_pads;
uint32_t g_next_id = 1;

// Bit numbers are SDL_GamepadButton values, axes are SDL_GamepadAxis order (platform.h).
GamepadRaw read(const wgi::Gamepad& pad) {
    using B = wgi::GamepadButtons;
    const wgi::GamepadReading r = pad.GetCurrentReading();
    static constexpr B map[] = {B::A, B::B, B::X, B::Y, B::View, B::None, B::Menu, B::LeftThumbstick, B::RightThumbstick,
                                B::LeftShoulder, B::RightShoulder, B::DPadUp, B::DPadDown, B::DPadLeft, B::DPadRight};
    GamepadRaw out;
    for (int i = 0; i < 15; ++i)
        if ((r.Buttons & map[i]) != B::None) out.buttons |= 1u << i;
    auto stick = [](double v) { return static_cast<int16_t>(std::clamp(v, -1.0, 1.0) * 32767.0); };
    out.axes[0] = stick(r.LeftThumbstickX);
    out.axes[1] = stick(-r.LeftThumbstickY);   // SDL: down is positive
    out.axes[2] = stick(r.RightThumbstickX);
    out.axes[3] = stick(-r.RightThumbstickY);
    out.axes[4] = stick(r.LeftTrigger);
    out.axes[5] = stick(r.RightTrigger);
    return out;
}

input::Event event(input::EventType type) {
    input::Event e;
    e.type = type;
    e.timestamp_ns = ticks_ns();
    return e;
}

int poll_pads() {
    int events = 0;
    const auto now = wgi::Gamepad::Gamepads();
    for (size_t i = 0; i < g_pads.size();) {
        uint32_t at = 0;
        if (now.IndexOf(g_pads[i].pad, at)) { ++i; continue; }
        auto e = event(input::EventType::GamepadRemoved);
        e.u.gamepad.id = g_pads[i].id;
        input::gamepad_remove_info(g_pads[i].id);
        input::queue_push(e);
        g_pads.erase(g_pads.begin() + i);
        ++events;
    }
    for (const wgi::Gamepad& pad : now) {
        if (std::any_of(g_pads.begin(), g_pads.end(), [&](const Pad& p) { return p.pad == pad; })) continue;
        g_pads.push_back({g_next_id++, pad, {}});
        input::GamepadInfo info;
        info.id = g_pads.back().id;
        std::snprintf(info.name, sizeof info.name, "Xbox controller");
        info.rumble = true;
        info.kind = input::PadKind::Xbox;
        info.player = static_cast<int>(g_pads.size()) - 1;
        input::gamepad_set_info(info);
        auto e = event(input::EventType::GamepadAdded);
        e.u.gamepad.id = info.id;
        input::queue_push(e);
        ++events;
    }
    for (Pad& p : g_pads) {
        const GamepadRaw cur = read(p.pad);
        const uint32_t changed = cur.buttons ^ p.last.buttons;
        for (int b = 0; b < 15; ++b) {
            if (!(changed & (1u << b))) continue;
            auto e = event(cur.buttons & (1u << b) ? input::EventType::GamepadButtonDown : input::EventType::GamepadButtonUp);
            e.u.gpbutton.id = p.id;
            e.u.gpbutton.button = static_cast<uint8_t>(b);
            input::queue_push(e);
            ++events;
        }
        for (int a = 0; a < 6; ++a) {
            if (cur.axes[a] == p.last.axes[a]) continue;
            auto e = event(input::EventType::GamepadAxis);
            e.u.gpaxis.id = p.id;
            e.u.gpaxis.axis = static_cast<uint8_t>(a);
            e.u.gpaxis.value = cur.axes[a];
            input::queue_push(e);
            ++events;
        }
        p.last = cur;
    }
    return events;
}

const Pad* find(uint32_t id) {
    for (const Pad& p : g_pads)
        if (p.id == id) return &p;
    return nullptr;
}

}  // namespace

bool init(const InitOptions& opt) {
    g_pads_wanted = opt.gamepads;
    g_init = true;
    return true;
}
void shutdown() {
    destroy_window();
    for (const Pad& p : g_pads) input::gamepad_remove_info(p.id);
    g_pads.clear();
    g_init = false;
}
bool initialised() { return g_init; }

bool create_window(const WindowDesc&) {
    g_window = CoreWindow::GetForCurrentThread();
    if (!g_window) return false;
    g_window.Closed([](auto&&, auto&&) { g_quit = true; });
    g_window.Activate();
    pump_events();
    return true;
}
void destroy_window() { g_window = nullptr; }
bool has_window() { return static_cast<bool>(g_window); }
void* native_window() { return winrt::get_abi(g_window); }
void* native_hwnd() { return winrt::get_abi(g_window); }   // the patched driver reads this as the CoreWindow
void set_window_title(const char*) {}
void pixel_size(int* w, int* h) {
    if (w) *w = g_window ? kWidth : 0;
    if (h) *h = g_window ? kHeight : 0;
}
uint64_t surface_generation() { return 0; }
bool surface_replaceable() { return false; }
bool set_window_size(int, int) { return false; }
bool minimized() { return false; }
int window_modes() { return kModeBorderless; }
bool landscape_only() { return false; }
bool portrait() { return false; }
bool focused() { return true; }
bool visible() { return has_window(); }

bool set_fullscreen(FullscreenMode mode, int, int, float) { return mode == FullscreenMode::Borderless; }
FullscreenMode fullscreen_mode() { return FullscreenMode::Borderless; }
bool describe_window(char* out, int cap) {
    if (!out || cap <= 0) return false;
    std::snprintf(out, static_cast<size_t>(cap), has_window() ? "Xbox CoreWindow %dx%d" : "no window", kWidth, kHeight);
    return has_window();
}
float display_refresh_hz() { return 60.f; }
float display_current_hz() { return 60.f; }
std::vector<float> display_refresh_rates() { return has_window() ? std::vector<float>{60.f} : std::vector<float>{}; }
void set_frame_rate(float) {}
float refresh_rate_for(double) { return 60.f; }
bool display_adaptive_refresh() { return false; }
bool window_hdr(WindowHdr* out) {
    if (!out || !has_window()) return false;
    *out = WindowHdr{};
    return true;
}
int display_count() { return 1; }
bool display_name(int number, char* out, int cap) {
    if (!out || cap <= 0) return false;
    std::snprintf(out, static_cast<size_t>(cap), "%s", number == 1 ? "TV" : "");
    return number == 1;
}
int window_display() { return has_window() ? 1 : 0; }
bool move_to_display(int number) { return number == 1; }
bool display_work_area(int number, Rect* out) { return display_bounds(number, out); }
bool display_bounds(int number, Rect* out) {
    if (!out || (number != 0 && number != 1)) return false;
    *out = {0, 0, kWidth, kHeight};
    return true;
}
bool place_window(const Rect&) { return false; }
bool window_rect(Rect* out) { return has_window() && display_bounds(1, out); }
void set_window_focusable(bool) {}

bool set_relative_mouse(bool) { return false; }
bool relative_mouse() { return false; }
void set_cursor_visible(bool) {}
void set_text_input(bool) {}
bool relative_mouse_is_raw() { return false; }

bool gamepad_poll(uint32_t id, GamepadRaw* out) {
    const Pad* p = find(id);
    if (!p || !out) return false;
    *out = read(p->pad);
    return true;
}
bool gamepad_sensors(uint32_t, float[3], float[3]) { return false; }   // Xbox pads have no gyro
bool gamepad_rumble(uint32_t id, uint16_t low, uint16_t high, uint32_t) {
    const Pad* p = find(id);
    if (!p) return false;
    wgi::GamepadVibration v{};
    v.LeftMotor = low / 65535.0;
    v.RightMotor = high / 65535.0;
    p->pad.Vibration(v);   // TODO: stop after duration_ms; for now until the next call
    return true;
}
void haptic(int) {}
bool direct_touch_present() { return false; }

int pump_events(bool wait, int) {
    if (g_window)
        g_window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
    const int n = g_init && g_pads_wanted ? poll_pads() : 0;
    if (wait && !n) Sleep(10);
    return n;
}
bool quit_requested() { return g_quit; }
void clear_quit() { g_quit = false; }
void request_quit() { g_quit = true; }

uint64_t ticks_ns() {
    static const auto freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return static_cast<uint64_t>(f.QuadPart); }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    const uint64_t q = static_cast<uint64_t>(t.QuadPart);
    return q / freq * 1000000000ull + q % freq * 1000000000ull / freq;
}

const char* const* vulkan_instance_extensions(uint32_t* count) {
    static const char* const names[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    if (count) *count = 2;
    return names;
}
bool create_vulkan_surface(void* vk_instance, uint64_t* surface_out) {
    if (!g_window || !surface_out) return false;
    VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    ci.hwnd = static_cast<HWND>(native_hwnd());
    VkSurfaceKHR surface{};
    if (vkCreateWin32SurfaceKHR(static_cast<VkInstance>(vk_instance), &ci, nullptr, &surface) != VK_SUCCESS) return false;
    *surface_out = (uint64_t)surface;
    return true;
}
void destroy_vulkan_surface(void* vk_instance, uint64_t surface) {
    if (surface) vkDestroySurfaceKHR(static_cast<VkInstance>(vk_instance), (VkSurfaceKHR)surface, nullptr);
}

}  // namespace nxrt::platform
#endif
