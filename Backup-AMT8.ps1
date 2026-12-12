# SPDX-License-Identifier: Apache-2.0
# Optional local-only backup for taikoro.tech AMT8 users.
param([string]$Destination = ([Environment]::GetFolderPath('MyDocuments')), [string]$Installer)
$ErrorActionPreference = 'Stop'
if (![Environment]::Is64BitProcess) { throw 'Run 64-bit Windows PowerShell.' }
$dir = Join-Path $Destination ("AMT8-private-" + (Get-Date -Format yyyyMMdd-HHmmss))
New-Item -ItemType Directory -Path $dir | Out-Null
Write-Host "Personal backup only. Keep private: $dir"
$sources = [ordered]@{
    x64 = "$env:windir\System32\AMT8_MIDI_Driver.dll"
    x86 = "$env:windir\SysWOW64\AMT8_MIDI_Driver.dll"
    Package = "$env:ProgramFiles\taikoro.tech\AMT8 MIDI Driver"
}
if ($Installer) {
    $file = Get-Item -LiteralPath $Installer
    if ($file.PSIsContainer) { throw 'Supply a single installer file.' }
    $sources['Installer'] = $file.FullName
}
$rows = foreach ($key in $sources.Keys) {
    $src = Get-Item -LiteralPath $sources[$key]
    $files = if ($src.PSIsContainer) { Get-ChildItem -LiteralPath $src.FullName -File -Recurse } else { $src }
    foreach ($item in $files) {
        $rel = if ($src.PSIsContainer) { $item.FullName.Substring($src.FullName.Length+1) } else { $item.Name }
        $dest = Join-Path $dir "$key\$rel"
        New-Item -ItemType Directory -Force -Path (Split-Path $dest) | Out-Null
        Copy-Item -LiteralPath $item.FullName -Destination $dest
        $hash = (Get-FileHash -LiteralPath $item.FullName).Hash
        if ((Get-FileHash -LiteralPath $dest).Hash -ne $hash) { throw "Mismatch: $rel" }
        [pscustomobject]@{File="$key\$rel"; SHA256=$hash}
    }
}
$rows | Export-Csv "$dir\verified.csv" -NoTypeInformation
Write-Host "Verified $($rows.Count) files. Keep the original installer for recovery."
