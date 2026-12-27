// Probe 3: what does Mesa's Dozen driver offer on this console?
#define VK_NO_PROTOTYPES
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
    line(L"Recompia Xbox probe 3: Dozen");
    HMODULE dll = LoadPackagedLibrary(L"vulkan_dzn.dll", 0);
    if (!dll) { line(L"FAIL  load vulkan_dzn.dll, error %lu", GetLastError()); return; }
    line(L"PASS  load vulkan_dzn.dll");
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(dll, "vk_icdGetInstanceProcAddr"));
    if (!gipa) { line(L"FAIL  no vk_icdGetInstanceProcAddr"); return; }

    auto create_instance = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VkInstance inst{};
    VkResult r = create_instance(&ici, nullptr, &inst);
    line(L"%s  create instance (%d)", r == VK_SUCCESS ? L"PASS" : L"FAIL", r);
    if (r != VK_SUCCESS) return;
#define VKI(name) auto name = reinterpret_cast<PFN_##name>(gipa(inst, #name))
    VKI(vkEnumeratePhysicalDevices); VKI(vkGetPhysicalDeviceProperties); VKI(vkGetPhysicalDeviceFeatures2);
    VKI(vkEnumerateDeviceExtensionProperties); VKI(vkCreateDevice); VKI(vkGetPhysicalDeviceQueueFamilyProperties);

    uint32_t n = 1;
    VkPhysicalDevice gpu{};
    r = vkEnumeratePhysicalDevices(inst, &n, &gpu);
    if (!n || !gpu) { line(L"FAIL  no GPU found (%d)", r); return; }
    VkPhysicalDeviceProperties p{};
    vkGetPhysicalDeviceProperties(gpu, &p);
    line(L"GPU: %hs", p.deviceName);
    line(L"Vulkan %u.%u (renderer wants 1.3)", VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion));

    uint32_t ne = 0;
    vkEnumerateDeviceExtensionProperties(gpu, nullptr, &ne, nullptr);
    std::vector<VkExtensionProperties> ex(ne);
    vkEnumerateDeviceExtensionProperties(gpu, nullptr, &ne, ex.data());
    auto has = [&](const char* name) {
        for (auto& e : ex) if (!std::strcmp(e.extensionName, name)) return true;
        return false;
    };
    const char* wanted[] = {"VK_KHR_swapchain", "VK_KHR_dynamic_rendering", "VK_KHR_synchronization2",
        "VK_KHR_maintenance4", "VK_KHR_copy_commands2", "VK_EXT_extended_dynamic_state", "VK_EXT_extended_dynamic_state3",
        "VK_EXT_vertex_input_dynamic_state", "VK_KHR_push_descriptor", "VK_EXT_custom_border_color",
        "VK_EXT_depth_clip_enable", "VK_EXT_depth_clip_control", "VK_EXT_transform_feedback",
        "VK_EXT_graphics_pipeline_library"};
    std::wstring missing;
    for (const char* w : wanted)
        if (!has(w)) line(L"missing %hs", w);

    VkPhysicalDeviceDynamicRenderingFeatures dr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES};
    VkPhysicalDeviceSynchronization2Features s2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, &dr};
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &s2};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v12};
    vkGetPhysicalDeviceFeatures2(gpu, &f2);
    const VkPhysicalDeviceFeatures& f = f2.features;
    line(L"dynamicRendering %u  sync2 %u  timeline %u  descIndexing %u", dr.dynamicRendering, s2.synchronization2,
         v12.timelineSemaphore, v12.descriptorIndexing);
    line(L"geometry %u  tessellation %u  BC %u  ASTC %u", f.geometryShader, f.tessellationShader,
         f.textureCompressionBC, f.textureCompressionASTC_LDR);
    line(L"dualSrc %u  logicOp %u  depthClamp %u  indepBlend %u", f.dualSrcBlend, f.logicOp, f.depthClamp, f.independentBlend);
    line(L"clipDist %u  cullDist %u  vertexStores %u  multiViewport %u", f.shaderClipDistance, f.shaderCullDistance,
         f.vertexPipelineStoresAndAtomics, f.multiViewport);

    uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qf(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nq, qf.data());
    uint32_t family = 0;
    for (uint32_t i = 0; i < nq; ++i)
        if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { family = i; break; }
    float prio = 1.f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = family;
    q.queueCount = 1;
    q.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &q;
    VkDevice dev{};
    r = vkCreateDevice(gpu, &dci, nullptr, &dev);
    line(L"%s  create device (%d)", r == VK_SUCCESS ? L"PASS" : L"FAIL", r);
}
