#pragma once

// Keyboard -> edit field. Listens on the input device manager (sees every key and every
// character the OS produces), so typing does not depend on what the Book Menu forwards.
//   not writing : edit key (Enter) starts writing at the end of the left page
//   writing     : characters and navigation keys go to BookSession (-> the page field), Esc stops

namespace engine
{
    class EditInput : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
        static EditInput* GetSingleton()
        {
            static EditInput instance;
            return &instance;
        }

        static void Register();

        RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override;

    private:
        EditInput() = default;

        struct Repeat
        {
            std::uint32_t scanCode{ 0 };
            float         next{ 0 };
        };
        Repeat _repeat;
    };
}
