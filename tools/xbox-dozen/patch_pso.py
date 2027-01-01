"""Mesa ignores a failed CreatePipelineState for a pipeline variant made at draw time (an assert, gone in release builds) and
gives Direct3D a null pipeline, which crashes in D3D12Core. Skip those draws instead, and log why pipelines fail."""
import re, sys
root = sys.argv[1]

LOG = r'''
#include <stdio.h>
/* Pipeline failures, in the file the app names in NXRT_DZN_LOG, else in its temporary folder (AC\Temp\dzn.log). */
static void
nx_dzn_log(const char *what, long code)
{
   wchar_t path[MAX_PATH + 16];
   DWORD n = GetEnvironmentVariableW(L"NXRT_DZN_LOG", path, MAX_PATH);
   if (!n || n >= MAX_PATH) {
      n = GetTempPathW(MAX_PATH, path);
      if (!n || n > MAX_PATH)
         return;
      wcscat(path, L"dzn.log");
   }
   FILE *f = _wfopen(path, L"a");
   if (f) {
      fprintf(f, "%s: 0x%08lx\n", what, (unsigned long)code);
      fclose(f);
   }
}

/* One line when the first pipeline is made, so that an empty log means "no failures" and not "no log". */
static void
nx_dzn_log_once(void)
{
   static int said;
   if (!said) {
      said = 1;
      nx_dzn_log("driver log started (first graphics pipeline)", 0);
   }
}

/* Draws left out for want of a pipeline: a line at the 1st, 10th, 100th ... */
void
nx_dzn_skipped_draw(void)
{
   static long count, next = 1;
   if (++count == next) {
      nx_dzn_log("draws skipped so far (the value, in hex)", count);
      next *= 10;
   }
}

/* A refused pipeline's shader, beside the log (<log>.vs.bin and so on). */
static void
nx_dzn_dump(const char *stage, const void *data, size_t size)
{
   wchar_t path[MAX_PATH + 32];
   DWORD n = GetEnvironmentVariableW(L"NXRT_DZN_LOG", path, MAX_PATH);
   if (!n || n >= MAX_PATH || !data || !size)
      return;
   swprintf(path + n, 32, L".%hs.bin", stage);
   FILE *f = _wfopen(path, L"wb");
   if (f) {
      fwrite(data, 1, size, f);
      fclose(f);
   }
}
'''

def edit(name, pairs):
    path = f'{root}/{name}'
    s = open(path, encoding='utf-8').read()
    for old, new, count in pairs:
        found = s.count(old)
        if found != count:
            sys.exit(f'patch_pso: {name}: expected {count} of {old!r}, found {found}')
        s = s.replace(old, new)
    open(path, 'w', encoding='utf-8').write(s)
    return s

path = f'{root}/dzn_pipeline.c'
s = open(path, encoding='utf-8').read()

# the log function, before the first function that uses it
s, n = re.subn(r'^static VkResult\ndzn_graphics_pipeline_create\(', lambda m: LOG + '\n' + m.group(0), s, flags=re.M)
if n != 1:
    sys.exit('patch_pso: no place for the log')

def one(old, new):
    global s
    if s.count(old) != 1:
        sys.exit(f'patch_pso: expected one {old!r}, found {s.count(old)}')
    s = s.replace(old, new)

