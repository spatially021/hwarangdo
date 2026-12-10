# Run after .\build.ps1 release. Only creates a unique test directory under build/.
param([string]$LLVMRoot = 'C:\Program Files\LLVM')
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$utf8 = [System.Text.UTF8Encoding]::new($false)
$fixture = Join-Path (Join-Path $repo 'build') (([string][char]0xD55C + [char]0xAE00) + ' portability-' + [guid]::NewGuid())
$prefix = Join-Path $fixture 'SDK prefix'
$project = Join-Path $fixture 'sample project'
$lib = Join-Path $fixture 'library project'
function Run([string]$exe, [string[]]$arguments) {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "$exe exited $LASTEXITCODE" }
}
New-Item -ItemType Directory -Force (Join-Path $project 'src'),(Join-Path $project 'native'),(Join-Path $project 'lib'),(Join-Path $lib 'src') | Out-Null
Run 'cmake' @('--install', (Join-Path $repo 'build/windows-msvc-release'), '--prefix', $prefix)
$hrd = Join-Path $prefix 'bin/hrd.exe'
$clang = Join-Path $LLVMRoot 'bin/clang++.exe'
$oldPath = $env:PATH
$oldClang = $env:HRD_CLANGXX
try {
$env:HRD_CLANGXX = $clang
$env:PATH = "$(Join-Path $LLVMRoot 'bin');$env:PATH"
[IO.File]::WriteAllText((Join-Path $project 'hwarangdo.toml'), "[package]`nname = `"sample`"`ndeveloper = `"fixture`"`nversion = `"1.0.0`"`n", $utf8)
[IO.File]::WriteAllText((Join-Path $lib 'hwarangdo.toml'), "[package]`nname = `"portabilitylib`"`ndeveloper = `"fixture`"`nversion = `"1.0.0`"`n", $utf8)
[IO.File]::WriteAllText((Join-Path $project 'src/main.hrd'), "class Main { frame void update() {} public init() {} }`n", $utf8)
[IO.File]::WriteAllText((Join-Path $lib 'src/types.hrd'), "class LibThing { }`n", $utf8)
$native = Join-Path $fixture 'native.c'
[IO.File]::WriteAllText($native, 'int native_probe(void) { return 37; }', $utf8)
Run $clang @('--target=x86_64-pc-windows-msvc','-fms-runtime-lib=static','-x','c','-c',$native,'-o',(Join-Path $project 'native/probe.obj'))
Run $hrd @('compile', $lib)
$package = Join-Path $lib 'build/lib/portabilitylib.hlib'
if (!(Test-Path -LiteralPath $package)) { throw 'Library package missing' }
Copy-Item -LiteralPath $package -Destination (Join-Path $project 'lib')
Run $hrd @('build', $project)
$exe = Join-Path $project 'build/bin/sample.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Windows executable missing' }
$bytes = [IO.File]::ReadAllBytes($exe)
if ($bytes[0] -ne 77 -or $bytes[1] -ne 90) { throw 'Not a PE executable' }
# The managed compiler is authoritative even if another clang++ is on PATH.
$env:HRD_CLANGXX = Join-Path $fixture 'missing-clang++.exe'
& $hrd build $project
if ($LASTEXITCODE -eq 0) { throw 'Unexpected PATH fallback for managed LLVM' }
$env:HRD_CLANGXX = $clang
# Confirm the SDK target is validated before generating an incompatible object.
$manifest = Join-Path $prefix 'share/hwarangdo/sdk.json'
$originalManifest = [IO.File]::ReadAllText($manifest)
try {
    [IO.File]::WriteAllText($manifest, $originalManifest.Replace('x86_64-pc-windows-msvc','x86_64-pc-windows-gnu'), $utf8)
    & $hrd build $project
    if ($LASTEXITCODE -eq 0) { throw 'Unexpected incompatible SDK success' }
} finally { [IO.File]::WriteAllText($manifest, $originalManifest, $utf8) }
Run $hrd @('build', $project)
Write-Host "Windows portability smoke PASS: $fixture"
 } finally {
    $env:PATH = $oldPath
    $env:HRD_CLANGXX = $oldClang
}
