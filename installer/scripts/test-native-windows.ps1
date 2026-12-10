# Smoke the real Windows native binary with a synthetic, isolated repository.
# No system PATH changes, network downloads or actual compiler releases are used.
param([string]$Executable = (Join-Path $PSScriptRoot '../build/native/nativeCompile/hrd-manager.exe'))
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath $Executable).Path
$testRoot = Join-Path ([IO.Path]::GetTempPath()) (([string][char]0xD55C + [char]0xAE00) + '-hrd-smoke-' + [Guid]::NewGuid())
$fixture = Join-Path $testRoot 'repository'
$install = Join-Path $testRoot 'installed'
New-Item -ItemType Directory (Join-Path $fixture 'releases') -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
$utf8 = New-Object System.Text.UTF8Encoding($false)
function Write-Text([string]$Path, [string]$Text) { [IO.File]::WriteAllText($Path, $Text, $utf8) }
function New-FixtureArchive([string]$Name, [hashtable]$Entries) {
    $path = Join-Path $fixture $Name
    $zip = [IO.Compression.ZipFile]::Open($path, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($key in $Entries.Keys) {
            $entry = $zip.CreateEntry($key)
            $stream = $entry.Open()
            try {
                $content = $Entries[$key]
                if ($content -isnot [byte[]]) { $content = $utf8.GetBytes([string]$content) }
                $stream.Write($content, 0, $content.Length)
            } finally { $stream.Dispose() }
        }
    } finally { $zip.Dispose() }
    (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
}
$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'aarch64' } else { 'x86_64' }
$platform = "windows-$arch"
$target = "$arch-pc-windows-msvc"
$llvmHash = New-FixtureArchive 'llvm.zip' @{'bin/clang++.exe' = 'fixture only'}
$cmdBytes = [IO.File]::ReadAllBytes((Join-Path $env:SystemRoot 'System32/cmd.exe'))
Write-Text (Join-Path $fixture 'index.toml') "schema = 1`nstable = `"2.0`"`n"
foreach ($version in @('1.0', '2.0', '3.0')) {
    $runtime = "lib/hwarangdo/targets/$target"
    $sdk = @{ sdkVersion = $version; compilerVersion = $version; llvmVersion = '21.1.8'; target = $target; runtimeLibrary = 'hrd_runtime.lib'; paths = @{ runtime = $runtime; include = 'include/hwarangdo' } } | ConvertTo-Json -Depth 5 -Compress
    $compilerHash = New-FixtureArchive "compiler-$version.zip" @{'bin/hrd.exe' = $cmdBytes}
    $entries = @{'share/hwarangdo/sdk.json' = $sdk; 'include/hwarangdo/hrd_runtime.h' = 'test header'}
    $entries["$runtime/hrd_runtime.lib"] = 'fixture runtime'
    $sdkHash = New-FixtureArchive "sdk-$version.zip" $entries
    if ($version -eq '3.0') { $sdkHash = '0' * 64 } # deliberately failing integrity fixture
    $manifest = "schema = 1`nversion = `"$version`"`n"
    foreach ($p in @(@{type='compiler'; v=$version; file="compiler-$version.zip"; hash=$compilerHash}, @{type='sdk'; v=$version; file="sdk-$version.zip"; hash=$sdkHash}, @{type='llvm'; v='21.1.8'; file='llvm.zip'; hash=$llvmHash})) {
        $manifest += "`n[artifacts.$platform.$($p.type)]`nversion = `"$($p.v)`"`nurl = `"../$($p.file)`"`nsha256 = `"$($p.hash)`"`nformat = `"zip`"`n"
    }
    Write-Text (Join-Path $fixture "releases/$version.toml") $manifest
}
$uri = ([Uri]($fixture + [IO.Path]::DirectorySeparatorChar)).AbsoluteUri
function Invoke-Manager([string[]]$Arguments, [int]$Expected = 0) {
    & $exe --root $install --repository $uri @Arguments
    if ($LASTEXITCODE -ne $Expected) { throw "Manager $Arguments returned $LASTEXITCODE, expected $Expected; fixture: $testRoot" }
}
Invoke-Manager @('install', '1.0')
if (!(Test-Path -LiteralPath (Join-Path $install 'bin/hrd.exe'))) { throw 'Unicode root was not preserved' }
Invoke-Manager @('bootstrap')
Invoke-Manager @('update')
Invoke-Manager @('doctor')
Invoke-Manager @('use', '1.0')
$statePath = Join-Path $install 'state/installed.toml'
$before = [IO.File]::ReadAllText($statePath)
Invoke-Manager @('update', '3.0') 1
if ([IO.File]::ReadAllText($statePath) -cne $before) { throw 'Failed update changed state' }
& (Join-Path $install 'bin/hrd.exe') /d /c exit 37
if ($LASTEXITCODE -ne 37) { throw "Launcher: unexpected exit code $LASTEXITCODE" }
$id = [regex]::Match($before, 'prefix = "([0-9a-f-]+)"').Groups[1].Value
if (!$id) { throw 'Cannot locate fixture prefix' }
Add-Content -LiteralPath (Join-Path $install "objects/$id/bin/hrd.exe") 'damage'
Invoke-Manager @('doctor') 1
Invoke-Manager @('repair')
Invoke-Manager @('doctor')
Invoke-Manager @('uninstall', '1.0')
Invoke-Manager @('uninstall')
Invoke-Manager @('clean')
Invoke-Manager @('status')
Write-Host "Native fixture lifecycle: PASS. Fixture retained at $testRoot"
