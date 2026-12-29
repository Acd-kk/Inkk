# Shared by the Windows packager, installer verifier and smoke tests.
function New-InkkScratch {
    param([string]$Project,[ValidateSet('pack','setup','zip-smoke','publish-test')] [string]$Purpose)
    $root = Join-Path $Project 'build'
    if (!(Test-Path -LiteralPath $root)) { $null = New-Item -ItemType Directory -Path $root }
    if ((Get-Item -LiteralPath $root -Force).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) {
        throw "Staging path is a link: $root"
    }
    $name = $Purpose + '-' + [IO.Path]::GetRandomFileName()
    return (New-Item -Path (Join-Path $root $name) -ItemType Directory -ErrorAction Stop).FullName
}

# Only a temporary tree allocated by these scripts may be removed as a unit.
function Remove-InkkScratch {
    param([string]$Project,[string]$Folder,[switch]$Published)
    $root = (Resolve-Path -LiteralPath (Join-Path $Project 'build')).Path
    $full = (Resolve-Path -LiteralPath $Folder).Path
    if ([IO.Path]::GetDirectoryName($full) -ne $root -or
        [IO.Path]::GetFileName($full) -notmatch '^(pack|setup|zip-smoke|publish-test)-[a-z0-9]{8}\.[a-z0-9]{3}$') {
        throw "Unexpected staging directory $full"
    }
    foreach ($path in @($root,$full)) {
        if ((Get-Item -LiteralPath $path -Force).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) {
            throw "Staging path is a link: $path"
        }
    }
    if (Get-ChildItem -LiteralPath $full -Recurse -Force -Attributes ReparsePoint) {
        throw "Refusing to clean a staging directory containing links."
    }
    # An interrupted rollback can leave originals in 'previous'. Keep those
    # available for recovery unless the full release was committed.
    $previous = Join-Path $full 'previous'
    if (!$Published -and (Test-Path -LiteralPath $previous) -and
        (Get-ChildItem -LiteralPath $previous -File -Recurse -Force)) {
        Write-Warning "Incomplete rollback. Original files were kept in $previous"
        return
    }
    Remove-Item -LiteralPath $full -Recurse -Force
}

