# SPDX-License-Identifier: GPL-3.0-or-later
# Builds Mesa's Vulkan-on-D3D12 driver (dzn) as a UWP DLL.
# Adapted from tools/xbox/build-spirv-to-dxil.ps1 in Jadyx (https://github.com/JulianDr14/jadyx), Copyright 2026 Jadyx Project.
$ErrorActionPreference = 'Stop'
$MesaVersion = '26.2.3'
$work = Join-Path $env:RUNNER_TEMP 'mesa-work'
$src = Join-Path $work "mesa-$MesaVersion"
$build = Join-Path $work 'build-uwp'
New-Item -ItemType Directory -Force $work, out | Out-Null

$tarball = Join-Path $work "mesa-$MesaVersion.tar.xz"
Invoke-WebRequest "https://archive.mesa3d.org/mesa-$MesaVersion.tar.xz" -OutFile $tarball
python -c "import sys, tarfile; t = tarfile.open(sys.argv[1]); t.extractall(sys.argv[2], members=[m for m in t if not m.issym() and not m.islnk()])" $tarball $work
if ($LASTEXITCODE) { throw 'extract failed' }

function Patch-File([string] $rel, [string] $old, [string] $new) {
    $path = Join-Path $src $rel
    $text = [IO.File]::ReadAllText($path)
    if (-not $text.Contains($old)) { throw "$rel changed upstream: the patch no longer applies" }
    [IO.File]::WriteAllText($path, $text.Replace($old, $new))
}
# UWP apps have no console window.
Patch-File "src\util\os_misc.c" "#if !defined(_GAMING_XBOX)`n   if(GetConsoleWindow()" "#if !defined(_GAMING_XBOX) && !defined(MESA_UWP)`n   if(GetConsoleWindow()"
# Xbox: SetViewInstanceMask makes a command list without view instancing fail to close. Only call it for multiview.
Patch-File "src\microsoft\vulkan\dzn_cmd_buffer.c" "         else`n            view_instance_mask = 1;" "#ifndef MESA_UWP`n         else`n            view_instance_mask = 1;`n#endif"

python (Join-Path $PSScriptRoot 'patch_wsi.py') (Join-Path $src 'src\vulkan\wsi\wsi_common_win32.cpp')
if ($LASTEXITCODE) { throw 'patching the window code failed' }
python (Join-Path $PSScriptRoot 'patch_cmd.py') (Join-Path $src 'src\microsoft\vulkan\dzn_cmd_buffer.c')
if ($LASTEXITCODE) { throw 'patching the draw code failed' }
python (Join-Path $PSScriptRoot 'patch_diag.py') (Join-Path $src 'src\microsoft\vulkan\dzn_pipeline.c')
if ($LASTEXITCODE) { throw 'patching the pipeline code failed' }
python (Join-Path $PSScriptRoot 'patch_wave.py') (Join-Path $src 'src\microsoft\compiler\nir_to_dxil.c')
if ($LASTEXITCODE) { throw 'patching the shader compiler failed' }
python (Join-Path $PSScriptRoot 'patch_pso.py') (Join-Path $src 'src\microsoft\vulkan')
if ($LASTEXITCODE) { throw 'patching the draw-time pipelines failed' }

python (Join-Path $PSScriptRoot 'patch_depth.py') (Join-Path $src 'src\microsoft\vulkan\dzn_image.c')
if ($LASTEXITCODE) { throw 'patching the depth images failed' }
python (Join-Path $PSScriptRoot 'patch_half.py') (Join-Path $src 'src\compiler\nir\nir_lower_alu_width.c')
if ($LASTEXITCODE) { throw 'patching the half unpacking failed' }

$vsRoot = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$vcvars = Join-Path $vsRoot 'VC\Auxiliary\Build\vcvarsall.bat'
foreach ($line in (& cmd.exe /c "`"$vcvars`" x64 >nul && set")) {
    if ($line -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
}
$storeLib = (Join-Path $env:VCToolsInstallDir 'lib\x64\store').Replace('\', '/')
if (-not (Test-Path $storeLib)) { throw 'the Store CRT is missing' }
$stubs = (Join-Path $work 'stubs.obj').Replace('\', '/')
cl /nologo /c /O2 /MD "/Fo$stubs" (Join-Path $PSScriptRoot 'stubs.c')
if ($LASTEXITCODE) { throw 'compiling stubs failed' }
$linkArgs = "['/LIBPATH:$storeLib', '$stubs', 'WindowsApp.lib', '/APPCONTAINER', '/MAP']"
$cross = Join-Path $work 'uwp-x64.cross.ini'
@"
[binaries]
c = 'cl'
cpp = 'cl'
ar = 'lib'

[built-in options]
c_args = ['/DMESA_UWP']
cpp_args = ['/DMESA_UWP']
c_winlibs = []
cpp_winlibs = []
c_link_args = $linkArgs
cpp_link_args = $linkArgs

[properties]
needs_exe_wrapper = true

[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
"@ | Set-Content -Encoding ascii $cross

meson setup $build $src --cross-file $cross --backend=ninja --buildtype=release -Db_vscrt=md `
    -Dplatforms=windows -Dgallium-drivers= -Dvulkan-drivers=microsoft-experimental `
    -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Degl=disabled -Dglx=disabled -Dgbm=disabled `
    -Dllvm=disabled -Dmicrosoft-clc=disabled -Dshader-cache=disabled -Dzlib=disabled -Dzstd=disabled `
    -Dexpat=disabled -Dxmlconfig=disabled -Dvalgrind=disabled -Dlibunwind=disabled `
    -Dbuild-tests=false -Dvideo-codecs=
if ($LASTEXITCODE) { throw 'meson setup failed' }

# -k 0: report every failure in one run.
ninja -C $build -k 0 src/microsoft/vulkan/vulkan_dzn.dll
if ($LASTEXITCODE) { throw 'building vulkan_dzn.dll failed' }
$dll = Join-Path $build 'src\microsoft\vulkan\vulkan_dzn.dll'
dumpbin /nologo /dependents $dll
Copy-Item $dll out/
$map = Get-ChildItem (Join-Path $build 'src\microsoft\vulkan') -Filter 'vulkan_dzn*.map' | Select-Object -First 1
if ($map) { python (Join-Path $PSScriptRoot 'name_offsets.py') $map.FullName d7c4 b4be 4549 }
