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

std::wstring mib(unsigned long long bytes) { return std::to_wstring(bytes >> 20) + L" MiB"; }

// Commits `base` in 128 MiB steps until Windows refuses or 6 GiB, and returns how much it took. Nothing is touched.
unsigned long long commit_until_refused(char* base, unsigned long& error) {
    constexpr unsigned long long kStep = 128ull << 20, kMost = 6ull << 30;
    unsigned long long done = 0;
    error = 0;
    while (done < kMost) {
        if (!VirtualAllocFromApp(base + done, static_cast<SIZE_T>(kStep), MEM_COMMIT, PAGE_READWRITE)) {
            error = GetLastError();
            break;
        }
        done += kStep;
    }
    return done;
}

// How much this app can really commit, as the two kinds of memory the runtime's heap can be: a section, or private memory.
void memory_ceiling() {
    using winrt::Windows::System::MemoryManager;
    note(L"app memory limit " + mib(MemoryManager::AppMemoryUsageLimit()) + L", in use " + mib(MemoryManager::AppMemoryUsage()));
    constexpr unsigned long long kSize = 8ull << 30;
    unsigned long error = 0;
    if (HANDLE sec = CreateFileMappingFromApp(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE | SEC_RESERVE, kSize, nullptr)) {
        if (void* view = MapViewOfFileFromApp(sec, FILE_MAP_ALL_ACCESS, 0, 0)) {
            const unsigned long long got = commit_until_refused(static_cast<char*>(view), error);
            note(L"section memory: " + mib(got) + L" committed, error " + std::to_wstring(error));
            UnmapViewOfFile(view);
        }
        CloseHandle(sec);
    }
    if (void* p = VirtualAllocFromApp(nullptr, static_cast<SIZE_T>(kSize), MEM_RESERVE, PAGE_NOACCESS)) {
        const unsigned long long got = commit_until_refused(static_cast<char*>(p), error);
        note(L"private memory: " + mib(got) + L" committed, error " + std::to_wstring(error));
        VirtualFree(p, 0, MEM_RELEASE);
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
        memory_ceiling();
        const std::wstring game = find_game(local);
        if (game.empty()) {
            note(L"no game folder: need exefs\\main in LocalState\\game or <USB>:\\recompia");
        } else {
            note(L"game folder: " + game);
            _putenv("NXRT_GFX_VULKAN_ICD=vulkan_dzn.dll");
            // The game asks for a 10.4 GiB heap and the app may commit 5120 MiB (GPU memory included): charge a heap page
            // only when the game first touches it ([memory] lazy_commit, mem/lazy_commit.h).
            _putenv("NXRT_MEMORY_LAZY_COMMIT=on");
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