function New-InkkSourceArchive {
    param([string]$Project,[string]$OutputFile)
    Add-Type -AssemblyName System.IO.Compression,System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::Open($OutputFile,[IO.Compression.ZipArchiveMode]::Create)
    try {
        $entries = [Collections.Generic.List[string]]::new()
        foreach ($name in @('.gitignore','.gitattributes','.github/workflows/desktop.yml','CMakeLists.txt','README.md')) {
            $entries.Add($name)
        }
        $dirs = [Collections.Generic.Stack[string]]::new()
        foreach ($name in @('src','docs','resources','translations','tests','scripts')) { $dirs.Push($name) }
        while ($dirs.Count) {
            $relative = $dirs.Pop()
            foreach ($item in Get-ChildItem -LiteralPath (Join-Path $Project $relative) -Force) {
                if ($item.Name -in @('node_modules','__pycache__','.git')) { continue }
                if ($item.Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) { throw "Link in sources: $item" }
                $child = "$relative/$($item.Name)"
                if ($item.PSIsContainer) { $dirs.Push($child) }
                elseif ($item.Extension -in @('.cpp','.h','.py','.ps1','.nsi','.md','.toml','.ts','.js','.cjs',
                       '.json','.ico','.icns','.svg','.rc','.png','.txt','.in','.desktop','.sh')) { $entries.Add($child) }
            }
        }
        # ZIP's DOS timestamps have no time zone. A recent file packed in
        # UTC+8 can otherwise be in the future on a Linux or macOS builder
        # and make Ninja regenerate its manifest indefinitely.
        $stamp = [DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
        foreach ($name in ($entries | Sort-Object)) {
            $entry = $zip.CreateEntry("Inkk/$name")
            $entry.LastWriteTime = $stamp
            if ($name.EndsWith('.sh') -and $entry.PSObject.Properties['ExternalAttributes']) {
                $entry.ExternalAttributes = 0x81ed -shl 16
            }
            $inputFile = [IO.File]::OpenRead((Join-Path $Project $name))
            try {
                $output = $entry.Open()
                try { $inputFile.CopyTo($output) } finally { $output.Dispose() }
            } finally { $inputFile.Dispose() }
        }
    } finally {
        $zip.Dispose()
    }
}

function Test-InkkPackageName {
    param([string]$Name)
    if ($Name -in @('Inkk-Setup-x64.exe','Inkk-Windows-x64.zip','Inkk-source.zip','Inkk-Guide-zh_CN.pdf')) {
        return $true
    }
    if ($Name.Contains('..') -or $Name -notmatch '^Inkk/([a-zA-Z0-9_+.-]+/)*[a-zA-Z0-9_+.-]+$') { return $false }
    return $Name -match '^Inkk/(Inkk\.exe|theme\.toml|guide\.md|third-party\.md|THIRD_PARTY\.txt|licenses/.+|.+\.(dll|qm))$'
}

function Publish-InkkRelease {
    param([string]$Stage,[string]$Destination)
    $ErrorActionPreference = 'Stop'
    $incoming = (Resolve-Path -LiteralPath (Join-Path $Stage 'release')).Path
    $null = New-Item -ItemType Directory -Force -Path $Destination
    $root = (Resolve-Path -LiteralPath $Destination).Path
    $exe = Join-Path $root 'Inkk\Inkk.exe'
    if (Get-Process Inkk -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }) {
        throw "Save your documents and close $exe before updating it."
    }
    $manifest = 'SHA256SUMS.txt'
    $old = @{}
    $fresh = @{}
    $otherPlatforms = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    foreach ($folder in @($incoming,$root)) {
        if ((Get-Item -LiteralPath $folder -Force).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) {
            throw "Unexpected link $folder"
        }
    }
    $sumPath = Join-Path $root $manifest
    if (Test-Path -LiteralPath $sumPath -PathType Leaf) {
        foreach ($line in Get-Content -LiteralPath $sumPath) {
            if ($line -match '^([0-9A-Fa-f]{64})  (.+)$') {
                $name = $Matches[2]
                $hash = $Matches[1]
                if (Test-InkkPackageName $name) { $old[$name] = $hash }
                elseif ($name -cmatch '^inkk_[0-9]+\.[0-9]+\.[0-9]+_(amd64|arm64|armhf|i386|riscv64|ppc64el|s390x)\.deb$' -or
                        $name -cmatch '^Inkk-[0-9]+\.[0-9]+\.[0-9]+-macOS-(universal|arm64|x86_64)\.dmg$') {
                    $otherPlatforms[$name] = $hash
                }
            }
        }
    }
    foreach ($item in Get-ChildItem -LiteralPath $incoming -File -Recurse -Force) {
        $name = $item.FullName.Substring($incoming.Length+1).Replace('\','/')
        if (!(Test-InkkPackageName $name)) { throw "Unexpected release file $name" }
        $fresh[$name] = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    foreach ($name in @('Inkk/Inkk.exe','Inkk-Windows-x64.zip','Inkk-source.zip','Inkk-Guide-zh_CN.pdf')) {
        if (!$fresh.ContainsKey($name)) { throw "Missing release file $name" }
    }
    # Only carry forward previously verified packages. Keep them outside both
    # dictionaries used to plan Windows file replacements and removals.
    $checksums = $fresh.Clone()
    if ($otherPlatforms.Count) {
        foreach ($item in Get-ChildItem -LiteralPath $root -File -Force) {
            if (!$otherPlatforms.ContainsKey($item.Name) -or
                $item.Attributes.HasFlag([IO.FileAttributes]::ReparsePoint) -or $item.LinkType) { continue }
            try { $hash = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256 -ErrorAction Stop).Hash }
            catch { continue }
            if ($hash -eq $otherPlatforms[$item.Name]) { $checksums[$item.Name] = $hash.ToLowerInvariant() }
        }
    }
    $lines = foreach ($name in ($checksums.Keys | Sort-Object)) { $checksums[$name]+'  '+$name }
    [IO.File]::WriteAllLines((Join-Path $incoming $manifest),[string[]]$lines,[Text.UTF8Encoding]::new($false))

    # Only replace files from our last recorded package. Leave personal notes
    # and other additions alone, even inside the portable application folder.
    $plan = [Collections.Generic.List[string]]::new()
    $names = @($old.Keys)+@($fresh.Keys)
    $candidates = @($names | Sort-Object -Unique) + @($manifest)
    foreach ($name in $candidates) {
        $path = $root
        foreach ($segment in $name.Split('/')) {
            $path = Join-Path $path $segment
            if ((Test-Path -LiteralPath $path) -and
                (Get-Item -LiteralPath $path -Force).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) {
                throw "Cannot publish through a link: $path"
            }
        }
        if (Test-Path -LiteralPath $path) {
            if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Expected a program file: $path" }
            $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
            if ($hash -eq $fresh[$name]) { continue }
            if ($name -ne $manifest -and $hash -ne $old[$name]) {
                throw "Preserved an unrecognized or locally edited file: $path"
            }
        }
        $plan.Add($name)
    }
    $previous = Join-Path $Stage 'previous'
    $saved = [Collections.Generic.Stack[string]]::new()
    $installed = [Collections.Generic.Stack[string]]::new()
    try {
        foreach ($name in $plan) {
            $target = Join-Path $root $name
            $source = Join-Path $incoming $name
            if (Test-Path -LiteralPath $target -PathType Leaf) {
                $backup = Join-Path $previous $name
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $backup)
                Move-Item -LiteralPath $target -Destination $backup -ErrorAction Stop
                $saved.Push($name)
            }
            if (Test-Path -LiteralPath $source -PathType Leaf) {
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target)
                Move-Item -LiteralPath $source -Destination $target -ErrorAction Stop
                $installed.Push($name)
            }
        }
    } catch {
        while ($installed.Count) {
            $name = $installed.Pop()
            Move-Item -LiteralPath (Join-Path $root $name) -Destination (Join-Path $incoming $name)
        }
        while ($saved.Count) {
            $name = $saved.Pop()
            Move-Item -LiteralPath (Join-Path $previous $name) -Destination (Join-Path $root $name)
        }
        throw
    }
    Write-Host "Ready: $exe"
}
