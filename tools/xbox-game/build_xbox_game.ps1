# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the game for Xbox Dev Mode from your own dump, on a Windows PC. See README.md beside this file.
param(
    [string]$Exefs,       # the dump's exefs folder (main, sdk, subsdk0, rtld), game update 3.0.0
    [string]$DozenAppx,   # RecompiaProbe.appx from the xbox-dozen download (brings the patched graphics driver)
    [string]$BuildDir = 'build/xbox',
    [int]$Jobs = 4,       # compiles at once while lifting; lower it if the PC runs out of memory
    [switch]$StandIn      # CI only: no dump
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
if (-not $DozenAppx) { throw 'give -DozenAppx <path to RecompiaProbe.appx>' }
$DozenAppx = (Resolve-Path $DozenAppx).Path
if (-not $StandIn) {
    if (-not $Exefs) { throw 'give -Exefs <path to the exefs folder>' }
    $Exefs = (Resolve-Path $Exefs).Path
    foreach ($f in 'main', 'sdk', 'subsdk0', 'rtld') { if (-not (Test-Path "$Exefs\$f")) { throw "no '$f' in $Exefs" } }
}
function Run([string]$exe, [string[]]$a) { & $exe @a; if ($LASTEXITCODE) { throw "$exe failed ($LASTEXITCODE)" } }
Set-Location $root

# the Visual C++ environment, then the tools
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
if (-not $vs) { throw 'Visual Studio Build Tools not found' }
foreach ($l in (& cmd.exe /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set")) {
    if ($l -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
}
$env:PATH = "C:\Program Files\LLVM\bin;$env:PATH"
foreach ($t in 'clang-cl', 'cmake', 'ninja', 'python') { if (-not (Get-Command $t -ErrorAction SilentlyContinue)) { throw "$t is not installed (see README.md)" } }
$cc = 'C:/Program Files/LLVM/bin/clang-cl.exe'
$common = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_C_COMPILER=$cc", "-DCMAKE_CXX_COMPILER=$cc")

if (-not (Test-Path tools/textures/build/release/astc2bc7.lib)) {
    ./tools/textures/scripts/fetch_third_party.ps1
    ./tools/textures/scripts/build.ps1
    Set-Location $root
}

$gameArgs = @('-DPKP_XBOX_STANDIN=ON')
if (-not $StandIn) {
    if (-not (Test-Path tools/.venv/Scripts/python.exe)) {
        Run python @('-m', 'venv', 'tools/.venv')
        Run tools/.venv/Scripts/python.exe @('-m', 'pip', 'install', '-r', 'recomp/requirements.txt')
    }
    # The lifted libraries must use the same static C runtime (/MT) as the runtime and app, or the link fails.
    Run cmake (@('-S', 'recomp/games/pkp', '-B', 'work/build/pkp', "-DPKP_EXEFS=$($Exefs -replace '\\','/')",
                 '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded') + $common)
    Run cmake @('--build', 'work/build/pkp', '--target', 'pkp_modules', '-j', "$Jobs")
    $gameArgs = @('-DPKP_XBOX_STANDIN=OFF', "-DPKP_XBOX_LIB_DIR=$($root -replace '\\','/')/work/build/pkp")
}

Run cmake (@('-S', 'runtime', '-B', $BuildDir, '-DNXRT_UWP_CHECK=ON', '-DCMAKE_C_STANDARD_LIBRARIES=WindowsApp.lib',
             '-DCMAKE_CXX_STANDARD_LIBRARIES=WindowsApp.lib') + $common + $gameArgs)
Run cmake @('--build', $BuildDir, '--target', 'nxrt_xbox_pkp')

# package
$out = if ($StandIn) { 'obj/standin-package' } else { 'out' }
$pkg = 'obj/game'
Remove-Item -Recurse -Force $pkg, obj/driver -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$pkg/Assets", "$pkg/fonts", "$pkg/prompts", obj/driver, $out | Out-Null
$sdk = (Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" | Sort-Object FullName | Select-Object -Last 1).DirectoryName
Run "$sdk\makeappx.exe" @('unpack', '/o', '/p', $DozenAppx, '/d', 'obj/driver')
foreach ($f in 'vulkan_dzn.dll', 'dxil.dll', 'vcruntime140_app.dll', 'vcruntime140_1_app.dll') { Copy-Item "obj/driver/$f" $pkg }
# Refuse a driver from an older download (the zips all have the same name): the link time is in the DLL's header.
$dll = [IO.File]::ReadAllBytes((Resolve-Path obj/driver/vulkan_dzn.dll).Path)
$built = [DateTimeOffset]::FromUnixTimeSeconds([BitConverter]::ToUInt32($dll, [BitConverter]::ToInt32($dll, 0x3C) + 8)).UtcDateTime
$needed = [DateTime]::new(2027, 1, 1, 6, 33, 0, [DateTimeKind]::Utc)   # the build with the shader and shadow map fixes
Write-Host "graphics driver built $($built.ToString('u'))"
if ($built -lt $needed) { throw "old graphics driver: $DozenAppx is from an earlier download. Delete it, download xbox-dozen again and retry." }
Copy-Item "$sdk\dxcompiler.dll" $pkg   # the driver uses it only to word the shader validator's errors
Copy-Item obj/driver/Assets/* "$pkg/Assets/"
Copy-Item "$BuildDir/nxrt_xbox_pkp.exe" "$pkg/probe.exe"   # the name the manifest starts
Copy-Item "$BuildDir/nxrt_xbox_pkp.map" "$pkg/probe.map"   # crash reports name host functions from it
Copy-Item runtime/assets/fonts/DejaVuSans.ttf "$pkg/fonts/"
Copy-Item runtime/assets/prompts/prompt_icons.pak "$pkg/prompts/"
Copy-Item tools/textures/build/release/astcdec-*-shared.dll $pkg -ErrorAction SilentlyContinue
(Get-Content tools/xbox-probe/AppxManifest.xml -Raw) -replace 'Version="1\.0\.\d+\.0"', 'Version="1.0.114.0"' | Set-Content "$pkg/AppxManifest.xml"
Run "$sdk\makeappx.exe" @('pack', '/o', '/d', $pkg, '/p', "$out/RecompiaGame.appx")
$cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=RecompiaProbe' -KeyUsage DigitalSignature `
    -CertStoreLocation Cert:\CurrentUser\My -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
Run "$sdk\signtool.exe" @('sign', '/fd', 'SHA256', '/sha1', $cert.Thumbprint, "$out/RecompiaGame.appx")
Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)"
Write-Host "built $out/RecompiaGame.appx"
