// Xbox: can the app run a compiler (Zig, as the Windows release uses) and the code it makes? Results on screen and in
// LocalState\compiler.txt.
// Xbox Dev Mode feasibility probe for the Recompia runtime. Reads no file contents.
#include <vector>
#include <string>
#include <winrt/Windows.ApplicationModel.h>
#include <windows.h>
#include <memoryapi.h>
#include <fileapifromapp.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>

using namespace winrt;
using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::UI::Core;

static std::wstring g_report;

static std::wstring g_local;

static void line(const wchar_t* fmt, ...) {
    wchar_t buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    g_report += buf;
    g_report += L"\n";
    FILE* f = nullptr;   // after every line: a crash must not lose what came before
    if (!g_local.empty() && !_wfopen_s(&f, (g_local + L"\\compiler.txt").c_str(), L"w, ccs=UTF-8") && f) {
        fputws(g_report.c_str(), f);
        fclose(f);
    }
}

// A system function the app's import library may not have: looked up in the module that holds CloseHandle.
template <class Fn> static Fn system_fn(const char* name) {
    MEMORY_BASIC_INFORMATION mbi{};
    VirtualQuery(reinterpret_cast<const void*>(&CloseHandle), &mbi, sizeof mbi);
    return reinterpret_cast<Fn>(GetProcAddress(static_cast<HMODULE>(mbi.AllocationBase), name));
}

// Runs a program from the package, its output into LocalState\out.txt; the first lines go on screen.
static bool run(const wchar_t* what, const std::wstring& exe, const std::wstring& args) {
    using CreateProcessFn = BOOL(WINAPI*)(LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID,
                                          LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION);
    const auto create = system_fn<CreateProcessFn>("CreateProcessW");
    if (!create) { line(L"FAIL  %s: no CreateProcessW", what); return false; }
    const std::wstring out = g_local + L"\\out.txt";
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    CREATEFILE2_EXTENDED_PARAMETERS p{};
    p.dwSize = sizeof p;
    p.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    p.lpSecurityAttributes = &sa;
    HANDLE log = CreateFile2(out.c_str(), GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, &p);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = log;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    const ULONGLONG start = GetTickCount64();
    const BOOL started = create(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, g_local.c_str(), &si, &pi);
    DWORD code = GetLastError();
    if (started) {
        const DWORD waited = WaitForSingleObject(pi.hProcess, 10 * 60 * 1000);
        code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        if (waited != WAIT_OBJECT_0) line(L"      still running after 10 minutes");
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(log);
    line(L"%s  %s: %s 0x%08lX, %.1f s", started && code == 0 ? L"PASS" : L"FAIL", what, started ? L"exit" : L"did not start, error",
         code, (GetTickCount64() - start) / 1000.0);
    FILE* f = nullptr;
    if (!_wfopen_s(&f, out.c_str(), L"r") && f) {
        char text[400];
        for (int i = 0; i < 8 && fgets(text, sizeof text, f); ++i) line(L"      %hs", std::string(text).substr(0, strcspn(text, "\r\n")).c_str());
        fclose(f);
    }
    return started && code == 0;
}

// Maps a DLL that imports nothing into memory the app makes executable (codeGeneration), and calls add(2, 3) in it.
static void load_and_call(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) { line(L"FAIL  no compiled DLL to load"); return; }
    std::vector<unsigned char> file;
    unsigned char chunk[4096];
    for (size_t n; (n = fread(chunk, 1, sizeof chunk, f)) != 0;) file.insert(file.end(), chunk, chunk + n);
    fclose(f);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(file.data() + dos->e_lfanew);
    const auto& opt = nt->OptionalHeader;
    auto* base = static_cast<unsigned char*>(VirtualAllocFromApp(nullptr, opt.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!base) { line(L"FAIL  memory for the code, error %lu", GetLastError()); return; }
    memcpy(base, file.data(), opt.SizeOfHeaders);
    const auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        memcpy(base + sec[i].VirtualAddress, file.data() + sec[i].PointerToRawData, sec[i].SizeOfRawData);
    const ptrdiff_t delta = base - reinterpret_cast<unsigned char*>(opt.ImageBase);
    const auto& rel = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    for (DWORD at = 0; at < rel.Size;) {
        auto* block = reinterpret_cast<IMAGE_BASE_RELOCATION*>(base + rel.VirtualAddress + at);
        if (!block->SizeOfBlock) break;
        auto* entry = reinterpret_cast<WORD*>(block + 1);
        for (DWORD i = 0; i < (block->SizeOfBlock - sizeof *block) / 2; ++i)
            if ((entry[i] >> 12) == IMAGE_REL_BASED_DIR64)
                *reinterpret_cast<ULONGLONG*>(base + block->VirtualAddress + (entry[i] & 0xFFF)) += delta;
        at += block->SizeOfBlock;
    }
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        ULONG old = 0;
        if ((sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) &&
            !VirtualProtectFromApp(base + sec[i].VirtualAddress, sec[i].Misc.VirtualSize, PAGE_EXECUTE_READ, &old)) {
            line(L"FAIL  making the code executable, error %lu", GetLastError());
            return;
        }
    }
    FlushInstructionCache(GetCurrentProcess(), base, opt.SizeOfImage);
    const auto* dir = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
    const auto* names = reinterpret_cast<const DWORD*>(base + dir->AddressOfNames);
    for (DWORD i = 0; i < dir->NumberOfNames; ++i) {
        if (strcmp(reinterpret_cast<const char*>(base + names[i]), "add")) continue;
        const auto ordinal = reinterpret_cast<const WORD*>(base + dir->AddressOfNameOrdinals)[i];
        auto add = reinterpret_cast<int (*)(int, int)>(base + reinterpret_cast<const DWORD*>(base + dir->AddressOfFunctions)[ordinal]);
        const int got = add(2, 3);
        line(L"%s  code compiled on this console ran: 2 + 3 = %d", got == 5 ? L"PASS" : L"FAIL", got);
        return;
    }
    line(L"FAIL  the DLL has no add");
}

