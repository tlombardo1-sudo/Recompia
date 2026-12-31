// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox Dev Mode: the graphics shell's test scene (apps/gfx_demo.cpp) as a UWP app, on Mesa's vulkan_dzn.dll.
// First the memory layout the game needs, then the scene. Background: green = settings written to the game on the USB, yellow = not written, red = memory failed.
// Left stick moves the square, right trigger grows it, A shows purple while held.
// Steps are written to LocalState\xbox.txt (and nxrt.log).
#if defined(NXRT_UWP)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "nxrt/config.h"
#include "nxrt/log.h"
#include "nxrt/memory.h"
#include "nxrt/nvn.h"
#include "nxrt/platform.h"
#include "nxrt/scene.h"

using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::UI::Core;

static std::wstring g_notes;
static bool g_usb_ok = false;

// Opened and closed per line: whatever was reached is on disk even if the next step crashes.
static void note(const std::string& s) {
    NXLOG_I("xbox", "%s", s.c_str());
    FILE* f = nullptr;
    if (!_wfopen_s(&f, g_notes.c_str(), L"a") && f) {
        std::fprintf(f, "%s\n", s.c_str());
        std::fclose(f);
    }
}
static bool step(const char* what, bool ok) {
    note(std::string(ok ? "PASS  " : "FAIL  ") + what);
    return ok;
}

// gfx_demo.cpp's --selftest: the guest address space without the game.
static bool memory_test() {
    namespace mem = nxrt::mem;
    note("memory test starts");
    if (!step("mem::init (stack and kernel regions)", mem::init())) return false;
    bool ok = step("6 GiB heap section", mem::heap_create(6ull << 30));
    const bool committed = ok && step("commit 1 MiB of it", mem::heap_commit(0, 1 << 20));
    const uint64_t alias = committed ? mem::heap_alias(0, 1 << 16) : 0;
    ok = step("second view of the heap", alias != 0) && committed && ok;
    if (alias) {
        *reinterpret_cast<volatile uint8_t*>(alias) = 0x5a;
        ok = step("write through the view", *reinterpret_cast<volatile uint8_t*>(alias) == 0x5a) && ok;
    }
    struct Image { uint64_t base, size; const char* name; };
    const Image images[] = {{mem::kMainBase, 0x3d20000ull, "main image"}, {mem::kSdkBase, 0xff0000ull, "sdk image"},
                            {mem::kSdkBase + 0x100000000ull, 0x140000ull, "subsdk0 image"},
                            {mem::kSdkBase + 0x200000000ull, 0x20000ull, "rtld image"}};
    for (const Image& im : images) {
        const bool r = mem::reserve_fixed(im.base, im.size, im.name) && mem::commit(im.base, im.size);
        if (r)
            for (uint64_t off = 0; off < im.size; off += 0x1000) *reinterpret_cast<volatile uint8_t*>(im.base + off) = 0x11;
        ok = step(im.name, r) && ok;
    }
    return ok;
}

// Called once a frame, after the window's events have been pumped.
// Can the game use the USB drive? It reads its files there and writes saves and caches beside them. For each drive: list it,
// read from one file (nothing of it is logged), then make <drive>:\recompia and write, read back and delete a file in it,
// with the same C file calls the runtime uses.
// Settings for the game on Xbox, written to pkp.ini in its folder on the USB (there is no other way in without a PC).
// The game gets memory only as it first touches it, and is told the sizes the Android build uses on 12 GB phones.
// Other settings already in the file are kept.
static bool write_game_settings(const std::string& dir) {
    if (GetFileAttributesA((dir + "\\exefs\\main").c_str()) == INVALID_FILE_ATTRIBUTES) {
        note("  no game in " + dir + " (no exefs\\main)");
        return false;
    }
    const std::string path = dir + "\\pkp.ini";
    std::string kept, line;
    FILE* f = nullptr;
    if (!fopen_s(&f, path.c_str(), "rb") && f) {
        auto keep = [&] {
            const size_t a = line.find_first_not_of(" \t");
            bool ours = false;
            for (const char* key : {"lazy_commit", "heap_gb", "app_memory_mb", "save_dir", "texture_cap", "shadow_map_scale",
                                    "shadow_block_mb", "pool_copy_mb", "pool_copy_spare_mb", "upload_slot_kb", "tex_prep_mb"})
                ours = ours || (a != std::string::npos && !line.compare(a, std::strlen(key), key));
            if (!ours) kept += line + "\n";
            line.clear();
        };
        for (int c; (c = std::fgetc(f)) != EOF;) {
            if (c == '\n') keep();
            else if (c != '\r') line += static_cast<char>(c);
        }
        if (!line.empty()) keep();
        std::fclose(f);
    }
    kept += "[memory]\nlazy_commit = on\nheap_gb = 9\napp_memory_mb = 8704\n";
    // The default save folder (%APPDATA%) is not writable for the app, so the game stops when it makes its save: keep saves
    // beside the game.
    kept += "[fs]\nsave_dir = " + dir + "\\save\n";
    // The app may commit 5120 MiB, graphics memory included, and the game ran out: smaller textures, shadows and buffers
    // (the first three as the Android build's low memory profile).
    kept += "[gfx]\ntexture_cap = 2\ntexture_cap_min_px = 256\nshadow_map_scale = 0.25\nshadow_block_mb = 16\n";
    kept += "[nvn]\npool_copy_mb = 384\npool_copy_spare_mb = 0\nupload_slot_kb = 2048\ntex_prep_mb = 128\n";
    f = nullptr;
    bool ok = !fopen_s(&f, path.c_str(), "wb") && f && std::fwrite(kept.data(), 1, kept.size(), f) == kept.size();
    if (f) ok = !std::fclose(f) && ok;
    return step("  game settings written to pkp.ini", ok);
}

