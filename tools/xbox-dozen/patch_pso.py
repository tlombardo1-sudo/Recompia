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
one('ASSERTED HRESULT hres = ID3D12Device4_CreatePipelineState(', 'HRESULT hres = ID3D12Device4_CreatePipelineState(')
one('assert(!FAILED(hres));\n      he = _mesa_hash_table_insert',
    'if (FAILED(hres)) {\n         nx_dzn_log("draw-time graphics pipeline variant failed", hres);\n         variant->state = NULL;\n      }\n      he = _mesa_hash_table_insert')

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
guard = 'if (cmdbuf->state.bindpoint[VK_PIPELINE_BIND_POINT_GRAPHICS].pipeline->state) '
s, n = re.subn(r'ID3D12GraphicsCommandList1_(DrawIndexedInstanced\(cmdbuf->cmdlist, (?:vertexCount|indexCount)|DrawInstanced\(cmdbuf->cmdlist, vertexCount)',
               lambda m: guard + m[0], s)
if n != 3:
    sys.exit(f'patch_pso: expected 3 draw calls, found {n}')
open(path, 'w', encoding='utf-8').write(s)
