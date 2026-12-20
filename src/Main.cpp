// Dynamic Book Framework
// Copyright (C) 2026 DEFAU7LT
// SPDX-License-Identifier: GPL-3.0-or-later
// Source: https://github.com/DEFAU-LT/DynamicBookFramework
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.

#include "Settings.h"
#include "api/Api.h"
#include "engine/BlankBooks.h"
#include "engine/BookAnimations.h"
#include "engine/BookMenuHook.h"
#include "engine/CreatedBooks.h"
#include "engine/EditInput.h"
#include "engine/PageFix.h"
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
        if (a_msg->type == SKSE::MessagingInterface::kPostLoadGame) {
            engine::CreatedBooks::RebuildWorldCopies();
            SKSE::GetTaskInterface()->AddTask([] { engine::BlankBooks::PrepareSpares(); });  // after the co-save is read
            engine::BookAnimations::Clear();  // a save made while the global was set
        }
        if (a_msg->type == SKSE::MessagingInterface::kNewGame) {
            engine::BookAnimations::Clear();
            SKSE::GetTaskInterface()->AddTask([] { engine::BlankBooks::PrepareSpares(); });  // after the co-save is read
        }
        if (a_msg->type == SKSE::MessagingInterface::kDataLoaded) {
            engine::EditInput::Register();
            engine::BookAnimations::Install();
            engine::BlankBooks::Install();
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
    engine::PageFix::Install();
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
