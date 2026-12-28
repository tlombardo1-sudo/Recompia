// Probe 4: can Dozen put a picture on the screen?
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#include <vector>
#include <cstring>

static void line(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    g_report += buf;
    g_report += L"\n";
    // Saved after every line, so a driver crash still leaves the trail in LocalState\report.txt.
    try {
        std::wstring path{winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()};
        path += L"\\report.txt";
        FILE* f = nullptr;
        if (!_wfopen_s(&f, path.c_str(), L"w, ccs=UTF-8") && f) { fputws(g_report.c_str(), f); fclose(f); }
    } catch (winrt::hresult_error const&) {}
}

static void run_tests() {
    line(L"Recompia Xbox probe 4: draw with Dozen");
    HMODULE dll = LoadPackagedLibrary(L"vulkan_dzn.dll", 0);
    if (!dll) { line(L"FAIL  load vulkan_dzn.dll, error %lu", GetLastError()); return; }
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(dll, "vk_icdGetInstanceProcAddr"));
    auto hr = reinterpret_cast<long*>(GetProcAddress(dll, "nx_swapchain_hr"));
    if (!gipa) { line(L"FAIL  no vk_icdGetInstanceProcAddr"); return; }
    VkInstance inst{};
#define VKI(name) auto name = reinterpret_cast<PFN_##name>(gipa(inst, #name))
#define TRY(call) do { VkResult r_ = (call); line(L"%s  %hs (%d)", r_ >= 0 ? L"PASS" : L"FAIL", #call, r_); if (r_ < 0) return; } while (0)
    VKI(vkCreateInstance);
    const char* iext[] = {"VK_KHR_surface", "VK_KHR_win32_surface"};
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = 2;
    ici.ppEnabledExtensionNames = iext;
    VkResult created = vkCreateInstance(&ici, nullptr, &inst);
    if (created != VK_SUCCESS) { line(L"FAIL  create instance (%d)", created); return; }

    VKI(vkEnumeratePhysicalDevices); VKI(vkCreateWin32SurfaceKHR); VKI(vkGetPhysicalDeviceSurfaceFormatsKHR);
    VKI(vkCreateDevice);
    uint32_t n = 1;
    VkPhysicalDevice gpu{};
    vkEnumeratePhysicalDevices(inst, &n, &gpu);
    if (!gpu) { line(L"FAIL  no GPU"); return; }

    CoreWindow window = CoreWindow::GetForCurrentThread();
    window.Activate();
    window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
    VkWin32SurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    sci.hwnd = static_cast<HWND>(winrt::get_abi(window));   // the patched driver reads it as the CoreWindow
    VkSurfaceKHR surface{};
    TRY(vkCreateWin32SurfaceKHR(inst, &sci, nullptr, &surface));
    uint32_t nf = 1;
    VkSurfaceFormatKHR fmt{};
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &nf, &fmt);

    float prio = 1.f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueCount = 1;
    q.pQueuePriorities = &prio;
    const char* dext[] = {"VK_KHR_swapchain"};
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &q;
    dci.enabledExtensionCount = 1;
    dci.ppEnabledExtensionNames = dext;
    VkDevice dev{};
    TRY(vkCreateDevice(gpu, &dci, nullptr, &dev));
    VKI(vkGetDeviceQueue); VKI(vkCreateSwapchainKHR); VKI(vkGetSwapchainImagesKHR); VKI(vkCreateCommandPool);
    VKI(vkAllocateCommandBuffers); VKI(vkCreateFence); VKI(vkAcquireNextImageKHR); VKI(vkWaitForFences); VKI(vkResetFences);
    VKI(vkBeginCommandBuffer); VKI(vkEndCommandBuffer); VKI(vkCmdPipelineBarrier); VKI(vkCmdClearColorImage);
    VKI(vkQueueSubmit); VKI(vkQueueWaitIdle); VKI(vkQueuePresentKHR);
    VkQueue queue{};
    vkGetDeviceQueue(dev, 0, 0, &queue);

    VkSwapchainCreateInfoKHR sw{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sw.surface = surface;
    sw.minImageCount = 2;
    sw.imageFormat = fmt.format;
    sw.imageColorSpace = fmt.colorSpace;
    sw.imageExtent = {1920, 1080};
    sw.imageArrayLayers = 1;
    sw.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sw.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    sw.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    sw.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    VkSwapchainKHR chain{};
    VkResult made = vkCreateSwapchainKHR(dev, &sw, nullptr, &chain);
    line(L"%s  create swapchain (%d), DXGI 0x%08lX", made == VK_SUCCESS ? L"PASS" : L"FAIL", made,
         static_cast<unsigned long>(hr ? *hr : 0));
    if (made != VK_SUCCESS) return;
    VkImage images[4]{};
    uint32_t ni = 4;
    vkGetSwapchainImagesKHR(dev, chain, &ni, images);

    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool{};
    TRY(vkCreateCommandPool(dev, &pci, nullptr, &pool));
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool;
    cai.commandBufferCount = 1;
    VkCommandBuffer cb{};
    TRY(vkAllocateCommandBuffers(dev, &cai, &cb));
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence{};
    TRY(vkCreateFence(dev, &fci, nullptr, &fence));
    line(L"drawing: the screen should now change colour every second");

    for (uint32_t frame = 0;; ++frame) {
        window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
        uint32_t index = 0;
        VkResult r = vkAcquireNextImageKHR(dev, chain, UINT64_MAX, VK_NULL_HANDLE, fence, &index);
        if (r < 0) { line(L"FAIL  acquire (%d) at frame %u", r, frame); break; }
        vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);
        vkResetFences(dev, 1, &fence);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vkBeginCommandBuffer(cb, &bi);
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.image = images[index];
        b.subresourceRange = range;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        VkClearColorValue colour{};
        colour.float32[(frame / 60) % 3] = 0.8f;
        colour.float32[3] = 1.f;
        vkCmdClearColorImage(cb, images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &colour, 1, &range);
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask = 0;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        vkEndCommandBuffer(cb);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cb;
        r = vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        if (r < 0) { line(L"FAIL  submit (%d) at frame %u", r, frame); break; }
        vkQueueWaitIdle(queue);
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.swapchainCount = 1;
        pi.pSwapchains = &chain;
        pi.pImageIndices = &index;
        r = vkQueuePresentKHR(queue, &pi);
        if (r < 0) { line(L"FAIL  present (%d) at frame %u", r, frame); break; }
    }
    // the window now belongs to the Vulkan swapchain, so no text screen can follow: leave the trail in report.txt and stay up
    for (;;) window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
}
