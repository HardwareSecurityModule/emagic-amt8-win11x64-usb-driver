$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$rx=Start-Process -FilePath '.\out\x86_64\winmm-check.exe' -ArgumentList 'listen' -WindowStyle Hidden -PassThru -RedirectStandardOutput "$PSScriptRoot\out\windows-rx.log" -RedirectStandardError "$PSScriptRoot\out\windows-rx-errors.log"
& '.\out\i686\winmm-check.exe' request
$txExit=$LASTEXITCODE
if(!$rx.WaitForExit(10000)){throw 'WinMM receiver timeout'}
Get-Content .\out\windows-rx.log,.\out\windows-rx-errors.log
if($txExit -or $rx.ExitCode){throw "Receiver $($rx.ExitCode) Sender $txExit"}
Write-Host 'PASS - simultaneous WinMM callbacks on both architectures'
