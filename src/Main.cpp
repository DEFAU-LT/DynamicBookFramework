#include "InputHandler.h"
#include "Settings.h"

namespace
{
    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        switch (a_msg->type) {
        case SKSE::MessagingInterface::kPostLoad:
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            // Reset any per-save state here.
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            Settings::Get().Load();
            InputHandler::Register();
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::InitInfo info{};
    info.logLevel = REX::ELogLevel::Info;
    info.trampoline = true;  // for write_call/write_branch hooks
    info.trampolineSize = 64;
    SKSE::Init(a_skse, info);

    logger::info("Runtime {}", REL::Module::get().version());

    // Install hooks here.

    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        logger::critical("Failed to register messaging listener");
        return false;
    }
    return true;
}
