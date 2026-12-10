<#
.SYNOPSIS
    One-shot setup for SKSE plugin development + Ghidra/GhidraMCP reverse engineering.

.DESCRIPTION
    Run from the repo root in a normal PowerShell window:
        powershell -ExecutionPolicy Bypass -File scripts\setup.ps1

    Safe to re-run: every step checks what is already there.
    Steps (skip any with the switches below):
      1. Tools via winget: Git, CMake, Ninja, VS 2022 Build Tools (C++), Temurin JDK 21, uv
      2. vcpkg (cloned to <ToolsDir>\vcpkg, VCPKG_ROOT set for your user)
    Big installs go to -ToolsDir (default D:\skyrim modding\Tools) to keep C: free.
      3. Shared CommonLibSSE-NG (Repos\Shared) and a Release build of the plugin
      4. Ghidra 12.1.4 + GhidraMCP 2.0 extension + the Skyrim Address Library script
      5. Registers the "ghidra" MCP server with the Claude desktop app (and writes .mcp.json for Claude Code)
#>
[CmdletBinding()]
param(
    [switch]$SkipTools,
    [switch]$SkipBuild,
    [switch]$SkipGhidra,
    [switch]$SkipClaudeConfig,
    [string]$ToolsDir = "D:\skyrim modding\Tools",
    [string]$GhidraVersion = "12.1.4",
    [string]$GhidraMcpTag = "2.0",
    [int]$GhidraMcpPort = 8080,
    [string]$CommonLibTag = "v20.0.0"
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"   # makes Invoke-WebRequest much faster on PS 5.1
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$RepoRoot = Split-Path -Parent $PSScriptRoot

# Everything printed below is also saved to setup.log in the repo (overwritten each run).
try { Stop-Transcript | Out-Null } catch {}
Start-Transcript -Path (Join-Path $RepoRoot "setup.log") -Force | Out-Null
trap { Write-Host "ERROR: $_" -ForegroundColor Red; try { Stop-Transcript | Out-Null } catch {}; break }

function Step($msg) { Write-Host "`n==> $msg" -ForegroundColor Cyan }
function Ok($msg)   { Write-Host "    $msg" -ForegroundColor Green }
function Warn($msg) { Write-Host "    $msg" -ForegroundColor Yellow }

function Refresh-Path {
    $env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" +
                [Environment]::GetEnvironmentVariable("Path", "User")
}

function Ensure-Winget($id, $exe, $extraArgs = @(), $location = $null) {
    if ($exe -and (Get-Command $exe -ErrorAction SilentlyContinue)) { Ok "$id already installed"; return }
    $listed = winget list --id $id -e --accept-source-agreements 2>$null | Select-String $id
    if ($listed) { Ok "$id already installed"; return }
    Write-Host "    installing $id ..."
    New-Item -ItemType Directory -Force -Path $ToolsDir | Out-Null
    if ($location) { $extraArgs = @("--location", $location) + $extraArgs }
    winget install --id $id -e --accept-package-agreements --accept-source-agreements --silent @extraArgs | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Installing $id failed (exit code $LASTEXITCODE). If it says the disk is full, free space on C: and re-run." }
    Refresh-Path
}

function Write-JsonNoBom($obj, $path) {
    # Claude's config reader does not accept a UTF-8 BOM, which Set-Content -Encoding UTF8 adds on PS 5.1.
    $json = $obj | ConvertTo-Json -Depth 10
    [IO.File]::WriteAllText($path, $json, (New-Object Text.UTF8Encoding($false)))
}

function Get-VsPath {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $null }
    & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}

function Get-GitHubRelease($repo, $tag) {
    $url = if ($tag) { "https://api.github.com/repos/$repo/releases/tags/$tag" } else { "https://api.github.com/repos/$repo/releases/latest" }
    Invoke-RestMethod -Uri $url -Headers @{ "User-Agent" = "skse-setup" }
}