static void run_tests() {
    g_local = winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path();
    const std::wstring package{winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path()};
    const std::wstring zig = package + L"\\zig\\zig.exe";
    line(L"Recompia compiler test 1");
    SetEnvironmentVariableW(L"ZIG_LOCAL_CACHE_DIR", (g_local + L"\\zig-cache").c_str());
    SetEnvironmentVariableW(L"ZIG_GLOBAL_CACHE_DIR", (g_local + L"\\zig-global").c_str());
    if (!run(L"the compiler starts", zig, L"version")) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f, (g_local + L"\\test.c").c_str(), L"w") || !f) { line(L"FAIL  writing test.c"); return; }
    fputs("__declspec(dllexport) int add(int a, int b) { return a + b; }\n"
          "int _DllMainCRTStartup(void* h, unsigned r, void* p) { (void)h; (void)r; (void)p; return 1; }\n", f);
    fclose(f);
    if (run(L"it compiles a file", zig, L"cc -target x86_64-windows-gnu -shared -nostdlib -O2 test.c -o test.dll"))
        load_and_call(g_local + L"\\test.dll");
    line(L"done");
}

struct View : implements<View, IFrameworkViewSource, IFrameworkView> {
    CoreWindow window{nullptr};
    IFrameworkView CreateView() { return *this; }
    void Initialize(CoreApplicationView const& v) {
        v.Activated([](auto&&, auto&&) { CoreWindow::GetForCurrentThread().Activate(); });
    }
    void SetWindow(CoreWindow const& w) { window = w; }
    void Load(hstring const&) {}
    void Uninitialize() {}

    void Run() {
        run_tests();
        try {
            std::wstring path{winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()};
            path += L"\\report.txt";
            FILE* f = nullptr;
            if (!_wfopen_s(&f, path.c_str(), L"w, ccs=UTF-8") && f) { fputws(g_report.c_str(), f); fclose(f); }
        } catch (hresult_error const&) { line(L"could not write report.txt"); }

        com_ptr<ID3D11Device> d3d;
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                        nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr));
        auto dxgi = d3d.as<IDXGIDevice>();
        com_ptr<IDXGIAdapter> adapter;
        check_hresult(dxgi->GetAdapter(adapter.put()));
        com_ptr<IDXGIFactory2> factory;
        check_hresult(adapter->GetParent(__uuidof(IDXGIFactory2), factory.put_void()));
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = 1920; sd.Height = 1080;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        com_ptr<IDXGISwapChain1> swap;
        check_hresult(factory->CreateSwapChainForCoreWindow(d3d.get(), static_cast<::IUnknown*>(get_abi(window)), &sd,
                                                            nullptr, swap.put()));
        com_ptr<ID2D1Factory1> d2f;
        check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2f.put()));
        com_ptr<ID2D1Device> d2d;
        check_hresult(d2f->CreateDevice(dxgi.get(), d2d.put()));
        com_ptr<ID2D1DeviceContext> dc;
        check_hresult(d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put()));
        dc->SetDpi(96.f, 96.f);
        com_ptr<IDXGISurface> surface;
        check_hresult(swap->GetBuffer(0, __uuidof(IDXGISurface), surface.put_void()));
        com_ptr<ID2D1Bitmap1> target;
        D2D1_BITMAP_PROPERTIES1 bp{};
        bp.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE};
        bp.dpiX = bp.dpiY = 96.f;
        bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        check_hresult(dc->CreateBitmapFromDxgiSurface(surface.get(), &bp, target.put()));
        dc->SetTarget(target.get());
        com_ptr<IDWriteFactory> dw;
        check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                          reinterpret_cast<::IUnknown**>(dw.put())));
        com_ptr<IDWriteTextFormat> font;
        check_hresult(dw->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, 16.f, L"en-us", font.put()));
        com_ptr<ID2D1SolidColorBrush> white;
        check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), white.put()));

        for (;;) {
            window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
            dc->BeginDraw();
            dc->Clear(D2D1::ColorF(0.05f, 0.05f, 0.1f));
            dc->DrawTextW(g_report.c_str(), static_cast<UINT32>(g_report.size()), font.get(),
                          D2D1::RectF(100, 60, 1820, 1040), white.get());
            check_hresult(dc->EndDraw());
            check_hresult(swap->Present(1, 0));
        }
    }
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    init_apartment();
    CoreApplication::Run(make<View>());
    return 0;
}
