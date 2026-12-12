# SPDX-License-Identifier: Apache-2.0
param(
    [string]$Tools="$PSScriptRoot\..\llvm-mingw-20261202-ucrt-x86_64\bin",
    [string]$ISCC="$PSScriptRoot\..\tools-setup\inno\ISCC.exe",
    [switch]$SkipBuild
)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
if(!$SkipBuild){ .\build.ps1 -Tools $Tools }
.\usb\build.ps1 -Tools $Tools
tar.exe -a -cf out\usb-source.zip usb
if($LASTEXITCODE){throw 'Failed to archive USB helper source'}
$h64=(Get-FileHash out\x86_64\amt8-native.dll).Hash
$h32=(Get-FileHash out\i686\amt8-native.dll).Hash
foreach($mode in 'isolated','release'){
    $options=@('/Q',"/DHash64=$h64","/DHash32=$h32")
    if($mode -eq 'isolated'){$options+='/DIsolatedTest=1'}
    & $ISCC @options setup.iss
    if($LASTEXITCODE){throw "Failed to compile $mode setup"}
}


