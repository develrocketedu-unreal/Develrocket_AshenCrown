# Default: EOS. -LocalTest opens two interactive windows. -VerifyLocal runs a headless loopback test.
[CmdletBinding(DefaultParameterSetName = 'EOS')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Preview')][switch]$LocalTest,
    [Parameter(Mandatory, ParameterSetName = 'Verify')][switch]$VerifyLocal,
    [Parameter(ParameterSetName = 'Preview')]
    [Parameter(ParameterSetName = 'Verify')]
    [ValidateRange(2, 4)][int]$Players = 2,
    [ValidateRange(1024, 64000)][int]$Port = 17977,
    [string]$EngineRoot,
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root 'Project_AshenCrown.uproject'
if (!$EngineRoot) {
    $install = Get-ItemPropertyValue 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' InstalledDirectory -ErrorAction SilentlyContinue
    $EngineRoot = @($install, "$env:ProgramFiles\Epic Games\UE_5.9", "$env:USERPROFILE\Epic Games\UE_5.9") |
        Where-Object { $_ -and (Test-Path -LiteralPath "$_\Engine\Binaries\Win64\UnrealEditor.exe") } |
        Select-Object -First 1
}
$engine = "$EngineRoot\Engine"
$editor = if ($VerifyLocal) { "$engine\Binaries\Win64\UnrealEditor-Cmd.exe" } else { "$engine\Binaries\Win64\UnrealEditor.exe" }
if (!(Test-Path -LiteralPath $editor)) { throw 'Use -EngineRoot with the folder containing Engine, e.g. D:\UE_5.9.' }
if (!$SkipBuild) {
    & "$engine\Build\BatchFiles\Build.bat" Project_AshenCrownEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
    if ($LASTEXITCODE -ne 0) { throw 'Editor build failed.' }
}

$local = $LocalTest -or $VerifyLocal
$profile = if ($local) { 'ACRoomsLocal' } else { 'ACRooms' }
$run = Join-Path $root ("Saved\ACRooms\{0}-{1}" -f $profile, (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $run | Out-Null
Write-Host "Logs: $run"

function Start-ACRoomInstance([int]$Index) {
    $log = Join-Path $run "$Index.log"
    $flags = @(
        ('"{0}"' -f $project), '-game', "-CustomConfig=$profile", '-NoSplash', '-NoLiveCoding',
        '-NoScreenMessages', '-NoLoadingScreen', '-nop4', '-Multiprocess', "-port=$($Port + $Index)",
        "-ModelContextProtocolPort=$($Port + 100 + $Index)", ('-abslog="{0}"' -f $log)
    )
    if ($local) { $flags += '-MULTIHOME=127.0.0.1' }
    if ($VerifyLocal) {
        # UE's CSV commands invoke the same methods as the buttons. Allow time for the 5s LAN query.
        $commands = if ($Index -eq 0) {
            "25:ac.Room.Local Host $room,1880:ac.Room.Local Leave,1960:quit"
        } else {
            "30:ac.Room.Local Find,230:ac.Room.Local Join $room,910:ac.Room.Local Leave,1000:quit"
        }
        $flags += @('-nullrhi', '-nosound', '-unattended', '-NoCrashDialog', '-NoAssetRegistryCache',
            '-seconds=120', '-ExecCmds="t.MaxFPS 25"', '-csvCaptureFrames=2100', ('-csvExecCmds="{0}"' -f $commands))
        return Start-Process -FilePath $editor -ArgumentList $flags -WorkingDirectory $root -WindowStyle Hidden -PassThru
    }
    $flags += @('-windowed', '-ResX=1100', '-ResY=650', "-WinX=$(30 + 110 * $Index)", "-WinY=$(40 + 60 * $Index)", '-ExecCmds="t.MaxFPS 45"')
    Start-Process -FilePath $editor -ArgumentList $flags -WorkingDirectory $root -WindowStyle Normal
}

if (!$VerifyLocal) {
    $windows = if ($LocalTest) { $Players } else { 1 }
    for ($i = 0; $i -lt $windows; $i++) { Start-ACRoomInstance $i }
    return
}

$room = 'Room-' + [Guid]::NewGuid().ToString('N').Substring(0, 8)
$serverLog = Join-Path $run '0.log'
$instances = @(Start-ACRoomInstance 0)
$deadline = [DateTime]::UtcNow.AddSeconds(60)
while (!$instances[0].HasExited -and [DateTime]::UtcNow -lt $deadline) {
    if ((Test-Path -LiteralPath $serverLog) -and
        (Select-String -LiteralPath $serverLog -Quiet -Pattern 'Event=RoomCreated Driver=IpNetDriver')) {
        for ($i = 1; $i -lt $Players; $i++) {
            if ($i -gt 1) { Start-Sleep -Milliseconds 2500 }
            $instances += Start-ACRoomInstance $i
        }
        break
    }
    Start-Sleep -Milliseconds 400
}
foreach ($instance in $instances) {
    if (!$instance.WaitForExit(155000) -or $instance.ExitCode -ne 0) { throw "UE process failed. See $run" }
}
if ($instances.Count -ne $Players) { throw "Local room did not open. See $serverLog" }

foreach ($i in 0..($Players - 1)) {
    $log = Join-Path $run "$i.log"
    $lines = Get-Content -LiteralPath $log -Raw
    $role = if ($i -eq 0) { 'Host' } else { 'Client' }
    if ($lines -match 'Error:|Ensure condition|Assertion failed|Event=(Timeout|NetworkFailure|TestRoomNotFound)' -or
        $lines -notmatch 'Event=Initialized Service=NULL' -or $lines -notmatch 'Event=ReturnedToMenu') {
        throw "Session did not run and close cleanly. See $log"
    }
    if ($lines -notmatch "Event=Roster Role=$role Count=$Players Ids=([0-9,]+)") {
        throw "Missing full roster. See $log"
    }
    $ids = $Matches[1]
    if ($i -eq 0) {
        $expected = $ids
        if (($ids.Split(',') | Select-Object -Unique).Count -ne $Players -or
            ([regex]::Matches($lines, 'Event=PostLogin Local=0')).Count -ne ($Players - 1) -or
            ([regex]::Matches($lines, 'Event=Logout')).Count -lt ($Players - 1) -or
            $lines -notmatch '(?s)Event=Logout.*Event=Roster Role=Host Count=1 ') {
            throw "Unexpected host roster or logout. See $log"
        }
    } elseif ($ids -ne $expected -or
        $lines -notmatch '(?s)Event=SearchComplete Count=[1-9].*Event=TravelToHost.*Event=ClientConnected Driver=IpNetDriver') {
        throw "Search, join or player IDs did not match. See $log"
    }
}
Write-Output "PASS: $Players players on loopback (OnlineSubsystemNull), matching roster $expected, clean exit."
