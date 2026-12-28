// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox / UWP: SDL has no UWP build, and the renderer and play layer call a few of its functions outside platform.h.
// The clocks work; the rest reports failure (no PNG files, no clipboard, no key names, no virtual gamepads).
#if defined(NXRT_UWP)
#include <SDL3/SDL.h>

#include <cstdlib>

static Uint64 nx_ticks_ns() {
    static const Uint64 freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return static_cast<Uint64>(f.QuadPart); }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    const Uint64 q = static_cast<Uint64>(t.QuadPart);
    return q / freq * 1000000000ull + q % freq * 1000000000ull / freq;
}
Uint64 SDL_GetTicksNS() { return nx_ticks_ns(); }
Uint64 SDL_GetTicks() { return nx_ticks_ns() / 1000000ull; }

const char* SDL_GetError() { return "not available on Xbox"; }
void SDL_free(void* mem) { std::free(mem); }
char* SDL_GetClipboardText() { return static_cast<char*>(std::calloc(1, 1)); }

SDL_Surface* SDL_CreateSurfaceFrom(int, int, SDL_PixelFormat, void*, int) { return nullptr; }
SDL_Surface* SDL_ConvertSurface(SDL_Surface*, SDL_PixelFormat) { return nullptr; }
void SDL_DestroySurface(SDL_Surface*) {}
SDL_Surface* SDL_LoadPNG(const char*) { return nullptr; }
bool SDL_SavePNG(SDL_Surface*, const char*) { return false; }

SDL_Scancode SDL_GetScancodeFromName(const char*) { return SDL_SCANCODE_UNKNOWN; }
const char* SDL_GetScancodeName(SDL_Scancode) { return ""; }
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode, SDL_Keymod, bool) { return 0; }
bool SDL_PushEvent(SDL_Event*) { return false; }

SDL_JoystickID SDL_AttachVirtualJoystick(const SDL_VirtualJoystickDesc*) { return 0; }
bool SDL_DetachVirtualJoystick(SDL_JoystickID) { return false; }
SDL_Joystick* SDL_OpenJoystick(SDL_JoystickID) { return nullptr; }
bool SDL_SetJoystickVirtualButton(SDL_Joystick*, int, bool) { return false; }
bool SDL_SendJoystickVirtualSensorData(SDL_Joystick*, SDL_SensorType, Uint64, const float*, int) { return false; }
void SDL_UpdateJoysticks() {}
void SDL_CloseJoystick(SDL_Joystick*) {}
bool SDL_SetJoystickVirtualAxis(SDL_Joystick*, int, Sint16) { return false; }
#endif
