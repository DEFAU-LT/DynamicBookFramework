#include "engine/CreatedBooks.h"

#include "core/Utf.h"

namespace engine::CreatedBooks
{
    namespace
    {
        std::mutex                                       g_lock;
        std::unordered_map<RE::FormID, core::CreatedBook> g_books;

        // A book of the base game for a book made without a template: a form from the factory has no
        // model, and opening a book without one crashes the game.
        const RE::TESObjectBOOK* DefaultLook()
        {
            static const RE::TESObjectBOOK* look = [] {
                const RE::TESObjectBOOK* best = nullptr;
                auto*                    data = RE::TESDataHandler::GetSingleton();
                if (!data) {
                    return best;
                }
                for (auto* book : data->GetFormArray<RE::TESObjectBOOK>()) {
                    const auto* file = book ? book->GetFile(0) : nullptr;
                    const char* model = book ? book->GetModel() : nullptr;
                    // the type byte read raw: 0 a book, 0xFF a note (the enum's -1 does not compare reliably)
                    if (!file || file->GetFilename() != "Skyrim.esm" || !model || !*model || *reinterpret_cast<const std::uint8_t*>(&book->data.type) != 0 ||
                        book->TeachesSpell()) {
                        continue;
                    }
                    if (!best || book->GetFormID() < best->GetFormID()) {
                        best = book;
                    }
                }
                logger::info("CreateBook: books without a template look like {:08X}", best ? best->GetFormID() : 0);
                return best;
            }();
            return look;
        }

