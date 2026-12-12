param([string]$Tools="$PSScriptRoot\..\llvm-mingw-20261202-ucrt-x86_64\bin")
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
foreach($arch in 'x86_64','i686'){
    $cc=Join-Path $Tools "$arch-w64-mingw32-clang.exe"
    $flags=@('-std=c11','-O2','-Wall','-Wextra','-Werror','-static','-fstack-protector-strong','-D_FORTIFY_SOURCE=2','-Wl,--dynamicbase,--nxcompat','-Wl,--kill-at','-Wl,--no-insert-timestamp')
    $dir="out\$arch"
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    & $cc @flags -DDEVICE_CHECK discovery.c -o "$dir\check-usb.exe" -lsetupapi -ladvapi32 -lole32
    if($LASTEXITCODE){throw "USB check failed to compile for $arch"}
    foreach($kind in 'native','simulation'){
        $defs=@()
        if($kind -eq 'simulation'){ $defs=@('-DSIMULATE') }
        & $cc @flags @defs -shared driver.c transport.c discovery.c -o "$dir\amt8-$kind.dll" -lwinmm -lsetupapi -lwinusb -ladvapi32 -lole32
        if($LASTEXITCODE){throw "DLL build failed for $arch $kind"}
    }
    & $cc @flags winmm-check.c -o "$dir\winmm-check.exe" -lwinmm
    if($LASTEXITCODE){throw "WinMM check build failed for $arch"}
    & $cc @flags physical-clock.c -o "$dir\physical-clock.exe" -lwinmm
    if($LASTEXITCODE){throw "Hardware test build failed for $arch"}
    & $cc @flags clock-test.c -o "$dir\clock-test.exe" -lwinmm
    if($LASTEXITCODE){throw "Clock test build failed for $arch"}
    & $cc @flags stress.c -o "$dir\stress.exe" -lwinmm
    if($LASTEXITCODE){throw "Stress check build failed for $arch"}
    if(Test-Path harness.c){
        & $cc @flags harness.c -o "$dir\harness.exe" -lwinmm
        if($LASTEXITCODE){throw "Harness build failed for $arch"}
    }
}





