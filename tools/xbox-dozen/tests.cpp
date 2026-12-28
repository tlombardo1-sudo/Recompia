// Probe 5: can Dozen draw the renderer's test scene? Same shaders (scene_shaders.inc, SPIR-V 1.6), push constants,
// texture + mips and draw calls as runtime/src/gfx/scene.cpp, on Vulkan 1.2 with KHR dynamic rendering and sync2.
// The device layer, the tiling library and the vk_compat12 fallbacks are not part of this.
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include "scene_shaders.inc"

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
    line(L"Recompia Xbox probe 7: which D3D12 call breaks the draw");
    HMODULE dll = LoadPackagedLibrary(L"vulkan_dzn.dll", 0);
    if (!dll) { line(L"FAIL  load vulkan_dzn.dll, error %lu", GetLastError()); return; }
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(dll, "vk_icdGetInstanceProcAddr"));
    auto hr = reinterpret_cast<long*>(GetProcAddress(dll, "nx_swapchain_hr"));
    auto presentHr = reinterpret_cast<long*>(GetProcAddress(dll, "nx_present_hr"));
    auto removedHr = reinterpret_cast<long*>(GetProcAddress(dll, "nx_removed_hr"));
    if (!gipa) { line(L"FAIL  no vk_icdGetInstanceProcAddr"); return; }
    auto skip = reinterpret_cast<unsigned*>(GetProcAddress(dll, "nx_skip"));
    if (!skip) { line(L"FAIL  no nx_skip in the driver"); return; }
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
    const char* dext[] = {"VK_KHR_swapchain", "VK_KHR_dynamic_rendering", "VK_KHR_synchronization2"};
    VkPhysicalDeviceSynchronization2Features sync2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES};
    sync2.synchronization2 = VK_TRUE;
    VkPhysicalDeviceDynamicRenderingFeatures dynr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, &sync2};
    dynr.dynamicRendering = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &q;
    dci.pNext = &dynr;
    dci.enabledExtensionCount = 3;
    dci.ppEnabledExtensionNames = dext;
    VkDevice dev{};
    TRY(vkCreateDevice(gpu, &dci, nullptr, &dev));
    VKI(vkGetDeviceQueue); VKI(vkCreateSwapchainKHR); VKI(vkGetSwapchainImagesKHR); VKI(vkCreateCommandPool);
    VKI(vkAllocateCommandBuffers); VKI(vkCreateFence); VKI(vkAcquireNextImageKHR); VKI(vkWaitForFences); VKI(vkResetFences);
    VKI(vkBeginCommandBuffer); VKI(vkEndCommandBuffer); VKI(vkQueueSubmit); VKI(vkQueueWaitIdle); VKI(vkQueuePresentKHR);
    VKI(vkGetPhysicalDeviceMemoryProperties); VKI(vkCreateBuffer); VKI(vkGetBufferMemoryRequirements);
    VKI(vkAllocateMemory); VKI(vkBindBufferMemory); VKI(vkMapMemory); VKI(vkCreateImage);
    VKI(vkGetImageMemoryRequirements); VKI(vkBindImageMemory); VKI(vkCreateImageView); VKI(vkCreateSampler);
    VKI(vkCreateDescriptorSetLayout); VKI(vkCreateDescriptorPool); VKI(vkAllocateDescriptorSets);
    VKI(vkUpdateDescriptorSets); VKI(vkCreatePipelineLayout); VKI(vkCreateShaderModule); VKI(vkCreateGraphicsPipelines);
    VKI(vkCmdPipelineBarrier2KHR); VKI(vkCmdCopyBufferToImage); VKI(vkCmdBeginRenderingKHR); VKI(vkCmdEndRenderingKHR);
    VKI(vkCmdBindPipeline); VKI(vkCmdBindDescriptorSets); VKI(vkCmdSetViewport); VKI(vkCmdSetScissor);
    VKI(vkCmdPushConstants); VKI(vkCmdDraw); VKI(vkCmdClearColorImage);
    VkQueue queue{};
    vkGetDeviceQueue(dev, 0, 0, &queue);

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

    // ---- the scene's texture: 256x256, 9 box-filtered levels, the same picture as scene.cpp
    constexpr uint32_t kSize = 256, kLevels = 9;
    std::vector<uint8_t> pixels(kSize * kSize * 4);
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x) {
            uint8_t* p = &pixels[(y * kSize + x) * 4];
            p[0] = static_cast<uint8_t>(x); p[1] = static_cast<uint8_t>(y);
            p[2] = (((x / 32) + (y / 32)) & 1) ? 230 : 40; p[3] = 255;
            const int dx = static_cast<int>(x) - 128, dy = static_cast<int>(y) - 128, d2 = dx * dx + dy * dy;
            if (d2 >= 84 * 84 && d2 <= 92 * 92) { p[0] = 250; p[1] = 220; p[2] = 20; }
            if (x < 28 && y < 28) { p[0] = p[1] = p[2] = 255; }
            if (x >= 228 && y >= 228 && x == y) { p[0] = p[1] = p[2] = 0; }
        }
    std::vector<VkBufferImageCopy> regions;
    for (uint32_t l = 0, w = kSize; l < kLevels; ++l, w /= 2) {
        const size_t off = l ? static_cast<size_t>(regions.back().bufferOffset) + static_cast<size_t>(w) * 2 * w * 2 * 4 : 0;
        if (l) {
            const size_t src = static_cast<size_t>(regions.back().bufferOffset);
            pixels.resize(off + static_cast<size_t>(w) * w * 4);
            for (uint32_t y = 0; y < w; ++y)
                for (uint32_t x = 0; x < w; ++x)
                    for (uint32_t c = 0; c < 4; ++c) {
                        auto at = [&](uint32_t sx, uint32_t sy) { return pixels[src + (sy * w * 2 + sx) * 4 + c]; };
                        pixels[off + (y * w + x) * 4 + c] = static_cast<uint8_t>(
                            (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1) + 2) / 4);
                    }
        }
        VkBufferImageCopy r{};
        r.bufferOffset = off;
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l, 0, 1};
        r.imageExtent = {w, w, 1};
        regions.push_back(r);
    }

    VkPhysicalDeviceMemoryProperties mem{};
    vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    auto allocate = [&](VkMemoryRequirements const& req, VkMemoryPropertyFlags want, VkDeviceMemory* out) {
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        for (uint32_t i = 0; i < mem.memoryTypeCount; ++i)
            if ((req.memoryTypeBits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & want) == want) {
                ai.memoryTypeIndex = i;
                return vkAllocateMemory(dev, &ai, nullptr, out);
            }
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    };

    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = pixels.size();
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    VkBuffer staging{};
    TRY(vkCreateBuffer(dev, &bci, nullptr, &staging));
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev, staging, &req);
    VkDeviceMemory stagingMem{};
    TRY(allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &stagingMem));
    TRY(vkBindBufferMemory(dev, staging, stagingMem, 0));
    void* mapped{};
    TRY(vkMapMemory(dev, stagingMem, 0, VK_WHOLE_SIZE, 0, &mapped));
    std::memcpy(mapped, pixels.data(), pixels.size());

    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {kSize, kSize, 1};
    ii.mipLevels = kLevels;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkImage texture{};
    TRY(vkCreateImage(dev, &ii, nullptr, &texture));
    vkGetImageMemoryRequirements(dev, texture, &req);
    VkDeviceMemory textureMem{};
    TRY(allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &textureMem));
    TRY(vkBindImageMemory(dev, texture, textureMem, 0));

    auto barrier = [&](VkImage image, uint32_t levels, VkImageLayout from, VkImageLayout to) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.srcAccessMask = b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2KHR(cb, &di);
    };
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    TRY(vkBeginCommandBuffer(cb, &bi));
    barrier(texture, kLevels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdCopyBufferToImage(cb, staging, texture, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           static_cast<uint32_t>(regions.size()), regions.data());
    barrier(texture, kLevels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    TRY(vkEndCommandBuffer(cb));
    TRY(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
    TRY(vkQueueWaitIdle(queue));

    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = texture;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = ii.format;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, kLevels, 0, 1};
    VkImageView textureView{};
    TRY(vkCreateImageView(dev, &vci, nullptr, &textureView));
    VkSamplerCreateInfo smp{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    smp.magFilter = smp.minFilter = VK_FILTER_LINEAR;
    smp.addressModeU = smp.addressModeV = smp.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    smp.maxLod = static_cast<float>(kLevels);
    VkSampler sampler{};
    TRY(vkCreateSampler(dev, &smp, nullptr, &sampler));

    VkDescriptorSetLayoutBinding bind{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dli.bindingCount = 1;
    dli.pBindings = &bind;
    VkDescriptorSetLayout setLayout{};
    TRY(vkCreateDescriptorSetLayout(dev, &dli, nullptr, &setLayout));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 1;
    dpi.poolSizeCount = 1;
    dpi.pPoolSizes = &ps;
    VkDescriptorPool descPool{};
    TRY(vkCreateDescriptorPool(dev, &dpi, nullptr, &descPool));
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = descPool;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &setLayout;
    VkDescriptorSet set{};
    TRY(vkAllocateDescriptorSets(dev, &dai, &set));
    VkDescriptorImageInfo dii{sampler, textureView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &dii;
    vkUpdateDescriptorSets(dev, 1, &write, 0, nullptr);

    struct Push { float center[2]; float half_size[2]; float angle, aspect, lod, pad; };
    VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &setLayout;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    VkPipelineLayout layout{};
    TRY(vkCreatePipelineLayout(dev, &pli, nullptr, &layout));

    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    mi.codeSize = sizeof kSceneVert;
    mi.pCode = kSceneVert;
    TRY(vkCreateShaderModule(dev, &mi, nullptr, &stages[0].module));
    mi.codeSize = sizeof kSceneFrag;
    mi.pCode = kSceneFrag;
    TRY(vkCreateShaderModule(dev, &mi, nullptr, &stages[1].module));
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[0].pName = stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = 0xf;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &cba;
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo pri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    pri.colorAttachmentCount = 1;
    pri.pColorAttachmentFormats = &fmt.format;
    VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &pri};
    gpi.stageCount = 2;
    gpi.pStages = stages;
    gpi.pVertexInputState = &vi;
    gpi.pInputAssemblyState = &ia;
    gpi.pViewportState = &vp;
    gpi.pRasterizationState = &rs;
    gpi.pMultisampleState = &ms;
    gpi.pColorBlendState = &blend;
    gpi.pDynamicState = &ds;
    gpi.layout = layout;
    VkPipeline pipeline{};
    TRY(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpi, nullptr, &pipeline));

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

    VkImageView views[4]{};
    for (uint32_t i = 0; i < ni && i < 4; ++i) {
        vci.image = images[i];
        vci.format = fmt.format;
        vci.subresourceRange.levelCount = 1;
        TRY(vkCreateImageView(dev, &vci, nullptr, &views[i]));
    }
    // Record only, never submit. The driver makes its D3D12 calls at draw time, so switch them on one by one there.
    auto records = [&](unsigned mask) {
        *skip = mask;
        VkCommandBuffer test{};
        if (vkAllocateCommandBuffers(dev, &cai, &test) != VK_SUCCESS) return VK_ERROR_UNKNOWN;
        vkBeginCommandBuffer(test, &bi);
        VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att.imageView = views[0];
        att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, sw.imageExtent};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &att;
        vkCmdBeginRenderingKHR(test, &ri);
        vkCmdBindPipeline(test, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(test, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        const VkViewport viewport{0, 0, 1920, 1080, 0, 1};
        const VkRect2D scissor{{0, 0}, sw.imageExtent};
        vkCmdSetViewport(test, 0, 1, &viewport);
        vkCmdSetScissor(test, 0, 1, &scissor);
        const float pc[8]{};
        vkCmdPushConstants(test, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, pc);
        vkCmdDraw(test, 4, 1, 0, 0);
        vkCmdEndRenderingKHR(test);
        return vkEndCommandBuffer(test);
    };
    const wchar_t* calls[] = {L"root signature", L"topology", L"pipeline state", L"view instance mask", L"descriptor heaps/tables",
                              L"driver constants", L"viewport/scissor", L"push constants", L"blend factor", L"draw"};
    constexpr unsigned kAll = 0x3ff;
    line(L"all draw calls off: %d", records(kAll));
    for (unsigned i = 0; i < 10; ++i)
        line(L"on up to %ls: %d", calls[i], records(kAll & ~((2u << i) - 1)));
    unsigned use = 0;
    if (records(0) < 0) {
        for (unsigned i = 0; i < 10; ++i) {
            const VkResult one = records(1u << i);
            line(L"everything except %ls: %d", calls[i], one);
            // only these two can be left out and still draw the right picture here
            if (one >= 0 && (i == 3 || i == 8) && !use) use = 1u << i;
        }
    }
    *skip = use;
    line(L"drawing with skip mask 0x%X", use);
    line(L"stage 1 red (plain clear), stage 2 green (render pass clear), stage 3 the squares");

    for (uint32_t frame = 0;; ++frame) {
        window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
        uint32_t index = 0;
        VkResult r = vkAcquireNextImageKHR(dev, chain, UINT64_MAX, VK_NULL_HANDLE, fence, &index);
        if (r < 0) { line(L"FAIL  acquire (%d) at frame %u", r, frame); break; }
        vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);
        vkResetFences(dev, 1, &fence);
        // 3 seconds each of stages 1 and 2, then stage 3 for good
        const uint32_t stage = frame < 180 ? 1 : frame < 360 ? 2 : 3;
        const bool first = frame == 0 || frame == 180 || frame == 360;
        if (first) line(L"stage %u starts", stage);
        vkBeginCommandBuffer(cb, &bi);
        if (stage == 1) {
            barrier(images[index], 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkClearColorValue red{{0.8f, 0.f, 0.f, 1.f}};
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(cb, images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &range);
            barrier(images[index], 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        } else {
        barrier(images[index], 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att.imageView = views[index];
        att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.clearValue.color = {{0.05f, stage == 2 ? 0.6f : 0.08f, 0.14f, 1.0f}};
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, sw.imageExtent};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &att;
        vkCmdBeginRenderingKHR(cb, &ri);
        if (stage == 3) {
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        const VkViewport viewport{0, 0, 1920, 1080, 0, 1};
        const VkRect2D scissor{{0, 0}, sw.imageExtent};
        vkCmdSetViewport(cb, 0, 1, &viewport);
        vkCmdSetScissor(cb, 0, 1, &scissor);
        const float t = static_cast<float>(frame);
        Push pc{};
        pc.half_size[0] = pc.half_size[1] = 0.62f + 0.06f * std::sin(t * 0.05f);
        pc.angle = t * 0.02f;
        pc.aspect = 1920.f / 1080.f;
        vkCmdPushConstants(cb, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
        vkCmdDraw(cb, 4, 1, 0, 0);
        pc.center[0] = 0.78f;
        pc.center[1] = -0.72f;
        pc.half_size[0] = pc.half_size[1] = 0.16f;
        pc.angle = 0.f;
        pc.lod = 2.f;
        vkCmdPushConstants(cb, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
        vkCmdDraw(cb, 4, 1, 0, 0);
        }
        vkCmdEndRenderingKHR(cb);
        barrier(images[index], 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        }
        const VkResult ended = vkEndCommandBuffer(cb);
        if (ended < 0) { line(L"FAIL  end commands (%d) at frame %u", ended, frame); break; }
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cb;
        r = vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        if (r < 0) { line(L"FAIL  submit (%d) at frame %u", r, frame); break; }
        const VkResult idle = vkQueueWaitIdle(queue);
        if (idle < 0) { line(L"FAIL  GPU wait (%d) at frame %u", idle, frame); break; }
        if (first) line(L"stage %u: GPU finished the frame", stage);
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.swapchainCount = 1;
        pi.pSwapchains = &chain;
        pi.pImageIndices = &index;
        r = vkQueuePresentKHR(queue, &pi);
        if (r < 0) {
            line(L"FAIL  present (%d) at frame %u, Present 0x%08lX, device removed 0x%08lX", r, frame,
                 static_cast<unsigned long>(presentHr ? *presentHr : 0), static_cast<unsigned long>(removedHr ? *removedHr : 0));
            break;
        }
        if (first) line(L"stage %u: on screen", stage);
    }
    // the window now belongs to the Vulkan swapchain, so no text screen can follow: leave the trail in report.txt and stay up
    for (;;) window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
}