# the variant made at draw time
RETRY = r'''if (FAILED(hres)) {
         char what[200];
         nx_dzn_log("draw-time graphics pipeline variant failed", hres);
         snprintf(what, sizeof(what), "  it was: topology %d, strip cut %d, stencil %d, depth format %d, multiview %d",
                  (int)pipeline->ia.topology, (int)masked_key.ib_strip_cut, (int)pipeline->zsa.stencil_test.enable,
                  (int)pipeline->zsa.ds_fmt, (int)pipeline->multiview.native_view_instancing);
         nx_dzn_log(what, 0);
         variant->state = NULL;

         D3D12_INDEX_BUFFER_STRIP_CUT_VALUE *cut =
            dzn_graphics_pipeline_get_desc(pipeline, stream_buf, ib_strip_cut);
         if (cut && *cut != D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED) {
            *cut = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
            hres = ID3D12Device4_CreatePipelineState(device->dev, &stream_desc,
                                                     &IID_ID3D12PipelineState, (void**)(&variant->state));
            nx_dzn_log("  retry without the strip cut value", hres);
         }
         /* both depth-stencil layouts begin with the same four members */
         D3D12_DEPTH_STENCIL_DESC1 *zs = (void *)dzn_graphics_pipeline_get_desc(pipeline, stream_buf, ds);
         if (FAILED(hres) && zs) {
            variant->state = NULL;
            zs->StencilEnable = FALSE;
            hres = ID3D12Device4_CreatePipelineState(device->dev, &stream_desc,
                                                     &IID_ID3D12PipelineState, (void**)(&variant->state));
            nx_dzn_log("  retry without stencil", hres);
            if (FAILED(hres)) {
               variant->state = NULL;
               zs->DepthEnable = FALSE;
               hres = ID3D12Device4_CreatePipelineState(device->dev, &stream_desc,
                                                        &IID_ID3D12PipelineState, (void**)(&variant->state));
               nx_dzn_log("  retry without depth", hres);
            }
         }
         if (FAILED(hres)) {
            variant->state = NULL;

            /* nothing helped: say what else it holds, and see whether the pixel shader is the part refused */
            static int dumped;
            static const char *stages[] = { "vs", "tcs", "tes", "gs", "ps" };
            for (int i = 0; i < MAX_VERTEX_GENERIC_ATTRIBS && pipeline->templates.inputs[i].SemanticName; i++) {
               const D3D12_INPUT_ELEMENT_DESC *in = &pipeline->templates.inputs[i];
               snprintf(what, sizeof(what), "  input %u: format %d, slot %u, offset %u, per instance %d",
                        in->SemanticIndex, (int)in->Format, in->InputSlot, in->AlignedByteOffset, (int)in->InputSlotClass);
               nx_dzn_log(what, 0);
            }
            for (int i = 0; i < 5; i++) {
               const D3D12_SHADER_BYTECODE *bc = pipeline->templates.shaders[i].bc;
               if (!bc)
                  continue;
               snprintf(what, sizeof(what), "  shader %s: bytes (hex)", stages[i]);
               nx_dzn_log(what, (long)bc->BytecodeLength);
               if (!dumped)
                  nx_dzn_dump(stages[i], bc->pShaderBytecode, bc->BytecodeLength);
            }
            dumped = 1;
            const D3D12_SHADER_BYTECODE *ps = pipeline->templates.shaders[MESA_SHADER_FRAGMENT].bc;
            if (ps) {
               D3D12_SHADER_BYTECODE *copy = (void *)((uint8_t *)stream_buf + ((const uint8_t *)ps - (const uint8_t *)pipeline->templates.stream_buf));
               const D3D12_SHADER_BYTECODE kept = *copy;
               copy->pShaderBytecode = NULL;
               copy->BytecodeLength = 0;
               ID3D12PipelineState *probe = NULL;
               HRESULT without = ID3D12Device4_CreatePipelineState(device->dev, &stream_desc,
                                                                   &IID_ID3D12PipelineState, (void**)(&probe));
               nx_dzn_log("  without the pixel shader", without);
               if (SUCCEEDED(without))
                  ID3D12PipelineState_Release(probe);
               *copy = kept;
            }
         }
      }
      '''
one('ASSERTED HRESULT hres = ID3D12Device4_CreatePipelineState(', 'HRESULT hres = ID3D12Device4_CreatePipelineState(')
one('assert(!FAILED(hres));\n      he = _mesa_hash_table_insert',
    RETRY + 'he = _mesa_hash_table_insert')

# graphics pipelines made ahead (compute: patch_diag.py)
s, n = re.subn(r'( +)(hres = ID3D12Device4_CreatePipelineState\(device->dev, stream_desc,[^;]*;)',
               lambda m: f'{m[1]}{m[2]}\n{m[1]}nx_dzn_log_once();\n{m[1]}if (FAILED(hres))\n{m[1]}   nx_dzn_log("graphics pipeline failed", hres);', s)
if n != 1:
    sys.exit('patch_pso: graphics creation not found')
open(path, 'w', encoding='utf-8').write(s)

# never hand Direct3D a null pipeline, and do not draw without one
path = f'{root}/dzn_cmd_buffer.c'
s = open(path, encoding='utf-8').read()
one('ID3D12GraphicsCommandList1_SetPipelineState(cmdbuf->cmdlist, pipeline->state);',
    'if (pipeline->state) ID3D12GraphicsCommandList1_SetPipelineState(cmdbuf->cmdlist, pipeline->state);')
guard = 'if (!cmdbuf->state.bindpoint[VK_PIPELINE_BIND_POINT_GRAPHICS].pipeline->state) nx_dzn_skipped_draw(); else '
s, n = re.subn(r'ID3D12GraphicsCommandList1_(DrawIndexedInstanced\(cmdbuf->cmdlist, (?:vertexCount|indexCount)|DrawInstanced\(cmdbuf->cmdlist, vertexCount)',
               lambda m: guard + m[0], s)
if n != 3:
    sys.exit(f'patch_pso: expected 3 draw calls, found {n}')
s, n = re.subn(r'^#include [^\n]*\n(?!#include)', lambda m: m[0] + '\nvoid nx_dzn_skipped_draw(void);\n', s, count=1, flags=re.M)
if n != 1:
    sys.exit('patch_pso: no place for the declaration')
open(path, 'w', encoding='utf-8').write(s)
