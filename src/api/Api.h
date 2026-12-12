#pragma once

// Public API for other mods (include/DynamicBookFrameworkAPI.h). Talks about books; the open-book
// view functions are for book menu replacements (Extended Book Menu). Papyrus comes later and will
// call the same functions.

namespace api
{
    // Answers DBF_API::Request messages from other SKSE plugins. Call at kPostLoad: SKSE connects a
    // listener for "every sender" only to plugins that are loaded when it is registered.
    void Register();
    // bDebug: requests the API like another plugin would and logs every event (kPostPostLoad).
    void SelfTest();
}
