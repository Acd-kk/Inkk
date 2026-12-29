[CmdletBinding()]
param([string] $Archive)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'release-files.ps1')
$project = Split-Path -Parent $PSScriptRoot
if (!$Archive) { $Archive = Join-Path $project 'dist\Inkk-Windows-x64.zip' }
$dir = New-InkkScratch -Project $project -Purpose zip-smoke
$root = Join-Path $dir 'Inkk'
$exe = Join-Path $root 'Inkk.exe'

# Test exactly what shipped, with an independent profile and no SDK paths.
$before = @{}
foreach ($key in @('Path','QTDIR','INKK_PROFILE','QT_PLUGIN_PATH','QT_QPA_PLATFORM','QT_QPA_PLATFORM_PLUGIN_PATH')) {
    $before[$key]=[Environment]::GetEnvironmentVariable($key,'Process')
    [Environment]::SetEnvironmentVariable($key,$null,'Process')
}
function Invoke-InkkExportCheck {
    param([string[]]$Options,[int]$Expected=0)
    $test=Start-Process -FilePath $exe -ArgumentList $Options -WorkingDirectory $dir -WindowStyle Hidden -PassThru
    if (!$test.WaitForExit(30000)) { Stop-Process -InputObject $test; throw "Export timeout. $Options" }
    if ($test.ExitCode -ne $Expected) { throw "Unexpected exit $($test.ExitCode) for $Options" }
}
try {
    Expand-Archive -LiteralPath $Archive -DestinationPath $dir
    $env:Path="$env:SystemRoot\system32;$env:SystemRoot"
    $env:INKK_PROFILE=Join-Path $dir 'profile'
    $sample=@'
# 春日笔记

## 样张

- [x] 中文
- [ ] **Markdown**

| 已知 → 求 | 公式 | 结果 |
| --- | --- | --- |
| $A\rightarrow F$ | $F=A\dfrac{(1+i)^n-1}{i}$ | 约 $12.5509\%$ |

$$
\int_0^1 t^2\,dt = \frac{1}{3}
$$

~~~mermaid
flowchart LR
  A[计划] --> B[出版]
~~~

~~~mermaid
pie showData
  "一月" : 48
  "二月" : 52
~~~
'@
    $note = Join-Path $dir '试写.md'
    [IO.File]::WriteAllText($note,$sample,[Text.UTF8Encoding]::new($false))
    foreach ($ext in @('html','docx','pdf','png')) {
        Invoke-InkkExportCheck -Options @('--export','试写.md',"note.$ext")
        $file=Get-Item -LiteralPath "$dir\note.$ext"
        if ($file.Length -lt 2000) { throw "Invalid $ext output" }
        Write-Host "$ext $($file.Length) bytes"
    }
    Invoke-InkkExportCheck -Options @('--export','试写.md','note.html') -Expected 3
    Invoke-InkkExportCheck -Options @('--export','试写.md','试写.md','--overwrite') -Expected 3
    Invoke-InkkExportCheck -Options @('--lang','en','--export','试写.md','note.html','--overwrite')
    if ([IO.File]::ReadAllText($note) -ne $sample) { throw 'Source changed' }
    $html=[IO.File]::ReadAllText((Join-Path $dir 'note.html'))
    if (!$html.Contains('春日笔记') -or !$html.Contains('image/svg+xml')) {throw 'Incomplete HTML'}
    if ([regex]::Matches($html,'class="inline"').Count -ne 3 -or !$html.Contains('约 <img')) {
        throw 'Missing inline formulas in the table'
    }
    $literal = '# 配置 **plain** $x^2$'
    [IO.File]::WriteAllText((Join-Path $dir 'Makefile'),$literal,[Text.UnicodeEncoding]::new($false,$true))
    Invoke-InkkExportCheck -Options @('--export','Makefile','plain.html')
    $plain=[IO.File]::ReadAllText((Join-Path $dir 'plain.html'))
    if (!$plain.Contains($literal) -or $plain.Contains('<h1') -or $plain.Contains('class="inline"')) {
        throw 'Plain text was interpreted as Markdown'
    }
    Write-Host 'Table math and extensionless UTF-16 text verified'
    $program=Start-Process -FilePath $exe -ArgumentList '--lang','en' -WindowStyle Hidden -WorkingDirectory $root -PassThru
    try {
        [void]$program.WaitForInputIdle(8000)
        $timer=[Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 100
            $program.Refresh()
        } while (!$program.HasExited -and !$program.MainWindowHandle -and $timer.ElapsedMilliseconds -lt 8000)
        if ($program.HasExited -or !$program.Responding -or !$program.MainWindowHandle) {
            throw "GUI launch failed. Exit $($program.ExitCode)"
        }
        if ($program.MainWindowTitle -notmatch '^Untitled\.md.*Inkk') { throw "Unexpected title $($program.MainWindowTitle)" }
        Write-Host "Launched $($program.MainWindowTitle)"
        foreach ($module in $program.Modules) {
            if ($module.ModuleName -match '^(Qt6|qwindows|libgcc|libstdc)' -and
                !$module.FileName.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase)) {
                throw "External dependency $($module.FileName)"
            }
        }
        if (!$program.CloseMainWindow() -or !$program.WaitForExit(6000) -or $program.ExitCode -ne 0) {
            throw 'Normal application close failed'
        }
    } finally {
        if (!$program.HasExited -and $program.Path -eq $exe) { Stop-Process -InputObject $program }
    }
    # Exercise the deployed local socket with ordinary file arguments. An
    # explicit --lang or --new is supposed to bypass reuse, so omit both.
    $env:INKK_PROFILE=Join-Path $dir 'shell-profile'
    $title='河边 记录.txt'
    [IO.File]::WriteAllText((Join-Path $dir $title),'来自第二个进程',[Text.UTF8Encoding]::new($false))
    $owner=Start-Process -FilePath $exe -ArgumentList '试写.md' -WindowStyle Hidden -WorkingDirectory $dir -PassThru
    try {
        [void]$owner.WaitForInputIdle(8000)
        $timer=[Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 100
            $owner.Refresh()
        } while (!$owner.HasExited -and $owner.MainWindowTitle -notlike '*试写.md*' -and $timer.ElapsedMilliseconds -lt 8000)
        if ($owner.HasExited -or $owner.MainWindowTitle -notlike '*试写.md*') { throw 'First file did not open.' }
        $window=$owner.MainWindowHandle
        $sender=Start-Process -FilePath $exe -ArgumentList 'Makefile',('"'+$title+'"') -WorkingDirectory $dir -WindowStyle Hidden -PassThru
        try {
            if (!$sender.WaitForExit(8000) -or $sender.ExitCode -ne 0) { throw 'Second launch did not forward the files.' }
        } finally {
            if (!$sender.HasExited -and $sender.Path -eq $exe) { Stop-Process -InputObject $sender }
        }
        $timer.Restart()
        do {
            Start-Sleep -Milliseconds 100
            $owner.Refresh()
        } while (!$owner.HasExited -and !$owner.MainWindowTitle.Contains($title) -and $timer.ElapsedMilliseconds -lt 8000)
        if ($owner.HasExited -or $owner.MainWindowHandle -ne $window -or !$owner.MainWindowTitle.Contains($title)) {
            throw 'Forwarded document did not appear in the original window.'
        }
        if (!$owner.CloseMainWindow() -or !$owner.WaitForExit(6000) -or $owner.ExitCode -ne 0) { throw 'File close failed' }
        Write-Host 'Same-window file opening verified'
    } finally {
        if (!$owner.HasExited -and $owner.Path -eq $exe) { Stop-Process -InputObject $owner }
    }
    # --preview with no file uses a separate temporary profile, even when
    # INKK_PROFILE is already set by the surrounding environment.
    $guard = Join-Path $dir 'profile-guard'
    $env:INKK_PROFILE=$guard
    $preview=Start-Process -FilePath $exe -ArgumentList '--lang','en','--preview' -WorkingDirectory $root -WindowStyle Hidden -PassThru
    try {
        [void]$preview.WaitForInputIdle(8000)
        $timer=[Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 120
            $preview.Refresh()
        } while (!$preview.HasExited -and !$preview.MainWindowHandle -and $timer.ElapsedMilliseconds -lt 8000)
        if (!$preview.MainWindowHandle -or $preview.MainWindowTitle -notmatch 'Inkk.+Demo') { throw 'Demo startup failed' }
        if (!$preview.CloseMainWindow() -or !$preview.WaitForExit(6000) -or $preview.ExitCode -ne 0) { throw 'Demo close failed' }
        if (Test-Path -LiteralPath $guard) { throw 'Demo wrote to the normal profile.' }
        Write-Host 'Isolated demo profile verified'
    } finally {
        if (!$preview.HasExited -and $preview.Path -eq $exe) { Stop-Process -InputObject $preview }
    }
    Write-Host "Verified $Archive"
} finally {
    foreach ($key in $before.Keys) { [Environment]::SetEnvironmentVariable($key,$before[$key],'Process') }
    Remove-InkkScratch -Project $project -Folder $dir
}
