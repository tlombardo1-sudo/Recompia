# Package nxrt_xbox_demo with the patched Dozen driver (taken from the probe package of the last Dozen build).
param([string]$Exe, [string]$ProbeAppx)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force pkg/Assets, obj, out | Out-Null
$kit = "${env:ProgramFiles(x86)}\Windows Kits\10"
$sdk = (Get-ChildItem "$kit\bin\10.*\x64\makeappx.exe" | Sort-Object FullName | Select-Object -Last 1).DirectoryName
& "$sdk\makeappx.exe" unpack /o /p $ProbeAppx /d obj/probe
if ($LASTEXITCODE) { throw 'unpacking the probe package failed' }
Copy-Item obj/probe/vulkan_dzn.dll, obj/probe/dxil.dll, obj/probe/vcruntime140_app.dll, obj/probe/vcruntime140_1_app.dll pkg/
Copy-Item obj/probe/Assets/* pkg/Assets/
Copy-Item $Exe pkg/probe.exe   # the name the manifest starts
(Get-Content "$PSScriptRoot\..\xbox-probe\AppxManifest.xml" -Raw) -replace 'Version="1\.0\.\d+\.0"', 'Version="1.0.11.0"' -replace 'Name="RecompiaProbe"', 'Name="RecompiaSettings"' -replace 'DisplayName="?Recompia Probe', { $_.Value -replace 'Probe', 'Settings' } -replace '<DisplayName>Recompia Probe', '<DisplayName>Recompia Settings' | Set-Content pkg/AppxManifest.xml
& "$sdk\makeappx.exe" pack /o /d pkg /p out/RecompiaSettings.appx
if ($LASTEXITCODE) { throw 'makeappx failed' }
$cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=RecompiaProbe' -KeyUsage DigitalSignature `
    -CertStoreLocation Cert:\CurrentUser\My -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
& "$sdk\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint out/RecompiaSettings.appx
if ($LASTEXITCODE) { throw 'signing failed' }
