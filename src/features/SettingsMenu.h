#pragma once

// In-game settings page in SKSE Menu Framework (optional: nothing happens without it).
// Every change is applied at once and written to DynamicBookFramework.ini.

namespace features::SettingsMenu
{
    void Register();  // kPostLoad (SKSE Menu Framework must be loaded)
}
