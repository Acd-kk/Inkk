[CmdletBinding()]
param([string]$MakeNSIS, [string]$Archive, [string]$OutputDirectory)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'release-files.ps1')
$project = Split-Path -Parent $PSScriptRoot
if (!$MakeNSIS) {
    $MakeNSIS = Join-Path $project 'build\nsis-3.13\Bin\makensis.exe'
    if (!(Test-Path -LiteralPath $MakeNSIS)) {
        $MakeNSIS = (Get-Command makensis.exe -ErrorAction Stop).Source
    }
}
$MakeNSIS = (Resolve-Path -LiteralPath $MakeNSIS).Path
if (!$Archive) { $Archive = Join-Path $project 'dist\Inkk-Windows-x64.zip' }
$stage = New-InkkScratch -Project $project -Purpose setup
try {
    Expand-Archive -LiteralPath $Archive -DestinationPath $stage
    $source = Join-Path $stage 'Inkk'
    $icon = Join-Path $project 'resources\inkk.ico'
    $filename = 'Inkk-Setup-x64.exe'
    $output = Join-Path $stage $filename
    $manifest = Join-Path $stage 'remove.nsh'
    $main = Get-Item -LiteralPath "$source\Inkk.exe"
    $version = $main.VersionInfo.ProductVersion
    if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid Inkk version.' }

    # Only named program files are removed. Neither user data nor future files
    # created inside the installation directory belong to the uninstall list.
    $files = Get-ChildItem -LiteralPath $source -Recurse -File -Force
    $folders = Get-ChildItem -LiteralPath $source -Recurse -Directory -Force | Sort-Object FullName -Descending
    $size = [math]::Ceiling(($files | Measure-Object -Property Length -Sum).Sum / 1024)
    $instructions = foreach ($item in @($files) + @($folders)) {
        $name = $item.FullName.Substring($source.Length + 1)
        if ($name -notmatch '^[A-Za-z0-9_. +\\-]+$' -or $name.Contains('..')) {
            throw "Unexpected archive entry: $name"
        }
        $verb = if ($item.PSIsContainer) { 'RMDir' } else { 'Delete' }
        $verb + ' "$INSTDIR\' + $name + '"'
    }
    Set-Content -LiteralPath $manifest -Value $instructions -Encoding Ascii
    $arguments = @('/V3','/INPUTCHARSET','UTF8',"/DVERSION=$version","/DSIZEKB=$size",
        "/DPAYLOAD=$source","/DICONFILE=$icon","/DSETUPFILE=$output","/DCLEANLIST=$manifest",
        (Join-Path $PSScriptRoot 'installer.nsi'))
    & $MakeNSIS @arguments
    if ($LASTEXITCODE) { throw 'Could not compile the installer.' }

    # Exercise the shipping binary with no registration, shortcuts or normal user profile.
    $unpack = Join-Path $stage 'Portable Test'
    $test = Start-Process -FilePath $output -ArgumentList "/S /PORTABLE /D=$unpack" -WindowStyle Hidden -PassThru
    if (!$test.WaitForExit(60000)) { Stop-Process -InputObject $test; throw 'Extraction timed out.' }
    if ($test.ExitCode -ne 0) { throw "Extraction failed, exit $($test.ExitCode)." }
    if ((Get-ChildItem -LiteralPath $unpack -File -Recurse -Force | Measure-Object).Count -ne $files.Count) {
        throw 'Unexpected number of extracted files.'
    }
    foreach ($item in $files) {
        $target = Join-Path $unpack $item.FullName.Substring($source.Length + 1)
        if ((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $item.FullName).Hash) {
            throw "File mismatch: $target"
        }
    }
    if (!$OutputDirectory) { $OutputDirectory = Join-Path $project 'dist' }
    $target = Join-Path $OutputDirectory $filename
    $checksums = Join-Path $OutputDirectory 'SHA256SUMS.txt'
    if (Test-Path -LiteralPath $checksums) {
        $lines = Get-Content -LiteralPath $checksums
        $archiveHash = (Get-FileHash -LiteralPath $Archive).Hash
        if ($lines -notcontains "$archiveHash  Inkk-Windows-x64.zip") {
            throw 'The archive does not belong to the current release.'
        }
        if (Test-Path -LiteralPath $target) {
            $existingHash = (Get-FileHash -LiteralPath $target).Hash
            if ($lines -notcontains "$existingHash  $filename") { throw "Preserved locally changed $target" }
        }
        $lines = @($lines | Where-Object { $_ -notlike "*  $filename" })
        $lines += (Get-FileHash -LiteralPath $output).Hash.ToLowerInvariant() + "  $filename"
    }
    Copy-Item -LiteralPath $output -Destination $target -Force
    if (Test-Path -LiteralPath $checksums) {
        [IO.File]::WriteAllLines($checksums,[string[]]$lines,[Text.UTF8Encoding]::new($false))
    }
    Write-Host "Verified $($files.Count) files. Ready: $target"
} finally {
    Remove-InkkScratch -Project $project -Folder $stage
}
