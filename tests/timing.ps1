$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
foreach($arch in 'x86_64','i686'){
    foreach($n in 1..3){
        foreach($scenario in 'clock','dump'){
            Write-Output "$arch $scenario $n"
            & ".\out\$arch\clock-test.exe" $scenario
            if($LASTEXITCODE){throw 'clock test failed'}
        }
    }
}
