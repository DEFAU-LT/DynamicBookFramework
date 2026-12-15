#include "engine/Events.h"

namespace engine::Events
{
    namespace
    {
        struct Entry
        {
            DBF_API::Listener listener;
            void*             user;
            friend bool       operator==(const Entry&, const Entry&) = default;
        };

        std::mutex         g_lock;
        std::vector<Entry> g_listeners;

        const char* ModEventName(DBF_API::Event a_event)
        {
            switch (a_event) {
            case DBF_API::Event::kBookOpened: return "DBF_BookOpened";
            case DBF_API::Event::kBookClosed: return "DBF_BookClosed";
            case DBF_API::Event::kWritingStarted: return "DBF_WritingStarted";
            case DBF_API::Event::kWritingStopped: return "DBF_WritingStopped";
            case DBF_API::Event::kBookChanged: return "DBF_BookChanged";
            case DBF_API::Event::kBookmarksChanged: return "DBF_BookmarksChanged";
            case DBF_API::Event::kFillEnter: return "DBF_FillEnter";
            case DBF_API::Event::kFillDone: return "DBF_FillDone";
            default: return nullptr;
            }
        }
    }

    void Send(DBF_API::Event a_event, RE::FormID a_book)
    {
        if (const char* name = ModEventName(a_event)) {
            if (auto* source = SKSE::GetModCallbackEventSource()) {
                SKSE::ModCallbackEvent event{ name, RE::BSFixedString(), 0.0f, RE::TESForm::LookupByID(a_book) };
                source->SendEvent(&event);
            }
        }

        std::vector<Entry> listeners;
        {
            std::scoped_lock lock(g_lock);
            listeners = g_listeners;  // a listener may add or remove listeners
        }
        for (const auto& entry : listeners) {
            entry.listener(a_event, a_book, entry.user);
        }
    }

    void AddListener(DBF_API::Listener a_listener, void* a_user)
    {
        if (!a_listener) {
            return;
        }
        std::scoped_lock lock(g_lock);
        const Entry      entry{ a_listener, a_user };
        if (std::ranges::find(g_listeners, entry) == g_listeners.end()) {
            g_listeners.push_back(entry);
        }
    }

    void RemoveListener(DBF_API::Listener a_listener, void* a_user)
    {
        std::scoped_lock lock(g_lock);
        std::erase(g_listeners, Entry{ a_listener, a_user });
    }
}
