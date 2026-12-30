# UE 5.9 에디터와 MassEffect_Combat 예제 레벨로 로컬 전용 서버·리슨 서버 복제 검증
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$EditorPath,
    [ValidateSet('Listen', 'Dedicated')][string]$Mode = 'Dedicated',
    [ValidateRange(1024, 64000)][int]$Port = 17984
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root 'Project_AshenCrown.uproject'
$editor = (Resolve-Path -LiteralPath $EditorPath).Path
$level = '/Game/Developers/dnj45/MassEffect_Combat'
$logDir = Join-Path $root ("Saved/MassTest/Combat/{0}-{1}" -f $Mode, (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
if ((Split-Path $editor -Leaf) -ne 'UnrealEditor-Cmd.exe') { throw 'Specify UnrealEditor-Cmd.exe' }
foreach ($file in @($project, "$root/Content/Developers/dnj45/MassEffect_Combat.umap",
    "$root/Content/Developers/dnj45/Mass/Config/DA_Mass_Combat_Animated.uasset", "$root/Binaries/Win64/UnrealEditor-Project_AshenCrown.dll")) {
    if (!(Test-Path -LiteralPath $file)) { throw "Missing $file" }
}
New-Item -ItemType Directory -Path $logDir -Force | Out-Null
Write-Host "Combat logs $logDir"

function Start-AshenCombatInstance([string]$role, [string]$url, [string]$flag, [int]$offset, [string]$steps) {
    $arguments = @(
        ('"{0}"' -f $project), $url, $flag, "-port=$Port", '-MULTIHOME=127.0.0.1',
        '-nullrhi', '-nosound', '-nop4', '-NoSplash', '-unattended', '-NoLiveCoding',
        '-NoCrashDialog', '-NoAssetRegistryCache', '-Multiprocess', '-ACMassCombatTest',
        "-ModelContextProtocolPort=$($Port+100+$offset)", '-seconds=110', '-ExecCmds="t.MaxFPS 25,ac.Mass.TraceID 1"',
        '-csvCaptureFrames=2200', ('-csvExecCmds="'+$steps+'"'), ('-abslog="'+$logDir+'/'+$role+'.log"')
    )
    Start-Process -FilePath $editor -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru
}

function Wait-AshenCombatServer([string]$pattern) {
    $until = [DateTime]::UtcNow.AddSeconds(65)
    while (!$server.HasExited -and [DateTime]::UtcNow -lt $until) {
        if ((Test-Path -LiteralPath "$logDir/Server.log") -and (Select-String -LiteralPath "$logDir/Server.log" -Pattern $pattern -Quiet)) { return }
        Start-Sleep -Milliseconds 300
    }
    throw "Missing server event $pattern"
}

function Start-AshenCombatClient([string]$role, [int]$offset, [int]$end) {
    $steps = @('110:ac.Mass.Combat damage 1 999')
    for ($i = 75; $i -lt $end; $i += 12) { $steps += "$($i):ac.Mass.Dump 1" }
    $steps += "$($end):quit"
    Start-AshenCombatInstance $role "127.0.0.1:$Port" '-game' $offset ($steps -join ',')
}

$actions = @(
    '310:ac.Mass.Dump 1', '400:ac.Mass.Combat damage 1 40', '411:ac.Mass.Dump 1',
    '880:ac.Mass.Combat heal 1 20', '916:ac.Mass.Dump 1',
    '985:ac.Mass.CombatRange far', '1050:ac.Mass.CombatRange back', '1100:ac.Mass.Dump 1',
    '1120:ac.Mass.Combat area 1200 0 0 2000 100 10', '1132:ac.Mass.Dump 1',
    '1220:ac.Mass.Combat damage 1 999', '1246:ac.Mass.Dump 1', '1320:ac.Mass.Dump 1',
    '1340:ac.Mass.Combat area 1200 0 0 2000 100 999', '1450:ac.Mass.Dump 1', '2040:quit'
) -join ','
$processes = @()
try {
    if ($Mode -eq 'Dedicated') { $server = Start-AshenCombatInstance 'Server' $level '-server' 0 $actions }
    else { $server = Start-AshenCombatInstance 'Server' ($level+'?listen') '-game' 0 $actions }
    $processes += $server
    Wait-AshenCombatServer 'IpNetDriver listening on port'
    $processes += Start-AshenCombatClient 'Early' 1 1540
    Wait-AshenCombatServer 'Event=CombatRequest Accepted=1 Args=damage 1 40'
    $processes += Start-AshenCombatClient 'Late' 2 1100
} finally {
    foreach ($proc in $processes) {
        if (!$proc.WaitForExit(145000)) { throw "Timed out waiting for test PID $($proc.Id)" }
    }
}
foreach ($proc in $processes) {
    if ($proc.ExitCode -ne 0) { throw "Test PID $($proc.Id) exited with code $($proc.ExitCode)" }
}

function Assert-AshenCombatEvent([string]$role, [string]$pattern) {
    if (!(Select-String -LiteralPath "$logDir/$role.log" -Pattern $pattern -Quiet)) { throw "$role missing $pattern" }
}

Assert-AshenCombatEvent 'Server' 'HealthByte=153 Dead=0 Health=60.00'
Assert-AshenCombatEvent 'Server' 'HealthByte=204 Dead=0 Health=80.00'
Assert-AshenCombatEvent 'Server' 'HealthByte=179 Dead=0 Health=70.00'
Assert-AshenCombatEvent 'Server' 'HealthByte=0 Dead=1 Health=0.00'
Assert-AshenCombatEvent 'Server' 'Event=Summary Transforms=0 Replicated=0 .*Items=0'
Assert-AshenCombatEvent 'Early' 'Event=ClientChange .*ActionIndex=4 HealthByte=153'
Assert-AshenCombatEvent 'Early' 'HealthByte=153 Dead=0 .*Clip=Hit'
Assert-AshenCombatEvent 'Late' 'Event=ClientAdd .*HealthByte=153'
Assert-AshenCombatEvent 'Late' 'HealthByte=153 Dead=0 .*Clip=Idle'
foreach ($role in @('Early','Late')) {
    Assert-AshenCombatEvent $role 'Event=CombatRequest Accepted=0'
    Assert-AshenCombatEvent $role 'Event=ClientRemove .*HealthByte=204'
    Assert-AshenCombatEvent $role 'Event=ClientAdd .*HealthByte=204'
    Assert-AshenCombatEvent $role 'Event=ClientChange .*ActionIndex=4 HealthByte=179'
    Assert-AshenCombatEvent $role 'Event=ClientChange .*ActionIndex=5 HealthByte=0'
    Assert-AshenCombatEvent $role 'HealthByte=0 Dead=1 .*Clip=Death'
    Assert-AshenCombatEvent $role 'Event=ClientRemove .*HealthByte=0'
    Assert-AshenCombatEvent $role 'Event=Summary Transforms=80 Replicated=80 .*HealthEntities=0'
    Assert-AshenCombatEvent $role 'Event=Summary Transforms=0 Replicated=0 .*Items=0'
    if (Select-String -LiteralPath "$logDir/$role.log" -Quiet -Pattern 'Fatal error|Ensure condition|LogNet: Error:|InvalidClips=[1-9]|DuplicateIDs=[1-9]') {
        throw "$role reported a runtime error or inconsistent state"
    }
}
Write-Host "PASS $Mode - stationary hit, heal, late join, re-entry, area damage, death, removal and client rejection."
