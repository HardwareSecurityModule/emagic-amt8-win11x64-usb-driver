# SPDX-License-Identifier: Apache-2.0
param(
    [string]$Tools="$PSScriptRoot\..\..\llvm-mingw-20261202-ucrt-x86_64\bin",
    [string]$RustBin="$PSScriptRoot\..\..\rust-v2-research\toolchain\bin"
)
. "$PSScriptRoot\environment.ps1" -Tools $Tools -RustBin $RustBin
foreach($arch in 'x86_64','i686'){
    $target="$arch-pc-windows-gnullvm"
    $cc="$Tools\$arch-w64-mingw32-clang.exe"
    $dir="out\$arch"
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    & "$Tools\$arch-w64-mingw32-windres.exe" -O coff src\version.rc "$dir\version.o"
    if($LASTEXITCODE){throw "Resource build failed for $arch"}
    $resource=(Resolve-Path "$dir\version.o").Path
    foreach($kind in 'native','simulation'){
        $features=@()
        if($kind -eq 'simulation'){$features=@('--features','simulation')}
        cargo rustc --locked --release --lib --target $target @features -- -C "link-arg=$resource"
        if($LASTEXITCODE){throw "Rust build failed for $target $kind"}
        $dll="$dir\amt8-$kind.dll"
        Copy-Item "$env:CARGO_TARGET_DIR\$target\release\amt8_native.dll" $dll -Force
        $pe=& "$Tools\llvm-objdump.exe" -p $dll
        if($LASTEXITCODE){throw "Cannot inspect $dll"}
        foreach($entry in 'midMessage','modMessage','DriverProc'){
            if(!($pe -match "^\s+\d+\s+0x\w+\s+$entry\s*$")){throw "Missing $entry in $dll"}
        }
        if([bool]($pe -match 'DLL Name: winusb.dll') -ne ($kind -eq 'native')){throw "Incorrect USB linkage in $dll"}
        if((Get-Item $dll).VersionInfo.FileVersion.Trim() -ne '2.0.0.0'){throw "Bad version $dll"}
    }
    $flags=@('-Isrc','-std=c11','-O2','-Wall','-Wextra','-Werror','-static','-fstack-protector-strong','-D_FORTIFY_SOURCE=2','-Wl,--dynamicbase,--nxcompat','-Wl,--kill-at','-Wl,--no-insert-timestamp')
    & $cc @flags -DDEVICE_CHECK src/discovery.c -o "$dir\check-usb.exe" -lsetupapi -ladvapi32 -lole32
    if($LASTEXITCODE){throw "USB check failed to compile for $arch"}
    foreach($file in 'tools/winmm-check.c','tests/harness.c','tests/physical-clock.c','tests/clock-test.c','tests/stress.c','tests/contracts.c'){
        $exe=[IO.Path]::GetFileNameWithoutExtension($file)
        & $cc @flags $file -o "$dir\$exe.exe" -lwinmm
        if($LASTEXITCODE){throw "$file build failed for $arch"}
    }
    & $cc @flags -DDIRECT tests/physical-clock.c -o "$dir\direct.exe" -lwinmm -ladvapi32
    if($LASTEXITCODE){throw "Direct hardware test build failed"}
}