# ---------------------------------------------------------------- 1. tools
if (-not $SkipTools) {
    Step "Installing build tools (winget)"
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        throw "winget not found. Install 'App Installer' from the Microsoft Store, then re-run."
    }
    $cFree = [math]::Round((Get-PSDrive C).Free / 1GB, 1)
    if ($cFree -lt 5) {
        throw "Only $cFree GB free on C:. The Windows SDK must go on C: - free at least 5 GB there (uninstall a game, empty the Recycle Bin, run Disk Cleanup) and re-run."
    }
    Ok "$cFree GB free on C:"
    Ensure-Winget "Git.Git" "git" @() (Join-Path $ToolsDir "Git")
    Ensure-Winget "Kitware.CMake" "cmake"
    Ensure-Winget "Ninja-build.Ninja" "ninja"
    try { Ensure-Winget "astral-sh.uv" "uvx" } catch { Warn $_.Exception.Message }
    if (-not (Get-Command uvx -ErrorAction SilentlyContinue) -and -not (Test-Path "$env:USERPROFILE\.local\bin\uvx.exe")) {
        # winget's portable-package database sometimes breaks; use uv's own installer instead.
        Write-Host "    winget could not install uv - using the official installer ..."
        Invoke-RestMethod https://astral.sh/uv/install.ps1 | Invoke-Expression
    }
    if (Test-Path "$env:USERPROFILE\.local\bin") { $env:Path += ";$env:USERPROFILE\.local\bin" }
    Ensure-Winget "EclipseAdoptium.Temurin.21.JDK" $null @() (Join-Path $ToolsDir "JDK21")
    if (Get-VsPath) {
        Ok "Visual Studio with MSVC C++ tools found at $(Get-VsPath)"
    } else {
        # Minimal C++ toolset only (no full workload), installed on the tools drive.
        # The Windows SDK always goes to C:\Program Files (x86)\Windows Kits (~2.5 GB) - that part can't move.
        $vsDir = Join-Path $ToolsDir "VS2022BuildTools"
        $vsCache = Join-Path $ToolsDir "VSPackageCache"
        $vsShared = Join-Path $ToolsDir "VSShared"
        $components = "--add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.22621"
        $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
        $existing = if (Test-Path $vswhere) { & $vswhere -all -products * -property installationPath | Select-Object -First 1 }
        if ($existing -and -not $existing.StartsWith((Split-Path $ToolsDir -Qualifier))) {
            throw ("A half-installed Visual Studio Build Tools is at $existing (wrong drive). " +
                "Open Visual Studio Installer, click More > Uninstall on it, then re-run this script so it installs to $ToolsDir.")
        }
        if ($existing) {
            # A (partial) Build Tools install already exists (e.g. a previous run ran out of space): add the C++ parts to it.
            Write-Host "    adding C++ tools to existing install at $existing ..."
            $setup = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\setup.exe"
            Start-Process $setup -Wait -ArgumentList ("modify --installPath `"$existing`" $components --passive --norestart")
        } else {
            Write-Host "    installing Visual Studio 2022 Build Tools to $vsDir (several GB, takes a while) ..."
            # Run the bootstrapper directly: winget's --override mangles paths that contain spaces.
            $boot = Join-Path $env:TEMP "vs_BuildTools.exe"
            Invoke-WebRequest "https://aka.ms/vs/17/release/vs_BuildTools.exe" -OutFile $boot
            $vsArgs = "--wait --passive --norestart --installPath `"$vsDir`" --path cache=`"$vsCache`" --path shared=`"$vsShared`" $components"
            $p = Start-Process $boot -ArgumentList $vsArgs -Wait -PassThru
            Write-Host "    Visual Studio installer exit code: $($p.ExitCode)"
            Remove-Item $boot -ErrorAction SilentlyContinue
        }
        if (-not (Get-VsPath)) {
            throw "Visual Studio Build Tools did not install (see the exit code above; 3010 = reboot needed, then re-run). If it mentions disk space, free some on C: and re-run."
        }
    }
}

# ---------------------------------------------------------------- 2. vcpkg
if (-not $SkipBuild) {
    Step "vcpkg"
    $vcpkg = $env:VCPKG_ROOT
    if (-not $vcpkg) { $vcpkg = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User") }
    $toolsDrive = Split-Path $ToolsDir -Qualifier
    if ($vcpkg -and -not $vcpkg.StartsWith($toolsDrive)) {
        Warn "Ignoring vcpkg at $vcpkg (not on $toolsDrive) - you can delete that folder."
        $vcpkg = $null
    }
    if (-not $vcpkg -or -not (Test-Path "$vcpkg\vcpkg.exe")) {
        $vcpkg = Join-Path $ToolsDir "vcpkg"
        New-Item -ItemType Directory -Force -Path $ToolsDir | Out-Null
        if (-not (Test-Path $vcpkg)) { git clone https://github.com/microsoft/vcpkg.git $vcpkg }
        & "$vcpkg\bootstrap-vcpkg.bat" -disableMetrics
        [Environment]::SetEnvironmentVariable("VCPKG_ROOT", $vcpkg, "User")
    } else {
        git -C $vcpkg pull --quiet
    }
    $env:VCPKG_ROOT = $vcpkg
    # vcpkg's binary cache defaults to %LOCALAPPDATA% on C: - keep it next to vcpkg.
    $cache = Join-Path $ToolsDir "vcpkg-cache"
    New-Item -ItemType Directory -Force -Path $cache | Out-Null
    [Environment]::SetEnvironmentVariable("VCPKG_DEFAULT_BINARY_CACHE", $cache, "User")
    $env:VCPKG_DEFAULT_BINARY_CACHE = $cache
    Ok "VCPKG_ROOT = $vcpkg"

    # Skyrim install (for SKYRIM_FOLDER auto-deploy) - optional
    if (-not [Environment]::GetEnvironmentVariable("SKYRIM_FOLDER", "User") -and
        -not [Environment]::GetEnvironmentVariable("SKYRIM_MODS_FOLDER", "User")) {
        $reg = Get-ItemProperty "HKLM:\SOFTWARE\WOW6432Node\Bethesda Softworks\Skyrim Special Edition" -ErrorAction SilentlyContinue
        if ($reg -and $reg."Installed Path") {
            $sky = $reg."Installed Path".TrimEnd("\")
            Warn "Skyrim found at $sky. To auto-copy builds, set ONE of these (user env vars):"
            Warn "  SKYRIM_MODS_FOLDER = <MO2>\mods        (recommended with Mod Organizer 2)"
            Warn "  SKYRIM_FOLDER      = $sky"
        }
    }

    # ------------------------------------------------------------ 3. shared CommonLib + build
    Step "Shared CommonLib + Release build"
    Push-Location $RepoRoot
    # CommonLibSSE-NG is shared by every mod in Repos\Shared (source + prebuilt bundle), see README.
    $shared = Join-Path (Split-Path -Parent $RepoRoot) "Shared"
    $commonLib = Join-Path $shared "CommonLibSSE-NG"
    $prebuilt = Join-Path $shared "CommonLibSSE-NG-prebuilt\$CommonLibTag"
    if (-not (Test-Path (Join-Path $commonLib "CMakeLists.txt"))) {
        Write-Host "    cloning CommonLibSSE-NG $CommonLibTag into $commonLib (one time) ..."
        git clone --recursive --depth 1 --branch $CommonLibTag https://github.com/alandtse/CommonLibSSE-NG.git $commonLib
        if ($LASTEXITCODE -ne 0) { Pop-Location; throw "CommonLibSSE-NG clone failed." }
    }
    if (-not (Test-Path (Join-Path $prebuilt "lib\CommonLibSSE.lib"))) {
        Warn "Official prebuilt CommonLib not found at $prebuilt (needed once for headers by make-commonlib-bundle.ps1)."
        Warn "Unzip commonlibsse-ng-prebuilt-$CommonLibTag-all-msvc-cmake.zip from the CommonLibSSE-NG release page there."
    }
    $vs = Get-VsPath
    if (-not $vs) { throw "MSVC not found. Finish the VS Build Tools install (C++ workload) and re-run." }
    Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64" | Out-Null
    cmake --preset release | Out-Host
    if ($LASTEXITCODE -ne 0) { Pop-Location; throw "CMake configure failed (see output above)." }
    cmake --build --preset release | Out-Host
    if ($LASTEXITCODE -ne 0) { Pop-Location; throw "Build failed (see output above)." }
    $dll = Get-ChildItem "build\release" -Filter *.dll | Select-Object -First 1
    Ok "Built $($dll.FullName)"
    if (-not (Test-Path (Join-Path $shared "CommonLibSSE-NG-prebuilt\$CommonLibTag-local\lib\CommonLibSSE.lib"))) {
        & (Join-Path $PSScriptRoot "make-commonlib-bundle.ps1") -Tag $CommonLibTag
    }
    Pop-Location
}

# ---------------------------------------------------------------- 4. Ghidra + GhidraMCP
$GhidraHome = Join-Path $ToolsDir "ghidra_${GhidraVersion}_PUBLIC"
if (-not $SkipGhidra) {
    Step "Ghidra $GhidraVersion"
    New-Item -ItemType Directory -Force -Path $ToolsDir | Out-Null
    if (Test-Path "$GhidraHome\ghidraRun.bat") {
        Ok "already at $GhidraHome"
    } else {
        $rel = Get-GitHubRelease "NationalSecurityAgency/ghidra" "Ghidra_${GhidraVersion}_build"
        $asset = $rel.assets | Where-Object { $_.name -like "ghidra_${GhidraVersion}_PUBLIC_*.zip" } | Select-Object -First 1
        $zip = Join-Path $env:TEMP $asset.name
        Write-Host "    downloading $($asset.name) ($([math]::Round($asset.size/1MB)) MB) ..."
        Invoke-WebRequest $asset.browser_download_url -OutFile $zip
        Expand-Archive $zip -DestinationPath $ToolsDir -Force
        Remove-Item $zip
        Ok "installed to $GhidraHome"
    }

    Step "GhidraMCP $GhidraMcpTag extension"
    $extDir = "$env:APPDATA\ghidra\ghidra_${GhidraVersion}_PUBLIC\Extensions"
    if (Test-Path "$extDir\GhidraMCP") {
        Ok "already installed in $extDir"
    } else {
        New-Item -ItemType Directory -Force -Path $extDir | Out-Null
        $rel = Get-GitHubRelease "LaurieWired/GhidraMCP" $GhidraMcpTag
        $asset = $rel.assets | Where-Object { $_.name -like "*${GhidraVersion}*GhidraMCP*.zip" } | Select-Object -First 1
        if (-not $asset) { $asset = $rel.assets | Where-Object { $_.name -like "*GhidraMCP*.zip" } | Select-Object -First 1 }
        $zip = Join-Path $env:TEMP $asset.name
        Invoke-WebRequest $asset.browser_download_url -OutFile $zip
        # A release may wrap the extension zip inside another zip - unwrap if so.
        $tmp = Join-Path $env:TEMP "ghidramcp_unpack"
        Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
        Expand-Archive $zip -DestinationPath $tmp -Force
        $inner = Get-ChildItem $tmp -Recurse -Filter "*GhidraMCP*.zip" | Select-Object -First 1
        if ($inner) { Expand-Archive $inner.FullName -DestinationPath $extDir -Force }
        else { Copy-Item (Get-ChildItem $tmp -Directory | Select-Object -First 1).FullName $extDir -Recurse -Force }
        Remove-Item $zip, $tmp -Recurse -Force
        Ok "installed to $extDir"
    }

    Step "Skyrim Address Library Ghidra script"
    $scripts = "$env:USERPROFILE\ghidra_scripts"
    New-Item -ItemType Directory -Force -Path $scripts | Out-Null
    Copy-Item "$RepoRoot\tools\ghidra\SkyrimAddressLibrary.java", "$RepoRoot\tools\ghidra\commonlib_ids.csv" $scripts -Force
    Ok "copied to $scripts (shows up in Script Manager under 'Skyrim')"
}

# ---------------------------------------------------------------- 5. Claude MCP config
if (-not $SkipClaudeConfig) {
    Step "Registering GhidraMCP with Claude"
    Refresh-Path
    $uvx = (Get-Command uvx -ErrorAction SilentlyContinue).Source
    if (-not $uvx) { $uvx = "uvx"; Warn "uvx not on PATH yet - using 'uvx'; restart Claude after installing uv." }
    $server = [ordered]@{
        command = $uvx
        args    = @("--from", "git+https://github.com/LaurieWired/GhidraMCP@$GhidraMcpTag", "ghidra-mcp",
                    "--ghidra-server", "http://127.0.0.1:$GhidraMcpPort/")
    }

    # Claude desktop app (regular installer and Microsoft Store builds)
    $candidates = @("$env:APPDATA\Claude") +
        (Get-ChildItem "$env:LOCALAPPDATA\Packages" -Directory -Filter "Claude_*" -ErrorAction SilentlyContinue |
            ForEach-Object { "$($_.FullName)\LocalCache\Roaming\Claude" })
    $written = $false
    foreach ($dir in $candidates) {
        if (-not (Test-Path $dir)) { continue }
        $cfgPath = "$dir\claude_desktop_config.json"
        $cfg = if (Test-Path $cfgPath) { Get-Content $cfgPath -Raw | ConvertFrom-Json } else { [pscustomobject]@{} }
        if (Test-Path $cfgPath) { Copy-Item $cfgPath "$cfgPath.bak" -Force }
        if (-not $cfg.PSObject.Properties["mcpServers"]) {
            $cfg | Add-Member -NotePropertyName mcpServers -NotePropertyValue ([pscustomobject]@{})
        }
        $cfg.mcpServers | Add-Member -Force -NotePropertyName ghidra -NotePropertyValue ([pscustomobject]$server)
        Write-JsonNoBom $cfg $cfgPath
        Ok "updated $cfgPath (backup: .bak)"
        $written = $true
    }
    if (-not $written) { Warn "Claude desktop config folder not found - install/open the Claude app once, then re-run with -SkipTools -SkipBuild -SkipGhidra." }

    # Claude Code (project scope)
    $mcp = [ordered]@{ mcpServers = [ordered]@{ ghidra = $server } }
    Write-JsonNoBom $mcp "$RepoRoot\.mcp.json"
    Ok "wrote $RepoRoot\.mcp.json for Claude Code"
}

Step "Done"
Write-Host @"
Next:
  1. Start Ghidra:   $GhidraHome\ghidraRun.bat
  2. New project -> import <Skyrim>\SkyrimSE.exe -> analyze (takes a while; save when done).
  3. In the CodeBrowser: File > Configure > Developer > tick GhidraMCPPlugin (once).
  4. Script Manager > Skyrim > SkyrimAddressLibrary.java -> pick Data\SKSE\Plugins\versionlib-*.bin
  5. Fully quit and reopen the Claude desktop app so it loads the 'ghidra' MCP server.
     Keep Ghidra open with SkyrimSE.exe whenever you want Claude to do RE.
"@
try { Stop-Transcript | Out-Null } catch {}
