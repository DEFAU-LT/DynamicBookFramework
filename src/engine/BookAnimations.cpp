#include "engine/BookAnimations.h"

#include "Settings.h"

#include <utility>
#include <windows.h>

namespace engine::BookAnimations
{
    namespace
    {
        constexpr RE::FormID       kStateGlobal = 0x800;  // DBF_BookState (light plugin)
        constexpr std::string_view kPlugin = "DynamicBookFramework.esp";

        constexpr float kNone = 0.0f;
        constexpr float kReading = 1.0f;
        constexpr float kWriting = 2.0f;

        RE::TESGlobal* g_state = nullptr;

        // The props. An OAR clip carries no anim objects (vanilla loads them from the idle's behaviour),
        // so the vanilla ones are attached here, each to the skeleton node its model names ("Prn",
        // AnimObjectL/R), which the clips move. Skyrim.esm ANIO:
        constexpr RE::FormID kBook = 0x9920D;   // AnimObjectBook: the same book reading and writing
        constexpr RE::FormID kQuill = 0xEA339;  // AnimObjectQuill

        enum class Props
        {
            kNone,
            kReading,       // the book in the hands
            kWriting,       // the book and the quill
        };

        Props g_wanted = Props::kNone;  // UI side: last asked for
        Props g_shown = Props::kNone;   // main thread

        struct Attached
        {
            RE::NiPointer<RE::NiNode> prop;
            RE::NiPointer<RE::NiNode> parent;
        };
        std::vector<Attached> g_attached;  // main thread

        std::vector<RE::FormID> ModelsFor(Props a_props)
        {
            switch (a_props) {
            case Props::kReading:
                return { kBook };
            case Props::kWriting:
                return { kBook, kQuill };
            default:
                return {};
            }
        }

        bool OarLoaded()
        {
            static const bool loaded = GetModuleHandleW(L"OpenAnimationReplacer") != nullptr;
            return loaded;
        }

        void RemoveProps()
        {
            for (auto& attached : g_attached) {
                if (attached.parent && attached.prop) {
                    attached.parent->DetachChild(attached.prop.get());
                }
            }
            g_attached.clear();
        }

        void AttachProp(RE::NiAVObject* a_root, RE::FormID a_id)
        {
            const auto* anio = RE::TESForm::LookupByID<RE::TESObjectANIO>(a_id);
            const char* model = anio ? anio->GetModel() : nullptr;
            if (!model || !*model) {
                return;
            }
            RE::NiPointer<RE::NiNode>         loaded;
            RE::BSModelDB::DBTraits::ArgsType args;
            if (RE::BSModelDB::Demand(model, loaded, args) != RE::BSResource::ErrorCode::kNone || !loaded) {
                logger::warn("BookAnimations: prop '{}' not loaded", model);
                return;
            }
            const auto* where = loaded->GetExtraData<RE::NiStringExtraData>("Prn");
            auto*       parentObject = where && where->value ? a_root->GetObjectByName(where->value) : nullptr;
            auto*       parent = parentObject ? parentObject->AsNode() : nullptr;
            auto*       clone = loaded->Clone();
            auto*       prop = clone ? clone->AsNode() : nullptr;
            if (!parent || !prop) {
                logger::warn("BookAnimations: prop '{}' has no place on the skeleton", model);
                return;
            }
            parent->AttachChild(prop, true);
            RE::NiUpdateData data;
            prop->Update(data);
            g_attached.push_back({ RE::NiPointer<RE::NiNode>(prop), RE::NiPointer<RE::NiNode>(parent) });
        }

        // main thread
        // Offset Movement Animation (Xing & GiraPomba, a behavior patch): a looping upper-body animation
        // over whatever the player is doing (standing, sitting, riding), started and stopped by these
        // events. Its clip (animations/GPMAOffsetAnimation.hkx) is replaced by OAR with our reading or
        // writing clip by DBF_BookState. bGPMAInstalled: its patch is in the behaviours.
        bool g_overlay = false;  // main thread: we started it

        void Overlay(RE::PlayerCharacter* a_player, bool a_on)
        {
            if (a_on == g_overlay) {
                return;
            }
            bool installed = false;
            if (a_on && (!a_player->GetGraphVariableBool("bGPMAInstalled", installed) || !installed)) {
                static bool told = false;
                if (!std::exchange(told, true)) {
                    logger::info("BookAnimations: Offset Movement Animation is not in the behaviours: no reading/writing animation");
                }
                return;
            }
            if (a_on) {
                a_player->SetGraphVariableInt("iGPMAOffsetType", 0);  // both arms and the upper body
            }
            a_player->NotifyAnimationGraph(a_on ? "OffsetGPMA" : "OffsetGPMAStop");
            g_overlay = a_on;
        }

        void ShowProps(Props a_props)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            Overlay(player, a_props != Props::kNone);
            auto* root = player->Get3D(false);
            RemoveProps();
            g_shown = a_props;
            if (!root || !g_overlay) {
                return;
            }
            for (const auto id : ModelsFor(a_props)) {
                AttachProp(root, id);
            }
        }

        void WantProps(Props a_props)
        {
            if (a_props == g_wanted) {
                return;
            }
            g_wanted = a_props;
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([a_props] { ShowProps(a_props); });
            }
        }

        void Set(float a_value)
        {
            if (g_state && g_state->value != a_value) {
                g_state->value = a_value;
            }
        }
    }

    void Install()
    {
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            g_state = data->LookupForm<RE::TESGlobal>(kStateGlobal, kPlugin);
        }
        if (!g_state) {
            logger::info("BookAnimations: {} is not active, no reading/writing animations", kPlugin);
        }
    }

    void Update(bool a_writing)
    {
        if (!Settings::Get().animations) {
            Clear();
            return;
        }
        Set(a_writing ? kWriting : kReading);
        if (!g_state || !OarLoaded()) {
            return;  // nothing plays the animations: no props either
        }
        WantProps(a_writing ? Props::kWriting : Props::kReading);
    }

    void Clear()
    {
        Set(kNone);
        WantProps(Props::kNone);
    }
}
