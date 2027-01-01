"""Print the driver functions at the offsets seen in a crash report (from the linker map)."""
import re, sys
syms = []
for line in open(sys.argv[1], encoding='utf-8', errors='replace'):
    m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s', line)
    if m:
        syms.append((int(m.group(2), 16) - 0x180000000, m.group(1)))
syms.sort()
for a in sys.argv[2:]:
    at = int(a, 16)
    below = [x for x in syms if 0 < x[0] <= at]
    print(f'vulkan_dzn.dll+{at:#x}: ' + (f'{below[-1][1]}+{at - below[-1][0]:#x}' if below else '?'))
