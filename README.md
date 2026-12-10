# NewMod

SKSE plugin for Skyrim. *(Description TBD.)*

> Status: clean template — builds, loads, logs, and shows a notification on the hotkey.

## Requirements (players)
- SKSE64, [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- One DLL for Skyrim SE 1.5.97, AE 1.6.x / 1.7.x and VR

## Settings
`Data/SKSE/Plugins/NewMod.ini` (created on first run)

| Key | Default | |
|---|---|---|
| `iHotkey` | `34` (G) | DirectInput scan code |
| `bDebug` | `false` | extra logging |

## Building
```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1   # first time: git init, CommonLib submodule, build, Ghidra + GhidraMCP
build.cmd                                                    # afterwards (or: cmake --preset release; cmake --build --preset release)
```
Set `SKYRIM_MODS_FOLDER` (MO2 `mods` folder) or `SKYRIM_FOLDER` to have builds copied automatically.

## Shared CommonLib
CommonLibSSE-NG is not inside this repo. Every mod uses the same copy next to the repos:
```
Repos/
├── Shared/CommonLibSSE-NG/                   source + CMake scripts (v20.0.0)
├── Shared/CommonLibSSE-NG-prebuilt/v20.0.0/        official bundle (headers; its lib needs MSVC 19.52+)
├── Shared/CommonLibSSE-NG-prebuilt/v20.0.0-local/  our own bundle, built with our MSVC (Release links this)
└── NewMod/                                   this repo
```
Release builds never compile CommonLib once `v20.0.0-local` exists. It is made once by
`scripts\make-commonlib-bundle.ps1` from a finished Release build (setup.ps1 runs it automatically).
Debug builds compile CommonLib once per project.
Use a different location with the `COMMONLIB_SSE_FOLDER` environment variable.

## Layout
```
├── include/, src/          plugin sources (Main.cpp entry point, InputHandler, Settings)
├── tools/addrlib.py        Address Library lookups (ID <-> address)
├── tools/ghidra/           Ghidra labelling script + CommonLib ID/name table
├── scripts/setup.ps1       dev environment + GhidraMCP setup
└── CLAUDE.md               conventions + RE workflow for Claude
```

## License
[MIT](LICENSE). CommonLibSSE-NG is GPL-3.0-or-later with the exceptions in its `EXCEPTIONS.md`.
