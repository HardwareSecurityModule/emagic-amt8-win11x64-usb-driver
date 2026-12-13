# SPDX-License-Identifier: Apache-2.0
param(
    [string]$Tools="$PSScriptRoot\..\..\llvm-mingw-20261202-ucrt-x86_64\bin",
    [string]$RustBin="$PSScriptRoot\..\..\rust-v2-research\toolchain\bin"
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$Tools=(Resolve-Path $Tools).Path
$env:PATH="$Tools;$env:PATH"
if(Test-Path "$RustBin\cargo.exe"){
    $env:PATH="$RustBin;$env:PATH"
    if(!$env:CARGO_HOME){$env:CARGO_HOME="$root\..\.cargo-v2"}
}
$env:CARGO_TARGET_I686_PC_WINDOWS_GNULLVM_LINKER="$Tools\i686-w64-mingw32-clang.exe"
$env:CARGO_TARGET_X86_64_PC_WINDOWS_GNULLVM_LINKER="$Tools\x86_64-w64-mingw32-clang.exe"
$env:CARGO_TARGET_DIR="$root\target"
Set-Location -LiteralPath $root