        // The look of a_template, our title. A form from the factory has none of this: without a
        // model and bounds a dropped book has no 3D. Not copied: the text (ours), the flags (a copy
        // must not teach a skill or a spell).
        void FillIn(RE::TESObjectBOOK* a_book, const RE::TESObjectBOOK* a_template, const std::u16string& a_title)
        {
            if (!a_template) {
                a_template = DefaultLook();
            }
            if (a_template) {
                a_book->data.type = a_template->data.type;  // tome (pages) or note (one page)
                a_book->inventoryModel = a_template->inventoryModel;
                a_book->itemCardDescription = a_template->itemCardDescription;
                // the model with its texture swaps (cover mods give each book its own cover with these)
                static_cast<RE::TESModelTextureSwap*>(a_book)->CopyComponent(
                    const_cast<RE::TESModelTextureSwap*>(static_cast<const RE::TESModelTextureSwap*>(a_template)));
                if (const char* model = a_template->GetModel(); model && *model && (!a_book->GetModel() || !*a_book->GetModel())) {
                    a_book->SetModel(model);
                }
                a_book->boundData = a_template->boundData;
                a_book->pickupSound = a_template->pickupSound;
                a_book->putdownSound = a_template->putdownSound;
                a_book->weight = a_template->weight;
                a_book->value = a_template->value;
                a_template->ForEachKeyword([a_book](RE::BGSKeyword* a_keyword) {
                    if (a_keyword && !a_book->HasKeyword(a_keyword)) {
                        a_book->AddKeyword(a_keyword);
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            a_book->data.flags = RE::OBJ_BOOK::Flag::kNone;
            a_book->SetFullName(core::ToUtf8(a_title).c_str());
        }
    }

    RE::TESObjectBOOK* Create(const RE::TESObjectBOOK* a_template, std::string_view a_title)
    {
        auto* book = RE::IFormFactory::Create<RE::TESObjectBOOK>();
        if (!book) {
            logger::error("CreateBook: the game could not make a book form");
            return nullptr;
        }
        // The change record is what puts the form in the save; temporary forms are turned away.
        book->formFlags &= ~RE::TESForm::RecordFlags::kTemporary;
        book->AddChange(RE::TESForm::ChangeFlags::kFlags);

        core::CreatedBook record{ book->GetFormID(), a_template ? a_template->GetFormID() : 0, core::ToUtf16(a_title) };
        FillIn(book, a_template, record.title);
        {
            std::scoped_lock lock(g_lock);
            g_books.insert_or_assign(record.formID, record);
        }
        logger::info("Created book {:08X} '{}' (looks like {:08X})", record.formID, a_title, record.templateID);
        return book;
    }

    bool IsCreated(RE::FormID a_book)
    {
        std::scoped_lock lock(g_lock);
        return g_books.contains(a_book);
    }

    RE::FormID TemplateOf(RE::FormID a_book)
    {
        std::scoped_lock lock(g_lock);
        const auto       it = g_books.find(a_book);
        return it == g_books.end() ? 0 : it->second.templateID;
    }

    bool SetTitle(RE::FormID a_book, std::string_view a_title)
    {
        auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(a_book);
        {
            std::scoped_lock lock(g_lock);
            const auto       it = g_books.find(a_book);
            if (!book || it == g_books.end()) {
                return false;
            }
            it->second.title = core::ToUtf16(a_title);
        }
        book->SetFullName(std::string(a_title).c_str());
        return true;
    }

    std::size_t Count()
    {
        std::scoped_lock lock(g_lock);
        return g_books.size();
    }

    void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type)
    {
        std::vector<core::CreatedBook> books;
        {
            std::scoped_lock lock(g_lock);
            for (const auto& [id, book] : g_books) {
                books.push_back(book);
            }
        }
        if (books.empty()) {
            return;
        }
        const auto bytes = core::EncodeCreatedBooks(books);
        if (!a_intfc->WriteRecord(a_type, core::kCreatedBooksVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
            logger::error("Save: could not write {} created books", books.size());
        }
    }

    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
    {
        std::vector<std::uint8_t> bytes(a_length);
        if (a_length > 0 && a_intfc->ReadRecordData(bytes.data(), a_length) != a_length) {
            logger::error("Load: created books record truncated");
            return;
        }
        auto books = core::DecodeCreatedBooks(bytes, a_version);
        if (!books) {
            logger::error("Load: created books record v{} could not be read", a_version);
            return;
        }
        // The engine recreated the forms before this callback; it renumbers one when another record
        // claims its FormID, so a form that is missing or not a book is no longer ours.
        std::size_t filled = 0, lost = 0;
        for (auto& record : *books) {
            auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(record.formID);
            if (!book) {
                logger::warn("Load: created book {:08X} '{}' is no longer in this save", record.formID, core::ToUtf8(record.title));
                ++lost;
                continue;
            }
            RE::FormID templateID = 0;
            if (record.templateID != 0 && !a_intfc->ResolveFormID(record.templateID, templateID)) {
                logger::warn("Load: created book '{}': its template's plugin is gone; title only", core::ToUtf8(record.title));
            }
            record.templateID = templateID;
            FillIn(book, templateID ? RE::TESForm::LookupByID<RE::TESObjectBOOK>(templateID) : nullptr, record.title);
            std::scoped_lock lock(g_lock);
            g_books.insert_or_assign(record.formID, record);
            ++filled;
        }
        logger::info("Load: {} created books{}", filled, lost ? std::format(" ({} lost)", lost) : "");
    }

    void Revert()
    {
        std::scoped_lock lock(g_lock);
        g_books.clear();
    }

    void RebuildWorldCopies()
    {
        auto* tes = RE::TES::GetSingleton();
        if (!tes || Count() == 0) {
            return;
        }
        std::size_t rebuilt = 0;
        tes->ForEachReference([&](RE::TESObjectREFR* a_ref) {
            const auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
            if (base && !a_ref->IsDeleted() && !a_ref->IsDisabled() && IsCreated(base->GetFormID())) {
                a_ref->Disable();
                a_ref->Enable(false);
                ++rebuilt;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        if (rebuilt > 0) {
            logger::info("Rebuilt the 3D of {} created books lying in the world", rebuilt);
        }
    }
}
