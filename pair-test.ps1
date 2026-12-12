param([switch]$Hardware,[switch]$Reverse)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$rx='x86_64'; $tx='i686'
if($Reverse){$rx='i686';$tx='x86_64'}
$kind=if($Hardware){'voice'}else{'sim'}
$proc=Start-Process -FilePath ".\out\$rx\harness.exe" -ArgumentList "$kind-rx" -WindowStyle Hidden -PassThru -RedirectStandardOutput "$PSScriptRoot\out\rx.log" -RedirectStandardError "$PSScriptRoot\out\rx-errors.log"
& ".\out\$tx\harness.exe" "$kind-tx"
$code=$LASTEXITCODE
if(!$proc.WaitForExit(12000)){throw 'Receiver timed out'}
Get-Content .\out\rx.log,.\out\rx-errors.log
if($code -or $proc.ExitCode){throw "Cross-process check failed, tx=$code rx=$($proc.ExitCode)"}
