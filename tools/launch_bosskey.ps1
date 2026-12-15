param([switch]$UpdateOnly)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$mainBuildExe = Join-Path $repo 'build\bin\Release\BossKey.exe'
$build = Join-Path $repo 'build\shortcut'
$install = Join-Path $env:LOCALAPPDATA 'Programs\BossKey'
$installedExe = Join-Path $install 'BossKey.exe'
$stamp = Join-Path $install '.local_build'
$log = Join-Path $build 'build.log'

function Get-SourceState {
    $sb = [Text.StringBuilder]::new(8192)
    $latestTicks = 0L
    $paths = [Collections.Generic.List[string]]::new()

    foreach ($directory in 'include', 'resources', 'src') {
        $dirPath = Join-Path $repo $directory
        if ([IO.Directory]::Exists($dirPath)) {
            foreach ($f in [IO.Directory]::EnumerateFiles($dirPath, '*', [IO.SearchOption]::AllDirectories)) {
                $paths.Add($f)
            }
        }
    }
    foreach ($single in (Join-Path $repo 'CMakeLists.txt'), $PSCommandPath) {
        if ([IO.File]::Exists($single)) { $paths.Add($single) }
    }
    $paths.Sort([StringComparer]::OrdinalIgnoreCase)

    foreach ($p in $paths) {
        $fi = [IO.FileInfo]::new($p)
        $ticks = $fi.LastWriteTimeUtc.Ticks
        if ($ticks -gt $latestTicks -and $p -ne $PSCommandPath) {
            $latestTicks = $ticks
        }
        [void]$sb.Append($p.Substring($repo.Length)).Append('|').Append($fi.Length).Append('|').Append($ticks).Append("`n")
    }

    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $hash = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($sb.ToString()))).Replace('-', '')
    } finally {
        $sha.Dispose()
    }
    return [pscustomobject]@{
        Hash        = $hash
        LatestTicks = $latestTicks
    }
}

function Get-ExeSignature([string]$Path) {
    if (![IO.File]::Exists($Path)) { return '' }
    $fi = [IO.FileInfo]::new($Path)
    return "$($fi.Length)|$($fi.LastWriteTimeUtc.Ticks)"
}

function Invoke-CMake([string[]]$CMakeArguments) {
    $ErrorActionPreference = 'Continue'
    & $cmake.Source @CMakeArguments 2>&1 | Out-File -LiteralPath $log -Append
    if ($LASTEXITCODE -ne 0) {
        throw "CMake failed (exit $LASTEXITCODE). Build log: $log"
    }
}

function Install-File([string]$Source, [string]$Destination) {
    $temp = "$Destination.$PID.tmp"
    try {
        [IO.File]::Copy($Source, $temp, $true)
        if ([IO.File]::Exists($Destination)) {
            [IO.File]::Replace($temp, $Destination, [NullString]::Value)
        } else {
            [IO.File]::Move($temp, $Destination)
        }
    } finally {
        if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
    }
}

$lock = [Threading.Mutex]::new($false, 'Local\BossKeyShortcutBuild')
$locked = $false
$errMessage = $null
try {
    try {
        try {
            $locked = $lock.WaitOne(0)
        } catch [Threading.AbandonedMutexException] {
            $locked = $true
        }
        if (!$locked) { return }

        $state = Get-SourceState
        $sourceHash = $state.Hash
        $recorded = if ([IO.File]::Exists($stamp)) { [IO.File]::ReadAllLines($stamp) } else { @() }
        $exeSig = Get-ExeSignature $installedExe
        $upToDate = $recorded.Count -eq 2 -and $recorded[0] -eq $sourceHash -and $exeSig -ne '' -and $recorded[1] -eq $exeSig

        if (!$upToDate) {
            if (Get-Process -Name BossKey -ErrorAction SilentlyContinue) {
                throw 'Close BossKey from its tray menu, then open the shortcut again to update.'
            }

            $builtExe = $null
            if ([IO.File]::Exists($mainBuildExe) -and ([IO.FileInfo]::new($mainBuildExe)).LastWriteTimeUtc.Ticks -ge $state.LatestTicks) {
                # Reuse the freshly compiled Release binary from build\bin\Release without running MSBuild again.
                $builtExe = $mainBuildExe
            } else {
                $cmake = Get-Command cmake.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1
                [void][IO.Directory]::CreateDirectory($build)
                [IO.File]::WriteAllText($log, '')
                $cacheFile = Join-Path $build 'CMakeCache.txt'
                $cmakeLists = Join-Path $repo 'CMakeLists.txt'
                $needConfigure = ![IO.File]::Exists($cacheFile) -or
                    ([IO.FileInfo]::new($cmakeLists)).LastWriteTimeUtc.Ticks -gt ([IO.FileInfo]::new($cacheFile)).LastWriteTimeUtc.Ticks
                if ($needConfigure) {
                    Invoke-CMake @('-S', $repo, '-B', $build, '-A', 'x64', '-DBUILD_TESTING=OFF')
                }
                Invoke-CMake @('--build', $build, '--config', 'Release', '--target', 'BossKey')
                $builtExe = Join-Path $build 'bin\Release\BossKey.exe'
            }

            if ((Get-SourceState).Hash -ne $sourceHash) {
                throw 'BossKey source changed during the build. Open the shortcut again to rebuild.'
            }

            [void][IO.Directory]::CreateDirectory($install)
            Install-File $builtExe $installedExe
            [IO.File]::WriteAllLines($stamp, [string[]]@($sourceHash, (Get-ExeSignature $installedExe)))
        }

        if ($UpdateOnly) {
            Write-Output $installedExe
        } else {
            Start-Process -FilePath $installedExe -WorkingDirectory $install -WindowStyle Hidden
        }
    } catch {
        if ($UpdateOnly) { throw }
        $errMessage = $_.Exception.Message
    }
} finally {
    if ($locked) { $lock.ReleaseMutex() }
    $lock.Dispose()
}

if ($errMessage) {
    Add-Type -AssemblyName System.Windows.Forms
    [void][Windows.Forms.MessageBox]::Show(
        $errMessage, 'BossKey',
        [Windows.Forms.MessageBoxButtons]::OK,
        [Windows.Forms.MessageBoxIcon]::Warning,
        [Windows.Forms.MessageBoxDefaultButton]::Button1,
        [Windows.Forms.MessageBoxOptions]::DefaultDesktopOnly)
    exit 1
}
