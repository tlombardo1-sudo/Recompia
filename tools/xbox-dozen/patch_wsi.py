"""UWP has a CoreWindow and no HWND or DirectComposition: the Win32 surface's hwnd carries the CoreWindow's IUnknown."""
import re, sys
path = sys.argv[1]
s = open(path, encoding='utf-8').read()

def sub(pattern, repl, at_least=1):
    global s
    s, n = re.subn(pattern, lambda m: repl.replace('@@', m.group(0)), s)
    if n < at_least:
        sys.exit(f'patch_wsi: no match for {pattern}')

# The desktop client rectangle: the app window is the 1080p screen.
sub(r'if \(!GetClientRect\(surface->hwnd, &win_rect\)\)\s*return VK_ERROR_SURFACE_LOST_KHR;',
    '\n#ifdef MESA_UWP\n   (void)surface;\n   win_rect = { 0, 0, 1920, 1080 };\n#else\n   @@\n#endif\n')
# No DirectComposition.
sub(r'wsi->dxgi\.dcomp = dcomp_get_device\(\);\s*if \(!wsi->dxgi\.dcomp\) \{[^}]*\}',
    '\n#ifndef MESA_UWP\n      @@\n#endif\n')
sub(r'wsi->dxgi\.dcomp &&', '\n#ifndef MESA_UWP\n                        @@\n#endif\n                        ')
sub(r'IDXGISwapChain1 \*swapchain1;\s*if \(FAILED\(factory->CreateSwapChainForComposition', '''
#ifdef MESA_UWP
   {
      IDXGISwapChain1 *core = NULL;
      HRESULT hr = factory->CreateSwapChainForCoreWindow(queue, (IUnknown *)surface->base.hwnd, &desc, NULL, &core);
      if (SUCCEEDED(hr)) {
         hr = core->QueryInterface(&chain->dxgi);
         core->Release();
      }
      nx_swapchain_hr = (long)hr;
      if (FAILED(hr))
         return VK_ERROR_INITIALIZATION_FAILED;
      surface->current_swapchain = chain;   /* so present never touches the absent visual */
      return VK_SUCCESS;
   }
#endif
   @@''')
# Record what Present really returned, and whether the D3D12 device was lost.
sub(r'HRESULT hres = chain->dxgi->Present1\([^;]*\);', '''@@
#ifdef MESA_UWP
   nx_present_hr = (long)hres;
   {
      ID3D12Device *d = NULL;
      if (SUCCEEDED(chain->dxgi->GetDevice(IID_PPV_ARGS(&d)))) {
         nx_removed_hr = (long)d->GetDeviceRemovedReason();
         d->Release();
      }
   }
#endif''')
sub(r'static VkResult\s+wsi_win32_queue_present_dxgi\(', '''#ifdef MESA_UWP
extern "C" __declspec(dllexport) long nx_present_hr = 0;
extern "C" __declspec(dllexport) long nx_removed_hr = 0;
#endif

@@''')
sub(r'static VkResult\s+wsi_win32_surface_create_swapchain_dxgi\(',
    '#ifdef MESA_UWP\nextern "C" __declspec(dllexport) long nx_swapchain_hr = 0;\n#endif\n\n@@')
open(path, 'w', encoding='utf-8').write(s)
