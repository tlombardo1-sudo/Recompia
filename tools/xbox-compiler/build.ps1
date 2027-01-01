$ErrorActionPreference = 'Stop'
$src = $PSScriptRoot
New-Item -ItemType Directory -Force pkg/Assets, obj, out | Out-Null

# The official Windows release of the same version: its Python, Zig, translator and build script.
$zip = 'obj/release.zip'
Invoke-WebRequest https://github.com/Dittobyte/Recompia/releases/download/v0.28.3/Recompia-0.28.3-windows-x64.zip -OutFile $zip
if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne '71a37b4a38a0950e18123b285ee51a86f1d4751b3f9be36caeac47b3e81ebc44') { throw 'the release download does not match its checksum' }
Expand-Archive $zip obj/release
$rel = 'obj/release/Recompia-0.28.3'
New-Item -ItemType Directory -Force pkg/tools | Out-Null
Copy-Item -Recurse "$rel/tools/python" pkg/tools/python
Copy-Item -Recurse "$rel/tools/build" pkg/tools/build
Remove-Item -Recurse -Force pkg/tools/build/pgo
Copy-Item -Recurse "$rel/licenses" pkg/licenses
Copy-Item "$src/sitecustomize.py" pkg/tools/python/
Copy-Item "$src/link_xbox.py" pkg/tools/
Add-Content pkg/tools/python/python313._pth 'import site'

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
