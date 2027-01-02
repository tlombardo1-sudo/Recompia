"""Xbox: Mesa lowers unpackHalf2x16 to real 16-bit types, so a shader using it needs native 16-bit support. The console
refuses the pipeline of one such vertex shader. Use D3D's f16tof32 on the 32-bit value instead, which needs none."""
import sys
path = sys.argv[1]
s = open(path, encoding='utf-8').read()
old = '''      nir_def *unpacked = nir_unpack_32_2x16(b, nir_ssa_for_alu_src(b, alu, 0));
      return nir_vec2(b,
                      nir_f2f32(b, nir_channel(b, unpacked, 0)),
                      nir_f2f32(b, nir_channel(b, unpacked, 1)));
'''
new = '''      nir_def *packed = nir_ssa_for_alu_src(b, alu, 0);
      return nir_vec2(b,
                      nir_unpack_half_x_dxil(b, packed),
                      nir_unpack_half_x_dxil(b, nir_ushr_imm(b, packed, 16)));
'''
if s.count(old) != 1:
    sys.exit('patch_half: the half unpacking changed upstream')
open(path, 'w', encoding='utf-8').write(s.replace(old, new))
print('patch_half: half unpacking kept 32-bit')
