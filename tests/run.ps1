# SPDX-License-Identifier: Apache-2.0
param(
    [ValidateRange(1,1000)][int]$Rounds=5,
    [ValidateRange(1,100)][int]$TimingRounds=3,
    [switch]$Installer,
    [string]$Tools="$PSScriptRoot\..\..\llvm-mingw-20261202-ucrt-x86_64\bin",
    [string]$RustBin="$PSScriptRoot\..\..\rust-v2-research\toolchain\bin"
)
. "$PSScriptRoot\..\scripts\environment.ps1" -Tools $Tools -RustBin $RustBin
$report=New-Item -Type Directory -Path ("test-output\run-"+[guid]::NewGuid()) -Force
$cases=[Collections.Generic.List[object]]::new()
$summary=Join-Path $report.FullName 'results.json'
Write-Output "Report $summary"
function Invoke-Amt8Case([string]$Name,[string]$Exe,[string[]]$Options,[int]$Timeout=60){
    $log=Join-Path $report.FullName "$Name.log"
    $err=Join-Path $report.FullName "$Name.err"
    $timer=[Diagnostics.Stopwatch]::StartNew()
    $parameters=@{FilePath=$Exe;WindowStyle='Hidden';PassThru=$true;RedirectStandardOutput=$log;RedirectStandardError=$err}
    if($Options){$parameters.ArgumentList=$Options}
    $p=Start-Process @parameters
    $status='FAIL'
    try{
        if(!$p.WaitForExit($Timeout*1000)){
            $status='TIMEOUT'
            $p.Kill($true)
            throw "Hung test $Name, see $log"
        }
        if($p.ExitCode){
            Get-Content $log,$err -Tail 10 | Write-Host
            throw "$Name exited $($p.ExitCode)"
        }
        $status='PASS'
        Write-Output "PASS $Name"
    }finally{
        $cases.Add([pscustomobject]@{test=$Name;result=$status;ms=$timer.ElapsedMilliseconds})
        ConvertTo-Json -InputObject $cases.ToArray() | Set-Content $summary -Encoding utf8
        $p.Dispose()
    }
}
$pwsh=(Get-Process -Id $PID).Path
$ps=@('-NoProfile','-NonInteractive','-File')
foreach($arch in 'x86_64','i686'){
    Invoke-Amt8Case "$arch-unit" 'cargo.exe' @('test','--locked','--offline','--release','--lib','--target',"$arch-pc-windows-gnullvm") 180
    Invoke-Amt8Case "$arch-contracts" ".\out\$arch\contracts.exe" @()
    Invoke-Amt8Case "$arch-loopback" ".\out\$arch\harness.exe" @('sim') 120
}
foreach($mode in 'normal','recovery'){
    foreach($rx in 'x86_64','i686'){
        $opts=$ps+@('tests\pair-test.ps1')
        if($mode -eq 'recovery'){$opts+='-Recovery'}
        if($rx -eq 'i686'){$opts+='-Reverse'}
        Invoke-Amt8Case "$mode-rx-$rx" $pwsh $opts 30
    }
}
foreach($arch in 'x86_64','i686'){
    Invoke-Amt8Case "$arch-all-music" ".\out\$arch\stress.exe" @('all-music')
}
foreach($i in 1..$Rounds){
    foreach($arch in 'x86_64','i686'){
        Invoke-Amt8Case "$arch-stress-$i" ".\out\$arch\stress.exe" @()
    }
}
foreach($i in 1..$TimingRounds){
    foreach($arch in 'x86_64','i686'){
        foreach($mode in 'clock','dump'){
            Invoke-Amt8Case "$arch-$mode-$i" ".\out\$arch\clock-test.exe" @($mode) 30
        }
    }
}
if($Installer){
    Invoke-Amt8Case 'isolated-setup' $pwsh ($ps+@('tests\test-setup.ps1')) 120
    Invoke-Amt8Case 'offline-signature' $pwsh ($ps+@('tests\test-usb.ps1','-Tools',('"'+$Tools+'"'))) 120
}
Write-Output "ALL PASS ($($cases.Count) cases). Results $summary"
