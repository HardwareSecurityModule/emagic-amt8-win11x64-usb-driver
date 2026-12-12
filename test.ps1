$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
foreach($arch in 'i686','x86_64'){
    & ".\out\$arch\harness.exe" sim
    if($LASTEXITCODE){throw "Loopback failed for $arch"}
}
.\pair-test.ps1
.\pair-test.ps1 -Reverse
Write-Host 'PASS isolated tests'
