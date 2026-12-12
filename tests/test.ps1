$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
foreach($arch in 'i686','x86_64'){
    & ".\out\$arch\harness.exe" sim
    if($LASTEXITCODE){throw "Loopback failed for $arch"}
}
.\tests\pair-test.ps1
.\tests\pair-test.ps1 -Reverse
Write-Host 'PASS isolated tests'
