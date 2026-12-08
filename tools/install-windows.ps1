# SPDX-License-Identifier: MIT
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$MsiPath,
    [string]$BuildDirectory = (Join-Path (Split-Path $PSScriptRoot -Parent) 'build\windows-release'),
    [string]$UserSettingsDirectory = (Join-Path $env:APPDATA 'Deskflow'),
    [Parameter(Mandatory)][string]$BackupDirectory,
    [Parameter(Mandatory)][string]$ResultPath
)
$ErrorActionPreference = 'Stop'
$installDirectory = Join-Path $env:ProgramFiles 'Deskflow'
$programDataDirectory = Join-Path $env:ProgramData 'Deskflow'
$serviceWasRunning = $false
$serviceStopped = $false
$installerExit = $null

try {
    $principal = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
    if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Run this installation script from an elevated PowerShell.'
    }
    $MsiPath = (Resolve-Path -LiteralPath $MsiPath).Path
    $BuildDirectory = (Resolve-Path -LiteralPath $BuildDirectory).Path
    if ([IO.Path]::GetExtension($MsiPath) -ne '.msi') { throw 'MsiPath must name an MSI package.' }
    if (Test-Path -LiteralPath $BackupDirectory) { throw 'BackupDirectory must be a new directory.' }
    New-Item -ItemType Directory -Path $BackupDirectory | Out-Null
    New-Item -ItemType Directory -Path (Split-Path $ResultPath -Parent) -Force | Out-Null

    $expected = @{}
    foreach ($name in @('deskflow.exe', 'deskflow-core.exe', 'deskflow-daemon.exe')) {
        $expected[$name] = (Get-FileHash -LiteralPath (Join-Path $BuildDirectory "bin\$name") -Algorithm SHA256).Hash
    }
    foreach ($item in @(
        @{ Source = $installDirectory; Name = 'installation' },
        @{ Source = $UserSettingsDirectory; Name = 'user-settings' },
        @{ Source = $programDataDirectory; Name = 'program-data' }
    )) {
        if (Test-Path -LiteralPath $item.Source) {
            Copy-Item -LiteralPath $item.Source -Destination (Join-Path $BackupDirectory $item.Name) -Recurse
        }
    }
    Get-CimInstance Win32_Service -Filter "Name='Deskflow'" |
        Select-Object Name, State, StartMode, PathName, StartName |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $BackupDirectory 'service.json') -Encoding utf8

    # Close the old GUI so it cannot keep using an IPC version from the previous build.
    foreach ($gui in @(Get-Process -Name deskflow -ErrorAction SilentlyContinue)) {
        [void]$gui.CloseMainWindow()
        if (!$gui.WaitForExit(2000)) { Stop-Process -Id $gui.Id }
    }
    if (Test-Path -LiteralPath $UserSettingsDirectory) {
        Copy-Item -LiteralPath $UserSettingsDirectory -Destination (Join-Path $BackupDirectory 'settings-after-gui-close') -Recurse
    }
    $service = Get-Service -Name Deskflow -ErrorAction SilentlyContinue
    $serviceWasRunning = $service -and $service.Status -eq 'Running'
    if ($serviceWasRunning) {
        Stop-Service -Name Deskflow
        $serviceStopped = $true
    }

    $installerLog = Join-Path (Split-Path $ResultPath -Parent) 'msi-install.log'
    $arguments = '/i "' + $MsiPath + '" /qn /norestart REINSTALLMODE=amus /L*v "' + $installerLog + '"'
    $installer = Start-Process msiexec.exe -ArgumentList $arguments -PassThru -Wait -WindowStyle Hidden
    $installerExit = $installer.ExitCode
    if ($installerExit -notin @(0, 3010)) { throw "MSI installation failed: $installerExit" }

    $hashes = foreach ($name in $expected.Keys) {
        $installed = (Get-FileHash -LiteralPath (Join-Path $installDirectory $name) -Algorithm SHA256).Hash
        if ($installed -ne $expected[$name]) { throw "Installed binary mismatch: $name" }
        [pscustomobject]@{ Name = $name; SHA256 = $installed }
    }
    foreach ($before in @(Get-ChildItem -LiteralPath (Join-Path $BackupDirectory 'program-data\tls') -File -Recurse -ErrorAction SilentlyContinue)) {
        $relative = [IO.Path]::GetRelativePath((Join-Path $BackupDirectory 'program-data'), $before.FullName)
        $after = Join-Path $programDataDirectory $relative
        if ((Get-FileHash -LiteralPath $before.FullName).Hash -ne (Get-FileHash -LiteralPath $after).Hash) {
            throw "TLS file changed during installation: $relative"
        }
    }
    Start-Service -Name Deskflow
    $serviceStopped = $false
    $core = $null
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    do {
        $core = Get-Process -Name deskflow-core -ErrorAction SilentlyContinue | Select-Object -First 1
        if (!$core) { Start-Sleep -Milliseconds 250 }
    } while (!$core -and [DateTime]::UtcNow -lt $deadline)
    if (!$core) { throw 'The service started but no core process appeared.' }

    # Keep the process handle open so its exit code remains readable after restart.
    [void]$core.Handle
    Restart-Service -Name Deskflow
    if (!$core.WaitForExit(15000)) { throw 'The installed core did not exit during the service restart.' }
    $restartExit = $core.ExitCode
    if ($restartExit -ne 0) { throw "Installed core restart exit code: $restartExit" }
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    do {
        $newCore = Get-CimInstance Win32_Process -Filter "Name='deskflow-core.exe'" |
            Where-Object { $_.ProcessId -ne $core.Id } | Select-Object -First 1
        if (!$newCore) { Start-Sleep -Milliseconds 250 }
    } while (!$newCore -and [DateTime]::UtcNow -lt $deadline)
    if (!$newCore) { throw 'No new core process appeared after the service restart.' }
    [pscustomobject]@{
        Success = $true
        ExitCode = $installerExit
        RestartRequired = $installerExit -eq 3010
        Service = (Get-Service -Name Deskflow).Status.ToString()
        RestartCoreExitCode = $restartExit
        Core = $newCore | Select-Object ProcessId, SessionId, ExecutablePath, CommandLine
        Binaries = $hashes
        TlsPreserved = $true
        Backup = $BackupDirectory
        Msi = $MsiPath
    } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $ResultPath -Encoding utf8
} catch {
    $failure = $_.Exception.Message
    $recovery = $null
    if ($serviceStopped -and $serviceWasRunning) {
        try { Start-Service -Name Deskflow } catch { $recovery = $_.Exception.Message }
    }
    [pscustomobject]@{
        Success = $false
        ExitCode = $installerExit
        Error = $failure
        RecoveryError = $recovery
        Backup = $BackupDirectory
    } | ConvertTo-Json | Set-Content -LiteralPath $ResultPath -Encoding utf8
    Write-Error $failure
    exit 1
}
