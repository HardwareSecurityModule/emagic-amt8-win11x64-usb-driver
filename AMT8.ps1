# SPDX-License-Identifier: Apache-2.0
[CmdletBinding()]
param(
    [ValidateSet('Check','Install','Start','Stop','EnableStartup','DisableStartup','Uninstall')]
    [string]$Action = 'Check',
    [string]$Archive,
    [switch]$AtLogon
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$homeDir = Join-Path $env:LOCALAPPDATA 'Emagic-AMT8-SysEx'
$exe = Join-Path $homeDir 'emagic-bridge.exe'
$launcher = Join-Path $homeDir 'AMT8.ps1'
$shortcut = Join-Path ([Environment]::GetFolderPath('Startup')) 'Emagic AMT8 SysEx.lnk'
$midi = Join-Path $env:ProgramFiles 'Windows MIDI Services\Tools\midi.exe'
$release = 'https://github.com/darkcoder2000/amt8-unitor8-windows/releases/download/v1.0.0/emagic-bridge-1.0.0-win-x64.zip'
$zipHash = 'A18F5C76A4A3E4B85AC23225C332504557B313B716D41ED647EE6B4FAB98D787'
$exeHash = 'F27024D1ADE3D2C350D878417E6862619A2472156D7DCFBAD83A956EEB955E1B'

function Assert-Hash($Path,$Expected) {
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Expected) {
        throw "Unexpected SHA-256 for $Path. Stopping."
    }
}

function Get-Product {
    $devices = @(Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match '^USB\\VID_086A&PID_000[12]\\' })
    if ($devices.Count -ne 1) { throw 'Connect exactly one AMT8 (086A:0001 or 086A:0002).' }
    $device = $devices[0]
    if ($device.Status -ne 'OK' -or $device.Service -ne 'WinUSB') {
        throw 'The AMT8 needs a working WinUSB binding. No drivers have been changed.'
    }
    if ($device.InstanceId -match 'PID_0001') { return 1 }
    return 2
}

function Invoke-MidiTool {
    $result = & $midi @args
    if ($LASTEXITCODE -ne 0) { throw "MIDI command failed: $args $result" }
    return $result
}

function Get-MissingPair([string[]]$Lines) {
    foreach ($n in 4,1,2,3,5,6,7,8) {
        $hits = @($Lines | Where-Object { $_ -match "\bUnitor (Bridge|Port) $n\b" })
        if (!$hits.Count) { $n; continue }
        if ($hits.Count -ne 1 -or $hits[0] -notmatch "\bUnitor Bridge $n\b.*\bUnitor Port $n\b") {
            throw "Conflicting loopback names for port $n. Inspect midi loopback list."
        }
    }
}

function Test-Prerequisites {
    if (![Environment]::Is64BitProcess -or [Environment]::OSVersion.Version.Build -lt 26200) {
        throw 'Use 64-bit PowerShell on Windows 11 25H2 or later.'
    }
    if (!(Test-Path -LiteralPath $midi)) { throw 'Install Windows MIDI Services Tools first. See README.' }
    $id = Get-Product
    if (!( (Invoke-MidiTool api-mode get) -match 'Effective Mode\s+Windows MIDI Services')) {
        throw 'Check midi api-mode get. Expected Windows MIDI Services mode (English CLI).'
    }
    $missing = @(Get-MissingPair (Invoke-MidiTool loopback list))
    Write-Host "WinUSB AMT8 086A:000$id detected. Missing pairs: $($missing.Count)."
    return $id
}

function Install-Bridge {
    $id = Test-Prerequisites
    if (Test-Path -LiteralPath $homeDir) { throw "Already exists: $homeDir. See README." }
    $stage = Join-Path $env:TEMP ("AMT8-" + [guid]::NewGuid())
    New-Item -ItemType Directory -Path $stage | Out-Null
    $zip = $Archive
    if (!$zip) {
        $zip = Join-Path $stage 'bridge.zip'
        Invoke-WebRequest -UseBasicParsing -Uri $release -OutFile $zip
    }
    Assert-Hash $zip $zipHash
    Expand-Archive -LiteralPath $zip -DestinationPath "$stage\release"
    $binary = "$stage\release\app\emagic-bridge.exe"
    Assert-Hash $binary $exeHash
    New-Item -ItemType Directory -Path $homeDir | Out-Null
    Copy-Item -LiteralPath $binary -Destination $exe
    Copy-Item -LiteralPath $PSCommandPath -Destination $launcher
    @{ProductId=$id} | ConvertTo-Json | Set-Content "$homeDir\emagic-bridge.json" -Encoding ASCII
    Write-Host "Installed in $homeDir. Download scratch files: $stage"
}

