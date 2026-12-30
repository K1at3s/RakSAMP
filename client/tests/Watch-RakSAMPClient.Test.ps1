# Runs the watch script against a stand-in program that ends with a prepared list of exit codes.
# No window is opened, the watch gives up after a few failures, and a run that takes too long is ended.
$ErrorActionPreference = 'Stop'
$watch = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../Watch-RakSAMPClient.ps1'))
$root = Join-Path ([IO.Path]::GetTempPath()) "raksamp-watch-$PID"
[IO.Directory]::CreateDirectory((Join-Path $root 'logs')) | Out-Null
$exe = Join-Path $root 'cmd.exe'
[IO.File]::Copy((Join-Path $env:SystemRoot 'System32/cmd.exe'), $exe, $true)
# Each run uses up one file: 1.txt, 2.txt ... An unexpected extra run ends with 0, which ends the watch.
[IO.File]::WriteAllText((Join-Path $root 'client.cmd'), "@echo off`r`nfor %%n in (1 2 3 4 5 6 7 8) do if exist %%n.txt (`r`n  for /f %%c in (%%n.txt) do (`r`n    del %%n.txt`r`n    >>runs.txt echo %RAKSAMP_SUPERVISED% %%c`r`n    exit %%c`r`n  )`r`n)`r`nexit 0`r`n")
$shell = (Get-Process -Id $PID).Path
function Invoke-Watch([int[]]$Codes) {
    Get-ChildItem -LiteralPath $root -Filter '*.txt' -File | ForEach-Object { [IO.File]::Delete($_.FullName) }
    $log = Join-Path $root 'logs/watch.log'; if (Test-Path -LiteralPath $log) { [IO.File]::Delete($log) }
    for ($i = 0; $i -lt $Codes.Count; $i++) { [IO.File]::WriteAllText((Join-Path $root "$($i + 1).txt"), "$($Codes[$i])`r`n") }
    $start = New-Object Diagnostics.ProcessStartInfo $shell, "-NoProfile -ExecutionPolicy Bypass -File `"$watch`" -ClientPath `"$exe`" -MinDelaySeconds 1 -MaxDelaySeconds 1 -MaxQuickCrashes 4 -KeepDumps 2 -ClientArguments `"/c .\client.cmd`""
    $start.UseShellExecute = $false; $start.CreateNoWindow = $true
    $process = [Diagnostics.Process]::Start($start)
    if (-not $process.WaitForExit(30000)) {
        & "$env:SystemRoot\System32\taskkill.exe" /PID $process.Id /T /F | Out-Null
        throw 'The watch script did not end within 30 s.'
    }
    $runs = Join-Path $root 'runs.txt'
    [pscustomobject]@{ Code = $process.ExitCode; Runs = $(if (Test-Path -LiteralPath $runs) { @(Get-Content -LiteralPath $runs) -join ',' }); Log = [IO.File]::ReadAllText($log) }
}
function Assert-Equal($Actual, $Expected, [string]$What) { if ("$Actual" -ne "$Expected") { throw "${What}: expected '$Expected', got '$Actual'`n$($result.Log)" } }
try {
    1..4 | ForEach-Object { [IO.File]::WriteAllText((Join-Path $root "logs/RakSAMPClient-crash-2026010$_-000000.dmp"), 'x') }
    [IO.File]::WriteAllText((Join-Path $root 'logs/RakSAMPClient-2026-01-01.log'), 'keep')

    $result = Invoke-Watch -1073741819, 2, 4, 0, 9
    Assert-Equal $result.Runs '1 -1073741819,1 2,1 4,1 0' 'restarts until the window is closed'
    Assert-Equal $result.Code 0 'exit code after a normal close'
    foreach ($text in '0xC0000005', 'backend could not be reached', 'stopped responding', 'Client was closed') { if (-not $result.Log.Contains($text)) { throw "watch.log misses '$text'" } }
    Assert-Equal ((Get-ChildItem -LiteralPath (Join-Path $root 'logs') -Filter '*.dmp' | Sort-Object Name).Name -join ',') 'RakSAMPClient-crash-20260103-000000.dmp,RakSAMPClient-crash-20260104-000000.dmp' 'newest dumps kept'
    if (-not (Test-Path -LiteralPath (Join-Path $root 'logs/RakSAMPClient-2026-01-01.log'))) { throw 'an ordinary log was removed' }

    $result = Invoke-Watch 3, 9
    Assert-Equal $result.Runs '1 3' 'no restart while a person is needed'
    Assert-Equal $result.Code 3 'exit code when a person is needed'

    $result = Invoke-Watch 1, 1, 1, 1, 1, 1
    Assert-Equal $result.Runs '1 1,1 1,1 1,1 1' 'a crash loop is given up'
    if (-not $result.Log.Contains('Gave up after 4')) { throw 'watch.log misses the reason for giving up' }
    Write-Output 'Watch script test: OK'
} finally { Remove-Item -LiteralPath $root -Recurse -Force -Confirm:$false }
