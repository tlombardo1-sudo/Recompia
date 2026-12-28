"""Diagnostic switch for probe 7: the app can turn off single D3D12 calls in dzn's draw path (bit set = skipped)."""
import re, sys
path = sys.argv[1]
s = open(path, encoding='utf-8').read()

def in_function(name, calls):
    global s
    m = re.search(r'^' + name + r'\(.*?^\}', s, re.M | re.S)
    if not m:
        sys.exit(f'patch_cmd: no function {name}')
    body = m.group(0)
    for call, bit in calls:
        body, n = re.subn(r'\b(ID3D12GraphicsCommandList1_' + call + r'\()', rf'NX_CALL({bit}) \1', body)
        if not n:
            sys.exit(f'patch_cmd: no {call} in {name}')
    s = s[:m.start()] + body + s[m.end():]

in_function('dzn_cmd_buffer_update_pipeline', [('SetGraphicsRootSignature', 0), ('IASetPrimitiveTopology', 1),
            ('SetPipelineState', 2), ('SetViewInstanceMask', 3), ('SetDescriptorHeaps', 4)])
in_function('dzn_cmd_buffer_update_heaps', [('SetDescriptorHeaps', 4), ('SetGraphicsRootDescriptorTable', 4)])
in_function('dzn_cmd_buffer_update_sysvals', [('SetGraphicsRoot32BitConstants', 5)])
in_function('dzn_cmd_buffer_update_viewports', [('RSSetViewports', 6)])
in_function('dzn_cmd_buffer_update_scissors', [('RSSetScissorRects', 6)])
in_function('dzn_cmd_buffer_update_push_constants', [('SetGraphicsRoot32BitConstants', 7)])
in_function('dzn_cmd_buffer_update_blend_constants', [('OMSetBlendFactor', 8)])
in_function('dzn_CmdDraw', [('DrawInstanced', 9)])

decl = '''__declspec(dllexport) unsigned nx_skip = 0;
#define NX_CALL(bit) if (nx_skip & (1u << (bit))) {} else

'''
s, n = re.subn(r'^static void\ndzn_cmd_buffer_update_pipeline\(', lambda m: decl + m.group(0), s, flags=re.M)
if n != 1:
    sys.exit('patch_cmd: no place for the switch')
open(path, 'w', encoding='utf-8').write(s)
