#include "engine/InkAndQuill.h"

#include "Settings.h"
#include "engine/FailSound.h"

namespace engine::InkAndQuill
{
    namespace
    {
        constexpr RE::FormID kInkwell = 0x0004C3C6;  // Skyrim.esm Inkwell01
        constexpr RE::FormID kQuill = 0x0004C3C8;    // Skyrim.esm Quill01

        bool Carries(RE::PlayerCharacter* a_player, RE::FormID a_item)
        {
            auto* item = RE::TESForm::LookupByID<RE::TESBoundObject>(a_item);
            if (!item) {
                return true;  // never block writing over a missing form
            }
            const auto items = a_player->GetInventory([item](RE::TESBoundObject& a_object) { return &a_object == item; });
            const auto it = items.find(item);
            return it != items.end() && it->second.first > 0;
        }
    }

    bool AllowWriting()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!Settings::Get().inkAndQuill || !player) {
            return true;
        }
        const bool ink = Carries(player, kInkwell);
        const bool quill = Carries(player, kQuill);
        if (ink && quill) {
            return true;
        }
        const char* message = !ink && !quill ? "You need an inkwell and a quill to write." :
                              !ink           ? "You need an inkwell to write." :
                                               "You need a quill to write.";
        SKSE::GetTaskInterface()->AddTask([message] { RE::SendHUDMessage::ShowHUDMessage(message); });
        FailSound::Play();
        logger::info("Writing: {}", message);
        return false;
    }
}
