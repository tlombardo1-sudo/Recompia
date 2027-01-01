$ErrorActionPreference = 'Stop'
$src = $PSScriptRoot
New-Item -ItemType Directory -Force pkg/Assets, obj, out | Out-Null

# Zig 0.17.0, the release's compiler, checked against ziglang.org's own index
$zip = 'obj/zig.zip'
$info = (Invoke-RestMethod https://ziglang.org/download/index.json).'0.17.0'.'x86_64-windows'
Invoke-WebRequest $info.tarball -OutFile $zip
if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $info.shasum) { throw 'the Zig download does not match its checksum' }
Expand-Archive $zip obj/zig-unpacked
$zig = (Get-ChildItem obj/zig-unpacked -Directory | Select-Object -First 1).FullName
New-Item -ItemType Directory -Force pkg/zig | Out-Null
Copy-Item "$zig/zig.exe", "$zig/LICENSE" pkg/zig/
Copy-Item -Recurse "$zig/lib" pkg/zig/lib

cl /nologo /std:c++20 /EHsc /O2 /MT /W3 /DUNICODE /D_UNICODE /Fo:obj/ /Fe:pkg/probe.exe "$src/main.cpp" `
   /link /APPCONTAINER /SUBSYSTEM:WINDOWS WindowsApp.lib d3d11.lib d3d12.lib dxgi.lib d2d1.lib dwrite.lib
if ($LASTEXITCODE) { throw 'compile failed' }

Add-Type -AssemblyName System.Drawing
foreach ($a in @(@('StoreLogo',50,50), @('Square150',150,150), @('Square44',44,44), @('Splash',620,300))) {
    $bmp = New-Object System.Drawing.Bitmap($a[1], $a[2])
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::DarkSlateBlue)
    $bmp.Save("$PWD/pkg/Assets/$($a[0]).png", [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
}
Copy-Item "$src/AppxManifest.xml" pkg/

$makeappx = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" |
            Sort-Object FullName | Select-Object -Last 1
$sdk = $makeappx.DirectoryName
& "$sdk\makeappx.exe" pack /o /d pkg /p out/RecompiaCompiler.appx
if ($LASTEXITCODE) { throw 'makeappx failed' }

# Throwaway self-signed certificate; the subject must match Publisher in the manifest.
$cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=RecompiaProbe' -KeyUsage DigitalSignature `
    -CertStoreLocation Cert:\CurrentUser\My `
    -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
& "$sdk\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint out/RecompiaCompiler.appx
if ($LASTEXITCODE) { throw 'signing failed' }
