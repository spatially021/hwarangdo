param(
    [ValidateSet('check','release','debug','ide','all','asan')]
    [string]$Task = 'check',
    [string]$LLVMRoot = 'C:\Program Files\LLVM',
    [string]$ReleaseVersion = '',
    [switch]$Clean
)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
function Run([string]$Exe, [string[]]$Arguments) {
    Write-Host ('> ' + $Exe + ' ' + ($Arguments -join ' ')) -ForegroundColor Cyan
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed with exit code $LASTEXITCODE" }
}
if ($Task -eq 'asan') { throw 'The GNU ASan/UBSan preset is not supported by MSVC. Use debug or release.' }
$llvmDir = Join-Path $LLVMRoot 'lib\cmake\llvm'
$config = Join-Path $llvmDir 'LLVMConfig.cmake'
if (-not (Test-Path $config)) { throw "Missing $config. Install the full LLVM 21.1.8 MSVC development SDK." }
if ((Get-Content $config -Raw) -notmatch 'set\(LLVM_PACKAGE_VERSION 21\.1\.8\)') { throw 'Expected LLVM 21.1.8 exactly.' }
if (-not (Test-Path (Join-Path $LLVMRoot 'lib\LLVMCore.lib'))) { throw 'Missing MSVC LLVM component libraries.' }
# Import an x64 MSVC environment without requiring a special terminal.
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64' -or -not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Install Visual Studio Build Tools with Desktop development with C++ (MSVC x64 and Windows SDK).' }
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No Visual Studio installation with MSVC x64 tools found.' }
    $devcmd = Join-Path $vs 'Common7\Tools\VsDevCmd.bat'
    # Use a raw command line so Windows PowerShell and PowerShell 7 agree
    # on the nested quotes required for a path containing spaces.
    $startInfo = New-Object System.Diagnostics.ProcessStartInfo
    $startInfo.FileName = $env:ComSpec
    $startInfo.Arguments = '/d /s /c ""' + $devcmd + '" -no_logo -arch=x64 -host_arch=x64 >nul && set"'
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $process = [System.Diagnostics.Process]::Start($startInfo)
    $environmentOutput = $process.StandardOutput.ReadToEnd()
    $process.WaitForExit()
    $environmentExitCode = $process.ExitCode
    $process.Dispose()
    if ($environmentExitCode -ne 0) { throw 'Could not initialize the MSVC environment.' }
    $lines = $environmentOutput -split '\r?\n'
    foreach ($line in $lines) {
        if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process') }
    }
}
foreach ($name in @('cmake','ninja','cl.exe','link.exe','rc.exe')) {
    if (-not (Get-Command $name -ErrorAction SilentlyContinue)) { throw "Missing $name. Install MSVC x64, Windows SDK, CMake and Ninja." }
}
# Resolve all host tools beside cl.exe, never from an old MinGW cache/PATH.
$msvcBin = Split-Path (Get-Command cl.exe).Source -Parent
$hostTools = @{ CMAKE_C_COMPILER='cl.exe'; CMAKE_CXX_COMPILER='cl.exe'; CMAKE_LINKER='link.exe'; CMAKE_AR='lib.exe' }
$hostToolArgs = @()
foreach ($entry in $hostTools.GetEnumerator()) {
    $toolPath = Join-Path $msvcBin $entry.Value
    if (-not (Test-Path $toolPath)) { throw "Missing MSVC tool: $toolPath" }
    $hostToolArgs += "-D$($entry.Key):FILEPATH=$toolPath"
}
# Keep clang++ used by the language compiler on the same LLVM installation.
$env:PATH = "$(Join-Path $LLVMRoot 'bin');$env:PATH"
if ($Task -eq 'check') {
    Run 'cmake' @('--version')
    Run 'ninja' @('--version')
    Write-Host "MSVC: $((Get-Command cl.exe).Source)"
    Write-Host "LLVM_DIR=$llvmDir (21.1.8); SDK runtime=x86_64-pc-windows-msvc"
    Run 'cmake' @('--list-presets')
    exit 0
}
$names = if ($Task -eq 'all') { @('release','debug') } elseif ($Task -eq 'ide') { @('debug') } else { @($Task) }
foreach ($name in $names) {
    $preset = "windows-$name"
    $configureArgs = @('--preset', $preset, "-DLLVM_DIR=$llvmDir", "-DHRD_DISTRIBUTION_VERSION=$ReleaseVersion") + $hostToolArgs
    # Fresh regenerates only this preset's cache; old GCC build trees stay separate.
    $cache = Join-Path $PSScriptRoot "build/windows-msvc-$name/CMakeCache.txt"
    $foreignTools = (Test-Path $cache) -and ((Get-Content $cache -Raw) -match '(?im)^CMAKE_(LINKER|AR):[^=]*=.*(?:[/\\](?:ld|ar)\.exe|msys|mingw)')
    if ($Clean -or $foreignTools) {
        if ($foreignTools) { Write-Host 'Replacing cached MinGW tools with MSVC tools.' }
        $configureArgs += '--fresh'
    }
    Run 'cmake' $configureArgs
    Run 'cmake' @('--build','--preset',$preset,'--parallel')
}
