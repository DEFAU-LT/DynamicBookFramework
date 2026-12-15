#include "engine/BookNotes.h"

#include "Settings.h"
#include "core/Html.h"
#include "core/Utf.h"
#include "engine/BookSession.h"
#include "engine/CreatedBooks.h"
#include "engine/Flash.h"
#include "engine/NoteOverlay.h"
#include "engine/Storage.h"

#include "engine/FillSession.h"

#include <deque>
#include <unordered_set>
#include <utility>

namespace engine::BookNotes
{
    namespace
    {
        constexpr std::uint32_t kPinsVersion = 1;

        std::mutex                                               g_lock;  // g_pins (cosave thread vs main)
        std::unordered_map<RE::FormID, std::vector<RE::FormID>> g_pins;

        // One item of the list browsed on the open book.
        struct Item
        {
            enum class Kind
            {
                kEmpty,
                kNote,
                kCodex
            };
            Kind        kind{ Kind::kEmpty };
            RE::FormID  note{ 0 };  // kNote
            std::string codex;      // kCodex: its id

            bool operator==(const Item&) const = default;
        };

        struct CodexEntry
        {
            std::string id;
            Codex       codex;
            bool        relevant{ false };
        };

        // main thread
        bool                       g_open = false;
        std::atomic<bool>          g_shownForInput{ false };  // g_open, readable from the input thread
        NoteOverlay::Side          g_side = NoteOverlay::Side::kRight;
        Item                       g_current;              // the item up (or last up)
        std::vector<CodexEntry>    g_codices;              // the open book's codices (API v4), in the order set
        bool                       g_pictureOn = false;    // a codex's picture is drawn in g_slot
        std::optional<std::size_t> g_slot;                 // the spare slot holding the note's text
        std::atomic<bool>          g_writing{ false };     // the note's field is being edited (read by the input thread)
        std::atomic<bool>          g_noteUp{ false };      // a note (not a codex) is up: Enter writes on it, even on a puzzle
        RE::FormID                 g_editing = 0;          // the note item written on (0: the empty note, no item yet)
        bool                       g_itemsChanged = false;  // notes / paper given or taken while the book was open
        std::optional<core::RichText> g_draft;             // while writing: undo / redo put this in the field

        // the item just replaced, lying under the one swinging in on top of it, its text in its own slot
        struct Under
        {
            std::size_t slot;
            Item        item;
            bool        picture{ false };  // a codex's picture drawn in that slot
        };
        std::optional<Under> g_under;
        // Shift+clicks made while a note is still settling: run one by one, each once the one before has
        // landed (two swinging in at once would take the page image of the one under from it)
        std::deque<bool> g_pendingClicks;
        constexpr std::size_t kMaxPendingClicks = 3;

        constexpr RE::FormID kPaper = 0x33761;  // Skyrim.esm PaperRoll ("Roll of Paper")

        bool Debug() { return Settings::Get().debug; }

        bool HasNoCase(std::string_view a_text, std::string_view a_part)
        {
            return std::ranges::search(a_text, a_part, [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            }).begin() != a_text.end();
        }

        // a vanilla note's reading model, for the note on the page: Skyrim.esm's first book whose model is a
        // note (not a scroll or journal), as SpellScribe's codex picks its look. (The books' note flag
        // is not set on vanilla notes.)
        const RE::TESObjectBOOK* g_look = nullptr;  // the vanilla note new notes look like

