<#
Starts the client and starts it again when it crashes, stops responding or cannot reach the backend.
Closing the client window ends the watch too; Ctrl+C here ends only the watch and leaves the client open.
Works in Windows PowerShell 5.1 and PowerShell 7. Nothing is registered with Windows; to start it at
logon, put a shortcut to this script in shell:startup.
#>
[CmdletBinding()]
param(
    [string]$ClientPath = (Join-Path $PSScriptRoot 'bin/RakSAMPClient.exe'),
    # The first restart waits this long; every further quick failure doubles the wait.
    [ValidateRange(1, 3600)][int]$MinDelaySeconds = 10,
    [ValidateRange(1, 86400)][int]$MaxDelaySeconds = 300,
    # A run at least this long counts as healthy and resets the wait.
    [ValidateRange(1, 86400)][int]$StableSeconds = 600,
    # Give up after this many crashes in a row within a minute of starting. An unreachable backend does not count.
    [ValidateRange(1, 1000)][int]$MaxQuickCrashes = 10,
    # Crash dumps are large: only the newest ones are kept. 0 keeps all.
    [ValidateRange(0, 1000)][int]$KeepDumps = 10,
    [string]$ClientArguments = ''
)
$ErrorActionPreference = 'Stop'
$exe = [IO.Path]::GetFullPath($ClientPath)
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Client executable not found: $exe" }
$folder = Split-Path -Parent $exe
$logs = Join-Path $folder 'logs'
[IO.Directory]::CreateDirectory($logs) | Out-Null
$logFile = Join-Path $logs 'watch.log'

function Write-Watch([string]$Text) {
    $line = "[$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')] $Text"
    Write-Host $line
    [IO.File]::AppendAllText($logFile, $line + [Environment]::NewLine)
}

# One watcher per executable; a client that was started by hand would connect with the same name.
$sha = [Security.Cryptography.SHA256]::Create()
$id = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($exe.ToLowerInvariant()))).Replace('-', '').Substring(0, 24)
$mutex = New-Object Threading.Mutex($false, "Local\RakSAMPWatch-$id")
$owned = $false
try { $owned = $mutex.WaitOne(0) } catch [Threading.AbandonedMutexException] { $owned = $true }
if (-not $owned) { throw 'Another watcher already runs this client.' }
try {
    $name = [IO.Path]::GetFileNameWithoutExtension($exe)
    $running = @(Get-Process -Name $name -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe })
    if ($running.Count -gt 0) { throw 'The client is already running. Close it first; this script starts it.' }

    $delay = $MinDelaySeconds
    $quickCrashes = 0
    while ($true) {
        $start = New-Object Diagnostics.ProcessStartInfo $exe, $ClientArguments
        $start.WorkingDirectory = $folder
        $start.UseShellExecute = $false
        $start.CreateNoWindow = $true # no console of its own; the client window is not affected
        $start.EnvironmentVariables['RAKSAMP_SUPERVISED'] = '1'
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $process = [Diagnostics.Process]::Start($start)
        Write-Watch "Client started (process $($process.Id))."
        while (-not $process.WaitForExit(500)) { } # short waits, so that Ctrl+C works
        $code = $process.ExitCode
        $process.Dispose()
        $seconds = [int]$clock.Elapsed.TotalSeconds

        if ($code -eq 0) { Write-Watch "Client was closed after $seconds s. Watch ended."; break }
        if ($code -eq 3) { Write-Watch 'The client needs you (approval, update or settings). See the newest file in logs, then start this script again.'; break }
        $reason = switch ($code) { 2 { 'backend could not be reached' } 4 { 'client stopped responding' } default { 'client crashed or was ended, code 0x{0:X8}' -f $code } }
        if ($code -ne 2) { $quickCrashes = if ($seconds -lt 60) { $quickCrashes + 1 } else { 0 } }
        if ($quickCrashes -ge $MaxQuickCrashes) { Write-Watch "Gave up after $quickCrashes quick failures in a row: $reason. Send the newest dump and log."; break }
        if ($KeepDumps -gt 0) {
            Get-ChildItem -LiteralPath $logs -Filter 'RakSAMPClient-crash-*.dmp' -File | Sort-Object Name -Descending | Select-Object -Skip $KeepDumps | Remove-Item -Force -Confirm:$false
        }
        if ($seconds -ge $StableSeconds) { $delay = $MinDelaySeconds }
        Write-Watch "Restart in $delay s: $reason (ran for $seconds s)."
        Start-Sleep -Seconds $delay
        $delay = [Math]::Min($MaxDelaySeconds, $delay * 2)
    }
    exit $code
} finally {
    $mutex.ReleaseMutex()
    $mutex.Dispose()
}
