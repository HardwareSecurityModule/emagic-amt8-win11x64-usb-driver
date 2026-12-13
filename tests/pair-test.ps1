param([switch]$Hardware,[switch]$Reverse,[switch]$Recovery)
$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$rx='x86_64'; $tx='i686'
if($Reverse){$rx='i686';$tx='x86_64'}
if($Hardware -and $Recovery){throw 'Recovery is simulation only'}
$kind=if($Recovery){'recover'}elseif($Hardware){'voice'}else{'sim'}
$proc=Start-Process -FilePath ".\out\$rx\harness.exe" -ArgumentList "$kind-rx" -WindowStyle Hidden -PassThru -RedirectStandardOutput "$root\out\rx.log" -RedirectStandardError "$root\out\rx-errors.log"
& ".\out\$tx\harness.exe" "$kind-tx"
$code=$LASTEXITCODE
if(!$proc.WaitForExit(12000)){throw 'Receiver timed out'}
Get-Content .\out\rx.log,.\out\rx-errors.log
if($code -or $proc.ExitCode){throw "Cross-process check failed, tx=$code rx=$($proc.ExitCode)"}
