# Build and stage a real Windows x86-64 development release. No publishing or credentials here.
param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9][A-Za-z0-9._+-]{0,79}$')][string]$Version,
    [string]$LLVMRoot = 'C:\Program Files\LLVM',
    [string]$OutputDir
)
$ErrorActionPreference='Stop'
$installer=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$project=(Resolve-Path (Join-Path $installer '..')).Path
if (!$OutputDir) { $OutputDir=Join-Path $project "build/release-packages/$Version" }
$OutputDir=[IO.Path]::GetFullPath($OutputDir)
if (Test-Path -LiteralPath $OutputDir) { throw "Output already exists: $OutputDir. Choose a new directory; never overwrite release assets." }
function Run([string]$exe,[string[]]$argsList) { & $exe @argsList; if($LASTEXITCODE -ne 0){throw "$exe exited $LASTEXITCODE"} }
if (!$env:GRAALVM_HOME) { throw 'Set JAVA_HOME and GRAALVM_HOME to GraalVM JDK 21 first.' }
$clang=Join-Path $LLVMRoot 'bin/clang++.exe'
$llvmVersion='21.1.8'
if ((& $clang --version | Select-Object -First 1) -notmatch "^clang version $([regex]::Escape($llvmVersion))\b") { throw "Expected LLVM $llvmVersion" }
New-Item -ItemType Directory -Path $OutputDir | Out-Null
$assets=New-Item -ItemType Directory (Join-Path $OutputDir 'assets')
$prefix=Join-Path $OutputDir 'prefix'
$licenses=New-Item -ItemType Directory (Join-Path $OutputDir 'llvm-licenses')
$manifestDir=New-Item -ItemType Directory (Join-Path $OutputDir 'local-repository/releases') -Force
$env:CMAKE_BUILD_PARALLEL_LEVEL='4'
$env:VSLANG='1033'
Push-Location $project
try {
    & (Join-Path $project 'build.ps1') release -LLVMRoot $LLVMRoot -ReleaseVersion $Version
    if ($LASTEXITCODE -ne 0) { throw 'Compiler build failed' }
    Run 'cmake' @('--install',(Join-Path $project 'build/windows-msvc-release'),'--prefix',$prefix)
} finally { Pop-Location }
Push-Location $installer
try { Run '.\gradlew.bat' @('--no-daemon','test','nativeCompile') } finally { Pop-Location }
$sdk=Get-Content -LiteralPath (Join-Path $prefix 'share/hwarangdo/sdk.json') -Raw | ConvertFrom-Json
if ($sdk.sdkVersion -ne $Version -or $sdk.compilerVersion -ne $Version -or $sdk.llvmVersion -ne $llvmVersion -or $sdk.target -ne 'x86_64-pc-windows-msvc') { throw 'SDK identity does not match release' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Add-File($zip,[string]$source,[string]$entry) {
    $file=Get-Item -LiteralPath $source
    if ($file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Not a regular file: $source" }
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$file.FullName,$entry,[IO.Compression.CompressionLevel]::Optimal) | Out-Null
}
function Add-Tree($zip,[string]$source,[string]$entryRoot) {
    $root=(Resolve-Path -LiteralPath $source).Path.TrimEnd('\','/')
    foreach ($f in Get-ChildItem -LiteralPath $root -Recurse -File) {
        $relative=$f.FullName.Substring($root.Length+1).Replace('\','/')
        Add-File $zip $f.FullName "$entryRoot/$relative"
    }
}
function New-Zip([string]$name,[scriptblock]$populate) {
    $out=Join-Path $assets.FullName $name
    $zip=[IO.Compression.ZipFile]::Open($out,[IO.Compression.ZipArchiveMode]::Create)
    try { & $populate $zip } finally { $zip.Dispose() }
    return $out
}
# Include exact upstream license notices for the redistributed LLVM components.
foreach ($component in @('llvm','clang','lld','compiler-rt')) {
    $url="https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-$llvmVersion/$component/LICENSE.TXT"
    Invoke-WebRequest -Uri $url -OutFile (Join-Path $licenses.FullName "$component-LICENSE.TXT")
}
$utf8=[Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllText((Join-Path $licenses.FullName 'README.txt'),"LLVM $llvmVersion binary subset from the Windows MSVC x64 SDK. Upstream: https://github.com/llvm/llvm-project/releases/tag/llvmorg-$llvmVersion`nClang resource files and linker are included; Microsoft CRT, SDK and Visual Studio tools are NOT redistributed.`n",$utf8)
$compiler=New-Zip "hrd-compiler-$Version-windows-x86_64.zip" {param($z) Add-File $z (Join-Path $prefix 'bin/hrd.exe') 'bin/hrd.exe'}
$sdkAsset=New-Zip "hrd-sdk-$Version-windows-x86_64.zip" {param($z) foreach($dir in @('include','lib','share')){Add-Tree $z (Join-Path $prefix $dir) $dir}}
$llvmAsset=New-Zip "hrd-llvm-$llvmVersion-windows-x86_64.zip" {param($z)
    foreach($name in @('clang.exe','clang++.exe','lld-link.exe')){Add-File $z (Join-Path $LLVMRoot "bin/$name") "bin/$name"}
    Add-Tree $z (Join-Path $LLVMRoot 'lib/clang/21') 'lib/clang/21'
    Add-Tree $z $licenses.FullName 'licenses'
}
$manager=Join-Path $assets.FullName 'hrd-manager-windows-x86_64.exe'
Copy-Item -LiteralPath (Join-Path $installer 'build/native/nativeCompile/hrd-manager.exe') -Destination $manager
$toml="schema = 1`nversion = `"$Version`"`n"
foreach ($entry in @(@{type='compiler';v=$Version;file=$compiler},@{type='sdk';v=$Version;file=$sdkAsset},@{type='llvm';v=$llvmVersion;file=$llvmAsset})) {
    $name=[IO.Path]::GetFileName($entry.file)
    $sha=(Get-FileHash -LiteralPath $entry.file -Algorithm SHA256).Hash.ToLowerInvariant()
    $toml+="`n[artifacts.windows-x86_64.$($entry.type)]`nversion = `"$($entry.v)`"`nurl = `"../../assets/$name`"`nsha256 = `"$sha`"`nformat = `"zip`"`n"
}
[IO.File]::WriteAllText((Join-Path $manifestDir.FullName "$Version.toml"),$toml,$utf8)
[IO.File]::WriteAllText((Join-Path $OutputDir 'local-repository/index.toml'),"schema = 1`nstable = `"$Version`"`n",$utf8)
$checksums=(Get-ChildItem -LiteralPath $assets.FullName -File | Sort-Object Name | ForEach-Object {"$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant())  $($_.Name)"}) -join "`n"
[IO.File]::WriteAllText((Join-Path $assets.FullName 'SHA256SUMS.txt'),$checksums+"`n",$utf8)
& (Join-Path $PSScriptRoot 'collect-release-notices.ps1') -OutputDir $OutputDir -Version $Version
Write-Host "Release assets ready: $($assets.FullName)"
