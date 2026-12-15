<#
.SYNOPSIS
    Builds our book.swf. Double-click build-swf.cmd in the repo root. Log: build-swf.log.

    1. MTASC compiles swf/src/BookMenu.as into a copy of vanilla book.swf (dist/obj/compiled.swf).
       swf/src/gfx/io/GameDelegate.as is a compile-only declaration so MTASC can type-check.
    2. SwfSplice.exe (built by build.cmd from tools/swfsplice) copies ONLY the compiled BookMenu
       class into vanilla swf/base/book.swf. Everything else, including the real GameDelegate,
       stays vanilla. Never ship the MTASC output directly: it contains the declaration stub.
       --fonts adds swf/fonts/BookFonts.swf (bold/italic copies of the book fonts, tools/fontgen).
    3. Result: dist/Interface/book.swf, copied to <MO2 mods>\DynamicBookFramework\Interface\book.swf.
       UI overhaul patches (swf/fonts/patches/<overhaul>/BookFonts.swf): dist/patches/<overhaul>/Interface/
       book.swf, copied to <MO2 mods>\DynamicBookFramework - <overhaul> patch\Interface\book.swf.
.PARAMETER MTASC
    Path to mtasc.exe if it is not found automatically.
#>
param([string]$MTASC)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$Log = Join-Path $Root "build-swf.log"
Start-Transcript -Path $Log -Force | Out-Null
trap { Write-Host "ERROR: $_" -ForegroundColor Red; Stop-Transcript | Out-Null; exit 1 }

$Base = Join-Path $Root "swf\base\book.swf"
$SrcDir = Join-Path $Root "swf\src"
$ObjDir = Join-Path $Root "dist\obj"
$Compiled = Join-Path $ObjDir "compiled.swf"
$OutDir = Join-Path $Root "dist\Interface"
$Out = Join-Path $OutDir "book.swf"
$Fonts = Join-Path $Root "swf\fonts\BookFonts.swf"

# --- tools ------------------------------------------------------------------------------
if (-not $MTASC) {
    $candidates = @(
        (Join-Path $Root "swf\tools\mtasc\mtasc.exe"),
        (Join-Path (Split-Path -Parent (Split-Path -Parent $Root)) "Tools")  # <...>\skyrim modding\Tools
    )
    foreach ($c in $candidates) {
        if (Test-Path $c -PathType Leaf) { $MTASC = $c; break }
        if (Test-Path $c -PathType Container) {
            $found = Get-ChildItem $c -Filter mtasc.exe -Recurse -Depth 2 -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($found) { $MTASC = $found.FullName; break }
        }
    }
    if (-not $MTASC) {
        $cmd = Get-Command mtasc -ErrorAction SilentlyContinue
        if ($cmd) { $MTASC = $cmd.Source }
    }
}
if (-not $MTASC) { throw "mtasc.exe not found. Pass -MTASC <path>, or put it in swf\tools\mtasc\ or <skyrim modding>\Tools\." }

$Splice = @("build\release\SwfSplice.exe", "build\debug\SwfSplice.exe") |
    ForEach-Object { Join-Path $Root $_ } | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $Splice) { throw "SwfSplice.exe not found - run build.cmd once first (it builds the tool)." }

Write-Host "MTASC    : $MTASC"
Write-Host "SwfSplice: $Splice"

# --- 1. compile -------------------------------------------------------------------------
New-Item -ItemType Directory -Force $ObjDir, $OutDir | Out-Null
Copy-Item $Base $Compiled -Force
Write-Host "`nCompiling swf\src\BookMenu.as ..."
$ErrorActionPreference = "Continue"
& $MTASC -swf $Compiled -cp $SrcDir -version 8 -mx BookMenu.as 2>&1 | ForEach-Object { "$_" } | Out-Host
$mtascExit = $LASTEXITCODE
$ErrorActionPreference = "Stop"
if ($mtascExit -ne 0) { throw "MTASC failed (exit $mtascExit) - see the compiler message above." }

# --- 2. splice --------------------------------------------------------------------------
Write-Host "`nSplicing BookMenu into vanilla book.swf ..."
$ErrorActionPreference = "Continue"
$SpliceArgs = @($Base, $Compiled, $Out, "__Packages.BookMenu")
if (Test-Path $Fonts) { $SpliceArgs += @("--fonts", $Fonts) }  # bold / italic book fonts (tools/fontgen)
& $Splice @SpliceArgs 2>&1 | ForEach-Object { "$_" } | Out-Host
$spliceExit = $LASTEXITCODE
$ErrorActionPreference = "Stop"
if ($spliceExit -ne 0) { throw "SwfSplice failed (exit $spliceExit)." }

# --- 2b. UI overhaul patches --------------------------------------------------------------
# swf\fonts\patches\<overhaul>\BookFonts.swf: our bold/italic copies of the fonts that overhaul maps
# $SkyrimBooks / $HandwrittenFont to (tools/fontgen). Each gives its own book.swf: the patch.
$Patches = @()
$PatchRoot = Join-Path $Root "swf\fonts\patches"
if (Test-Path $PatchRoot) {
    foreach ($dir in Get-ChildItem $PatchRoot -Directory) {
        $patchFonts = Join-Path $dir.FullName "BookFonts.swf"
        if (-not (Test-Path $patchFonts)) { continue }
        $patchOut = Join-Path $Root "dist\patches\$($dir.Name)\Interface\book.swf"
        New-Item -ItemType Directory -Force (Split-Path -Parent $patchOut) | Out-Null
        Write-Host "`nPatch for $($dir.Name) ..."
        $ErrorActionPreference = "Continue"
        & $Splice $Base $Compiled $patchOut "__Packages.BookMenu" "--fonts" $patchFonts 2>&1 | ForEach-Object { "$_" } | Out-Host
        $patchExit = $LASTEXITCODE
        $ErrorActionPreference = "Stop"
        if ($patchExit -ne 0) { throw "SwfSplice failed for the $($dir.Name) patch (exit $patchExit)." }
        $Patches += [pscustomobject]@{ Name = $dir.Name; File = $patchOut }
    }
}

# --- 3. deploy --------------------------------------------------------------------------
if ($env:SKYRIM_MODS_FOLDER) {
    $Deploy = Join-Path $env:SKYRIM_MODS_FOLDER "DynamicBookFramework\Interface"
    New-Item -ItemType Directory -Force $Deploy | Out-Null
    Copy-Item $Out (Join-Path $Deploy "book.swf") -Force
    Write-Host "`nDeployed to $Deploy\book.swf" -ForegroundColor Green
    foreach ($patch in $Patches) {
        # a separate MO2 mod per patch, to enable with that overhaul (after DynamicBookFramework)
        $patchDeploy = Join-Path $env:SKYRIM_MODS_FOLDER "DynamicBookFramework - $($patch.Name) patch\Interface"
        New-Item -ItemType Directory -Force $patchDeploy | Out-Null
        Copy-Item $patch.File (Join-Path $patchDeploy "book.swf") -Force
        Write-Host "Deployed the $($patch.Name) patch to $patchDeploy\book.swf" -ForegroundColor Green
    }
} else {
    Write-Host "`nSKYRIM_MODS_FOLDER not set: copy $Out to <MO2>\mods\DynamicBookFramework\Interface\ yourself." -ForegroundColor Yellow
}
Write-Host "Built $Out" -ForegroundColor Green
Stop-Transcript | Out-Null
