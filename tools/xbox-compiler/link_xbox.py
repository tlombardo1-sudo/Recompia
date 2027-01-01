"""On the console: build the game's libraries if they are not there yet (pkp_build.py), then link them into
<out>/pkp.dll, which the Xbox game app loads.   link_xbox.py <dump folder> <out folder>"""
import os
import shutil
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
# Zig finds its libraries beside its own exe, which in an installed app resolves to a \\?\Volume{...} path, where the
# forward slashes it uses do not work. Point it at a copy on the dump's drive.
source = os.path.join(os.path.dirname(zig), 'lib')
copy = os.path.join(out, 'zig-lib')
marker = os.path.join(copy, 'copied.txt')
if not os.path.isfile(marker):
    print('copying the compiler libraries to the USB drive (once, several minutes)', flush=True)
    shutil.rmtree(copy, ignore_errors=True)
    for count, (folder, _, files) in enumerate(os.walk(source)):
        target = os.path.join(copy, os.path.relpath(folder, source))
        os.makedirs(target, exist_ok=True)
        for name in files:
            shutil.copyfile(os.path.join(folder, name), os.path.join(target, name))
        if count % 100 == 0:
            print('  %d folders copied' % count, flush=True)
    with open(marker, 'w') as f:
        f.write('complete')
os.environ['ZIG_LIB_DIR'] = os.path.normpath(copy)
# a cache of its own, started clean: the last try left damaged entries
cache = os.path.join(out, 'zig-cache-dll')
shutil.rmtree(cache, ignore_errors=True)
os.environ['ZIG_LOCAL_CACHE_DIR'] = cache
os.environ['ZIG_GLOBAL_CACHE_DIR'] = cache
print('compiler libraries: ' + os.environ['ZIG_LIB_DIR'], flush=True)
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
