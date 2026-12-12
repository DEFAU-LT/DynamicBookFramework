#include "engine/EditRules.h"

namespace engine
{
    namespace
    {
        std::unique_ptr<EditRules>& Current()
        {
            static std::unique_ptr<EditRules> rules = std::make_unique<EditRules>();
            return rules;
        }
    }

    const EditRules& EditRules::Get() { return *Current(); }

    void EditRules::Set(std::unique_ptr<EditRules> a_rules)
    {
        if (a_rules) {
            Current() = std::move(a_rules);
            logger::info("Writing rules: {}", Current()->Name());
        }
    }
}
