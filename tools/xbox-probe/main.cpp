// Xbox Dev Mode feasibility probe for the Recompia runtime. Reads no file contents.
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

static void line(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    g_report += buf;
    g_report += L"\n";
}
static void check(const wchar_t* name, bool ok) {
    DWORD err = ok ? 0 : GetLastError();
    line(L"%s  %s%s%s", ok ? L"PASS" : L"FAIL", name, ok ? L"" : L"  error ",
         ok ? L"" : std::to_wstring(err).c_str());
}

// Fixed bases from runtime/include/nxrt/memory.h
static void test_reserve(const wchar_t* name, unsigned long long at, unsigned long long size) {
    void* p = VirtualAllocFromApp(reinterpret_cast<void*>(at), size, MEM_RESERVE, PAGE_NOACCESS);
    check(name, p == reinterpret_cast<void*>(at));
    if (p) VirtualFree(p, 0, MEM_RELEASE);
}

static void unmap(void* v) { if (v) UnmapViewOfFile(v); }

// Do two views share memory?
static void shares(const wchar_t* name, char* a, char* b, bool reserved) {
    if (!a || !b) return;
    if (reserved && !VirtualAllocFromApp(a, 65536, MEM_COMMIT, PAGE_READWRITE)) { check(name, false); return; }
    a[100] = 42;
    if (reserved && !VirtualAllocFromApp(b, 65536, MEM_COMMIT, PAGE_READWRITE)) { check(name, false); return; }
    line(L"%s  %s", b[100] == 42 ? L"PASS" : L"FAIL", name);
}

typedef void*(WINAPI* MapExFn)(HANDLE, DWORD, DWORD, DWORD, SIZE_T, void*);

static void test_views(const wchar_t* kind, DWORD sec_flag, unsigned long long size) {
    const unsigned long long heap = 0x7800000000ull, alias = 0x7300000000ull;
    const SIZE_T view = 1 << 20;
    line(L"-- %s section", kind);
    HANDLE sec = CreateFileMappingFromApp(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE | sec_flag, size, nullptr);
    check(L"create", sec != nullptr);
    if (!sec) return;
    const bool res = sec_flag == SEC_RESERVE;

    // 1. system chooses the address
    char* a = static_cast<char*>(MapViewOfFile3FromApp(sec, GetCurrentProcess(), nullptr, 0, view, 0, PAGE_READWRITE, nullptr, 0));
    check(L"View3 any address", a != nullptr);
    char* b = static_cast<char*>(MapViewOfFileFromApp(sec, FILE_MAP_ALL_ACCESS, 0, view));
    check(L"ViewFromApp any address", b != nullptr);
    shares(L"two views share memory", a, b, res);
    unmap(a); unmap(b);

    // 2. fixed address, direct
    a = static_cast<char*>(MapViewOfFile3FromApp(sec, GetCurrentProcess(), reinterpret_cast<void*>(heap), 0, view, 0,
                                                 PAGE_READWRITE, nullptr, 0));
    check(L"View3 fixed address", a != nullptr);
    unmap(a);

    // 3. fixed address through a placeholder
    auto holder = [&](unsigned long long at) -> char* {
        void* p = VirtualAlloc2FromApp(GetCurrentProcess(), reinterpret_cast<void*>(at), view,
                                       MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0);
        check(L"placeholder reserve", p != nullptr);
        if (!p) return nullptr;
        void* v = MapViewOfFile3FromApp(sec, GetCurrentProcess(), p, 0, view, MEM_REPLACE_PLACEHOLDER,
                                        PAGE_READWRITE, nullptr, 0);
        check(L"View3 into placeholder", v != nullptr);
        if (!v) VirtualFree(p, 0, MEM_RELEASE);
        return static_cast<char*>(v);
    };
    a = holder(heap);
    b = holder(alias);
    shares(L"placeholder views share memory", a, b, res);
    unmap(a); unmap(b);

    // 4. the desktop call the runtime uses today, if the console exports it
    MEMORY_BASIC_INFORMATION mbi{};
    VirtualQuery(reinterpret_cast<void*>(&CreateFileMappingFromApp), &mbi, sizeof mbi);
    auto map_ex = reinterpret_cast<MapExFn>(GetProcAddress(static_cast<HMODULE>(mbi.AllocationBase), "MapViewOfFileEx"));
    line(L"MapViewOfFileEx exported: %s", map_ex ? L"yes" : L"no");
    if (map_ex) {
        a = static_cast<char*>(map_ex(sec, FILE_MAP_ALL_ACCESS, 0, 0, view, reinterpret_cast<void*>(heap)));
        check(L"MapViewOfFileEx fixed address", a != nullptr);
        b = static_cast<char*>(map_ex(sec, FILE_MAP_ALL_ACCESS, 0, 0, view, reinterpret_cast<void*>(alias)));
        shares(L"MapViewOfFileEx views share memory", a, b, res);
        unmap(a); unmap(b);
    }
    CloseHandle(sec);
}

static void* g_guard;
static volatile LONG g_faults;
static LONG CALLBACK on_fault(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    char* at = reinterpret_cast<char*>(e->ExceptionRecord->ExceptionInformation[1]);
    if (at < g_guard || at >= static_cast<char*>(g_guard) + 4096) return EXCEPTION_CONTINUE_SEARCH;
    ULONG old;
    InterlockedIncrement(&g_faults);
    return VirtualProtectFromApp(g_guard, 4096, PAGE_READWRITE, &old) ? EXCEPTION_CONTINUE_EXECUTION
                                                                      : EXCEPTION_CONTINUE_SEARCH;
}

static void test_protect() {
    g_guard = VirtualAllocFromApp(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_guard) { check(L"allocate test page", false); return; }
    ULONG old;
    check(L"protect page execute-read", VirtualProtectFromApp(g_guard, 4096, PAGE_EXECUTE_READ, &old) != 0);
    bool ro = VirtualProtectFromApp(g_guard, 4096, PAGE_READONLY, &old) != 0;
    check(L"protect page read-only", ro);
    void* h = AddVectoredExceptionHandler(1, on_fault);
    if (ro && h) {
        *static_cast<volatile char*>(g_guard) = 1;
        check(L"write-watch fault caught and resumed", g_faults == 1);
    }
    if (h) RemoveVectoredExceptionHandler(h);
    VirtualFree(g_guard, 0, MEM_RELEASE);
}

static void test_d3d12() {
    com_ptr<ID3D12Device> dev;
    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), dev.put_void());
    line(L"%s  D3D12 device (0x%08lX)", SUCCEEDED(hr) ? L"PASS" : L"FAIL", static_cast<unsigned long>(hr));
    if (FAILED(hr)) return;
    D3D12_FEATURE_DATA_D3D12_OPTIONS o{};
    if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof o)))
        line(L"    ROVs %d, binding tier %d, tiled tier %d", o.ROVsSupported, o.ResourceBindingTier, o.TiledResourcesTier);
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_0};
    if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof sm)))
        line(L"    shader model 6.0 query returned 0x%X", sm.HighestShaderModel);
}

static void run_tests() {
    line(L"Recompia Xbox probe 2: mapping");
    test_views(L"8 GiB reserve", SEC_RESERVE, 8ull << 30);
    test_views(L"64 MiB commit", SEC_COMMIT, 64ull << 20);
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
