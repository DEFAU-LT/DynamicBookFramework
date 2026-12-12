#pragma once

// Book events for other mods: SKSE mod events (Papyrus RegisterForModEvent) and C++ listeners
// (DynamicBookFrameworkAPI.h). Sent on the main thread.

#include "DynamicBookFrameworkAPI.h"

namespace engine::Events
{
    void Send(DBF_API::Event a_event, RE::FormID a_book);

    void AddListener(DBF_API::Listener a_listener, void* a_user);
    void RemoveListener(DBF_API::Listener a_listener, void* a_user);
}
