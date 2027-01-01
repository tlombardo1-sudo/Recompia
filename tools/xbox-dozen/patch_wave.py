"""Xbox: dzn marks compute shaders WaveSize=64 in the DXIL module but not in its PSV0 part, and the validator then refuses
every one of them. The console only has 64-wide waves, so leave the mark out."""
import re, sys
path = sys.argv[1]
s = open(path, encoding='utf-8').read()
s, n = re.subn(r'emit_tag\(\s*ctx\s*,\s*DXIL_SHADER_TAG_WAVE_SIZE(?:_RANGE)?\s*,\s*emit_wave_size(?:_range)?\(ctx\)\s*\)', 'true', s)
if not n:
    sys.exit('patch_wave: no wave size tag found')
print(f'patch_wave: {n} wave size tag(s) left out')
open(path, 'w', encoding='utf-8').write(s)
