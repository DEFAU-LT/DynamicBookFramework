#include "Settings.h"
#include "api/Api.h"
#include "engine/BookAnimations.h"
#include "engine/BookMenuHook.h"
#include "engine/Migration.h"
#include "engine/PageDiagnostics.h"
#include "engine/CreatedBooks.h"
#include "engine/EditInput.h"
#include "engine/ScaleformApi.h"
#include "engine/Storage.h"
#include "features/Hardcore.h"
#include "features/SettingsMenu.h"

namespace
{
    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        if (a_msg->type == SKSE::MessagingInterface::kPostLoad) {
            // every plugin is loaded now: SKSE connects the API listener to all of them
            api::Register();
            features::SettingsMenu::Register();
        }
        if (a_msg->type == SKSE::MessagingInterface::kPostPostLoad && Settings::Get().debug) {
            api::SelfTest();  // asks the way other plugins do (kPostPostLoad or later)
        }
        if ((a_msg->type == SKSE::MessagingInterface::kPreLoadGame || a_msg->type == SKSE::MessagingInterface::kSaveGame) && a_msg->data) {
            // the save's file name: which 1.x save history it continues (Migration)
            engine::Migration::OnLoadingSave(std::string_view(static_cast<const char*>(a_msg->data), a_msg->dataLen));
        }
        if (a_msg->type == SKSE::MessagingInterface::kPostLoadGame) {
            engine::CreatedBooks::RebuildWorldCopies();
            engine::BookAnimations::Clear();  // a save made while the global was set
        }
        if (a_msg->type == SKSE::MessagingInterface::kNewGame) {
            engine::BookAnimations::Clear();
        }
        if (a_msg->type == SKSE::MessagingInterface::kDataLoaded) {
            engine::EditInput::Register();
            engine::BookAnimations::Install();
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::InitInfo info{};
    info.logLevel = REX::ELogLevel::Info;
    info.trampoline = true;  // for future write_call/write_branch hooks
    info.trampolineSize = 64;
    SKSE::Init(a_skse, info);

    logger::info("Runtime {}, built {} {}", REL::Module::get().version(), __DATE__, __TIME__);
    Settings::Get().Load();
    features::Hardcore::Install();

    engine::BookMenuHook::Install();
    engine::PageDiagnostics::Install();
    engine::Storage::Register();
    if (!engine::ScaleformApi::Register()) {
        return false;
    }
    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        logger::critical("Failed to register messaging listener");
        return false;
    }
    return true;
}
