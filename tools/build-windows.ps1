# SPDX-License-Identifier: MIT
[CmdletBinding()]
param(
    [ValidateSet('Configure', 'Build', 'Test', 'Package')]
    [string]$Action = 'Build',
    [string]$QtRoot,
    [switch]$IncludeClipboardTests,
    [ValidateRange(1, 64)][int]$Jobs = 8
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsRoot = & $vswhere -latest -version '[17.0,18.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vsRoot) { throw 'Visual Studio 2022 C++ tools are required.' }
Import-Module "$vsRoot\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vsRoot -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
if (!$QtRoot) { $QtRoot = Join-Path $repoRoot 'deps\Qt\6.11.3\msvc2022_64' }
if (!(Test-Path "$QtRoot\bin\windeployqt.exe")) { throw "Qt SDK missing: $QtRoot" }
$env:PATH = "$QtRoot\bin;$env:USERPROFILE\.dotnet\tools;$env:PATH"
$env:QT_QPA_PLATFORM = 'offscreen'
$buildDir = Join-Path $repoRoot 'build\windows-release'
function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed: $LASTEXITCODE" }
}
if ($Action -in 'Configure', 'Build') {
    Invoke-Checked cmake @('-S', $repoRoot, '-B', $buildDir, '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_PREFIX_PATH=$QtRoot",
        "-DCMAKE_TOOLCHAIN_FILE=$vsRoot/VC/vcpkg/scripts/buildsystems/vcpkg.cmake",
        '-DVCPKG_TARGET_TRIPLET=x64-windows', '-DVCPKG_QT=OFF',
        '-DBUILD_TESTS=ON', '-DSKIP_BUILD_TESTS=ON', '-DBUILD_INSTALLER=ON')
}
if ($Action -eq 'Build') {
    Invoke-Checked cmake @('--build', $buildDir, '--parallel', "$Jobs")
}
if ($Action -eq 'Test') {
    $testArgs = @('--test-dir', "$buildDir/src/unittests", '--output-on-failure', '--no-tests=error')
    if (!$IncludeClipboardTests) { $testArgs += @('-E', '^MSWindowsClipboardTests$') }
    Invoke-Checked ctest $testArgs
}
if ($Action -eq 'Package') {
    Invoke-Checked cmake @('--build', $buildDir, '--target', 'package')
}
