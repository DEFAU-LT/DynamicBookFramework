#include "engine/Storage.h"

#include "core/SaveFormat.h"
#include "engine/BookNotes.h"
#include "engine/CreatedBooks.h"

namespace engine::Storage
{
    namespace
    {
        constexpr std::uint32_t FourCC(const char (&a_tag)[5])
        {
            return (static_cast<std::uint32_t>(a_tag[0]) << 24) | (static_cast<std::uint32_t>(a_tag[1]) << 16) |
                   (static_cast<std::uint32_t>(a_tag[2]) << 8) | static_cast<std::uint32_t>(a_tag[3]);
        }

        constexpr std::uint32_t kUniqueID = FourCC("DBF2");  // not 1.x's id: old cosave data is ignored
        constexpr std::uint32_t kBooksRecord = FourCC("BOOK");
        constexpr std::uint32_t kAccessRecord = FourCC("ACCS");
        constexpr std::uint32_t kAccessVersion = 1;
        constexpr std::uint32_t kBookmarksRecord = FourCC("BMRK");
        constexpr std::uint32_t kCreatedRecord = FourCC("CBOK");
        constexpr std::uint32_t kNotesRecord = FourCC("NOTS");  // notes pinned to books (BookNotes)

        std::mutex                                     g_lock;
        std::unordered_map<RE::FormID, core::RichText> g_books;
        std::unordered_map<RE::FormID, core::Access>   g_access;
        std::unordered_map<RE::FormID, core::Bookmarks> g_bookmarks;

