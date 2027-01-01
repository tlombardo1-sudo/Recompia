"""Xbox: dzn records a required wave size of 64 twice, as a DXIL metadata tag and in the PSV0 part, and the validator
refuses every compute shader because its two readings differ. The console only has 64-wide waves, so leave out both.
(The validator's message swaps the two names: the side it calls 'DXIL module' is what the PSV0 part holds.)"""
import re, sys
path = sys.argv[1]
s = open(path, encoding='utf-8').read()
s, tags = re.subn(r'emit_tag\(\s*ctx\s*,\s*DXIL_SHADER_TAG_WAVE_SIZE(?:_RANGE)?\s*,\s*emit_wave_size(?:_range)?\(ctx\)\s*\)', 'true', s)
s, counts = re.subn(r'psv0->(?:min|max)_expected_wave_lane_count = ctx->shader->info\.min_subgroup_size;', ';', s)
if tags != 2 or counts != 2:
    sys.exit(f'patch_wave: expected 2 tags and 2 lane counts, found {tags} and {counts}')
print(f'patch_wave: {tags} wave size tags and {counts} PSV0 lane counts left out')
open(path, 'w', encoding='utf-8').write(s)
