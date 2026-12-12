param([switch]$Offline,[string]$Tools="$PSScriptRoot\..\..\..\llvm-mingw-20261202-ucrt-x86_64\bin")
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
New-Item -ItemType Directory -Force ..\..\out\x86_64 | Out-Null
try{
$flags=@()
$name="amt8-usb"
if($Offline){$flags+="-DOFFLINE_SIGN_TEST";$name="offline-test"}
& "$Tools\x86_64-w64-mingw32-clang.exe" @flags -I. -std=c11 -O2 -static -ffunction-sections -fdata-sections -fstack-protector-strong '-Wl,--gc-sections,--dynamicbase,--nxcompat,--no-insert-timestamp' helper.c pki.c -lcfgmgr32 -o "..\..\out\x86_64\$name.exe" -lsetupapi -lnewdev -lcrypt32 -lole32 -luuid -lshell32 -ladvapi32 -lwintrust
if($LASTEXITCODE){throw 'USB build failed'}
}finally{Pop-Location}