function Get-BridgeProcess {
    $running = @(Get-Process -Name emagic-bridge -ErrorAction SilentlyContinue)
    if ($running.Count -gt 1 -or ($running.Count -eq 1 -and $running[0].Path -ne $exe)) {
        throw 'Another bridge installation is running. Close it using its own stop command.'
    }
    if ($running.Count) { return $running[0] }
}

function Start-Bridge {
    Assert-Hash $exe $exeHash
    $running = Get-BridgeProcess
    if ($running) { Write-Host 'Already running. Check the latest log for USB status.'; return }
    $id = Test-Prerequisites
    if ((Get-Content "$homeDir\emagic-bridge.json" -Raw | ConvertFrom-Json).ProductId -ne $id) {
        throw 'AMT8 product ID differs from the installed configuration.'
    }
    $missing = @(Get-MissingPair (Invoke-MidiTool loopback list))
    foreach ($n in $missing) {
        Invoke-MidiTool loopback create --name-a "Unitor Bridge $n" --name-b "Unitor Port $n" --unique-identifier "unitor-port-$n" | Out-Host
    }
    Start-Sleep -Seconds 2
    if (@(Get-MissingPair (Invoke-MidiTool loopback list)).Count) { throw 'Missing pairs after creation.' }
    $log = "session-$(Get-Date -Format yyyyMMdd-HHmmss-fff).log"
    $p = Start-Process -FilePath $exe -WorkingDirectory $homeDir -ArgumentList "run --log $log" -WindowStyle Hidden -PassThru
    for ($i=0; $i -lt 30; $i++) {
        Start-Sleep -Milliseconds 500
        if ($p.HasExited) { throw "Bridge exited. Check $homeDir\$log" }
        if (Select-String -LiteralPath "$homeDir\$log" -Pattern 'Device online' -Quiet -ErrorAction SilentlyContinue) {
            Write-Host 'AMT8 online. Select Unitor Port 1 through 8 in your apps.'
            return
        }
    }
    throw "Bridge still waiting for USB. Check $homeDir\$log. Use Stop before retrying."
}

function Stop-Bridge {
    $running = Get-BridgeProcess
    if (!$running) { return }
    Assert-Hash $exe $exeHash
    & $exe stop
    if (!$running.WaitForExit(15000)) { throw 'Timed out waiting for bridge shutdown.' }
}

function Set-Startup([bool]$Enable) {
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
    $arguments = '-NoProfile -WindowStyle Hidden -File "' + $launcher + '" Start -AtLogon'
    if ((Test-Path -LiteralPath $shortcut) -and $link.Arguments -ne $arguments) {
        throw "Unrelated shortcut found: $shortcut"
    }
    if ($Enable) {
        Assert-Hash $exe $exeHash
        $link.TargetPath = "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe"
        $link.Arguments = $arguments
        $link.WorkingDirectory = $homeDir
        $link.Save()
    } elseif (Test-Path -LiteralPath $shortcut) {
        Remove-Item -LiteralPath $shortcut
    }
}

try {
    switch ($Action) {
        Check { $null = Test-Prerequisites }
        Install { Install-Bridge }
        Start {
            if ($AtLogon) { Start-Sleep -Seconds 8 }
            Start-Bridge
        }
        Stop { Stop-Bridge }
        EnableStartup { Set-Startup $true }
        DisableStartup { Set-Startup $false }
        Uninstall {
            Assert-Hash $exe $exeHash
            Stop-Bridge
            Set-Startup $false
            Remove-Item -LiteralPath $exe,$launcher,"$homeDir\emagic-bridge.json"
            Write-Host "Logs retained in $homeDir. Temporary loopbacks expire on service restart."
        }
    }
} catch {
    if ($AtLogon) { Add-Content "$homeDir\startup-errors.log" "$(Get-Date) $_" }
    throw
}