        const char* NoteModel()
        {
            static std::string model = [] {
                const RE::TESObjectBOOK* pick = nullptr;
                auto*                    data = RE::TESDataHandler::GetSingleton();
                if (!data) {
                    return std::string();
                }
                for (auto* book : data->GetFormArray<RE::TESObjectBOOK>()) {
                    const auto* file = book ? book->GetFile(0) : nullptr;
                    const char* path = book ? book->GetModel() : nullptr;
                    if (!file || !HasNoCase(file->GetFilename(), "Skyrim.esm") || book->TeachesSpell() || !path || !*path) {
                        continue;
                    }
                    if (HasNoCase(path, "note") && !HasNoCase(path, "scroll") && !HasNoCase(path, "journal") &&
                        (!pick || book->GetFormID() < pick->GetFormID())) {
                        pick = book;
                    }
                }
                if (!pick) {
                    logger::error("Book notes: no note in Skyrim.esm to look like");
                    return std::string();
                }
                // its reading model (made for the book camera, with the paper and the open pose), as the codex
                const char* reading = pick->inventoryModel ? pick->inventoryModel->GetModel() : nullptr;
                if (!reading || !*reading) {
                    logger::error("Book notes: {:08X} has no reading model", pick->GetFormID());
                    return std::string();
                }
                logger::info("Book notes: notes look like {:08X} ('{}')", pick->GetFormID(), reading);
                g_look = pick;
                return std::string(reading);
            }();
            return model.empty() ? nullptr : model.c_str();
        }

        // every pinned note the player carries (a note given away leaves its book)
        std::unordered_set<RE::FormID> CarriedNotes()
        {
            std::unordered_set<RE::FormID> pinned;
            {
                std::scoped_lock lock(g_lock);
                for (const auto& [book, notes] : g_pins) {
                    pinned.insert(notes.begin(), notes.end());
                }
            }
            std::unordered_set<RE::FormID> out;
            auto*                          player = RE::PlayerCharacter::GetSingleton();
            if (!player || pinned.empty()) {
                return out;
            }
            const auto carried = player->GetInventory([&](RE::TESBoundObject& a_item) { return pinned.contains(a_item.GetFormID()); });
            for (const auto& [item, entry] : carried) {
                if (item && entry.first > 0) {
                    out.insert(item->GetFormID());
                }
            }
            return out;
        }

        // The list browsed on the open book, the relevant first: its codex (a puzzle's own), its notes,
        // the other codices, the notes on other books; the empty note last.
        std::vector<Item> Items()
        {
            const auto        book = BookSession::Get().OpenBook();
            const auto        carried = CarriedNotes();
            std::vector<Item> out;
            for (const auto& entry : g_codices) {
                if (entry.relevant) {
                    out.push_back({ Item::Kind::kCodex, 0, entry.id });
                }
            }
            for (const auto id : NotesOf(book)) {
                if (carried.contains(id)) {
                    out.push_back({ Item::Kind::kNote, id, {} });
                }
            }
            for (const auto& entry : g_codices) {
                if (!entry.relevant) {
                    out.push_back({ Item::Kind::kCodex, 0, entry.id });
                }
            }
            std::vector<std::pair<RE::FormID, std::vector<RE::FormID>>> others;
            {
                std::scoped_lock lock(g_lock);
                for (const auto& [other, notes] : g_pins) {
                    if (other != book) {
                        others.emplace_back(other, notes);
                    }
                }
            }
            std::ranges::sort(others, {}, &decltype(others)::value_type::first);  // a steady order
            for (const auto& [other, notes] : others) {
                for (const auto id : notes) {
                    if (carried.contains(id)) {
                        out.push_back({ Item::Kind::kNote, id, {} });
                    }
                }
            }
            out.push_back({});  // the empty note
            return out;
        }

        bool AtCodex() { return g_current.kind == Item::Kind::kCodex; }

        const CodexEntry* FindCodex(std::string_view a_id)
        {
            const auto it = std::ranges::find(g_codices, a_id, &CodexEntry::id);
            return it == g_codices.end() ? nullptr : &*it;
        }

        // the book a note is pinned to (0: none)
        RE::FormID BookOf(RE::FormID a_note)
        {
            std::scoped_lock lock(g_lock);
            for (const auto& [book, notes] : g_pins) {
                if (std::ranges::find(notes, a_note) != notes.end()) {
                    return book;
                }
            }
            return 0;
        }