        void SaveBookmarks(SKSE::SerializationInterface* a_intfc)
        {
            std::vector<core::StoredBookmarks> books;
            {
                std::scoped_lock lock(g_lock);
                for (const auto& [id, marks] : g_bookmarks) {
                    books.push_back({ id, marks });
                }
            }
            if (books.empty()) {
                return;
            }
            const auto bytes = core::EncodeBookmarks(books);
            if (!a_intfc->WriteRecord(kBookmarksRecord, core::kBookmarksVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
                logger::error("Save: could not write bookmarks");
            }
        }

        void LoadBookmarks(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
        {
            std::vector<std::uint8_t> bytes(a_length);
            if (a_length > 0 && a_intfc->ReadRecordData(bytes.data(), a_length) != a_length) {
                logger::error("Load: BMRK record truncated");
                return;
            }
            auto books = core::DecodeBookmarks(bytes, a_version);
            if (!books) {
                logger::error("Load: BMRK record v{} could not be read, bookmarks not loaded", a_version);
                return;
            }
            std::scoped_lock lock(g_lock);
            std::size_t      count = 0;
            for (auto& book : *books) {
                RE::FormID current = 0;
                if (a_intfc->ResolveFormID(book.formID, current) && !book.marks.empty()) {
                    count += book.marks.size();
                    g_bookmarks[current] = std::move(book.marks);
                }
            }
            logger::info("Load: {} bookmarks", count);
        }

        void SaveAccess(SKSE::SerializationInterface* a_intfc)
        {
            std::vector<std::pair<RE::FormID, core::Access>> entries;
            {
                std::scoped_lock lock(g_lock);
                entries.assign(g_access.begin(), g_access.end());
            }
            if (entries.empty()) {
                return;
            }
            if (!a_intfc->OpenRecord(kAccessRecord, kAccessVersion)) {
                logger::error("Save: could not write book access overrides");
                return;
            }
            const auto count = static_cast<std::uint32_t>(entries.size());
            a_intfc->WriteRecordData(count);
            for (const auto& [id, access] : entries) {
                a_intfc->WriteRecordData(id);
                a_intfc->WriteRecordData(static_cast<std::int8_t>(access));
            }
        }

        void LoadAccess(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
        {
            if (a_version != kAccessVersion) {
                logger::warn("Load: ACCS record v{} not understood, skipped", a_version);
                return;
            }
            std::uint32_t count = 0;
            if (!a_intfc->ReadRecordData(count)) {
                return;
            }
            std::scoped_lock lock(g_lock);
            for (std::uint32_t i = 0; i < count; ++i) {
                RE::FormID  id = 0;
                std::int8_t access = 0;
                if (!a_intfc->ReadRecordData(id) || !a_intfc->ReadRecordData(access)) {
                    logger::error("Load: ACCS record truncated");
                    return;
                }
                RE::FormID current = 0;
                if (a_intfc->ResolveFormID(id, current) && access >= 0 && access <= 2) {
                    g_access[current] = static_cast<core::Access>(access);
                }
            }
        }

        void OnSave(SKSE::SerializationInterface* a_intfc)
        {
            CreatedBooks::Save(a_intfc, kCreatedRecord);  // first: the books themselves
            std::vector<core::StoredBook> books;
            {
                std::scoped_lock lock(g_lock);
                books.reserve(g_books.size());
                for (const auto& [id, doc] : g_books) {
                    books.push_back({ id, doc });
                }
            }
            const auto bytes = core::EncodeBooks(books);
            if (!a_intfc->WriteRecord(kBooksRecord, core::kSaveFormatVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
                logger::error("Save: could not write {} edited books ({} bytes)", books.size(), bytes.size());
                return;
            }
            logger::info("Save: {} edited books ({} bytes)", books.size(), bytes.size());
            SaveAccess(a_intfc);
            SaveBookmarks(a_intfc);
            BookNotes::Save(a_intfc, kNotesRecord);  // after CBOK: the notes are created books
        }

        void OnLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::uint32_t type = 0, version = 0, length = 0;
            std::size_t   loaded = 0, dropped = 0;
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (type == kAccessRecord) {
                    LoadAccess(a_intfc, version);
                    continue;
                }
                if (type == kBookmarksRecord) {
                    LoadBookmarks(a_intfc, version, length);
                    continue;
                }
                if (type == kCreatedRecord) {
                    CreatedBooks::Load(a_intfc, version, length);
                    continue;
                }
                if (type == kNotesRecord) {
                    BookNotes::Load(a_intfc, version, length);
                    continue;
                }
                if (type != kBooksRecord) {
                    logger::warn("Load: skipping unknown record {:08X}", type);
                    continue;
                }
                std::vector<std::uint8_t> bytes(length);
                if (length > 0 && a_intfc->ReadRecordData(bytes.data(), length) != length) {
                    logger::error("Load: BOOK record truncated");
                    continue;
                }
                auto books = core::DecodeBooks(bytes, version);
                if (!books) {
                    logger::error("Load: BOOK record v{} could not be read ({} bytes), edits not loaded", version, length);
                    continue;
                }

                std::scoped_lock lock(g_lock);
                for (auto& book : *books) {
                    RE::FormID current = 0;
                    if (!a_intfc->ResolveFormID(book.formID, current)) {
                        logger::warn("Load: book {:08X} no longer exists (plugin removed?), its edits are dropped", book.formID);
                        ++dropped;
                        continue;
                    }
                    g_books[current] = std::move(book.doc);
                    ++loaded;
                }
            }
            // Text and bookmarks of a created book whose form did not come back (renumbered by the
            // engine) belong to no book any more; another form may now have that FormID.
            {
                std::scoped_lock lock(g_lock);
                const auto       orphan = [](RE::FormID a_id) { return (a_id >> 24) == 0xFF && !CreatedBooks::IsCreated(a_id); };
                std::erase_if(g_books, [&](const auto& a_entry) { return orphan(a_entry.first); });
                std::erase_if(g_bookmarks, [&](const auto& a_entry) { return orphan(a_entry.first); });
                std::erase_if(g_access, [&](const auto& a_entry) { return orphan(a_entry.first); });
            }
            logger::info("Load: {} edited books{}", loaded, dropped ? std::format(" ({} dropped)", dropped) : "");
        }

        void OnRevert(SKSE::SerializationInterface*)
        {
            CreatedBooks::Revert();
            BookNotes::Revert();
            std::scoped_lock lock(g_lock);
            g_books.clear();
            g_access.clear();
            g_bookmarks.clear();
        }
    }

    void Register()
    {
        const auto* serialization = SKSE::GetSerializationInterface();
        serialization->SetUniqueID(kUniqueID);
        serialization->SetSaveCallback(OnSave);
        serialization->SetLoadCallback(OnLoad);
        serialization->SetRevertCallback(OnRevert);
        logger::info("Cosave storage registered");
    }

    std::optional<core::RichText> Find(RE::FormID a_book)
    {
        std::scoped_lock lock(g_lock);
        const auto       it = g_books.find(a_book);
        return it != g_books.end() ? std::optional(it->second) : std::nullopt;
    }

    void Set(RE::FormID a_book, core::RichText a_doc)
    {
        a_doc.Compact();
        std::scoped_lock lock(g_lock);
        g_books[a_book] = std::move(a_doc);
    }

    void Erase(RE::FormID a_book)
    {
        std::scoped_lock lock(g_lock);
        g_books.erase(a_book);
    }

    std::size_t Count()
    {
        std::scoped_lock lock(g_lock);
        return g_books.size();
    }

    std::optional<core::Access> FindAccess(RE::FormID a_book)
    {
        std::scoped_lock lock(g_lock);
        const auto       it = g_access.find(a_book);
        return it != g_access.end() ? std::optional(it->second) : std::nullopt;
    }

    void SetAccess(RE::FormID a_book, core::Access a_access)
    {
        std::scoped_lock lock(g_lock);
        if (a_access == core::Access::kDefault) {
            g_access.erase(a_book);
        } else {
            g_access[a_book] = a_access;
        }
    }

    core::Bookmarks FindBookmarks(RE::FormID a_book)
    {
        std::scoped_lock lock(g_lock);
        const auto       it = g_bookmarks.find(a_book);
        return it != g_bookmarks.end() ? it->second : core::Bookmarks{};
    }

    void SetBookmarks(RE::FormID a_book, core::Bookmarks a_marks)
    {
        std::scoped_lock lock(g_lock);
        if (a_marks.empty()) {
            g_bookmarks.erase(a_book);
        } else {
            g_bookmarks[a_book] = std::move(a_marks);
        }
    }
}
