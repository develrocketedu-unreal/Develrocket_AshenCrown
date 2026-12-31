# UE 5.9에서 1,000명 동시 이동과 한쪽 통로 차단 검증. Loopback은 리슨 서버와 별도 클라이언트로 복제 검사
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$EditorPath,
    [ValidateSet('Standalone', 'Listen', 'Dedicated', 'Loopback')][string]$Mode = 'Standalone',
    [ValidateSet(15, 30, 60)][int]$Fps = 30,
    [ValidateRange(1024, 64000)][int]$Port = 17848,
    [switch]$DebugGame
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$editor = (Resolve-Path -LiteralPath $EditorPath).Path
$project = Join-Path $root 'Project_AshenCrown.uproject'
$map = '/Game/Developers/dnj45/MassEffect_Movement'
$dir = Join-Path $root ("Saved/MassTest/Movement/{0}-{1}-{2}" -f $Mode, $Fps, (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
if ((Split-Path -Leaf $editor) -eq 'UnrealEditor-Win64-DebugGame-Cmd.exe') { $DebugGame = $true }
if ($DebugGame) { $editor = (Resolve-Path -LiteralPath (Join-Path (Split-Path -Parent $editor) 'UnrealEditor-Win64-DebugGame-Cmd.exe')).Path }
if ((Split-Path -Leaf $editor) -notin @('UnrealEditor-Cmd.exe','UnrealEditor-Win64-DebugGame-Cmd.exe')) { throw 'Specify UnrealEditor-Cmd.exe' }
$manifest = if ($DebugGame) { 'UnrealEditor-Win64-DebugGame.modules' } else { 'UnrealEditor.modules' }
$module = (Get-Content -Raw -LiteralPath "$root/Binaries/Win64/$manifest" | ConvertFrom-Json).Modules.Project_AshenCrown
if (!$module) { throw 'Build Project_AshenCrownEditor first.' }
foreach ($file in @($project, "$root/Content/Developers/dnj45/MassEffect_Movement.umap",
    "$root/Content/Developers/dnj45/Mass/Config/DA_Mass_Movement.uasset", "$root/Binaries/Win64/$module")) {
    if (!(Test-Path -LiteralPath $file)) { throw "Missing $file. Build the editor and run Scripts/Build-MassMovementExample.py first." }
}
New-Item -ItemType Directory -Path $dir | Out-Null
Write-Host "Mass movement logs $dir"

function Start-AshenFlowProcess([string]$name, [string]$url, [string]$role, [int]$end, [int]$offset = 0) {
    $flags = @(
        ('"{0}"' -f $project), $url, $role, '-NoEOS', '-NoSteam', '-NoAnalytics', '-MULTIHOME=127.0.0.1', "-port=$Port",
        '-nullrhi', '-nosound', '-nop4', '-unattended', '-NoSplash', '-NoLiveCoding', '-NoCrashDialog', '-Multiprocess',
        '-NoAssetRegistryCache', "-ModelContextProtocolPort=$($Port+100+$offset)", "-csvCaptureFrames=$($end+10)",
        ('-abslog="{0}/{1}.log"' -f $dir, $name)
    )
    if ($name -ne 'Client') { $flags += '-ACMassFlowTest' }
    if ($name -eq 'Blocked') { $flags += '-ACMassFlowBlocked' }
    if ($Mode -eq 'Loopback') {
        # 접속과 복제가 진행되는 동안 두 프로세스의 실제 시간 유지
        $flags += @('-seconds=110', ('-ExecCmds="t.MaxFPS {0}"' -f $Fps))
        $steps = for ($i = 3 * $Fps; $i -lt $end; $i += 2 * $Fps) { "${i}:ac.Mass.Dump 500" }
    } else {
        $flags += @('-benchmark', "-fps=$Fps", '-UseFixedTimeStep', '-seconds=85')
        $steps = @("$(5 * $Fps):ac.Mass.Dump", "$($end - 3):ac.Mass.Dump")
    }
    $steps += "${end}:quit"
    $flags += ('-csvExecCmds="{0}"' -f ($steps -join ','))
    Start-Process -FilePath $editor -ArgumentList $flags -WorkingDirectory $root -WindowStyle Hidden -PassThru
}

function Wait-AshenFlowProcess($process) {
    if (!$process.WaitForExit(150000)) { throw "Timed out waiting for PID $($process.Id)" }
    if ($process.ExitCode -ne 0) { throw "Exit code $($process.ExitCode) for PID $($process.Id). See $dir" }
}

function Read-AshenFlowLog([string]$name) {
    $lines = Get-Content -LiteralPath "$dir/$name.log"
    if ($lines -match 'Fatal error|Ensure condition|: Error:|InvalidTransforms=[1-9]|InvalidClips=[1-9]|DuplicateIDs=[1-9]|Result=FAIL') {
        throw "$name runtime error. See $dir/$name.log"
    }
    $lines
}

if ($Mode -eq 'Loopback') {
    $client = $null
    $server = Start-AshenFlowProcess 'Listen' ($map + '?listen') '-game' (72 * $Fps)
    try {
        $limit = [DateTime]::UtcNow.AddSeconds(45)
        while (!$server.HasExited -and [DateTime]::UtcNow -lt $limit) {
            if ((Test-Path -LiteralPath "$dir/Listen.log") -and (Select-String -LiteralPath "$dir/Listen.log" -Pattern "IpNetDriver listening on port $Port\b" -Quiet)) {
                $client = Start-AshenFlowProcess 'Client' "127.0.0.1:$Port" '-game' (54 * $Fps) 1
                break
            }
            Start-Sleep -Milliseconds 250
        }
        if (!$client) { throw "Server did not open port $Port. See $dir" }
    } finally {
        if ($client) { Wait-AshenFlowProcess $client }
        Wait-AshenFlowProcess $server
    }
    foreach ($peer in @('Listen','Client')) {
        $lines = Read-AshenFlowLog $peer
        if ($peer -eq 'Listen' -and !($lines -match 'FlowProbe Scenario=March Result=PASS')) { throw "March failed. See $dir" }
        $full = @($lines -match "Mode=$peer .*Event=Summary Transforms=1000 Replicated=1000 .*Items=1000 .*ISM=1000 .*OffLOD=0 .*AnimEntities=1000 ")
        if (!($full -match 'Jog=1000 ') -or !($full[-1] -match 'Idle=1000 ')) { throw "$peer incomplete movement or roster. See $dir" }
        Write-Host "$peer PASS - 1000 moving, 1000 idle"
    }
    return
}

$role = if ($Mode -eq 'Dedicated') { '-server' } else { '-game' }
if ($Mode -eq 'Listen') { $map += '?listen' }

foreach ($scenario in @('March', 'Blocked')) {
    $log = Join-Path $dir "$scenario.log"
    $end = if ($scenario -eq 'Blocked') { 13 * $Fps } else { 63 * $Fps }
    $process = Start-AshenFlowProcess $scenario $map $role $end
    Wait-AshenFlowProcess $process
    $lines = Read-AshenFlowLog $scenario
    $required = @("FlowProbe Scenario=$scenario Result=PASS", "Mode=$Mode .*Event=Summary Transforms=1000 ")
    if ($scenario -eq 'March') {
        $required += @('Routes Ready Left=13 Right=13 ', 'Formation Ready=1000 Blocked=0 Lanes=40',
            'DirectBlocked=1000 FirstMoving=1000 Moving=1000 ', 'Left=500 Right=500 Arrived=1000 JogSeen=1000 Idle=1000',
            'WallHits=0 BadSteps=0 Pauses=0 ')
    } else {
        $required += @('\[AC Flow\] Invalid goal', 'Formation held: flow field unavailable', 'FirstMoving=0 Moving=0 ', 'AtStart=1000 WallHits=0 BadSteps=0 ')
    }
    foreach ($pattern in $required) {
        if (!($lines -match $pattern)) { throw "Missing $pattern in $log" }
    }
    ($lines -match 'FlowProbe Time=')[-1]
    Write-Host "$scenario PASS"
}
