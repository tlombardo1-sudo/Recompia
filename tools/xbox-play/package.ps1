# SPDX-License-Identifier: GPL-3.0-or-later
# Packages the app that plays a game compiled on the console (CI; the exe is in build/rt).
param([Parameter(Mandatory)][string]$DozenAppx, [string]$BuildDir = 'build/rt')
$ErrorActionPreference = 'Stop'
Set-Location (Resolve-Path "$PSScriptRoot\..\..").Path
function Run([string]$exe, [string[]]$a) { & $exe @a; if ($LASTEXITCODE) { throw "$exe failed ($LASTEXITCODE)" } }

# package
$out = 'out'
$pkg = 'obj/game'
Remove-Item -Recurse -Force $pkg, obj/driver -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$pkg/Assets", "$pkg/fonts", "$pkg/prompts", obj/driver, $out | Out-Null
$sdk = (Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" | Sort-Object FullName | Select-Object -Last 1).DirectoryName
Run "$sdk\makeappx.exe" @('unpack', '/o', '/p', $DozenAppx, '/d', 'obj/driver')
foreach ($f in 'vulkan_dzn.dll', 'dxil.dll', 'vcruntime140_app.dll', 'vcruntime140_1_app.dll') { Copy-Item "obj/driver/$f" $pkg }
# Refuse a driver from an older download (the zips all have the same name): the link time is in the DLL's header.
$dll = [IO.File]::ReadAllBytes((Resolve-Path obj/driver/vulkan_dzn.dll).Path)
$built = [DateTimeOffset]::FromUnixTimeSeconds([BitConverter]::ToUInt32($dll, [BitConverter]::ToInt32($dll, 0x3C) + 8)).UtcDateTime
$needed = [DateTime]::new(2027, 1, 1, 11, 36, 0, [DateTimeKind]::Utc)   # the build that writes its log where the app says
Write-Host "graphics driver built $($built.ToString('u'))"
if ($built -lt $needed) { throw "old graphics driver: $DozenAppx is from an earlier download. Delete it, download xbox-dozen again and retry." }
Copy-Item "$sdk\dxcompiler.dll" $pkg   # the driver uses it only to word the shader validator's errors
Copy-Item obj/driver/Assets/* "$pkg/Assets/"
Copy-Item "$BuildDir/nxrt_xbox_play.exe" "$pkg/probe.exe"   # the name the manifest starts
Copy-Item "$BuildDir/nxrt_xbox_play.map" "$pkg/probe.map"   # crash reports name host functions from it
Copy-Item runtime/assets/fonts/DejaVuSans.ttf "$pkg/fonts/"
Copy-Item runtime/assets/prompts/prompt_icons.pak "$pkg/prompts/"
Copy-Item tools/textures/build/release/astcdec-*-shared.dll $pkg -ErrorAction SilentlyContinue
(Get-Content tools/xbox-probe/AppxManifest.xml -Raw) -replace 'Version="1\.0\.\d+\.0"', 'Version="1.0.2.0"' -replace 'Name="RecompiaProbe"', 'Name="RecompiaPlay"' -replace 'Recompia Probe', 'Recompia Play' | Set-Content "$pkg/AppxManifest.xml"
Run "$sdk\makeappx.exe" @('pack', '/o', '/d', $pkg, '/p', "$out/RecompiaPlay.appx")
$cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=RecompiaProbe' -KeyUsage DigitalSignature `
    -CertStoreLocation Cert:\CurrentUser\My -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
Run "$sdk\signtool.exe" @('sign', '/fd', 'SHA256', '/sha1', $cert.Thumbprint, "$out/RecompiaPlay.appx")
Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)"
Write-Host "built $out/RecompiaPlay.appx"
