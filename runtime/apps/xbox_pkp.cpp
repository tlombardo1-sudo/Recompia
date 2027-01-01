// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox Dev Mode: the solo game's app entry. Finds the game folder (exefs\ and romfs\), then runs the desktop startup
// (game-build/src/pkp_stub.cpp with main renamed to pkp_stub_main, into pkp_main.cpp) on the view's thread.
// Notes go to LocalState\xbox.txt, the runtime's log to LocalState\pkp.log.
#if defined(NXRT_UWP)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include <cstdio>
#include <cstdlib>
#include <string>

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
            // Tell the game it has less memory, so it asks for a smaller heap: the sizes the Android build uses on 12 GB phones.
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
            _putenv("NXRT_NVN_SHOT_FRAMES=450,600:3600:300");
            // Paint frames 300 to 599 (about five seconds) magenta on their way to the screen, to test that way.
            _putenv("NXRT_NVN_TEST_FRAMES=300:599");
            // Trace two later frames, with the render targets copied after some of their draws.
            _putenv("NXRT_NVN_TRACE_FRAME=1800,2700");
            _putenv("NXRT_NVN_TRACE_SNAP=1,10,50,150,400");
            // The graphics driver's own notes (failed pipelines) beside the other logs.
            _wremove((local + L"\\dzn.log").c_str());
            _putenv(("NXRT_DZN_LOG=" + winrt::to_string(local + L"\\dzn.log")).c_str());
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
