<#
.SYNOPSIS
    Packages the CommonLib compiled by this project's Release build as a local "prebuilt bundle"
    in Repos\Shared, so every mod links it instead of recompiling CommonLib.

    Needed because the official bundle is compiled with a newer MSVC than ours; CommonLib's CMake
    refuses a bundle built by a newer compiler. Run once after a successful Release build, and again
    if you update CommonLib or install an older/different Visual Studio.

    Layout produced (same as the official bundle, so CommonLib's CMake accepts it):
      Shared\CommonLibSSE-NG-prebuilt\<Tag>-local\
        include\  extern\openvr\headers\  lib\CommonLibSSE.lib  lib\commonlib-shared.lib
        lib\openvr_api.lib  TOOLSET_VERSION.txt  TOOLCHAIN_ID.txt  DEPENDENCY_VERSIONS.txt
#>
param(
    [string]$Tag = "v20.0.0",
    [string]$BuildDir = ""
)
$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$Shared = Join-Path (Split-Path -Parent $RepoRoot) "Shared"
if (-not $BuildDir) { $BuildDir = Join-Path $RepoRoot "build\release" }

$official = Join-Path $Shared "CommonLibSSE-NG-prebuilt\$Tag"
$local    = Join-Path $Shared "CommonLibSSE-NG-prebuilt\$Tag-local"

# Headers, openvr and stamps come from the official bundle (same tag = same headers).
foreach ($p in "include", "extern\openvr\headers", "lib\openvr_api.lib", "DEPENDENCY_VERSIONS.txt", "TOOLCHAIN_ID.txt") {
    if (-not (Test-Path (Join-Path $official $p))) { throw "Official bundle incomplete: missing $official\$p" }
}

# The two libraries compiled by our own build (skip any downloaded .prebuilt cache).
function Find-Lib($name) {
    $hit = Get-ChildItem $BuildDir -Recurse -Filter $name -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -notmatch '\\\.prebuilt\\' } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $hit) { throw "$name not found under $BuildDir - run a Release build first (build.cmd)." }
    return $hit.FullName
}
$commonLib = Find-Lib "CommonLibSSE.lib"
$sharedLib = Find-Lib "commonlib-shared.lib"

# Compiler version that built them.
$compilerFile = Get-ChildItem (Join-Path $BuildDir "CMakeFiles") -Recurse -Filter "CMakeCXXCompiler.cmake" | Select-Object -First 1
if (-not $compilerFile) { throw "CMakeCXXCompiler.cmake not found in $BuildDir\CMakeFiles" }
$m = Select-String -Path $compilerFile.FullName -Pattern 'set\(CMAKE_CXX_COMPILER_VERSION "([0-9.]+)"\)'
if (-not $m) { throw "Could not read the compiler version from $($compilerFile.FullName)" }
$toolset = $m.Matches[0].Groups[1].Value

Write-Host "Creating $local"
Write-Host "  CommonLibSSE.lib     <- $commonLib"
Write-Host "  commonlib-shared.lib <- $sharedLib"
Write-Host "  toolset              =  $toolset"

if (Test-Path $local) { Remove-Item $local -Recurse -Force }
New-Item -ItemType Directory "$local\lib", "$local\extern\openvr" -Force | Out-Null
Copy-Item "$official\include" "$local\include" -Recurse
Copy-Item "$official\extern\openvr\headers" "$local\extern\openvr\headers" -Recurse
Copy-Item "$official\lib\openvr_api.lib" "$local\lib\"
Copy-Item "$official\DEPENDENCY_VERSIONS.txt", "$official\TOOLCHAIN_ID.txt" $local
Copy-Item $commonLib "$local\lib\CommonLibSSE.lib"
Copy-Item $sharedLib "$local\lib\commonlib-shared.lib"
Set-Content -Path "$local\TOOLSET_VERSION.txt" -Value $toolset -NoNewline -Encoding ascii

Write-Host "`nDone. Release builds in every mod now link $local" -ForegroundColor Green
Write-Host "Rebuild with: build.cmd release -Clean" -ForegroundColor Green
