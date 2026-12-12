#include "features/Hardcore.h"

#include "Settings.h"
#include "engine/EditRules.h"

namespace features::Hardcore
{
    namespace
    {
        class Rules final : public engine::EditRules
        {
        public:
            [[nodiscard]] const char* Name() const override { return "hardcore (permanent ink)"; }
            [[nodiscard]] bool        CanDelete() const override { return false; }
            [[nodiscard]] bool        AppendOnly() const override { return true; }
            [[nodiscard]] bool        CanUndo() const override { return false; }
        };
    }

    void Install()
    {
        if (Settings::Get().hardcore) {
            engine::EditRules::Set(std::make_unique<Rules>());
        }
    }

    void Apply()
    {
        if (Settings::Get().hardcore) {
            engine::EditRules::Set(std::make_unique<Rules>());
        } else {
            engine::EditRules::Set(std::make_unique<engine::EditRules>());
        }
    }
}
