#include "Settings.h"

#include "SimpleIni.h"
#include "Version.h"

void Settings::Load()
{
    const auto path = std::format("Data/SKSE/Plugins/{}.ini", Version::PROJECT);

    CSimpleIniA ini;
    ini.SetUnicode();
    const bool exists = ini.LoadFile(path.c_str()) >= 0;

    hotkey = static_cast<std::uint32_t>(ini.GetLongValue("General", "iHotkey", static_cast<long>(hotkey)));
    debug = ini.GetBoolValue("General", "bDebug", debug);

    if (!exists) {
        ini.SetLongValue("General", "iHotkey", static_cast<long>(hotkey), "; DirectInput scan code, 34 (0x22) = G", true);
        ini.SetBoolValue("General", "bDebug", debug, "; extra logging");
        ini.SaveFile(path.c_str());
    }
    logger::info("Settings: iHotkey=0x{:X} bDebug={}", hotkey, debug);
}