        // A slot of the 4-page cache that the open spread does not use (BookModel's slots of the left
        // and right pages); its image is on the turning sheet only during a turn. (The page meshes do not
        // say it: after a turn the sheet's meshes are the ones on top, 'Base Page1/2' keep their images.)
        std::optional<std::size_t> SpareSlot()
        {
            auto&                    session = BookSession::Get();
            std::vector<std::size_t> used;
            for (int side = 0; side < 2; ++side) {
                if (const auto slot = session.SlotForSide(side)) {
                    used.push_back(*slot);
                }
            }
            for (std::size_t slot = 4; slot-- > 0;) {
                if (std::ranges::find(used, slot) == used.end() && !(g_under && g_under->slot == slot)) {
                    if (Debug()) {
                        logger::info("Book notes: spare slot {} (the spread uses {})", slot, used.size() == 2 ? std::format("{} and {}", used[0], used[1]) : "?");
                    }
                    return slot;
                }
            }
            return std::nullopt;
        }

        void HidePictureNow()
        {
            if (!std::exchange(g_pictureOn, false) || !g_slot) {
                return;
            }
            if (auto* movie = Flash::BookMovie()) {
                Flash::HidePicture(movie, static_cast<int>(*g_slot));
            }
        }

        void DrawCodex(const Codex& a_codex)
        {
            auto* movie = Flash::BookMovie();
            if (!g_slot || !movie) {
                return;
            }
            g_pictureOn = Flash::ShowPicture(movie, *g_slot, a_codex.image, a_codex.width, a_codex.height, a_codex.marks, a_codex.font,
                a_codex.color, false);
            if (Debug()) {
                logger::info("Book notes: codex '{}' drawn in slot {}: {}", g_current.codex, *g_slot, g_pictureOn);
            }
        }

        RE::TESBoundObject* Paper() { return RE::TESForm::LookupByID<RE::TESBoundObject>(kPaper); }

