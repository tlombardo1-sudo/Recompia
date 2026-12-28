// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox Dev Mode: the graphics shell's test scene (apps/gfx_demo.cpp) as a UWP app, on Mesa's vulkan_dzn.dll.
// Everything it has to say goes to LocalState\nxrt.log.
#if defined(NXRT_UWP)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Core.h>

#include <string>

#include "nxrt/config.h"
#include "nxrt/log.h"
#include "nxrt/nvn.h"
#include "nxrt/scene.h"

using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::UI::Core;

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
        nxrt::config_set("gfx", "vulkan_icd", "vulkan_dzn.dll");
        nxrt::nvn::install();
        nxrt::gfx::SceneRunDesc d;
        d.headless = false;
        d.frames = 0;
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
