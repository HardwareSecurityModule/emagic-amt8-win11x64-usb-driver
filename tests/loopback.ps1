# SPDX-License-Identifier: Apache-2.0
param([Parameter(Mandatory)][switch]$CableOut8ToIn8,[ValidateRange(1,30)][int]$Rounds=1,[switch]$MusicOnly)
$ErrorActionPreference='Stop'
if(!$CableOut8ToIn8){throw 'Dedicated cable required'}
Set-Location (Split-Path -Parent $PSScriptRoot)
$log="out\loopback-$(Get-Date -Format yyyyMMdd-HHmmss).log"
$modes=@('check','play','clock')
if(!$MusicOnly){$modes+='dump'}
foreach($round in 1..$Rounds){
 foreach($arch in 'x86_64','i686'){
    foreach($mode in $modes){
        "Round $round $arch $mode" | Tee-Object $log -Append
        & ".\out\$arch\direct.exe" --cable-out8-to-in8 $mode | Tee-Object $log -Append
        if($LASTEXITCODE){throw "Stopped at $arch $mode, see $log"}
    }
 }
}
