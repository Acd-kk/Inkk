# Stage updates and the source archive inside a private build directory.
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
. (Join-Path $project 'scripts\release-files.ps1')
$workspace = New-InkkScratch -Project $project -Purpose publish-test
$dist = Join-Path $workspace 'dist'

function New-InkkFixture {
    param([string]$Version,[switch]$Extras)
    $stage = Join-Path $workspace ([IO.Path]::GetRandomFileName())
    $dir = Join-Path $stage 'release'
    $null = New-Item -ItemType Directory -Path (Join-Path $dir 'Inkk')
    $files = @('Inkk/Inkk.exe','Inkk/theme.toml','Inkk-Windows-x64.zip','Inkk-source.zip','Inkk-Guide-zh_CN.pdf')
    if ($Extras) { $files += @('Inkk/optional.dll','Inkk-Setup-x64.exe') }
    foreach ($file in $files) { [IO.File]::WriteAllText((Join-Path $dir $file),"$Version $file") }
    return $stage
}

function Assert-InkkContents {
    param([string]$File,[string]$Expected)
    if ([IO.File]::ReadAllText((Join-Path $dist $File)) -cne $Expected) { throw "Unexpected contents of $File" }
}

function Assert-InkkChecksums {
    foreach ($line in Get-Content -LiteralPath (Join-Path $dist 'SHA256SUMS.txt')) {
        if ($line -notmatch '^([a-f0-9]{64})  (.+)$') { throw "Bad checksum entry: $line" }
        if ((Get-FileHash -LiteralPath (Join-Path $dist $Matches[2])).Hash -ne $Matches[1]) {
            throw "Checksum mismatch: $line"
        }
    }
}

Publish-InkkRelease -Stage (New-InkkFixture 'one' -Extras) -Destination $dist
Assert-InkkChecksums
$note = Join-Path $dist 'Inkk\my notes.md'
[IO.File]::WriteAllText($note,'do not change')
foreach ($unused in 1..2) {
    Publish-InkkRelease -Stage (New-InkkFixture 'two') -Destination $dist
    Assert-InkkContents 'Inkk/Inkk.exe' 'two Inkk/Inkk.exe'
    Assert-InkkContents 'Inkk/my notes.md' 'do not change'
    Assert-InkkChecksums
    foreach ($obsolete in @('Inkk/optional.dll','Inkk-Setup-x64.exe')) {
        if (Test-Path -LiteralPath (Join-Path $dist $obsolete)) { throw "Left behind $obsolete" }
    }
    if ((Get-ChildItem -LiteralPath $dist -Directory | Measure-Object).Count -ne 1) { throw 'Unexpected old release.' }
}

# A locked program file must roll back files already replaced in this batch.
$theme = Join-Path $dist 'Inkk\theme.toml'
$lock = [IO.File]::Open($theme,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
$failed = $false
try {
    Publish-InkkRelease -Stage (New-InkkFixture 'three' -Extras) -Destination $dist
} catch {
    $failed = $true
} finally {
    $lock.Dispose()
}
if (!$failed) { throw 'Replaced a locked file.' }
foreach ($extra in @('Inkk/optional.dll','Inkk-Setup-x64.exe')) {
    if (Test-Path -LiteralPath (Join-Path $dist $extra)) { throw "Incomplete rollback: $extra" }
}
Assert-InkkContents 'Inkk/Inkk.exe' 'two Inkk/Inkk.exe'
Assert-InkkContents 'Inkk/my notes.md' 'do not change'
Assert-InkkChecksums

[IO.File]::WriteAllText($theme,'custom')
$failed = $false
try { Publish-InkkRelease -Stage (New-InkkFixture 'three') -Destination $dist }
catch { if ($_.Exception.Message -like '*locally edited file*') { $failed = $true } else { throw } }
if (!$failed) { throw 'Replaced a custom theme.' }
Assert-InkkContents 'Inkk/Inkk.exe' 'two Inkk/Inkk.exe'
Assert-InkkContents 'Inkk/theme.toml' 'custom'
Assert-InkkContents 'Inkk/my notes.md' 'do not change'
foreach ($bad in @('../draft.md','Inkk/photo.png','Inkk/../Inkk.exe','Inkk/profile/settings.ini','Inkk-source-old.zip')) {
    if (Test-InkkPackageName $bad) { throw "Accepted an unmanaged file: $bad" }
}
$archive = Join-Path $workspace 'sources.zip'
New-InkkSourceArchive -Project $project -OutputFile $archive
$sources = [IO.Compression.ZipFile]::OpenRead($archive)
try {
    foreach ($path in @('CMakeLists.txt','scripts/build-unix.sh','resources/inkk.svg',
                       'resources/linux/org.inkk.Inkk.desktop','resources/macos/Inkk.icns',
                       'resources/macos/Info.plist.in','.github/workflows/desktop.yml')) {
        $entry = $sources.GetEntry("Inkk/$path")
        if (!$entry -or !$entry.Length) { throw "Missing portable source: $path" }
        if ($entry.LastWriteTime.DateTime -gt [DateTime]::UtcNow.AddHours(-12)) {
            throw "Source may unpack with a future timestamp: $path"
        }
    }
} finally { $sources.Dispose() }
Remove-InkkScratch -Project $project -Folder $workspace
Write-Host 'Single-release updates, recovery and portable sources verified.'
