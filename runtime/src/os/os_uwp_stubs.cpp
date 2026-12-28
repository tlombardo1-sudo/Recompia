// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox / UWP stand-ins for desktop-only files.
#if defined(NXRT_UWP)
#include <cstdio>
#include <vector>
#include "nxrt/audio_sink.h"
#include "../gfx/extras/win_display.h"

namespace nxrt::audio {
std::vector<OutputDevice> list_output_devices() { return {}; }   // the system's default output is used
}

namespace nxrt::extras {
bool query_display_hdr(void*, DisplayHdrInfo* out) {   // HDR reads as off
    if (!out) return false;
    *out = DisplayHdrInfo{};
    std::snprintf(out->how, sizeof out->how, "not queried on Xbox");
    return false;
}
}
#endif
