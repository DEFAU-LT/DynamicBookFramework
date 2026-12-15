#include "engine/BlankBooks.h"

#include "engine/CreatedBooks.h"

#include <array>
#include <mutex>
#include <set>

namespace engine::BlankBooks
{
    namespace
    {
        constexpr std::string_view kPlugin = "DynamicBookFramework.esp";
        constexpr std::uint32_t    kSparesVersion = 1;

        // one per recipe: 0 the journal, 1 the note
        struct Kind
        {
            RE::TESObjectBOOK*           blank = nullptr;
            RE::BGSConstructibleObject*  recipe = nullptr;
            RE::FormID                   spare = 0;  // the created book the recipe hands out next
        };
        std::array<Kind, 2>  g_kinds;
        std::mutex           g_lock;               // g_kinds' spares, g_handedOut
        std::set<RE::FormID> g_handedOut;          // spares already crafted (this session)
        bool                 g_ready = false;

        Kind* KindOfBlank(RE::FormID a_form)
        {
            for (auto& kind : g_kinds) {
                if (kind.blank && kind.blank->GetFormID() == a_form) {
                    return &kind;
                }
            }
            return nullptr;
        }

        std::int32_t Count(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_item)
        {
            const auto items = a_player->GetInventory([a_item](RE::TESBoundObject& a_object) { return &a_object == a_item; });
            const auto it = items.find(a_item);
            return it == items.end() ? 0 : it->second.first;
        }

        // Main thread. All but a_keep copies of a_item the player carries become books of their own,
        // looking like a_blank.
        void Split(RE::TESBoundObject* a_item, RE::TESObjectBOOK* a_blank, std::int32_t a_keep)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !a_item || !a_blank) {
                return;
            }
            const auto extra = Count(player, a_item) - a_keep;
            if (extra <= 0) {
                return;  // an earlier task did it
            }
            player->RemoveItem(a_item, extra, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            for (std::int32_t i = 0; i < extra; ++i) {
                auto* book = CreatedBooks::Create(a_blank, a_blank->GetFullName());
                if (!book) {
                    player->AddObjectToContainer(a_item, nullptr, extra - i, nullptr);  // give the rest back as they were
                    break;
                }
                player->AddObjectToContainer(book, nullptr, 1, nullptr);
                RE::SendUIMessage::SendInventoryUpdateMessage(player, book);
            }
            logger::info("Blank books: {} shared copies of '{}' became books of their own", extra, a_blank->GetFullName());
        }

        bool IsSpareOf(const Kind& a_kind, RE::FormID a_book)
        {
            return a_book != 0 && CreatedBooks::TemplateOf(a_book) == a_kind.blank->GetFormID();
        }

        // Main thread. A new spare for a_kind, the recipe pointed at it.
        void NewSpare(Kind& a_kind)
        {
            auto* spare = CreatedBooks::Create(a_kind.blank, a_kind.blank->GetFullName());
            {
                std::scoped_lock lock(g_lock);
                a_kind.spare = spare ? spare->GetFormID() : 0;
            }
            // no spare (the game refused the form): the recipe hands out the blank, swapped on arrival
            a_kind.recipe->createdItem = spare ? static_cast<RE::TESForm*>(spare) : a_kind.blank;
            if (spare) {
                logger::info("Blank books: next '{}' from the tanning rack is {:08X}", a_kind.blank->GetFullName(), spare->GetFormID());
            }
        }

        // Main thread: what arrived in the player's inventory.
        void OnArrived(RE::FormID a_form)
        {
            if (auto* kind = KindOfBlank(a_form)) {
                Split(kind->blank, kind->blank, 0);  // the shared blank itself: every copy
                return;
            }
            for (auto& kind : g_kinds) {
                if (!kind.blank || !kind.recipe) {
                    continue;
                }
                bool crafted = false, again = false;
                {
                    std::scoped_lock lock(g_lock);
                    crafted = a_form == kind.spare;
                    again = !crafted && g_handedOut.contains(a_form);
                    if (crafted) {
                        g_handedOut.insert(a_form);
                    }
                }
                if (crafted) {
                    NewSpare(kind);  // this one is the player's now
                    return;
                }
                if (again) {
                    // the crafting menu handed the same book out again: only one copy may keep it
                    Split(RE::TESForm::LookupByID<RE::TESBoundObject>(a_form), kind.blank, 1);
                    return;
                }
            }
        }

