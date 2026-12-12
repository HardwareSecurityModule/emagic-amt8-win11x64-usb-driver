# SPDX-License-Identifier: Apache-2.0
# Offline checks. No hardware, registry changes or downloads.
$ErrorActionPreference = 'Stop'
foreach ($file in Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.ps1') {
    $errors = $null
    $null = [Management.Automation.Language.Parser]::ParseFile($file.FullName,[ref]$null,[ref]$errors)
    if ($errors) { throw "$file $errors" }
}
function Get-PnpDevice([switch]$PresentOnly) {
    [pscustomobject]@{InstanceId='USB\VID_086A&PID_0001\demo';Status='OK';Service='WINUSB'}
}
# Exercise pure functions from the parsed script without invoking its entry point.
$tree = [Management.Automation.Language.Parser]::ParseFile("$PSScriptRoot\AMT8.ps1",[ref]$null,[ref]$null)
foreach ($fn in $tree.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst]},$true)) {
    . ([scriptblock]::Create($fn.Extent.Text))
}
if ((Get-Product) -ne 1) { throw 'USB discovery' }
$all = 1..8 | ForEach-Object { "id | Unitor Bridge $_ | Unitor Port $_ |" }
if (@(Get-MissingPair $all).Count) { throw 'Unexpected missing ports' }
if ((@(Get-MissingPair $all[0..6]) -join ',') -ne '8') { throw 'Missing port not detected' }
if (@(Get-MissingPair @('No pairs')).Count -ne 8) { throw 'Empty list' }
foreach ($bad in 'Unitor Bridge 2 | Other','Other | Unitor Port 3','Unitor Bridge 5 | Unitor Port 6') {
    $failed = $false
    try { $null = Get-MissingPair ($all + $bad) } catch { $failed = $true }
    if (!$failed) { throw 'Conflict not detected' }
}
Write-Output 'PASS - syntax, USB discovery, missing and conflicting loopbacks.'

# Simulate an empty service, bridge startup and a second invocation.
& {
    $script:pairs = @()
    $script:launches = 0
    $homeDir = 'TestHome'
    $exe = 'TestBridge'
    $exeHash = 'TestHash'
    function Assert-Hash {}
    function Get-BridgeProcess { return ($script:launches -gt 0) }
    function Test-Prerequisites { return 1 }
    function Get-Content { '{"ProductId":1}' }
    function Start-Sleep {}
    function Select-String { return $true }
    function Start-Process {
        $script:launches++
        [pscustomobject]@{HasExited=$false}
    }
    function Invoke-MidiTool {
        if ($args[1] -eq 'list') { return $script:pairs }
        if ($args[1] -ne 'create' -or $args[2] -ne '--name-a' -or $args[4] -ne '--name-b') {
            throw "Bad CLI arguments: $args"
        }
        $script:pairs += "$($args[3]) | $($args[5])"
    }
    Start-Bridge
    Start-Bridge
    if ($script:launches -ne 1 -or $script:pairs.Count -ne 8) { throw 'Startup should be idempotent' }
}
Write-Output 'PASS - simulated eight-port startup and repeated launch.'
