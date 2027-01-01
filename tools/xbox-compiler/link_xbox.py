"""On the console: build the game's libraries if they are not there yet (pkp_build.py), then link them into
<out>/pkp.dll, which the Xbox game app loads.   link_xbox.py <dump folder> <out folder>"""
import os
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
tools = os.path.join(here, 'build')
sdk = os.path.join(tools, 'sdk')
dump, out = sys.argv[1], sys.argv[2]
lib = os.path.join(out, 'build', 'lib')
libs = [os.path.join(lib, 'pkp_%s.a' % m) for m in ('main', 'sdk', 'subsdk0', 'rtld')]
header = os.path.join(lib, 'gen', 'nx_modules.gen.h')

if not all(os.path.isfile(f) for f in libs + [header]):
    print('the libraries are not there: building the game (this takes hours)', flush=True)
    rc = subprocess.run([sys.executable, '-I', '-u', os.path.join(tools, 'pkp_build.py'), '--exefs',
                         os.path.join(dump, 'exefs'), '--game', out, '--jobs', '2']).returncode
    if rc:
        sys.exit(rc)
else:
    print('the libraries from the last build are there: only linking', flush=True)

zig = next((p for p in (os.path.join(tools, 'zig', 'zig.exe'), os.path.join(tools, 'zig.exe')) if os.path.isfile(p)), None)
if not zig:
    zig = next(os.path.join(d, 'zig.exe') for d, _, files in os.walk(tools) if 'zig.exe' in files)
temp = os.environ['TEMP']
os.environ['ZIG_LOCAL_CACHE_DIR'] = os.path.join(temp, 'zig-local')
os.environ['ZIG_GLOBAL_CACHE_DIR'] = os.path.join(temp, 'zig-global')
wrapper = os.path.join(temp, 'nx_game_main.cpp')
with open(wrapper, 'w') as f:
    f.write('int pkp_stub_main(int argc, char** argv);\n'
            'extern "C" __declspec(dllexport) int nx_game_main(int argc, char** argv) { return pkp_stub_main(argc, argv); }\n')
dll = os.path.join(out, 'pkp.dll')
cmd = [zig, 'c++', '-target', 'x86_64-windows-gnu', '-mcpu=x86_64+cx16', '-O1', '-fno-exceptions', '-fno-rtti',
       '-Dmain=pkp_stub_main', '-I', sdk, '-I', os.path.join(lib, 'gen'), os.path.join(sdk, 'pkp_stub.cpp'), wrapper] + libs + [
       os.path.join(sdk, 'pkp_rt.lib'), '-shared', '-o', dll + '.new']
print('linking pkp.dll', flush=True)
rc = subprocess.run(cmd, cwd=sdk).returncode
if rc:
    sys.exit(rc)
os.replace(dll + '.new', dll)
print('pkp.dll is ready: %d MB' % (os.path.getsize(dll) >> 20))
