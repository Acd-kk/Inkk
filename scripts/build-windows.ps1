[CmdletBinding()]
param(
    [string] $QtDir = $env:QTDIR,
    [string] $MinGWBin,
    [switch] $Package,
    [switch] $Installer,
    [string] $MakeNSIS
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'release-files.ps1')
$project = Split-Path -Parent $PSScriptRoot
if (-not $QtDir) {
    throw "Specify -QtDir pointing to the Qt MinGW kit (for example D:\Qt\6.10.1\mingw_64)."
}
$QtDir = (Resolve-Path -LiteralPath $QtDir).Path
$tools = Join-Path (Split-Path -Parent (Split-Path -Parent $QtDir)) 'Tools'
if (-not $MinGWBin) {
    $MinGWBin = Join-Path $tools 'mingw1310_64\bin'
}
$qtBin = Join-Path $QtDir 'bin'
foreach ($tool in @("$MinGWBin\g++.exe", "$qtBin\windeployqt.exe")) {
    if (-not (Test-Path -LiteralPath $tool)) {
        throw "Missing $tool. Check -QtDir and -MinGWBin."
    }
}

$oldPath = $env:Path
$stage = $null
$published = $false
Push-Location -LiteralPath $project
try {
    $env:Path = "$MinGWBin;$qtBin;$tools\Ninja;$env:Path;$tools\CMake_64\bin"
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QtDir" -DBUILD_TESTING=ON
    if ($LASTEXITCODE) { throw "CMake configuration failed." }
    cmake --build build --parallel 5
    if ($LASTEXITCODE) { throw "Build failed." }
    $extras = Join-Path $project 'build\qt-addons\plugins\imageformats'
    $useExtras = ((& "$qtBin\qmake.exe" -query QT_VERSION) -eq '6.10.1') -and (Test-Path -LiteralPath "$extras\qwebp.dll")
    if ($useExtras) {
        New-Item -ItemType Directory -Path 'build\imageformats' -Force | Out-Null
        foreach ($plugin in @('qwebp.dll','qtiff.dll')) {
            Copy-Item -LiteralPath "$extras\$plugin" -Destination 'build\imageformats' -Force
        }
    }
    ctest --test-dir build --output-on-failure --timeout 60
    if ($LASTEXITCODE) { throw "Tests failed." }

    if ($Package -or $Installer) {
        # Stage only build outputs. Never include stray notes, local profiles
        # or credentials written beside an existing copy of the application.
        $stage = New-InkkScratch -Project $project -Purpose pack
        $ready = Join-Path $stage 'release'
        $dest = Join-Path $ready 'Inkk'
        $dist = Join-Path $project 'dist'
        New-Item -Path $dist -ItemType Directory -Force | Out-Null
        New-Item -Path "$dest\translations" -ItemType Directory -Force | Out-Null
        Copy-Item -LiteralPath 'build\Inkk.exe' -Destination $dest -Force
        $options = @('--release', '--compiler-runtime', '--no-translations', '--no-opengl-sw', '--no-system-d3d-compiler')
        $deployHelp = & "$qtBin\windeployqt.exe" --help
        if ($deployHelp | Select-String -SimpleMatch '--no-system-dxc-compiler') {
            $options += '--no-system-dxc-compiler'
        }
        if ($deployHelp | Select-String -SimpleMatch '--no-quick-import') { $options += '--no-quick-import' }
        if ($deployHelp | Select-String -SimpleMatch '--skip-plugin-types') {
            $options += @('--skip-plugin-types', 'qmltooling')
        }
        & "$qtBin\windeployqt.exe" @options "$dest\Inkk.exe"
        if ($LASTEXITCODE) { throw "Qt deployment failed." }
        if ($useExtras) {
            foreach ($plugin in @('qwebp.dll','qtiff.dll')) {
                Copy-Item -LiteralPath "$extras\$plugin" -Destination "$dest\imageformats" -Force
            }
        }
        foreach ($language in @('zh_CN','zh_TW','ko','ja')) {
            Copy-Item -LiteralPath "$QtDir\translations\qtbase_$language.qm" -Destination "$dest\translations" -Force
        }
        Copy-Item -LiteralPath 'resources\typeset\THIRD_PARTY.txt' -Destination $dest -Force
        $licenses = Join-Path $dest 'licenses'
        New-Item -Type Directory -Path $licenses | Out-Null
        $runtime = Join-Path (Split-Path -Parent $MinGWBin) 'licenses'
        foreach ($name in @('gcc\COPYING3','gcc\COPYING3.LIB','gcc\COPYING.RUNTIME','winpthreads','mingw-w64')) {
            $text = Join-Path $runtime $name
            if (Test-Path -LiteralPath $text) { Copy-Item -LiteralPath $text -Destination $licenses -Recurse }
        }
        $qtNotice = Join-Path (Split-Path -Parent $tools) 'Licenses\LICENSE'
        if (Test-Path -LiteralPath $qtNotice) { Copy-Item -LiteralPath $qtNotice -Destination "$licenses\Qt.txt" }
        foreach ($doc in @('guide.md','theme.toml','third-party.md')) {
            $path = Join-Path 'docs' $doc
            if (Test-Path -LiteralPath $path) { Copy-Item -LiteralPath $path -Destination $dest -Force }
        }
        foreach ($item in @('Qt6Qml.dll','Qt6Widgets.dll','Qt6Network.dll','platforms\qwindows.dll','tls\qschannelbackend.dll')) {
            if (!(Test-Path -LiteralPath (Join-Path $dest $item))) { throw "Missing deployed component: $item" }
        }
        $version = (Get-Item -LiteralPath "$dest\Inkk.exe").VersionInfo.ProductVersion
        if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Unexpected product version.' }
        $archive = Join-Path $ready 'Inkk-Windows-x64.zip'
        Compress-Archive -LiteralPath $dest -DestinationPath $archive
        New-InkkSourceArchive -Project $project -OutputFile (Join-Path $ready 'Inkk-source.zip')
        $profileBefore = $env:INKK_PROFILE
        try {
            $env:INKK_PROFILE = Join-Path $stage 'profile'
            $guide = Start-Process -FilePath "$dest\Inkk.exe" -WorkingDirectory $dest -WindowStyle Hidden -PassThru -ArgumentList @(
                '--lang','zh_CN','--export','guide.md','..\Inkk-Guide-zh_CN.pdf')
            if (!$guide.WaitForExit(60000)) { Stop-Process -InputObject $guide; throw 'Guide export timed out.' }
            if ($guide.ExitCode -ne 0) { throw 'Guide export failed.' }
        } finally {
            $env:INKK_PROFILE = $profileBefore
        }
        if ($Installer) {
            & (Join-Path $PSScriptRoot 'installer.ps1') -Archive $archive -MakeNSIS $MakeNSIS -OutputDirectory $ready
        }
        Publish-InkkRelease -Stage $stage -Destination $dist
        $published = $true
        Write-Host "Published Inkk $version"
    }
}
finally {
    $env:Path = $oldPath
    Pop-Location
    if ($stage) { Remove-InkkScratch -Project $project -Folder $stage -Published:$published }
}
