$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
.\tests\test.ps1
foreach($arch in 'i686','x86_64'){
    foreach($run in 1..5){
        Write-Output "$arch run $run"
        & ".\out\$arch\stress.exe"
        if($LASTEXITCODE){throw "Stress test failed: $arch run $run"}
    }
}
Write-Output 'ALL PASS'
