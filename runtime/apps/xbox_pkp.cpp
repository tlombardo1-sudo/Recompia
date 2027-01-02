// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox Dev Mode: the solo game's app entry. Finds the game folder (exefs\ and romfs\), then runs the desktop startup
// (game-build/src/pkp_stub.cpp with main renamed to pkp_stub_main, into pkp_main.cpp) on the view's thread.
// Notes go to LocalState\xbox.txt, the runtime's log to LocalState\pkp.log.
#if defined(NXRT_UWP)
#include "nxrt/memory.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include <windows.h>
#include <zstd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

int pkp_stub_main(int argc, char** argv);

using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::UI::Core;

namespace {

std::wstring g_notes;

void note(const std::wstring& s) {
    FILE* f = nullptr;
    if (!_wfopen_s(&f, g_notes.c_str(), L"a") && f) {
        std::fwprintf(f, L"%ls\n", s.c_str());
        std::fclose(f);
    }
}

bool has_game(const std::wstring& dir) {
    const DWORD a = GetFileAttributesW((dir + L"\\exefs\\main").c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// LocalState\game first, then a "recompia" folder at the top of a USB drive.
std::wstring find_game(const std::wstring& local) {
    std::wstring dir = local + L"\\game";
    note(L"looking in " + dir);
    if (has_game(dir)) return dir;
    for (wchar_t letter = L'D'; letter <= L'K'; ++letter) {
        dir = std::wstring(1, letter) + L":\\recompia";
        if (has_game(dir)) return dir;
    }
    return L"";
}

// Diagnostic: when commit runs low, write what the game's heap holds to LocalState\\heap.txt: how much of it is all
// zeros and how far a sample of it compresses. Says whether idle memory could be given back or held compressed.
bool copy_chunk(void* to, const void* from, size_t n) {
    __try {
        std::memcpy(to, from, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void scan_heap(const std::wstring& path, unsigned long long left_mib, ZSTD_CCtx* ctx, std::vector<char>& in, std::vector<char>& out) {
    const char* const base = reinterpret_cast<const char*>(0x7800000000ull);
    const char* const end = base + (9216ull << 20);
    unsigned long long committed = 0, zero = 0, sampled = 0, packed = 0, n = 0;
    for (const char* p = base; p < end;) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(p, &m, sizeof m)) break;
        const char* stop = std::min(end, static_cast<const char*>(m.BaseAddress) + m.RegionSize);
        const bool readable = m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD));
        for (; readable && p + in.size() <= stop; p += in.size()) {
            if (!copy_chunk(in.data(), p, in.size())) continue;
            committed += in.size();
            if (in[0] == 0 && std::memcmp(in.data(), in.data() + 1, in.size() - 1) == 0) {
                zero += in.size();
            } else if (n++ % 8 == 0) {
                const size_t c = ZSTD_compressCCtx(ctx, out.data(), out.size(), in.data(), in.size(), 1);
                sampled += in.size();
                packed += ZSTD_isError(c) ? in.size() : c;
            }
        }
        p = stop;
    }
    FILE* f = nullptr;
    if (!_wfopen_s(&f, path.c_str(), L"a") && f) {
        std::fwprintf(f, L"commit left %llu MiB: heap committed %llu MiB, all zero %llu MiB, sample of the rest %llu MiB compresses to %llu MiB\n",
                      left_mib, committed >> 20, zero >> 20, sampled >> 20, packed >> 20);
        std::fclose(f);
    }
}

void watch_heap(std::wstring path) {
    // Everything is allocated now, while there is memory.
    std::vector<char> in(64 * 1024), out(ZSTD_compressBound(64 * 1024));
    ZSTD_CCtx* ctx = ZSTD_createCCtx();
    if (!ctx) return;
    ZSTD_compressCCtx(ctx, out.data(), out.size(), in.data(), in.size(), 1);
    const unsigned long long marks[] = {1536, 768, 320};
    ULONGLONG last_release = 0;
    for (size_t next = 0;;) {
        Sleep(200);
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof ms;
        if (!GlobalMemoryStatusEx(&ms)) continue;
        const unsigned long long left = ms.ullAvailPageFile >> 20;
        if (next < 3 && left < marks[next]) {
            scan_heap(path, left, ctx, in, out);
            ++next;
        }
        // Short of memory: give back heap pages that hold only zeros (every few seconds: a page must be zero twice).
        if (left < 2048 && GetTickCount64() - last_release >= 3000) {
            const unsigned long long given = nxrt::mem::release_zero_pages() >> 20;
            last_release = GetTickCount64();
            FILE* f = nullptr;
            if (given && !_wfopen_s(&f, path.c_str(), L"a") && f) {
                std::fwprintf(f, L"commit left %llu MiB: gave back %llu MiB of zero pages\n", left, given);
                std::fclose(f);
            }
        }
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
        const std::wstring local{winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()};
        g_notes = local + L"\\xbox.txt";
        _wremove(g_notes.c_str());
        CoreWindow::GetForCurrentThread().Activate();
        using winrt::Windows::System::MemoryManager;
        note(L"app memory limit " + std::to_wstring(MemoryManager::AppMemoryUsageLimit() >> 20) + L" MiB");
        const std::wstring game = find_game(local);
        if (game.empty()) {
            note(L"no game folder: need exefs\\main in LocalState\\game or <USB>:\\recompia");
        } else {
            note(L"game folder: " + game);
            _putenv("NXRT_GFX_VULKAN_ICD=vulkan_dzn.dll");
            // The game asks for a 10.4 GiB heap and the app may commit 5120 MiB (GPU memory included): charge a heap page
            // only when the game first touches it ([memory] lazy_commit, mem/lazy_commit.h).
            _putenv("NXRT_MEMORY_LAZY_COMMIT=on");
            // A section (the runtime's usual heap) can only be committed up to 896 MiB here (Series X, app type Game), private
            // memory up to 4992 MiB: keep the heap in private memory. No alias views of it then, as on Linux.
            _putenv("NXRT_MEMORY_HEAP_SECTION=0");
            // Tell the game it has less memory, so it asks for a smaller heap: the sizes the Android build uses on 12 GB phones. (At 8192 the game exits at boot here.)
            _putenv("NXRT_MEMORY_HEAP_GB=9");
            _putenv("NXRT_MEMORY_APP_MEMORY_MB=8704");
            // %APPDATA% is not writable for the app: saves go beside the game.
            _putenv(("NXRT_FS_SAVE_DIR=" + winrt::to_string(game) + "\\save").c_str());
            // Record what holds the memory, twice a second, in LocalState\memory.txt ([diag] soak_csv: one JSON line each).
            _wremove((local + L"\\memory.txt").c_str());
            _putenv(("NXRT_DIAG_SOAK_CSV=" + winrt::to_string(local + L"\\memory.txt")).c_str());
            _putenv("NXRT_DIAG_SOAK_INTERVAL_S=0.5");
            // The smallest shader preload (the runtime keeps at least 64 MiB), as the Android build asks for on low memory.
            _putenv("NXRT_NVN_SHADER_PRELOAD_MB=0");
            // Diagnostic: save the presented picture as a PNG now and then (LocalState\\shots), and log every draw of one frame
            // with what its render targets hold ([nvn] shot_frames / trace_frame).
            CreateDirectoryW((local + L"\\shots").c_str(), nullptr);
            _putenv(("NXRT_NVN_SHOT_DIR=" + winrt::to_string(local + L"\\shots")).c_str());
            _putenv("NXRT_NVN_SHOT_FRAMES=600:3600:600");
            // The graphics driver's own notes (failed pipelines) beside the other logs.
            _wremove((local + L"\\dzn.log").c_str());
            _putenv(("NXRT_DZN_LOG=" + winrt::to_string(local + L"\\dzn.log")).c_str());
            // Trial against running out of memory: the game's lighter handheld settings, and smaller textures on the GPU.
            _putenv("NXRT_AM_OPERATION_MODE=handheld");
            _putenv("NXRT_GFX_BC_DECODE_SMALL=true");
            _putenv("NXRT_GFX_TEXTURE_CAP=2");
            _putenv("NXRT_GFX_TEXTURE_CAP_MIN_PX=256");
            _wremove((local + L"\\heap.txt").c_str());
            std::thread(watch_heap, local + L"\\heap.txt").detach();
            std::string args[] = {"pkp", "--game", winrt::to_string(game), "--log", winrt::to_string(local + L"\\pkp.log"), "--window"};
            char* argv[] = {args[0].data(), args[1].data(), args[2].data(), args[3].data(), args[4].data(), args[5].data(), nullptr};
            const int code = pkp_stub_main(6, argv);
            note(L"the game startup returned " + std::to_wstring(code));
        }
        // stay up, so the notes and log can be fetched through the Device Portal
        for (;;) CoreWindow::GetForCurrentThread().Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
    }
};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment();
    CoreApplication::Run(winrt::make<View>());
    return 0;
}
#endif
