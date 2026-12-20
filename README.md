# Dynamic Book Framework 2.0

Write in Skyrim's books, on the page itself. Full rewrite of Dynamic Book Framework 1.x
(not save-compatible). Design: `docs/Design.md`. Current milestone: `docs/Design.md` section 11.

> Status: spike works in game (C++-owned pages, typing with Enter/Esc, reflow). Next: saving per save game.

## Requirements (players)
- SKSE64, [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- One DLL for Skyrim SE 1.5.97, AE 1.6.x / 1.7.x and VR
- Optional: SKSE Menu Framework (settings page); Open Animation Replacer and Offset Movement Animation (run
  Nemesis or Pandora) for the reading and writing animations

## Blank books
Tanning rack: **Blank Journal** (1 Leather + 4 Roll of Paper) and **Blank Note** (1 Roll of Paper). Rename it on the settings
page (My books). `DynamicBookFramework.esp` (ESL-flagged, written by `tools/makeesp/make_esp.py`) holds them.

## Settings
In game: **SKSE Menu Framework** (optional) > Dynamic Book Framework > Settings / Shortcuts / My books (create a book with any look you carry, rename your books). Changes apply
at once and are saved to the ini.

`Data/SKSE/Plugins/DynamicBookFramework.ini` (created on first run)

| Key | Default | |
|---|---|---|
| `iEditKey` | `28` (Enter) | DirectInput scan code that starts typing in an open book |
| `iLoreBooks` | `0` | books that already have text: 0 editable, 1 add only (original locked), 2 read-only |
| `iBoldItalicFonts` | `-1` | bold/italic font copies: -1 auto (off with font mods), 0 never, 1 always |
| `bHardcore` | `false` | permanent ink: no delete/cut/undo, writing only at the end of the book |
| `bInkAndQuill` | `false` | writing needs an Inkwell and a Quill in the inventory (not used up) |
| `[Shortcuts] sBold` ... | `Ctrl+B` ... | every editing shortcut, `Ctrl(+Shift/Alt)+letter` |
| `bDebug` | `false` | extra logging |

## Building
```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1   # first time: git init, CommonLib submodule, build, Ghidra + GhidraMCP
build.cmd                                                    # afterwards: plugin + SwfSplice + unit tests
build-swf.cmd                                                # after editing swf\src\BookMenu.as (MTASC + SwfSplice)
```
Set `SKYRIM_MODS_FOLDER` (MO2 `mods` folder) or `SKYRIM_FOLDER` to have builds copied automatically.

## Shared CommonLib
CommonLibSSE-NG is not inside this repo. Every mod uses the same copy next to the repos:
```
Repos/
├── Shared/CommonLibSSE-NG/                   source + CMake scripts (v20.0.0)
├── Shared/CommonLibSSE-NG-prebuilt/v20.0.0/        official bundle (headers; its lib needs MSVC 19.52+)
├── Shared/CommonLibSSE-NG-prebuilt/v20.0.0-local/  our own bundle, built with our MSVC (Release links this)
└── DynamicBookFramework/                   this repo
```
Release builds never compile CommonLib once `v20.0.0-local` exists. It is made once by
`scripts\make-commonlib-bundle.ps1` from a finished Release build (setup.ps1 runs it automatically).
Debug builds compile CommonLib once per project.
Use a different location with the `COMMONLIB_SSE_FOLDER` environment variable.

## Layout
```
├── src/core/               book model, pagination, text conversion (pure C++, unit tested)
├── src/engine/             Skyrim side: Book Menu hook, book.swf bridge, input, (cosave)
├── src/api/, src/features/ public API for other mods / optional behaviour
├── swf/                    BookMenu.as + vanilla base book.swf + build-swf.ps1
├── tools/swfsplice/        SwfSplice.exe: puts our compiled class into vanilla book.swf
├── tests/                  unit tests for src/core
├── tools/addrlib.py        Address Library lookups (ID <-> address)
├── tools/ghidra/           Ghidra labelling script + CommonLib ID/name table
└── scripts/setup.ps1       dev environment + GhidraMCP setup
```

## License

Dynamic Book Framework
Copyright (C) 2026 DEFAU7LT

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <https://www.gnu.org/licenses/>.

The full text is in [LICENSE](LICENSE).

Built with [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG) (GPL-3.0-or-later with its Modding
Exception and GPL-3.0 Linking Exception). `external/SKSEMenuFramework/SKSEMenuFramework.h` is LGPL-2.1
(its own LICENSE is beside it).