static bool usb_test() {
    note("USB test starts");
    bool good = false;
    for (char letter = 'D'; letter <= 'K'; ++letter) {
        const std::string root = std::string(1, letter) + ":\\";
        WIN32_FIND_DATAA fd{};
        HANDLE find = FindFirstFileExA((root + "*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
        if (find == INVALID_HANDLE_VALUE) continue;
        note("drive " + root);
        std::string file;
        do {
            if (!(fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) &&
                fd.nFileSizeLow && !std::strstr(fd.cFileName, "key")) { file = fd.cFileName; break; }
        } while (FindNextFileA(find, &fd));
        FindClose(find);
        bool read_ok = true;
        if (!file.empty()) {
            FILE* f = nullptr;
            char byte = 0;
            read_ok = !fopen_s(&f, (root + file).c_str(), "rb") && f && std::fread(&byte, 1, 1, f) == 1;
            if (f) std::fclose(f);
            step("  read an existing file", read_ok);
        }
        const std::string dir = root + "recompia";
        const bool made = CreateDirectoryA(dir.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
        if (!step("  folder recompia", made)) { note("  error " + std::to_string(GetLastError())); continue; }
        const std::string path = dir + "\\write_test.tmp";
        FILE* f = nullptr;
        bool wrote = !fopen_s(&f, path.c_str(), "wb") && f && std::fwrite("recompia", 1, 8, f) == 8;
        if (f) wrote = !std::fclose(f) && wrote;
        step("  write a file", wrote);
        char back[8]{};
        f = nullptr;
        const bool reread = wrote && !fopen_s(&f, path.c_str(), "rb") && f && std::fread(back, 1, 8, f) == 8 && !std::memcmp(back, "recompia", 8);
        if (f) std::fclose(f);
        step("  read it back", reread);
        if (wrote) step("  delete it", DeleteFileA(path.c_str()) != 0);
        good = (read_ok && reread && write_game_settings(dir)) || good;
    }
    step("game folder found and settings written", good);
    return good;
}

static void controls(bool memory_ok) {
    auto& c = nxrt::gfx::scene_control();
    c.clear[0] = memory_ok ? 0.02f : 0.35f;
    c.clear[1] = memory_ok ? 0.22f : 0.02f;
    c.clear[2] = 0.05f;
    if (memory_ok && !g_usb_ok) { c.clear[0] = 0.35f; c.clear[1] = 0.25f; c.clear[2] = 0.0f; }   // yellow: settings not written
    nxrt::platform::GamepadRaw pad;
    for (uint32_t id = 1; id <= 16; ++id) {
        if (!nxrt::platform::gamepad_poll(id, &pad)) continue;
        auto axis = [&](int i) {
            const float v = pad.axes[i] / 32767.0f;
            return v > -0.15f && v < 0.15f ? 0.0f : v;   // dead zone
        };
        c.x = std::clamp(c.x + axis(0) * 0.02f, -1.0f, 1.0f);
        c.y = std::clamp(c.y + axis(1) * 0.02f, -1.0f, 1.0f);   // stick down = down (Vulkan NDC y points down)
        c.size = 0.4f + 0.45f * (pad.axes[5] / 32767.0f);
        if (pad.buttons & 1u) { c.clear[0] = 0.25f; c.clear[1] = 0.02f; c.clear[2] = 0.3f; }   // A
        break;
    }
}

struct View : winrt::implements<View, IFrameworkViewSource, IFrameworkView> {
    IFrameworkView CreateView() { return *this; }
    void Initialize(CoreApplicationView const& v) {
        v.Activated([](auto&&, auto&&) { CoreWindow::GetForCurrentThread().Activate(); });
    }
    void SetWindow(CoreWindow const&) {}
    void Load(winrt::hstring const&) {}
    void Uninitialize() {}
    void Run() {
        const std::wstring dir{winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()};
        const std::string log = winrt::to_string(dir + L"\\nxrt.log");
        nxrt::LogOptions lo;
        lo.path = log.c_str();
        nxrt::log_init(lo);
        g_notes = dir + L"\\xbox.txt";
        _wremove(g_notes.c_str());
        const bool memory_ok = memory_test();
        g_usb_ok = usb_test();
        nxrt::config_set("gfx", "vulkan_icd", "vulkan_dzn.dll");
        nxrt::nvn::install();
        nxrt::gfx::SceneRunDesc d;
        d.headless = false;
        d.frames = 0;
        d.per_frame = [memory_ok](uint64_t frame, nxrt::gfx::Renderer&) {
            if (frame == 0) note("first frame");
            controls(memory_ok);
        };
        const nxrt::gfx::SceneRunResult r = nxrt::gfx::run_scene(d);
        NXLOG_I("xbox", "scene ended: %s, %llu frames", r.ok ? "ok" : r.error.c_str(), static_cast<unsigned long long>(r.frames));
        nxrt::log_flush();
        // stay up on failure, so the log can be fetched through the Device Portal
        for (;;) CoreWindow::GetForCurrentThread().Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
    }
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment();
    CoreApplication::Run(winrt::make<View>());
    return 0;
}
#endif
