"""Diagnostics: keep why a compute pipeline failed in an exported string (Dozen reports every cause as out of host memory)."""
import re, sys
path = sys.argv[1]
s = open(path, encoding='utf-8').read()

helpers = r'''
#include <stdio.h>
__declspec(dllexport) char nx_cs_error[4096];

static HRESULT
nx_cs_create_hr(HRESULT hr, ID3D12Device4 *dev)
{
   if (FAILED(hr))
      snprintf(nx_cs_error, sizeof(nx_cs_error), "CreatePipelineState 0x%08lx, device removed reason 0x%08lx",
               (unsigned long)hr, (unsigned long)ID3D12Device4_GetDeviceRemovedReason(dev));
   return hr;
}

static bool
nx_cs_validated(bool ok, char **err)
{
   if (!ok)
      snprintf(nx_cs_error, sizeof(nx_cs_error), "DXIL validation: %s", *err ? *err : "(no message)");
   return ok;
}

'''

def function(name):
    m = re.search(r'^' + name + r'\(.*?^\}', s, re.M | re.S)
    if not m:
        sys.exit(f'patch_diag: no function {name}')
    return m

def sub_in(name, pattern, repl):
    global s
    m = function(name)
    body, n = re.subn(pattern, repl, m.group(0), flags=re.S)
    if not n:
        sys.exit(f'patch_diag: no match for {pattern} in {name}:\n{m.group(0)}')
    s = s[:m.start()] + body + s[m.end():]

# The D3D12 call itself: wrap the whole call, found by counting brackets (it sits inside FAILED(...)).
def wrap_create():
    global s
    m = function('dzn_compute_pipeline_create')
    start = s.find('ID3D12Device4_CreatePipelineState(', m.start(), m.end())
    if start < 0:
        sys.exit('patch_diag: no CreatePipelineState:\n' + m.group(0))
    depth, i = 0, s.index('(', start)
    while True:
        depth += {'(': 1, ')': -1}.get(s[i], 0)
        if not depth:
            break
        i += 1
    s = s[:start] + 'nx_cs_create_hr(' + s[start:i + 1] + ', device->dev)' + s[i + 1:]

wrap_create()
# The validator.
sub_in('dzn_pipeline_compile_shader', r'dxil_validate_module\(([^;{]*?),\s*(&\w+)\)',
       lambda m: f'nx_cs_validated(dxil_validate_module({m.group(1)}, {m.group(2)}), {m.group(2)})')
# The translation itself: nir_to_dxil failing.
sub_in('dzn_pipeline_compile_shader', r'(else \{\s*?\n)(\s*result = vk_error\(device, VK_ERROR_OUT_OF_HOST_MEMORY\);)',
       lambda m: m.group(1) + '      snprintf(nx_cs_error, sizeof(nx_cs_error), "nir_to_dxil failed");\n' + m.group(2))

# Helpers go after the last #include at the top of the file.
first_static = re.search(r'^static ', s, re.M).start()
last = list(re.finditer(r'^#include [^\n]*\n', s[:first_static], re.M))[-1].end()
s = s[:last] + helpers + s[last:]
open(path, 'w', encoding='utf-8').write(s)
