<#
.SYNOPSIS
    Packs the release archive with its FOMOD installer: build\DynamicBookFramework-<version>.zip
    Build first: build.cmd (the SKSE plugin) and build-swf.cmd (book.swf and the font patches).
    Layout of the archive:
        fomod\                 info.xml, ModuleConfig.xml (the installer)
        Core\                  always installed: data\ (plugin file, animations), Interface\book.swf, the SKSE plugin
        Patches\<font>\        one of these, picked for the font mod found installed: Interface\book.swf
#>
param([ValidateSet("release", "debug")] [string]$Preset = "release")
$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

# Copies every file under $From into $To, keeping the folders (merges into folders already there).
function Copy-Tree([string]$From, [string]$To) {
    $root = (Resolve-Path $From).Path.TrimEnd('\')
    Get-ChildItem $root -Recurse -File | ForEach-Object {
        $target = Join-Path $To $_.FullName.Substring($root.Length + 1)
        New-Item -ItemType Directory -Force (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath $_.FullName -Destination $target -Force
    }
}

$version = (Select-String -Path CMakeLists.txt -Pattern 'project\(DynamicBookFramework VERSION ([0-9.]+)').Matches[0].Groups[1].Value
$dll = "build\$Preset\DynamicBookFramework.dll"
if (-not (Test-Path $dll)) { throw "$dll not found - run build.cmd first." }
if (-not (Test-Path "dist\Interface\book.swf")) { throw "dist\Interface\book.swf not found - run build-swf.cmd first." }

$stage = "build\package"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path "$stage\Core\SKSE\Plugins", "$stage\Core\Interface", "$stage\fomod" | Out-Null
Copy-Tree "data" "$stage\Core"
Copy-Item "dist\Interface\book.swf" "$stage\Core\Interface"
Copy-Item $dll "$stage\Core\SKSE\Plugins"
Copy-Item "fomod\info.xml", "fomod\ModuleConfig.xml" "$stage\fomod"

# the font patches the installer names (dist\patches\<font>\Interface\book.swf, from build-swf)
$config = Get-Content "fomod\ModuleConfig.xml" -Raw
foreach ($match in [regex]::Matches($config, 'source="Patches\\([^"]+)"')) {
    $name = $match.Groups[1].Value
    $swf = "dist\patches\$name\Interface\book.swf"
    if (-not (Test-Path $swf)) { throw "$swf not found - run build-swf.cmd (swf\fonts\patches\$name)." }
    New-Item -ItemType Directory -Force "$stage\Patches\$name\Interface" | Out-Null
    Copy-Item $swf "$stage\Patches\$name\Interface"
}

# the fomod's version from CMakeLists.txt
$info = "$stage\fomod\info.xml"
(Get-Content $info -Raw) -replace '<Version>[^<]*</Version>', "<Version>$version</Version>" | Set-Content $info -Encoding UTF8

$zip = "build\DynamicBookFramework-$version.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Write-Host "Packed $((Resolve-Path $zip).Path)" -ForegroundColor Green
