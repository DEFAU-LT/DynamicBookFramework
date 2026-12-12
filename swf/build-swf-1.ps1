<#
.SYNOPSIS
    Builds book.swf: copies vanilla swf/base/book.swf and compiles swf/src/BookMenu.as
    into __Packages.BookMenu using MTASC.
    Output: dist/Interface/book.swf (and copies to <MO2 mods>\NewMod\Interface\book.swf if set).
#>
param([string]$MTASC)

$ErrorActionPreference = "Continue"
$Root = Split-Path -Parent $PSScriptRoot
$LogFile = Join-Path $PSScriptRoot "build-swf.log"

Start-Transcript -Path $LogFile -Force | Out-Null

function Exit-WithPause {
    param([int]$Code = 1, [string]$Message = "")
    if ($Message) {
        Write-Host ""
        Write-Host "ERROR: $Message" -ForegroundColor Red
    }
    Write-Host "Full log saved to: $LogFile" -ForegroundColor Cyan
    Stop-Transcript | Out-Null
    Write-Host ""
    Read-Host "Press Enter to close"
    exit $Code
}

try {
    $Base = Join-Path $Root "swf\base\book.swf"
    $SrcDir = Join-Path $Root "swf\src"
    $Src = Join-Path $SrcDir "BookMenu.as"
    $OutDir = Join-Path $Root "dist\Interface"
    $Out = Join-Path $OutDir "book.swf"
    $ToolsDir = Join-Path $Root "swf\tools\mtasc"

    if (-not (Test-Path $Base)) { Exit-WithPause 1 "Base SWF not found at $Base" }
    if (-not (Test-Path $Src))  { Exit-WithPause 1 "Source AS file not found at $Src" }

    # 1. Locate MTASC or download it automatically
    if (-not $MTASC) {
        $candidates = @(
            (Join-Path $ToolsDir "mtasc.exe"),
            "C:\Tools\mtasc\mtasc.exe",
            "$env:LOCALAPPDATA\Programs\mtasc\mtasc.exe"
        )
        foreach ($path in $candidates) {
            if (Test-Path $path) {
                $MTASC = $path
                break
            }
        }
        if (-not $MTASC) {
            $cmd = Get-Command mtasc -ErrorAction SilentlyContinue
            if ($cmd) { $MTASC = $cmd.Source }
        }
    }

    if (-not $MTASC) {
        Write-Host "MTASC not found. Downloading automatically to $ToolsDir..." -ForegroundColor Yellow
        New-Item -ItemType Directory -Force $ToolsDir | Out-Null
        $ZipPath = Join-Path $ToolsDir "mtasc.zip"
        $DownloadUrl = "https://github.com/markhughes/mtasc/releases/latest/download/mtasc-win64.zip"

        try {
            [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
            Invoke-WebRequest -Uri $DownloadUrl -OutFile $ZipPath -UseBasicParsing
            Expand-Archive -Path $ZipPath -DestinationPath $ToolsDir -Force
            Remove-Item $ZipPath -Force -ErrorAction SilentlyContinue

            $found = Get-ChildItem -Path $ToolsDir -Filter "mtasc.exe" -Recurse
            if ($found) {
                $MTASC = $found[0].FullName
                Write-Host "MTASC downloaded and ready at $MTASC" -ForegroundColor Green
            }
        } catch {
            Write-Host "Auto-download failed: $_" -ForegroundColor Yellow
        }
    }

    if (-not $MTASC -or -not (Test-Path $MTASC)) {
        Exit-WithPause 1 "Could not find or download mtasc.exe. Download it from https://github.com/markhughes/mtasc/releases and extract it into $ToolsDir"
    }

    $MtascRoot = Split-Path -Parent $MTASC

    # 2. Ensure Scaleform GameDelegate stub exists in swf\src\gfx\io\GameDelegate.as
    $GfxDir = Join-Path $SrcDir "gfx\io"
    $GameDelegateFile = Join-Path $GfxDir "GameDelegate.as"
    if (-not (Test-Path $GameDelegateFile)) {
        New-Item -ItemType Directory -Force $GfxDir | Out-Null
        $stubCode = @"
class gfx.io.GameDelegate {
    static function addCallBack(methodName:String, scope:Object, callBack:String):Void {}
    static function sendTask(taskName:String):Void {}
}
"@
        Set-Content -Path $GameDelegateFile -Value $stubCode -Encoding ASCII
        Write-Host "Created Scaleform stub: $GameDelegateFile" -ForegroundColor Gray
    }

    # 3. Patch MTASC's std/std8 TextField.as to allow Skyrim's 'noTranslate' property
    foreach ($stdFolder in @("std", "std8")) {
        $tfStub = Join-Path $MtascRoot "$stdFolder\TextField.as"
        if (Test-Path $tfStub) {
            $content = Get-Content $tfStub -Raw
            if ($content -notmatch "noTranslate") {
                $content = $content -replace "(class TextField\s*\{)", "`$1`r`n`tvar noTranslate:Boolean;"
                Set-Content -Path $tfStub -Value $content -Encoding ASCII
                Write-Host "Patched $tfStub with noTranslate" -ForegroundColor Gray
            }
        }
    }

    # 4. Copy base SWF to output and compile BookMenu.as into it
    New-Item -ItemType Directory -Force $OutDir | Out-Null
    Copy-Item $Base $Out -Force

    Write-Host "MTASC: $MTASC"
    Write-Host "Compiling $Src into $Out ..."

    $mtascOutput = & $MTASC -swf $Out -cp $SrcDir -version 8 -mx BookMenu.as 2>&1
    $code = $LASTEXITCODE
    if ($mtascOutput) { Write-Host $mtascOutput }

    $ok = ($code -eq 0) -and (Test-Path $Out) -and ((Get-FileHash $Out).Hash -ne (Get-FileHash $Base).Hash)
    if (-not $ok) {
        Exit-WithPause 1 "MTASC compilation failed (exit code $code). Check the compiler message above."
    }

    Write-Host "Successfully built $Out" -ForegroundColor Green

    # 5. Deploy to MO2 if SKYRIM_MODS_FOLDER is set
    if ($env:SKYRIM_MODS_FOLDER) {
        $Deploy = Join-Path $env:SKYRIM_MODS_FOLDER "NewMod\Interface"
        New-Item -ItemType Directory -Force $Deploy | Out-Null
        Copy-Item $Out (Join-Path $Deploy "book.swf") -Force
        Write-Host "Deployed to $Deploy\book.swf" -ForegroundColor Green
    } else {
        Write-Host "SKYRIM_MODS_FOLDER not set: copy $Out to <MO2>\mods\NewMod\Interface\book.swf yourself." -ForegroundColor Yellow
    }

    Stop-Transcript | Out-Null
    exit 0
}
catch {
    Exit-WithPause 1 "Unexpected error: $_"
}