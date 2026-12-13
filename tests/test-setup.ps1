$ErrorActionPreference='Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$path=Join-Path $env:LOCALAPPDATA 'AMT8NativeIsolatedTest200'
$reg='HKCU:\Software\AMT8NativeTest200'
$installer=(Resolve-Path .\test-output\Isolated-Test.exe).Path
if((Test-Path $reg) -or (Test-Path $path)){ throw 'Existing test directory or key' }
function Invoke-PackageTest($Exe,$Label){
    $p=Start-Process -FilePath $Exe -ArgumentList "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=""$root\test-output\$Label.log""" -Wait -PassThru -WindowStyle Hidden
    if($p.ExitCode){throw "$Label failed $($p.ExitCode)"}
}
New-Item -Path "$reg\View64" -Force | Out-Null
New-Item -Path "$reg\View32" -Force | Out-Null
New-ItemProperty "$reg\View64" -Name midi -Value occupied64 | Out-Null
New-ItemProperty "$reg\View32" -Name midi1 -Value occupied32 | Out-Null
Invoke-PackageTest $installer 'test-install'
foreach($v in 32,64){
    if((Get-ItemPropertyValue "$reg\View$v" -Name midi2) -ne 'AMT8Native200.dll'){throw 'Wrong registration'}
    if(!(Test-Path "$path\test$v\AMT8Native200.dll")){throw 'Missing driver'}
}
Set-ItemProperty "$reg\View32" -Name midi2 -Value reassigned
Invoke-PackageTest "$path\unins000.exe" 'test-uninstall'
Start-Sleep -Seconds 1
if((Get-ItemPropertyValue "$reg\View32" -Name midi2) -ne 'reassigned' -or
   (Get-ItemPropertyValue "$reg\View64" -Name midi) -ne 'occupied64' -or
   (Get-ItemPropertyValue "$reg\View32" -Name midi1) -ne 'occupied32' -or
   (Get-Item "$reg\View64").GetValue('midi2') -or
   (Test-Path "$path\test64\AMT8Native200.dll") -or (Test-Path "$path\test32\AMT8Native200.dll")){
    throw 'Removal conflict'
}
Remove-ItemProperty "$reg\View32" -Name midi2,midi1
Remove-ItemProperty "$reg\View64" -Name midi
foreach($k in "$reg\View32","$reg\View64",$reg){
    $item=Get-Item $k
    if($item.SubKeyCount -eq 0 -and $item.ValueCount -eq 0){Remove-Item -LiteralPath $k}
}
'PASS isolated install, occupied slot avoidance, ownership-aware uninstall'



foreach($probe in 10,11,12,13,14){
    $log="$root\test-output\probe-$probe.log"
    $argsList="/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /Probe=$probe /LOG=""$log"""
    $p=Start-Process -FilePath $installer -ArgumentList $argsList -Wait -PassThru -WindowStyle Hidden
    if($p.ExitCode -ne 7 -or (Test-Path $path) -or (Test-Path $reg)){throw "Probe $probe did not stop safely ($($p.ExitCode))"}
    if($probe -eq 12 -and !(Select-String -Path $log -SimpleMatch 'requires interactive approval')){throw 'No consent gate'}
    Write-Output "PASS blocked probe $probe"
}
