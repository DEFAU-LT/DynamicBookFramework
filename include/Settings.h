#pragma once

// Data/SKSE/Plugins/<PluginName>.ini (created with defaults on first run)
struct Settings
{
    static Settings& Get()
    {
        static Settings instance;
        return instance;
    }

    void Load();

    // DirectInput scan code (https://www.creationkit.com/index.php?title=Input_Script#DXScanCodes). 0x22 = G
    std::uint32_t hotkey = 0x22;
    bool          debug = false;
};
