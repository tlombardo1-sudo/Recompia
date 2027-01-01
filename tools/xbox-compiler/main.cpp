// Xbox: can the app run a compiler (Zig, as the Windows release uses) and the code it makes? Results on screen and in
// LocalState\compiler.txt.
// Xbox Dev Mode feasibility probe for the Recompia runtime. Reads no file contents.
#include <mutex>
#include <thread>
#include <share.h>
#include <winrt/Windows.System.Display.h>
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
static std::mutex g_lock;            // g_report and g_tail: written by the build thread, drawn by the view's
static std::wstring g_tail;          // the running program's latest output

static void line(const wchar_t* fmt, ...) {
    wchar_t buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> hold(g_lock);
    g_report += buf;
    g_report += L"\n";
    FILE* f = nullptr;
    if (!_wfopen_s(&f, (g_local + L"\\compiler.txt").c_str(), L"w, ccs=UTF-8") && f) {
        fputws(g_report.c_str(), f);
        fclose(f);
    }
}

template <class Fn> static Fn system_fn(const char* name) {
    MEMORY_BASIC_INFORMATION mbi{};
    VirtualQuery(reinterpret_cast<const void*>(&CloseHandle), &mbi, sizeof mbi);
    return reinterpret_cast<Fn>(GetProcAddress(static_cast<HMODULE>(mbi.AllocationBase), name));
}

// The last lines of the output file, for the screen.
static void show_tail(const std::wstring& path, ULONGLONG seconds) {
    FILE* f = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
    if (!f) return;
    _fseeki64(f, 0, SEEK_END);
    const long long size = _ftelli64(f);
    _fseeki64(f, size > 2400 ? size - 2400 : 0, SEEK_SET);
    std::string text(2400, 0);
    text.resize(fread(text.data(), 1, text.size(), f));
    fclose(f);
    size_t from = text.size();
    for (int lines = 0; from > 0 && lines < 16; --from)
        if (text[from - 1] == '\n') ++lines;
    std::wstring shown = L"running for " + std::to_wstring(seconds / 60) + L" min " + std::to_wstring(seconds % 60) + L" s\n";
    for (size_t i = from; i < text.size(); ++i)
        if (text[i] != '\r') shown += static_cast<wchar_t>(static_cast<unsigned char>(text[i]));
    std::lock_guard<std::mutex> hold(g_lock);
    g_tail = shown;
}

// Runs a program from the package with no time limit, its output into LocalState\<log>.
static bool run(const wchar_t* what, const std::wstring& exe, const std::wstring& args, const wchar_t* log_name) {
    using CreateProcessFn = BOOL(WINAPI*)(LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID,
                                          LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION);
    const auto create = system_fn<CreateProcessFn>("CreateProcessW");
    if (!create) { line(L"FAIL  %s: no CreateProcessW", what); return false; }
    const std::wstring out = g_local + L"\\" + log_name;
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
    line(L"....  %s", what);
    const BOOL started = create(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, g_local.c_str(), &si, &pi);
    DWORD code = GetLastError();
    if (started) {
        while (WaitForSingleObject(pi.hProcess, 2000) == WAIT_TIMEOUT) show_tail(out, (GetTickCount64() - start) / 1000);
        code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(log);
    show_tail(out, (GetTickCount64() - start) / 1000);
    line(L"%s  %s: %s 0x%08lX, %.0f s", started && code == 0 ? L"PASS" : L"FAIL", what,
         started ? L"exit" : L"did not start, error", code, (GetTickCount64() - start) / 1000.0);
    return started && code == 0;
}

static std::wstring find_drive() {
    for (wchar_t c = L'D'; c <= L'K'; ++c) {
        const std::wstring dir = std::wstring(1, c) + L":\\recompia";
        if (GetFileAttributesW((dir + L"\\exefs\\main").c_str()) != INVALID_FILE_ATTRIBUTES) return dir;
    }
    return L"";
}

// The Windows release's own build (pkp_build.py): translate the dump, compile it, make the libraries, link.
static void run_tests() {
    winrt::init_apartment();
    const std::wstring package{winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path()};
    const std::wstring python = package + L"\\tools\\python\\python.exe";
    line(L"Recompia on-console build (test 2). Leave this app open; it can take hours.");
    const std::wstring temp = g_local + L"\\temp";
    CreateDirectoryW(temp.c_str(), nullptr);
    SetEnvironmentVariableW(L"TEMP", temp.c_str());
    SetEnvironmentVariableW(L"TMP", temp.c_str());
    if (!run(L"Python starts", python, L"-I -c \"import sys; print(sys.version)\"", L"python.txt")) return;
    if (!run(L"Python starts workers", python,
             L"-I -c \"import concurrent.futures as f; print(list(f.ProcessPoolExecutor(2).map(abs, [-1, -2])))\"", L"workers.txt"))
        return;
    const std::wstring drive = find_drive();
    if (drive.empty()) { line(L"FAIL  no <USB>:\\recompia\\exefs\\main"); return; }
    const std::wstring game = drive + L"\\xbuild";
    CreateDirectoryW(game.c_str(), nullptr);
    ULARGE_INTEGER free_bytes{};
    if (GetDiskFreeSpaceExW(game.c_str(), &free_bytes, nullptr, nullptr))
        line(L"      free on the USB drive: %llu GB", free_bytes.QuadPart >> 30);
    run(L"the game build", python,
        L"-I -u \"" + package + L"\\tools\\build\\pkp_build.py\" --exefs \"" + drive + L"\\exefs\" --game \"" + game +
            L"\" --jobs 2 --keep",
        L"build.txt");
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
        g_local = winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path();
        winrt::Windows::System::Display::DisplayRequest awake;
        awake.RequestActive();
        std::thread([] { run_tests(); }).detach();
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
            std::wstring text;
            {
                std::lock_guard<std::mutex> hold(g_lock);
                text = g_report + L"\n" + g_tail;
            }
            dc->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), font.get(),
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
