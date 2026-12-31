# UE 5.9에서 조작, 바닥 명령, 1,000명 분리와 실제 플레이어 추적을 검증
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$EditorPath,
    [ValidateSet('Standalone','Listen','Loopback')][string]$Mode = 'Standalone',
    [ValidateSet('Command','Chase','Both','Edge')][string]$Scenario = 'Both',
    [ValidateSet(15,30,60)][int]$Fps = 30,
    [ValidateRange(1024,64000)][int]$Port = 17952
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$editor = (Resolve-Path -LiteralPath $EditorPath).Path
$project = Join-Path $root 'Project_AshenCrown.uproject'
if ((Split-Path -Leaf $editor) -notin @('UnrealEditor-Cmd.exe', 'UnrealEditor-Win64-DebugGame-Cmd.exe')) {
    throw 'Specify UnrealEditor-Cmd.exe or UnrealEditor-Win64-DebugGame-Cmd.exe.'
}
$dir = Join-Path $root ("Saved/MassTest/Separation/{0}-{1}-{2}" -f $Mode, $Fps, (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $dir | Out-Null
Write-Host "Logs $dir"
$common = @(
    '-game', '-NoEOS', '-NoSteam', '-NoAnalytics', '-MULTIHOME=127.0.0.1', "-port=$Port",
    '-nullrhi', '-nosound', '-nop4', '-unattended', '-NoSplash', '-NoLiveCoding', '-NoCrashDialog',
    '-Multiprocess', '-NoAssetRegistryCache'
)
$problems = 'Fatal error|Ensure condition|: Error:|Result=FAIL|InvalidTransforms=[1-9]|InvalidClips=[1-9]|DuplicateIDs=[1-9]'

# 별도 프로세스에서 복제된 플레이어 컨트롤러에 E 입력. 응답까지 확인하는 이동 맵 전용 시나리오
if ($Mode -eq 'Loopback') {
    if ($Scenario -eq 'Chase') { throw 'Loopback tests the Movement map only.' }
    function Start-AshenSeparationPeer([string]$name, [string]$url, [int]$offset, [int]$seconds) {
        $frames = $Fps * $seconds
        $flags = @(('"{0}"' -f $project), $url) + $common + @(
            "-ModelContextProtocolPort=$($Port+100+$offset)", ('-abslog="{0}/{1}.log"' -f $dir,$name),
            '-seconds=60', ('-ExecCmds="t.MaxFPS {0}"' -f $Fps), "-csvCaptureFrames=$($frames+10)",
            ('-csvExecCmds="{0}:ac.Mass.Dump,{1}:quit"' -f ($frames-3),$frames)
        )
        if ($name -eq 'Client') { $flags += '-ACMassSeparationTest' }
        Start-Process -FilePath $editor -ArgumentList $flags -WorkingDirectory $root -WindowStyle Hidden -PassThru
    }
    $server = Start-AshenSeparationPeer 'Listen' '/Game/Developers/dnj45/MassEffect_Movement?listen' 0 36
    $client = $null
    try {
        $limit = [DateTime]::UtcNow.AddSeconds(50)
        while (!$server.HasExited -and [DateTime]::UtcNow -lt $limit) {
            if ((Test-Path -LiteralPath "$dir/Listen.log") -and (Select-String -LiteralPath "$dir/Listen.log" -Pattern "IpNetDriver listening on port $Port\b" -Quiet)) {
                $client = Start-AshenSeparationPeer 'Client' "127.0.0.1:$Port" 1 15
                break
            }
            Start-Sleep -Milliseconds 250
        }
        if (!$client) { throw "No loopback listener on $Port. See $dir" }
    } finally {
        foreach ($peer in @($client,$server)) {
            if ($peer -and (!$peer.WaitForExit(100000) -or $peer.ExitCode -ne 0)) { Write-Warning "Check PID $($peer.Id)" }
        }
    }
    $hostLog = Get-Content -LiteralPath "$dir/Listen.log"
    $clientLog = Get-Content -LiteralPath "$dir/Client.log"
    $hostLog -match 'MassOrder '
    $clientLog -match 'SeparationRemote'
    if ($client.ExitCode -ne 0 -or $server.ExitCode -ne 0 -or ($hostLog -match $problems) -or ($clientLog -match $problems) -or
        !($hostLog -match 'MassOrder Accepted=1 ') -or !($clientLog -match 'SeparationRemote .*Result=PASS')) {
        throw "Remote order failed. See $dir"
    }
    return
}
$failures = @()
foreach ($test in @('Command','Chase')) {
    if ($Scenario -eq 'Edge' -and $test -ne 'Command') { continue }
    if ($Scenario -notin @('Both','Edge',$test)) { continue }
    $level = if ($test -eq 'Command') { 'MassEffect_Movement' } else { 'MassEffect_Separation' }
    if (!(Test-Path -LiteralPath "$root/Content/Developers/dnj45/$level.umap")) { throw "Missing $level" }
    $url = "/Game/Developers/dnj45/$level"
    if ($Mode -eq 'Listen') { $url += '?listen' }
    $end = if ($test -eq 'Command') { 136 * $Fps } else { 54 * $Fps }
    $log = Join-Path $dir "$test.log"
    $flags = @(('"{0}"' -f $project), $url) + $common + @(
        '-ACMassSeparationTest', "-ModelContextProtocolPort=$($Port+100)",
        '-benchmark', "-fps=$Fps", '-UseFixedTimeStep', '-seconds=150',
        "-csvCaptureFrames=$($end+10)", ('-csvExecCmds="{0}:ac.Mass.Dump,{1}:quit"' -f (12*$Fps), $end),
        ('-abslog="{0}"' -f $log)
    )
    if ($Scenario -eq 'Edge') { $flags += '-ACMassFloorEdgeTest' }
    $process = Start-Process -FilePath $editor -ArgumentList $flags -WorkingDirectory $root -WindowStyle Hidden -PassThru
    if (!$process.WaitForExit(300000)) { throw "Timed out waiting for $($process.Id). See $log" }
    $lines = Get-Content -LiteralPath $log
    $lines -match 'SeparationResult|SeparationRest|SeparationInput|MassOrder '
    if ($process.ExitCode -ne 0 -or ($lines -match $problems) -or
        !($lines -match "SeparationResult Mode=$test .*Result=PASS") -or !($lines -match "Mode=$Mode .*Event=Summary Transforms=1000 ")) {
        $failures += $test
        Write-Warning "Check $log"
    }
}
if ($failures.Count) { throw "Failed $($failures -join ', '). See $dir" }
