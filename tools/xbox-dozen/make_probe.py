"""Derive probe 3's source from probe 1/2's window and text code (tools/xbox-probe/main.cpp)."""
import sys
base, tests, out = sys.argv[1:4]
s = open(base, encoding='utf-8').read()
t = open(tests, encoding='utf-8').read()
start = s.index('static void line(const wchar_t* fmt, ...)')
view = s.index('struct View : implements')
head = s[:start].replace('static std::wstring g_report;', 'static std::wstring g_report;')
open(out, 'w', encoding='utf-8').write(head + t + '\n' + s[view:])
