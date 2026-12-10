# How vanilla Skyrim books work (reverse-engineered)

Source: SkyrimSE.exe **AE** (recent build with the `+0x98` page rect) in Ghidra, plus the vanilla
ActionScript (`Repos\Shared\vanilla-ui`, from the SkyUI team's decompile of the original game).

Tags: **[AE ✓]** checked in Ghidra on AE · **[SE ?]** SE ID/offset not verified (needs an SE exe) ·
**[assumed]** inferred, to confirm in game.

## 1. The big picture

```
open a book ─┬─ from the world:     TESObjectBOOK::Activate (AE 17840)            [AE ✓]
             └─ from inventory/container: UseBookItem (AE 51149)                  [AE ✓]
                   │  text = the book's DESC (TESDescription at form+0xA8)
                   │  spell tomes (book flag 0x04) never open the menu: Read() directly
                   ▼
BookMenu::OpenMenu_Impl (AE 51053, SE 50122)   stores text/book/ref/pose in statics,
                                               calls TESObjectBOOK::Read, queues "Book Menu"
BookMenu::ctor (AE 51047)                       loads TWO movies:
        uiMovie (+0x10) = bookmenu.swf  -> 2D bottom bar (Turn Pages / Take)
        book    (+0x68) = book.swf      -> page content, never drawn on screen directly
ProcessMessage(kUpdate), first frames:
        LoadBookModel (AE 51058)   Book01.nif, or the book's Inventory Art model if set
        InitializeBook (AE 51057, SE 50126)
            - finds 3D nodes "Base Page1".."Base Page4", binds their material to render
              targets 0x69..0x6C   (fewer than 4 found => note mode, see §5)
            - crops book.swf's viewport to the UVs of the "PageText" mesh
            - SendBookText (AE 51054): alias/token substitution (ExtraTextDisplayData),
              PreloadImagesFromText, Invoke("SetBookText", text, isNote)
            - Invoke("ShowTakeButton", canTake, isSteal) on bookmenu.swf
        then plays the model's "Open" animation
every frame:
        AdvanceMovie (vtable[5])   book->Advance()
        PreDisplay   (vtable[7])   for i in 0..numRenderTargets-1:
                                     book.ShowPageAtOffset(i); render book.swf into RT 0x69+i
        PostDisplay  (vtable[6])   draw bookmenu.swf on screen
close (kHide): Invoke("PrepForClose"), play "Close" animation
```

**The 3D book shows 4 textures; each is a full render of book.swf with one page clip visible.**
Texture `i` always shows page `iPageSetIndex + i` (a sliding window kept by the AS). **[AE ✓]**
Which of `Base Page1..4` is the left page, right page, or a flipping page is decided by the book
model's animation, not by code. **[assumed: check Book01.nif]**

## 2. What book.swf must provide (the engine ↔ Flash contract)

From the vanilla `BookMenu.as` and the engine calls. **[AE ✓]**

| Direction | Call | Notes |
|---|---|---|
| engine → swf | `SetBookText(text, isNote)` (GameDelegate callback) | once, on open |
| engine → swf | `BookMenu.BookMenuInstance.ShowPageAtOffset(i)` | up to 4× per frame, before each render |
| engine → swf | `BookMenu.BookMenuInstance.TurnPage(delta)` → **Boolean** | delta = ±2 for books, ±1 for notes; `true` = engine plays the flip |
| engine → swf | `BookMenu.BookMenuInstance.PrepForClose()` | on close |
| engine → bookmenu.swf | `ShowTakeButton(show, steal)` | bottom bar |

Anything that implements these can replace vanilla `book.swf`. Everything else (pagination,
page clips, edit mode) is up to us.

## 3. Page turns **[AE ✓]**
- Input → `TurnPage(±2)` on book.swf. Blocked while the model's graph variable
  **`bPageFlipping`** is true.
- If `TurnPage` returns true, the engine sends graph event **`PageForward`** / **`PageBack`**.
- The engine **does not track when a flip ends**; its animation-event handler
  (`ProcessEvent_AnimGraph`, AE 51059) only plays the sound named by each event. To know when a
  flip finished, read `bPageFlipping` ourselves.
- Vanilla AS updates the page window immediately in `TurnPage`; the 4 textures keep rendering
  during the flip, which is how the old and new pages both appear.

## 4. Input **[AE ✓]**
`BookMenu::ProcessMessage` (vtable[4], AE 51049):
- kUserEvent: next/prev page (several user events), Accept = take book, Cancel = close.
- kScaleformEvent: **only** KeyDown on arrow keys (VK 0x25–0x28) → TurnPage. Up/Down only for notes.
- everything else → `IMenu::ProcessMessage` (AE 82306), which forwards Scaleform events to
  **bookmenu.swf (uiMovie) only**. book.swf never receives input or focus.

**Template for typing: the console.** `Console::ProcessMessage` (AE 442669):
- `ControlMap::AllowTextInput(true)` on show, `(false)` on hide. It's a counter at ControlMap+0x128
  (AE 68552, SE 67252) that makes the keyboard produce character events.
- forwards GFx events to its movie with `HandleEvent` (movie vtbl +0x168):
  type **13 = Char** (char code), **5 = KeyDown**, **6 = KeyUp** (VK codes).
- Ctrl+V paste is done by hand: clipboard text turned into Char events. Ctrl+C copies.

So typing on a page = hook BookMenu::ProcessMessage, and in edit mode forward
Char/KeyDown/KeyUp to `book` (+0x68) instead of uiMovie, swallow arrows/page-turn events, and
call AllowTextInput on enter/exit. Mouse clicks on the 3D page are a separate problem (screen →
page UV → book.swf coordinates).

## 5. Notes vs books **[AE ✓]**
- Note mode (`isNote`, +0x95) is set when the model has **fewer than 4** `Base Page` nodes;
  `numRenderTargets` = how many were found (a note has 1).
- Notes: `TurnPage(±1)`, Up/Down arrows scroll, AS uses `NOTE_WIDTH = 400` and screen offsets.
- Custom-looking books use the book's **Inventory Art** model (form+0x120) if set, else
  `Clutter/Books/Book01/Character Assets/Book01.nif`. A custom model with 4 `Base Page` nodes
  behaves like a book.

## 6. Text and images **[AE ✓]**
- Text = the book's **DESC** field, then alias/token substitution from `ExtraTextDisplayData`
  (e.g. quest alias names in letters) before it is sent.
- `PreloadImagesFromText` (AE 51055) runs **once** on the initial text: for each
  `<img src='img://path'>` it loads a `BSScaleformExternalTexture` into BookMenu+0x50
  (PNG via `LoadPNG`, DDS via the texture loader).
- Every texture load registers in the **global** `BSScaleformImageLoader` (AddTexture AE 84469,
  SE 82382), refcounted by path. Any texture object we own works the same way, at any time.
- `BSScaleformExternalTexture::SetRenderTarget` (AE 82319) exposes a render target as `img://name`.

## 7. Function / address table

| Name (in Ghidra DB) | AE ID | SE ID |
|---|---|---|
| `BookMenu::OpenMenu_Impl` | 51053 | 50122 |
| `BookMenu::ctor` | 51047 | |
| `BookMenu::ProcessMessage` (vtable[4]) | 51049 | |
| `BookMenu::AdvanceMovie` (vtable[5]) | 51050 | |
| `BookMenu::PostDisplay` (vtable[6]) | 51051 | |
| `BookMenu::RenderPagesToTargets` = PreDisplay (vtable[7]) | 51052 | |
| `BookMenu::SendBookText` (Invoke call at +0x318) | 51054 | 50123 / +0x314 **[SE ?]** |
| `BookMenu::PreloadImagesFromText` | 51055 | |
| `BookMenu::InitializeBook` | 51057 | 50126 |
| `BookMenu::LoadBookModel` | 51058 | |
| `BookMenu::ProcessEvent_AnimGraph` | 51059 | |
| `IMenu::ProcessMessage` | 82306 | |
| `Console::ProcessMessage` (text input reference) | 442669 | |
| `ControlMap::AllowTextInput` | 68552 | 67252 |
| `BSScaleformExternalTexture::LoadPNG / SetTexture / ReleaseTexture` | 82321 / 82318 / 443440 | 80298 / 80295 / 80294 |
| `BSScaleformExternalTexture::SetRenderTarget` | 82319 | |
| `BSScaleformImageLoader::AddTexture` | 84469 | 82382 |
| `TESObjectBOOK::Activate_maybe` | 17840 | |
| `InventoryOrContainer::UseBookItem_maybe` | 51149 | |

Vtables (AE): BookMenu `0x14196FD90`, its SimpleAnimationGraphManagerHolder part `0x14196FDE0`,
its BSTEventSink<BSAnimationGraphEvent> part `0x14196FE88`. Hook vtables through CommonLib's
`RE::VTABLE_BookMenu[n]` + `write_vfunc`, which works on every runtime without IDs.

Member layout = CommonLib `RE::BookMenu::RUNTIME_DATA`: +0x50 textures, +0x68 `book` movie,
+0x70 `bookModel`, +0x78 `numRenderTargets`, +0x80 page texture, +0x88 `pageTextGeo`,
+0x92 open-anim frame counter, +0x94 closing, +0x95 isNote, +0x96 initialized, +0x98 page UV rect.

## 8. Still open
- **[SE ?]** all SE IDs/offsets not in CommonLib (needs an SE exe in Ghidra).
- **[assumed]** which `Base Page` node is which physical page (read Book01.nif).
- **[assumed]** that Char events reach BookMenu while `AllowTextInput` is on (they reach the
  console the same way; confirm with the in-game test).
- Page render target resolution (decides text sharpness).
