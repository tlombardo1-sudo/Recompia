$ErrorActionPreference = 'Stop'
$work = Join-Path $env:RUNNER_TEMP 'mesa-work'
$probe = Join-Path $PSScriptRoot '..\xbox-probe'
New-Item -ItemType Directory -Force pkg/Assets, obj | Out-Null

$vsRoot = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
foreach ($line in (& cmd.exe /c "`"$vsRoot\VC\Auxiliary\Build\vcvarsall.bat`" x64 >nul && set")) {
    if ($line -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
}
python (Join-Path $PSScriptRoot 'make_probe.py') "$probe\main.cpp" (Join-Path $PSScriptRoot 'tests.cpp') obj/probe3.cpp
if ($LASTEXITCODE) { throw 'generating source failed' }
cl /nologo /std:c++20 /EHsc /O2 /MT /W3 /DUNICODE /D_UNICODE "/I$work\mesa-26.2.3\include" "/I$PSScriptRoot\..\..\runtime\src\gfx" /Fo:obj/ /Fe:pkg/probe.exe obj/probe3.cpp `
   /link /APPCONTAINER /SUBSYSTEM:WINDOWS WindowsApp.lib d3d11.lib d3d12.lib dxgi.lib d2d1.lib dwrite.lib
if ($LASTEXITCODE) { throw 'compile failed' }

Copy-Item out/vulkan_dzn.dll pkg/
$kit = "${env:ProgramFiles(x86)}\Windows Kits\10"
$sdk = (Get-ChildItem "$kit\bin\10.*\x64\makeappx.exe" | Sort-Object FullName | Select-Object -Last 1).DirectoryName
Copy-Item "$sdk\dxil.dll" pkg/

# The driver uses the app-model C runtime: ship its DLLs inside the package.
$vclibs = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs\14.0\Appx\Retail\x64\Microsoft.VCLibs.x64.14.00.appx"
& "$sdk\makeappx.exe" unpack /o /p $vclibs /d obj/vclibs
if ($LASTEXITCODE) { throw 'unpacking VCLibs failed' }
Copy-Item obj/vclibs/vcruntime140_app.dll, obj/vclibs/vcruntime140_1_app.dll pkg/

Add-Type -AssemblyName System.Drawing
foreach ($a in @(@('StoreLogo',50,50), @('Square150',150,150), @('Square44',44,44), @('Splash',620,300))) {
    $bmp = New-Object System.Drawing.Bitmap($a[1], $a[2])
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::DarkSlateBlue)
    $bmp.Save("$PWD/pkg/Assets/$($a[0]).png", [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
}
(Get-Content "$probe\AppxManifest.xml" -Raw) -replace 'Version="1\.0\.\d+\.0"', 'Version="1.0.6.0"' | Set-Content pkg/AppxManifest.xml

Remove-Item out/*
& "$sdk\makeappx.exe" pack /o /d pkg /p out/RecompiaProbe.appx
if ($LASTEXITCODE) { throw 'makeappx failed' }
$cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=RecompiaProbe' -KeyUsage DigitalSignature `
    -CertStoreLocation Cert:\CurrentUser\My -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
& "$sdk\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint out/RecompiaProbe.appx
if ($LASTEXITCODE) { throw 'signing failed' }
