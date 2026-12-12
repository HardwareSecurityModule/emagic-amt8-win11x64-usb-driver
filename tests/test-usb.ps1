param([string]$Tools="$PSScriptRoot\..\..\llvm-mingw-20261202-ucrt-x86_64\bin")
$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
.\installer\usb\build.ps1 -Offline -Tools $Tools
$bin=(Resolve-Path out\x86_64).Path
& "$bin\amt8-usb.exe" test
if($LASTEXITCODE){throw 'USB identity checks failed'}
& "$Tools\x86_64-w64-mingw32-clang.exe" -municode tests/verify-cat.c -o out\verify-cat.exe -lwintrust -lsetupapi
if($LASTEXITCODE){throw 'Windows verifier build failed'}
foreach($test in 'sample1','sample2','sign-test'){
    $folder=New-Item -Type Directory -Path ("test-output\usb-"+[guid]::NewGuid()) -Force
    Push-Location $folder
    try{
        $exe=if($test -eq 'sign-test'){'offline-test'}else{'amt8-usb'}
        & "$bin\$exe.exe" $test
        if($LASTEXITCODE){throw "$test failed $LASTEXITCODE"}
        $inf=Get-Content amt8.inf -Raw
        $id=if($test -eq 'sample2'){'0002'}else{'0001'}
        if(!$inf.Contains("USB\VID_086A&PID_$id") -or ([regex]::Matches($inf,'VID_')).Count -ne 1){throw 'Wrong hardware ID'}
        if($test -eq 'sign-test'){
            $status=& "$root\out\verify-cat.exe" amt8.inf amt8.cat
            Write-Output $status
            if($LASTEXITCODE -or $status -notmatch 'SetupVerifyInfFile=800b0109'){throw 'Expected only an untrusted root for the offline signed INF'}
            Add-Type -AssemblyName System.Security
            $cms=[System.Security.Cryptography.Pkcs.SignedCms]::new()
            $cms.Decode([IO.File]::ReadAllBytes((Resolve-Path amt8.cat).Path))
            $cms.CheckSignature($true)
            if($cms.SignerInfos.Count -ne 1){throw 'Unexpected signers'}
            $cert=[Security.Cryptography.X509Certificates.X509Certificate2]::new((Resolve-Path amt8.cat).Path)
            foreach($store in 'LocalMachine\Root','LocalMachine\TrustedPublisher','CurrentUser\Root','CurrentUser\TrustedPublisher'){
                if(Test-Path "Cert:\$store\$($cert.Thumbprint)"){throw 'Unexpected trust'}
            }
            Write-Output "Offline signer $($cert.Subject)"
        }
        Write-Output "PASS $test"
    }finally{Pop-Location}
}
