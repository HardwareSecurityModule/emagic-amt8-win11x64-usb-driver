$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$rx=Start-Process -FilePath '.\out\x86_64\winmm-check.exe' -ArgumentList 'listen' -WindowStyle Hidden -PassThru -RedirectStandardOutput "$root\out\windows-rx.log" -RedirectStandardError "$root\out\windows-rx-errors.log"
& '.\out\i686\winmm-check.exe' request
$txExit=$LASTEXITCODE
if(!$rx.WaitForExit(10000)){throw 'WinMM receiver timeout'}
Get-Content .\out\windows-rx.log,.\out\windows-rx-errors.log
if($txExit -or $rx.ExitCode){throw "Receiver $($rx.ExitCode) Sender $txExit"}
Write-Host 'PASS - simultaneous WinMM callbacks on both architectures'
