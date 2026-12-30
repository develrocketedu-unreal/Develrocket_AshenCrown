# Local Win64 development client only. Do not provide the secret on the command line.
[CmdletBinding(DefaultParameterSetName = 'Write')]
param(
    [Parameter(ParameterSetName = 'Write')][switch]$Force,
    [Parameter(Mandatory, ParameterSetName = 'Check')][switch]$Check
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$relativePath = 'Config/Windows/Custom/ACRooms/WindowsEngine.ini'
$path = Join-Path $root $relativePath
$fields = @('ProductId', 'SandboxId', 'DeploymentId', 'ClientId', 'ClientSecret')
# UE parses the artifact at startup by splitting on parentheses, commas and '='.
$allowed = '[A-Za-z0-9_+./-]{1,256}'

if ($Check) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) {
        throw 'EOS is not configured. Run Set-ACRoomsEOS.ps1 after registering the product.'
    }
    $contents = [IO.File]::ReadAllText($path)
    if ($contents -cnotmatch '(?m)^DefaultPlatformService=EOS\r?$' -or
        $contents -cnotmatch '(?m)^\+Artifacts=\(ArtifactName="AshenCrownRooms",') {
        throw 'The ACRooms EOS client configuration is incomplete.'
    }
    foreach ($field in $fields) {
        if ($contents -cnotmatch (',' + $field + '="' + $allowed + '"[,\)]')) {
            throw "Missing or invalid EOS field $field."
        }
    }
    Write-Output 'ACRooms EOS client settings present. Offline format check only.'
    return
}

if ((Test-Path -LiteralPath $path) -and !$Force) {
    throw 'Local settings already exist. Use -Check to check them, or -Force to replace them.'
}
if (Test-Path -LiteralPath (Join-Path $root '.git')) {
    git -C $root check-ignore --quiet -- $relativePath
    if ($LASTEXITCODE -ne 0) { throw 'Refusing to write settings to a Git-visible file.' }
}

$artifact = '+Artifacts=(ArtifactName="AshenCrownRooms"'
foreach ($field in $fields) {
    if ($field -eq 'ClientSecret') {
        $secure = Read-Host 'Peer2Peer game ClientSecret (hidden)' -AsSecureString
        try { $value = [Net.NetworkCredential]::new('', $secure).Password }
        finally { $secure.Dispose() }
    } else {
        $value = (Read-Host $field).Trim()
    }
    if ($value -cnotmatch ('\A' + $allowed + '\z')) {
        throw "Invalid $field. Check the value in the Epic Developer Portal."
    }
    $artifact += ',' + $field + '="' + $value + '"'
}
$lines = @(
    '[OnlineSubsystem]',
    'DefaultPlatformService=EOS',
    '',
    '[/Script/OnlineSubsystemEOS.EOSSettings]',
    '!Artifacts=ClearArray',
    ($artifact + ')')
)
$mode = if ($Force) { [IO.FileMode]::Create } else { [IO.FileMode]::CreateNew }
$stream = [IO.File]::Open($path, $mode, [IO.FileAccess]::Write, [IO.FileShare]::None)
try {
    $bytes = [Text.Encoding]::ASCII.GetBytes(($lines -join [Environment]::NewLine) + [Environment]::NewLine)
    $stream.Write($bytes, 0, $bytes.Length)
} finally {
    $stream.Dispose()
}
Write-Output 'Wrote local ACRooms settings. Keep the plaintext WindowsEngine.ini private.'
