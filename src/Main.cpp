// Ink Map
// Copyright (C) 2026 DEFAU7LT
// SPDX-License-Identifier: GPL-3.0-or-later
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
#include "Version.h"
#include "engine/Atlas.h"
#include "engine/Cursor.h"
#include "engine/Input.h"
#include "engine/Map.h"
#include "engine/Note.h"
#include "engine/SettingsMenu.h"

// Ink Map: a folded parchment map that opens with a phrase, draws the places you have been in ink
// (remembered with your save), and shows everyone walking about as footprints with their names on
// ribbons. README.md.
namespace
{
    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        if (a_msg->type == SKSE::MessagingInterface::kPostPostLoad) {
            engine::Note::Connect();  // Dynamic Book Framework answers from kPostLoad on
        } else if (a_msg->type == SKSE::MessagingInterface::kDataLoaded) {
            engine::Cursor::Register();
            engine::Input::Install();
            engine::Map::Install();
            engine::Note::Install();
            engine::SettingsMenu::Register();
            logger::info("Started");
        } else if (a_msg->type == SKSE::MessagingInterface::kPostLoadGame || a_msg->type == SKSE::MessagingInterface::kNewGame) {
            engine::Note::Give();
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::InitInfo info{};
    info.logLevel = REX::ELogLevel::Info;
    SKSE::Init(a_skse, info);
    logger::info("Ink Map {}.{}.{}, runtime {}, built {} {}", Version::MAJOR, Version::MINOR, Version::PATCH, REL::Module::get().version(), __DATE__, __TIME__);
    Settings::Get().Load();
    engine::Atlas::Install();
    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        logger::critical("Failed to register messaging listener");
        return false;
    }
    return true;
}
