[CmdletBinding()]
param()

# Optional add-on for the specific Qt 6.10.1 Windows x64 MinGW kit.
# With another kit, install Qt Image Formats for that kit in Maintenance Tool.
$ErrorActionPreference='Stop'
$base=Join-Path (Split-Path -Parent $PSScriptRoot) 'build'
$dest=Join-Path $base 'qt-addons'
$archive=Join-Path $base 'qt-formats.7z'
New-Item -Type Directory -Path $dest -Force | Out-Null
$source='https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6101/qt6_6101/qt.qt6.6101.addons.qtimageformats.win64_mingw/6.10.1-0-202511161843qtimageformats-Windows-Windows_11_24H2-Mingw-Windows-Windows_11_24H2-X86_64.7z'
$expected='7e1144f21c5a30e5c26bcc9355f890e744366c9823e65e10ac3b238e71f75d24'
if (!(Test-Path -LiteralPath $archive)) { Invoke-WebRequest -Uri $source -OutFile $archive -TimeoutSec 90 }
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $expected) { throw 'Qt archive checksum mismatch' }
tar -xf $archive -C $dest plugins/imageformats/qwebp.dll plugins/imageformats/qtiff.dll
if ($LASTEXITCODE) { throw 'Cannot extract the Qt image plugins.' }
Write-Host "Verified Qt Image Formats in $dest"
