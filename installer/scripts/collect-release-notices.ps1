# Append third-party notices to the staged compiler archive and release assets.
param([Parameter(Mandatory=$true)][string]$OutputDir,[Parameter(Mandatory=$true)][string]$Version)
$ErrorActionPreference='Stop'
$installer=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$project=(Resolve-Path (Join-Path $installer '..')).Path
$OutputDir=(Resolve-Path -LiteralPath $OutputDir).Path
$assets=Join-Path $OutputDir 'assets'
$compiler=Join-Path $assets "hrd-compiler-$Version-windows-x86_64.zip"
$notices=Join-Path $assets 'THIRD_PARTY_NOTICES.zip'
if(!$env:GRAALVM_HOME){throw 'GRAALVM_HOME is required'}
if(Test-Path -LiteralPath $notices){throw 'Notices already exist; never overwrite staged release artifacts'}
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Add($archive,[string]$source,[string]$name){
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive,$source,$name,[IO.Compression.CompressionLevel]::Optimal) | Out-Null
}
$cpp=@{
  'magic_enum-LICENSE.txt'=(Join-Path $project 'external/magic_enum/LICENSE');
  'miniz-LICENSE.txt'=(Join-Path $project 'build/windows-msvc-release/_deps/miniz-src/LICENSE');
  'tomlplusplus-LICENSE.txt'=(Join-Path $project 'build/windows-msvc-release/_deps/tomlplusplus-src/LICENSE')
}
foreach($file in Get-ChildItem -LiteralPath (Join-Path $OutputDir 'llvm-licenses') -File){$cpp[$file.Name]=$file.FullName}
$archive=[IO.Compression.ZipFile]::Open($compiler,[IO.Compression.ZipArchiveMode]::Update)
try { foreach($name in $cpp.Keys){ Add $archive $cpp[$name] "licenses/$name" } } finally {$archive.Dispose()}
Push-Location $installer
try { & .\gradlew.bat --no-daemon installDist; if($LASTEXITCODE -ne 0){throw 'installDist failed'} } finally {Pop-Location}
$archive=[IO.Compression.ZipFile]::Open($notices,[IO.Compression.ZipArchiveMode]::Create)
try {
    foreach($name in $cpp.Keys){Add $archive $cpp[$name] "compiler/$name"}
    foreach($name in @('LICENSE.txt','license-information-user-manual.zip')){Add $archive (Join-Path $env:GRAALVM_HOME $name) "graalvm/$name"}
    $legal=(Resolve-Path -LiteralPath (Join-Path $env:GRAALVM_HOME 'legal')).Path
    foreach($file in Get-ChildItem -LiteralPath $legal -Recurse -File){Add $archive $file.FullName ('graalvm/legal/'+$file.FullName.Substring($legal.Length+1).Replace('\','/'))}
    foreach($jar in Get-ChildItem -LiteralPath (Join-Path $installer 'build/install/hrd-manager/lib') -Filter '*.jar'){
        $j=[IO.Compression.ZipFile]::OpenRead($jar.FullName)
        try { foreach($entry in $j.Entries | Where-Object {$_.Name -and $_.FullName -match '(?i)(license|notice|copying)'}){
            $out=$archive.CreateEntry("java-dependencies/$($jar.Name)/$($entry.FullName)")
            $from=$entry.Open(); $to=$out.Open(); try{$from.CopyTo($to)}finally{$to.Dispose();$from.Dispose()}
        }}finally{$j.Dispose()}
    }
} finally {$archive.Dispose()}
$manifest=Join-Path $OutputDir "local-repository/releases/$Version.toml"
$sha=(Get-FileHash -LiteralPath $compiler -Algorithm SHA256).Hash.ToLowerInvariant()
$text=[IO.File]::ReadAllText($manifest)
$pattern='(?s)(\[artifacts\.windows-x86_64\.compiler\].*?sha256 = ")[0-9a-f]{64}(\")'
if([regex]::Matches($text,$pattern).Count -ne 1){throw 'Compiler digest not found in manifest'}
$text=[regex]::Replace($text,$pattern,('${1}'+$sha+'${2}'))
$utf8=[Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllText($manifest,$text,$utf8)
$checksums=(Get-ChildItem -LiteralPath $assets -File | Where-Object Name -ne 'SHA256SUMS.txt' | Sort-Object Name | ForEach-Object {"$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant())  $($_.Name)"}) -join "`n"
[IO.File]::WriteAllText((Join-Path $assets 'SHA256SUMS.txt'),$checksums+"`n",$utf8)
Write-Host "Third-party notices and final checksums collected: $notices"