        std::int32_t Count(RE::TESBoundObject* a_item)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !a_item) {
                return 0;
            }
            const auto items = player->GetInventory([a_item](RE::TESBoundObject& a_object) { return &a_object == a_item; });
            const auto it = items.find(a_item);
            return it == items.end() ? 0 : it->second.first;
        }

        void Tell(const char* a_message) { RE::SendHUDMessage::ShowHUDMessage(a_message); }

        // a new note may be started: a Roll of Paper in the inventory (used up unless bUsePaper is off)
        bool HavePaper() { return Count(Paper()) > 0; }

        // A new note item about a_book (its text set after), pinned to it, given to the player; a roll of
        // paper used up. 0 if it could not be made.
        RE::FormID NewNote(RE::FormID a_book)
        {
            auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(a_book);
            NoteModel();  // g_look
            if (!book || !g_look) {
                return 0;
            }
            const auto  count = NotesOf(a_book).size();
            std::string title = std::format("Notes on {}", book->GetFullName());
            if (count > 0) {
                title += std::format(" part {}", count + 1);
            }
            auto* note = CreatedBooks::Create(g_look, title);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!note || !player) {
                logger::error("Book notes: the note could not be made");
                return 0;
            }
            Pin(a_book, note->GetFormID());
            player->AddObjectToContainer(note, nullptr, 1, nullptr);
            // as picking it up: "<note> added" with its sound, and an open inventory shows it
            RE::SendHUDMessage::ShowInventoryChangeMessage(note, 1, true, true);
            RE::SendUIMessage::SendInventoryUpdateMessage(player, note);
            g_itemsChanged = true;
            if (Settings::Get().notesUsePaper) {
                if (auto* paper = Paper()) {
                    const auto before = Count(paper);
                    player->RemoveItem(paper, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    const auto after = Count(paper);
                    RE::SendHUDMessage::ShowInventoryChangeMessage(paper, 1, false, false);
                    RE::SendUIMessage::SendInventoryUpdateMessage(player, paper);
                    logger::info("Book notes: a roll of paper used ({} -> {})", before, after);
                }
            } else {
                logger::info("Book notes: no roll of paper used (bUsePaper off)");
            }
            RefreshInventory();
            logger::info("Book notes: '{}' ({:08X}) made", title, note->GetFormID());
            return note->GetFormID();
        }

        void Refresh()
        {
            if (auto* movie = Flash::BookMovie()) {
                Flash::RefreshSlots(movie);
            }
        }

        // the text a slot shows for an item (not while writing)
        std::u16string ItemText(const Item& a_item)
        {
            if (a_item.kind == Item::Kind::kCodex) {
                return std::u16string();  // the codex's picture covers it
            }
            if (a_item.note) {
                const auto doc = Storage::Find(a_item.note).value_or(core::RichText{});
                return core::ExportHtml(doc, 0, doc.Size(), BookSession::Get().PageExportOptions());
            }
            return core::ToUtf16("<p align='center'><font color='#8a7a66'><i>An empty note</i></font></p>");
        }

        // the item that lay under the new one is covered: its slot is free again
        void OnUnderGone()
        {
            const auto under = std::exchange(g_under, std::nullopt);
            if (!under) {
                return;
            }
            if (under->picture) {
                if (auto* movie = Flash::BookMovie()) {
                    Flash::HidePicture(movie, static_cast<int>(under->slot));
                }
            }
            Refresh();
        }

        // main thread: shows g_current on g_side (a_onTop: laid over the item there, which stays under
        // it, showing its own text, until it has landed)
        void ShowCurrent(bool a_onTop = false)
        {
            NoteOverlay::SetOnUnderGone(OnUnderGone);
            const auto* codex = AtCodex() ? FindCodex(g_current.codex) : nullptr;
            if (AtCodex() && !codex) {
                g_current = {};  // taken back meanwhile: the empty note
            }
            const auto  book = BookSession::Get().OpenBook();
            const char* model = codex ? codex->codex.model.c_str() : NoteModel();
            const auto  slot = SpareSlot();
            if (!book || !model || !slot) {
                logger::warn("Book notes: cannot show a note here ({})", !model ? "no vanilla note model" : !slot ? "no spare page image" : "no book");
                g_open = false;
                return;
            }
            if (g_slot && *g_slot != *slot) {
                HidePictureNow();
                g_slot.reset();
                Refresh();  // the old slot back to its page
            }
            if (!codex) {
                HidePictureNow();  // a note in a codex's place
            }
            g_slot = slot;
            Refresh();
            if (codex) {
                DrawCodex(codex->codex);
            }
            const int  paper = 0x69 + static_cast<int>(*slot);
            const bool shown = a_onTop ? NoteOverlay::ShowOnTop(model, g_side, paper) : NoteOverlay::Show(model, g_side, paper, true);
            if (!shown && a_onTop && g_under) {
                // the new one could not be made: the one there stays up, as it was
                HidePictureNow();
                g_slot = g_under->slot;
                g_current = g_under->item;
                g_pictureOn = g_under->picture;
                g_under.reset();
                Refresh();
                return;
            }
            if (!shown) {
                HidePictureNow();
                g_slot.reset();
                Refresh();
                g_open = false;
                g_shownForInput = false;
                return;
            }
            g_open = true;
            g_shownForInput = true;
            g_noteUp = !codex;
            if (Debug()) {
                const auto what = codex ? std::format("codex '{}'", g_current.codex) :
                                  g_current.note ? std::format("note {:08X}", g_current.note) :
                                                   std::string("the empty note");
                logger::info("Book notes: {} on the {} page", what, g_side == NoteOverlay::Side::kLeft ? "left" : "right");
            }
        }

        void OnClick(bool a_right)
        {
            if (NoteOverlay::IsSettling() || !g_pendingClicks.empty()) {
                if (g_pendingClicks.size() < kMaxPendingClicks) {
                    g_pendingClicks.push_back(a_right);  // after the one coming has landed (Tick)
                }
                return;
            }
            auto& session = BookSession::Get();
            if (!session.IsOpen() || !session.OpenBook() || session.IsNoteOpen()) {
                return;  // a note read on its own has no second page to lay one on
            }
            if (g_open && (!NoteOverlay::IsShown() || NoteOverlay::CoversRightPageImage())) {
                g_open = false;  // sent away meanwhile (another mod's page note, the book closing)
            }
            if (g_writing) {
                session.StopWriting();  // what was written is kept; then the next / previous item
            }
            const auto items = Items();
            if (!g_open) {
                g_side = a_right ? NoteOverlay::Side::kRight : NoteOverlay::Side::kLeft;
                g_current = items.front();
                ShowCurrent();
                return;
            }
            const auto        at = std::ranges::find(items, g_current);
            const std::size_t n = items.size();
            const std::size_t i = at == items.end() ? 0 : static_cast<std::size_t>(at - items.begin());
            const auto        next = items[a_right ? (i + 1) % n : (i + n - 1) % n];  // round the list
            if (next == g_current || !g_slot || !NoteOverlay::IsShown()) {
                g_current = next;
                ShowCurrent();
                return;
            }
            // the next one laid on top of this one, which stays (with its text) until it is covered
            NoteOverlay::DropUnder();  // a third one: the bottom one goes (OnUnderGone frees its slot)
            g_under = Under{ *g_slot, g_current, g_pictureOn };
            g_pictureOn = false;
            g_slot.reset();
            g_current = next;
            ShowCurrent(true);
        }
    }

    void Click(bool a_right)
    {
        SKSE::GetTaskInterface()->AddUITask([a_right] { OnClick(a_right); });
    }

    void Tick()
    {
        if (g_pendingClicks.empty() || NoteOverlay::IsSettling()) {
            return;
        }
        if (!BookSession::Get().IsOpen()) {
            g_pendingClicks.clear();
            return;
        }
        const bool right = g_pendingClicks.front();
        g_pendingClicks.pop_front();
        if (g_pendingClicks.empty()) {
            OnClick(right);
        } else {
            std::deque<bool> rest;
            rest.swap(g_pendingClicks);  // OnClick runs it now (the queue would hold it back)
            OnClick(right);
            g_pendingClicks = std::move(rest);
        }
    }

    bool IsOpen() { return g_open && NoteOverlay::IsShown(); }

    bool IsUpForInput() { return g_shownForInput.load(); }

    void CloseSoon()
    {
        g_shownForInput = false;
        SKSE::GetTaskInterface()->AddUITask([] { Close(); });
    }

    void Close()
    {
        g_pendingClicks.clear();
        g_shownForInput = false;
        if (g_writing) {
            BookSession::Get().StopWriting();  // keeps what was written (calls StopWriting below)
        }
        if (!g_open) {
            return;
        }
        g_open = false;
        if (g_pictureOn && g_slot) {
            NoteOverlay::HidePictureWhenGone(static_cast<int>(*g_slot));  // a codex keeps its drawing while it leaves
        }
        NoteOverlay::Hide();
        // the slot keeps the note's text while it swings away; the next page turn or refresh frees it
    }

    void OnPageTurn()
    {
        g_pendingClicks.clear();
        g_shownForInput = false;
        if (g_open) {
            g_open = false;
            NoteOverlay::Hide();
        }
        HidePictureNow();
        if (g_under) {
            OnUnderGone();
        }
        g_slot.reset();  // the turn needs the slot (book.swf refreshes the slots after this)
    }

    void RefreshInventory()
    {
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!ui || !player) {
            return;
        }
        const auto menu = ui->GetMenu<RE::InventoryMenu>();
        if (auto* list = menu ? menu->GetRuntimeData().itemList : nullptr) {
            list->Update(player);  // rebuilt from the inventory: new notes in, used paper out
            if (Debug()) {
                logger::info("Book notes: the inventory list was refreshed");
            }
        }
    }

    void OnBookClosing()
    {
        // The note keeps its text (or drawing) while it swings away with the closing book; the book's
        // page that has the same image shows paper meanwhile (BookMenuHook: PagesUnderNotes).
        if (g_writing) {
            BookSession::Get().StopWriting();  // what was written is kept
        }
        if (std::exchange(g_itemsChanged, false)) {
            SKSE::GetTaskInterface()->AddUITask([] { RefreshInventory(); });  // again once the book is gone
        }
    }

    void OnBookClose()
    {
        g_pendingClicks.clear();
        g_writing = false;
        g_editing = 0;
        g_open = false;
        g_shownForInput = false;
        g_slot.reset();
        g_current = {};
        g_codices.clear();
        g_pictureOn = false;  // the pictures went with the book
        g_under.reset();
        g_draft.reset();
    }

    bool SetCodex(std::string_view a_id, Codex a_codex, bool a_relevant)
    {
        if (a_id.empty() || !BookSession::Get().IsOpen()) {
            return false;  // forgotten when the book closes: set on kBookOpened
        }
        auto it = std::ranges::find(g_codices, a_id, &CodexEntry::id);
        if (it == g_codices.end()) {
            g_codices.push_back({ std::string(a_id), std::move(a_codex), a_relevant });
            return true;
        }
        it->codex = std::move(a_codex);
        it->relevant = a_relevant;
        if (g_open && AtCodex() && g_current.codex == a_id) {
            DrawCodex(it->codex);  // e.g. a letter learned
        }
        return true;
    }

    void RemoveCodex(std::string_view a_id)
    {
        if (g_open && AtCodex() && (a_id.empty() || g_current.codex == a_id)) {
            Close();
        }
        if (a_id.empty()) {
            g_codices.clear();
        } else {
            std::erase_if(g_codices, [a_id](const CodexEntry& a_entry) { return a_entry.id == a_id; });
        }
    }

    bool IsWriting() { return g_writing.load(); }

    bool IsNoteUpForInput() { return g_noteUp.load() && g_shownForInput.load(); }

    bool StartWriting()
    {
        if (!IsOpen() || !g_slot || g_writing || AtCodex()) {  // (a puzzle page too: the note is not the puzzle)
            return false;
        }
        g_editing = g_current.note;
        g_draft.reset();
        if (!g_editing && !HavePaper()) {
            Tell("You need a roll of paper to write a new note.");
            return false;
        }
        g_writing = true;
        Refresh();  // the empty note's hint goes: an empty field to write in
        auto* movie = Flash::BookMovie();
        constexpr std::size_t kAll = 1u << 20;  // caret at the end; the whole field is the note
        if (movie) {
            Flash::SetFocus(movie, true);  // stopping any writing took it away: typing would go nowhere
        }
        if (!movie || !Flash::BeginEdit(movie, *g_slot, kAll, kAll)) {
            g_writing = false;
            Refresh();
            return false;
        }
        logger::info("Book notes: writing on {}", g_editing ? std::format("{:08X}", g_editing) : std::string("a new note"));
        return true;
    }

    void StopWriting()
    {
        if (!g_writing) {
            return;
        }
        auto*      movie = Flash::BookMovie();
        const auto page = movie ? Flash::EndEdit(movie) : std::nullopt;
        g_writing = false;
        g_draft.reset();
        if (page) {
            auto doc = core::ImportHtml(page->html);
            if (!g_editing && doc.Size() > 0) {
                g_editing = NewNote(BookSession::Get().OpenBook());  // a new note is about the open book
                if (g_editing) {
                    g_current = { Item::Kind::kNote, g_editing, {} };
                }
            }
            if (g_editing) {
                Storage::Set(g_editing, std::move(doc));
            }
        }
        g_editing = 0;
        Refresh();
    }

    void OnOverflow()
    {
        auto* movie = Flash::BookMovie();
        if (!g_writing || !movie || !g_slot) {
            return;
        }
        const auto page = Flash::EndEdit(movie);
        if (!page) {
            return;
        }
        g_draft.reset();
        auto       doc = core::ImportHtml(page->html);
        const auto fit = std::clamp<std::size_t>(Flash::MakeMeasurer(movie, BookSession::Get().PageExportOptions())(doc, 0, doc.Size()), 1, doc.Size());
        constexpr std::size_t kAll = 1u << 20;
        if (fit >= doc.Size()) {
            Flash::BeginEdit(movie, *g_slot, page->caret, kAll);  // fits after all
            return;
        }
        auto rest = doc;
        rest.Replace(0, fit, core::RichText{});
        doc.Replace(fit, doc.Size(), core::RichText{});
        if (!g_editing) {
            g_editing = NewNote(BookSession::Get().OpenBook());  // the first note, full at once (a paste)
        }
        // the rest continues about the same book as the full note (which may be another book's)
        const auto about = g_editing ? BookOf(g_editing) : 0;
        if (g_editing) {
            Storage::Set(g_editing, std::move(doc));
        }
        if (!HavePaper()) {
            Tell("This note is full. You need a roll of paper for another.");
            g_writing = false;
            g_editing = 0;
            Refresh();
            BookSession::Get().StopWriting();
            return;
        }
        g_editing = NewNote(about ? about : BookSession::Get().OpenBook());
        if (g_editing) {
            Storage::Set(g_editing, std::move(rest));
            g_current = { Item::Kind::kNote, g_editing, {} };
        }
        Refresh();
        Flash::BeginEdit(movie, *g_slot, kAll, kAll);
        logger::info("Book notes: the note was full, continued on {:08X}", g_editing);
    }

    std::optional<std::u16string> SlotText(std::size_t a_slot)
    {
        if (g_under && g_under->slot == a_slot) {
            return ItemText(g_under->item);  // under the one coming: keeps its text
        }
        if (!g_slot || *g_slot != a_slot) {
            return std::nullopt;
        }
        if (g_writing) {
            const auto doc = g_draft ? *g_draft : g_editing ? Storage::Find(g_editing).value_or(core::RichText{}) : core::RichText{};
            return core::ExportHtml(doc, 0, doc.Size(), BookSession::Get().PageExportOptions());
        }
        return ItemText(g_current);
    }

    void RestoreDraft(const core::RichText& a_doc, std::size_t a_caretChars)
    {
        auto* movie = Flash::BookMovie();
        if (!g_writing || !movie || !g_slot) {
            return;
        }
        Flash::EndEdit(movie);  // what is there now went to the history
        g_draft = a_doc;
        Refresh();
        constexpr std::size_t kAll = 1u << 20;
        Flash::BeginEdit(movie, *g_slot, a_caretChars, kAll);
    }

    std::vector<RE::FormID> NotesOf(RE::FormID a_book)
    {
        std::scoped_lock lock(g_lock);
        const auto       it = g_pins.find(a_book);
        return it == g_pins.end() ? std::vector<RE::FormID>{} : it->second;
    }

    void Pin(RE::FormID a_book, RE::FormID a_note)
    {
        std::scoped_lock lock(g_lock);
        auto&            notes = g_pins[a_book];
        if (std::ranges::find(notes, a_note) == notes.end()) {
            notes.push_back(a_note);
        }
    }

    // record: u32 books; per book: u32 book, u32 notes, u32 note...
    void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type)
    {
        std::scoped_lock lock(g_lock);
        if (g_pins.empty() || !a_intfc->OpenRecord(a_type, kPinsVersion)) {
            return;
        }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_pins.size()));
        for (const auto& [book, notes] : g_pins) {
            a_intfc->WriteRecordData(book);
            a_intfc->WriteRecordData(static_cast<std::uint32_t>(notes.size()));
            for (const auto note : notes) {
                a_intfc->WriteRecordData(note);
            }
        }
    }

    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t)
    {
        if (a_version != kPinsVersion) {
            return;
        }
        std::scoped_lock lock(g_lock);
        std::uint32_t    books = 0;
        a_intfc->ReadRecordData(books);
        for (std::uint32_t i = 0; i < books; ++i) {
            RE::FormID    book = 0, current = 0;
            std::uint32_t notes = 0;
            a_intfc->ReadRecordData(book);
            a_intfc->ReadRecordData(notes);
            const bool             known = a_intfc->ResolveFormID(book, current);
            std::vector<RE::FormID> list;
            for (std::uint32_t n = 0; n < notes; ++n) {
                RE::FormID note = 0, noteNow = 0;
                a_intfc->ReadRecordData(note);
                if (a_intfc->ResolveFormID(note, noteNow) && CreatedBooks::IsCreated(noteNow)) {
                    list.push_back(noteNow);
                }
            }
            if (known && !list.empty()) {
                g_pins[current] = std::move(list);
            }
        }
    }

    void Revert()
    {
        std::scoped_lock lock(g_lock);
        g_pins.clear();
    }
}
