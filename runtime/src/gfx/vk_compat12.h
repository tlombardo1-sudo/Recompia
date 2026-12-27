// Stand-ins for Vulkan 1.3 device entry points on a 1.2 driver (Mesa's Dozen on Xbox).
#pragma once

namespace nxrt::gfx {

// Call after volkLoadDevice and before anything wraps the entry points, on devices below 1.3 only.
// Needs VK_KHR_dynamic_rendering and VK_KHR_synchronization2 enabled. Extended dynamic state is not covered:
// that state has to be part of the pipeline.
void install_vulkan12_fallbacks();

}  // namespace nxrt::gfx