        class Sink final : public RE::BSTEventSink<RE::TESContainerChangedEvent>
        {
        public:
            static Sink* Get()
            {
                static Sink sink;
                return &sink;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (a_event && a_event->newContainer == 0x14 && a_event->baseObj != 0) {
                    const RE::FormID form = a_event->baseObj;
                    bool             ours = KindOfBlank(form) != nullptr;
                    if (!ours) {
                        std::scoped_lock lock(g_lock);
                        ours = std::ranges::any_of(g_kinds, [form](const Kind& a_kind) { return a_kind.spare == form; }) || g_handedOut.contains(form);
                    }
                    if (ours) {
                        SKSE::GetTaskInterface()->AddTask([form] { OnArrived(form); });  // not while the inventory sends its event
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return;
        }
        g_kinds[0] = { data->LookupForm<RE::TESObjectBOOK>(kJournal, kPlugin), data->LookupForm<RE::BGSConstructibleObject>(kJournalRecipe, kPlugin), 0 };
        g_kinds[1] = { data->LookupForm<RE::TESObjectBOOK>(kNote, kPlugin), data->LookupForm<RE::BGSConstructibleObject>(kNoteRecipe, kPlugin), 0 };
        if (std::ranges::any_of(g_kinds, [](const Kind& a_kind) { return !a_kind.blank || !a_kind.recipe; })) {
            logger::info("Blank books: {} is not active (or older), no blank journals and notes", kPlugin);
            g_kinds = {};
            return;
        }
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESContainerChangedEvent>(Sink::Get());
        }
        g_ready = true;
        logger::info("Blank books: journal {:08X}, note {:08X} (tanning rack)", g_kinds[0].blank->GetFormID(), g_kinds[1].blank->GetFormID());
    }

    void PrepareSpares()
    {
        if (!g_ready) {
            return;
        }
        for (auto& kind : g_kinds) {
            RE::FormID spare = 0;
            {
                std::scoped_lock lock(g_lock);
                spare = kind.spare;
            }
            auto* book = spare ? RE::TESForm::LookupByID<RE::TESObjectBOOK>(spare) : nullptr;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (book && IsSpareOf(kind, spare) && player && Count(player, book) == 0) {
                kind.recipe->createdItem = book;  // the save's spare, still unused
                logger::info("Blank books: next '{}' from the tanning rack is {:08X} (kept)", kind.blank->GetFullName(), spare);
            } else {
                NewSpare(kind);
            }
        }
    }

    bool IsFromBlank(RE::FormID a_book)
    {
        const auto look = CreatedBooks::TemplateOf(a_book);
        return look != 0 && KindOfBlank(look) != nullptr;
    }

    void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type)
    {
        std::array<RE::FormID, 2> spares{};
        {
            std::scoped_lock lock(g_lock);
            spares = { g_kinds[0].spare, g_kinds[1].spare };
        }
        if (spares[0] == 0 && spares[1] == 0) {
            return;
        }
        if (!a_intfc->OpenRecord(a_type, kSparesVersion) || !a_intfc->WriteRecordData(spares[0]) || !a_intfc->WriteRecordData(spares[1])) {
            logger::error("Save: could not write the blank book spares");
        }
    }

    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
    {
        std::array<RE::FormID, 2> spares{};
        if (a_version != kSparesVersion || a_length < sizeof(spares) || !a_intfc->ReadRecordData(spares[0]) || !a_intfc->ReadRecordData(spares[1])) {
            logger::warn("Load: blank book spares record v{} not read (new spares are made)", a_version);
            return;
        }
        std::scoped_lock lock(g_lock);
        for (std::size_t i = 0; i < spares.size(); ++i) {
            RE::FormID current = 0;
            // created books keep their FormID within a save; checked again in PrepareSpares
            g_kinds[i].spare = spares[i] != 0 && a_intfc->ResolveFormID(spares[i], current) && CreatedBooks::IsCreated(current) ? current : 0;
        }
    }

    void Revert()
    {
        std::scoped_lock lock(g_lock);
        g_handedOut.clear();
        for (auto& kind : g_kinds) {
            kind.spare = 0;
            if (kind.recipe && kind.blank) {
                kind.recipe->createdItem = kind.blank;  // until PrepareSpares: never another save's book
            }
        }
    }
}
