"""Xbox: dzn gives a 16 or 32 bit depth image that shaders also read (the game's shadow map) a colour format, R16_UNORM or
R32_FLOAT, which Direct3D refuses for a depth buffer. Make it typeless, as dzn already does for the 24 bit one."""
import sys
path = sys.argv[1]
s = open(path, encoding='utf-8').read()
mark = '*out = dzn_image_to_handle(image);'
if s.count(mark) != 1:
    sys.exit(f'patch_depth: expected one {mark!r}, found {s.count(mark)}')
fix = '''if ((image->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) &&
       (image->desc.Format == DXGI_FORMAT_R16_UNORM || image->desc.Format == DXGI_FORMAT_R32_FLOAT)) {
      image->desc.Format = image->desc.Format == DXGI_FORMAT_R16_UNORM ?
                           DXGI_FORMAT_R16_TYPELESS : DXGI_FORMAT_R32_TYPELESS;
      image->castable_format_count = 0;
   }

   '''
open(path, 'w', encoding='utf-8').write(s.replace(mark, fix + mark))
