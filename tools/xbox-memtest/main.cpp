// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox Dev Mode memory test: can an app use more than its 5 GB by keeping part of its memory in a file on the internal drive
// (a file-backed mapping)? Writes LocalState\\memtest.txt a line at a time, so a crash still leaves the results so far.
#include <windows.h>
#include <memoryapi.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>

using namespace winrt;
using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::UI::Core;
using winrt::Windows::System::MemoryManager;

static std::mutex g_lock;
static std::wstring g_report, g_path;

static void line(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> hold(g_lock);
    g_report += buf;
    g_report += L"\n";
    FILE* f = nullptr;
    if (!_wfopen_s(&f, g_path.c_str(), L"a") && f) { fwprintf(f, L"%ls\n", buf); fclose(f); }
}

constexpr unsigned long long kMiB = 1ull << 20, kStep = 256 * kMiB;

static unsigned long long used() { return MemoryManager::AppMemoryUsage() / kMiB; }

// One word a page, holding its own number; false if the system refused a page.
static bool write_pages(char* p, unsigned long long bytes, unsigned long long first) {
    __try {
        for (unsigned long long o = 0; o < bytes; o += 4096) *reinterpret_cast<unsigned long long*>(p + o) = first + o;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static long long bad_pages(const char* p, unsigned long long bytes, unsigned long long first) {
    __try {
        long long bad = 0;
        for (unsigned long long o = 0; o < bytes; o += 4096) bad += *reinterpret_cast<const unsigned long long*>(p + o) != first + o;
        return bad;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static bool add_private(unsigned long long mib, const wchar_t* what) {
    char* p = static_cast<char*>(VirtualAllocFromApp(nullptr, mib * kMiB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    const bool ok = p && write_pages(p, mib * kMiB, 0);
    line(L"%s  %s: %llu MiB ordinary memory (app uses %llu MiB)%s", ok ? L"PASS" : L"FAIL", what, mib, used(),
         p ? L"" : (L"  error " + std::to_wstring(GetLastError())).c_str());
    return ok;
}

static void run_tests(std::wstring folder) {
    line(L"Recompia memory test 1");
    line(L"app memory limit %llu MiB, in use %llu MiB", MemoryManager::AppMemoryUsageLimit() / kMiB, used());
    ULARGE_INTEGER free_now{};
    GetDiskFreeSpaceExW(folder.c_str(), &free_now, nullptr, nullptr);
    line(L"free drive space %llu MiB", free_now.QuadPart / kMiB);

    // what the runtime, graphics and shaders need, roughly
    add_private(2048, L"stand-in for the runtime");

    unsigned long long size = 6144 * kMiB;
    if (free_now.QuadPart < size + 1024 * kMiB)
        size = free_now.QuadPart > 1280 * kMiB ? (free_now.QuadPart - 1024 * kMiB) / kStep * kStep : 0;
    if (!size) { line(L"FAIL  not enough free drive space for the test"); return; }

    CREATEFILE2_EXTENDED_PARAMETERS ex{};
    ex.dwSize = sizeof ex;
    ex.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    ex.dwFileFlags = FILE_FLAG_DELETE_ON_CLOSE;
    const std::wstring name = folder + L"\\memtest.bin";
    HANDLE file = CreateFile2(name.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_DELETE, CREATE_ALWAYS, &ex);
    if (file == INVALID_HANDLE_VALUE) { line(L"FAIL  create the file, error %lu", GetLastError()); return; }
    HANDLE map = CreateFileMappingFromApp(file, nullptr, PAGE_READWRITE, size, nullptr);
    if (!map) { line(L"FAIL  map the file (%llu MiB), error %lu", size / kMiB, GetLastError()); CloseHandle(file); return; }
    line(L"PASS  file of %llu MiB mapped (app uses %llu MiB)", size / kMiB, used());

    // 1. can the runtime put such a view where it needs the game's heap?
    void* hold = VirtualAlloc2FromApp(GetCurrentProcess(), reinterpret_cast<void*>(0x7800000000ull), kStep,
                                      MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0);
    void* fixed = hold ? MapViewOfFile3FromApp(map, GetCurrentProcess(), hold, 0, kStep, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0) : nullptr;
    line(L"%s  file view at the game's heap address%s", fixed ? L"PASS" : L"FAIL", fixed ? L"" : (L"  error " + std::to_wstring(GetLastError())).c_str());
    if (fixed) UnmapViewOfFile(fixed);

    // 2. fill it
    std::vector<char*> views;
    unsigned long long done = 0;
    for (; done < size; done += kStep) {
        char* v = static_cast<char*>(MapViewOfFileFromApp(map, FILE_MAP_ALL_ACCESS, done, kStep));
        const ULONGLONG t = GetTickCount64();
        if (!v || !write_pages(v, kStep, done)) { line(L"FAIL  at %llu MiB of the file, error %lu", done / kMiB, GetLastError()); break; }
        views.push_back(v);
        line(L"PASS  %llu MiB of the file written (app uses %llu MiB, %llu ms)", (done + kStep) / kMiB, used(), GetTickCount64() - t);
    }

    // 3. is it all still there, and how fast does it come back?
    long long bad = 0;
    const ULONGLONG t = GetTickCount64();
    for (size_t i = 0; i < views.size(); ++i) {
        const long long n = bad_pages(views[i], kStep, i * kStep);
        bad = n < 0 || bad < 0 ? -1 : bad + n;
    }
    line(L"%s  read back %llu MiB in %llu ms, %lld wrong pages (app uses %llu MiB)", bad == 0 ? L"PASS" : L"FAIL",
         static_cast<unsigned long long>(views.size()) * kStep / kMiB, GetTickCount64() - t, bad, used());

    // 4. is there still room for ordinary memory beside it?
    add_private(1024, L"with the file filled");
    add_private(1024, L"and more");

    for (char* v : views) UnmapViewOfFile(v);
    CloseHandle(map);
    CloseHandle(file);
    line(L"memory test finished");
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
        window.Activate();
        const std::wstring folder{winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()};
        g_path = folder + L"\\memtest.txt";
        _wremove(g_path.c_str());
        std::thread(run_tests, folder).detach();   // the window stays responsive while the test runs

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
            { std::lock_guard<std::mutex> hold(g_lock); text = g_report; }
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
