#pragma once

// What the player may do while writing. The engine asks these rules; features install other rules
// (features/Hardcore). Keeps the dependency direction features -> engine.

namespace engine
{
    class EditRules
    {
    public:
        virtual ~EditRules() = default;

        [[nodiscard]] virtual const char* Name() const { return "normal"; }
        // Backspace, Delete, Cut, typing over a selection
        [[nodiscard]] virtual bool CanDelete() const { return true; }
        // new text only after the last written character of the book
        [[nodiscard]] virtual bool AppendOnly() const { return false; }
        [[nodiscard]] virtual bool CanUndo() const { return true; }

        static const EditRules& Get();
        static void             Set(std::unique_ptr<EditRules> a_rules);
    };
}
