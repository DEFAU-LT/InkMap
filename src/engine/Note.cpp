#include "engine/Note.h"

#include "DynamicBookFrameworkAPI.h"
#include "Settings.h"
#include "engine/Map.h"

namespace engine::Note
{
    namespace
    {
        constexpr RE::FormID       kLookID = 0x0F6931;  // Skyrim.esm "Have Need of Cynric": the plain note paper
        constexpr const char*      kTitle = "Ink Map";
        constexpr std::uint32_t    kVersion = 2;  // 2: the character's phrase

        DBF_API::IFramework1*           g_dbf{ nullptr };
        RE::TESObjectBOOK*              g_look{ nullptr };  // the note it is made to look like
        std::atomic<RE::TESObjectBOOK*> g_note{ nullptr };  // this save's note
        std::atomic<bool>  g_open{ false };    // our note's menu is up
        std::atomic<bool>  g_letGo{ false };   // the map erased: its hide goes through
        std::atomic<bool>  g_closing{ false }; // the map is erasing itself
        std::atomic<bool>  g_toMap{ false };   // closing for the game's map: it opens once the note is gone

        bool Ours()
        {
            auto* note = g_note.load();
            return note && RE::BookMenu::GetTargetForm() == note;
        }

        void StartClosing()
        {
            if (!g_closing) {
                g_closing = true;
                if (Settings::Get().debug) {
                    logger::info("Note: closing, the map erases itself first");
                }
                Map::CloseNote();
            }
        }


        // the turn, a_part of the way (0 - 1)
        RE::NiMatrix3 Turn(float a_part = 1.0f)
        {
            const float a = Settings::Get().noteTurn * a_part * std::numbers::pi_v<float> / 180.0f;
            const float c = std::cos(a), s = std::sin(a);
            RE::NiMatrix3 m{};
            const int     axis = Settings::Get().noteAxis;
            const int     i = (axis + 1) % 3, j = (axis + 2) % 3;
            m.entry[axis][axis] = 1.0f;
            m.entry[i][i] = c;
            m.entry[i][j] = -s;
            m.entry[j][i] = s;
            m.entry[j][j] = c;
            return m;
        }

        // the size the book menu gives the note, scaled before it is shown; put back when it closes
        RE::NiMatrix3 g_poseWas{};
        float         g_scaleWas{ 1.0f };
        bool          g_posed{ false };

        void Pose()
        {
            auto& rot = RE::BookMenu::GetDisplayRotation();
            auto& scale = RE::BookMenu::GetDisplayScale();
            g_poseWas = rot;
            g_scaleWas = scale;
            g_posed = true;
        }

        void Unpose()
        {
            if (g_posed) {
                RE::BookMenu::GetDisplayRotation() = g_poseWas;
                RE::BookMenu::GetDisplayScale() = g_scaleWas;
                g_posed = false;
            }
        }

        // the note on its side: its model's parts moved under a node of ours, turned about the note's own
        // axis. The menu places and swings the model's root and the note's fold animates its parts;
        // neither touches our node, so it stays turned all the way in and out
        RE::NiAVObject*          g_turnedModel{ nullptr };
        RE::NiPointer<RE::NiNode> g_turnNode;
        float                    g_turnPart{ 0.0f };   // 0 upright - 1 on its side
        std::atomic<bool>        g_unturning{ false }; // closing: back upright, then the menu may close

        float g_waited{ 0.0f };  // since the note's menu opened

        float Ease(float a_t) { return a_t * a_t * (3.0f - 2.0f * a_t); }

        void Place(float a_part)
        {
            if (!g_turnNode) {
                return;
            }
            // 0 - 1 it turns on its side, 1 - 2 it grows to its size (once it is open)
            const float turn = Ease(std::clamp(a_part, 0.0f, 1.0f));
            const float grow = Ease(std::clamp(a_part - 1.0f, 0.0f, 1.0f));
            g_turnNode->local.rotate = Turn(turn);
            g_turnNode->local.scale = 1.0f + (Settings::Get().noteScale - 1.0f) * grow;
            RE::NiUpdateData data;
            g_turnNode->Update(data);
        }

        void LetGoNow()
        {
            g_unturning = false;
            g_letGo = true;
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
            }
        }

        void TurnNote(RE::BookMenu* a_menu, float a_seconds)
        {
            auto* model = a_menu->GetRuntimeData().bookModel.get();
            auto* root = model ? model->AsNode() : nullptr;
            if (root && model != g_turnedModel) {
                auto* turn = RE::NiNode::Create(static_cast<std::uint16_t>(root->GetChildren().size()));
                if (!turn) {
                    return;
                }
                turn->name = "InkMapTurn";
                std::vector<RE::NiPointer<RE::NiAVObject>> parts;
                for (auto& child : root->GetChildren()) {
                    if (child) {
                        parts.push_back(child);
                    }
                }
                for (auto& part : parts) {
                    root->DetachChild(part.get());
                    turn->AttachChild(part.get(), true);
                }
                root->AttachChild(turn, true);
                g_turnNode = RE::NiPointer<RE::NiNode>(turn);
                g_turnedModel = model;
                g_turnPart = 0.0f;
                g_waited = 0.0f;
                if (Settings::Get().debug) {
                    logger::info("Note: turning on its side ({} parts)", parts.size());
                }
            }
            if (!g_turnNode) {
                return;
            }
            // once the game has brought it up (0.45 s): it turns (0.5 s), then grows (0.4 s); closing, it
            // shrinks and turns back upright before it goes
            const float dt = std::clamp(a_seconds, 0.0f, 0.1f);
            g_waited += dt;
            if (g_waited < 0.45f && !g_unturning) {
                return;
            }
            const float step = dt / (g_turnPart < 1.0f ? 0.5f : 0.4f);
            if (g_unturning) {
                g_turnPart = std::max(0.0f, g_turnPart - step);
                Place(g_turnPart);
                if (g_turnPart <= 0.0f) {
                    LetGoNow();
                }
            } else if (!g_letGo && g_turnPart < 2.0f) {  // let go: it stays upright as it swings away
                g_turnPart = std::min(2.0f, g_turnPart + step);
                Place(g_turnPart);
                if (g_turnPart >= 2.0f) {
                    Map::NoteSettled();  // turned and grown: the cover's ink may come
                }
            }
        }

        // the book menu's bar at the bottom ("Turn Pages"): hidden over the map. true: found
        bool HideBar(RE::BookMenu* a_menu)
        {
            struct Hider : RE::GFxValue::ObjectVisitor
            {
                bool found{ false };
                int  depth{ 0 };
                void Visit(const char* a_name, const RE::GFxValue& a_val) override
                {
                    if (!a_val.IsDisplayObject()) {
                        return;
                    }
                    std::string name = a_name ? a_name : "";
                    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (name.find("bottom") != std::string::npos || name.find("buttonbar") != std::string::npos) {
                        RE::GFxValue clip = a_val;
                        clip.SetMember("_visible", RE::GFxValue(false));
                        found = true;
                    } else if (depth < 2) {  // the bar may sit inside the menu's main clip
                        ++depth;
                        a_val.VisitMembers(this);
                        --depth;
                    }
                }
            };
            Hider hider;
            RE::GFxValue root;
            if (auto* movie = a_menu->uiMovie.get(); movie && movie->GetVariable(&root, "_root") && root.IsObject()) {
                root.VisitMembers(&hider);
            }
            return hider.found;
        }
        int g_barTries{ 0 };

        // the book menu's messages: on our note, no cursor; Esc and the hide wait while the map erases
        // itself
        struct ProcessMessage
        {
            static RE::UI_MESSAGE_RESULTS Thunk(RE::BookMenu* a_this, RE::UIMessage& a_msg)
            {
                const auto type = *a_msg.type;
                if (type == RE::UI_MESSAGE_TYPE::kShow && Ours()) {
                    g_turnedModel = nullptr;
                    g_turnNode.reset();
                    g_unturning = false;
                    g_barTries = 0;
                    Pose();
                    const auto result = _original(a_this, a_msg);
                    a_this->menuFlags.set(RE::UI_MENU_FLAGS::kUsesCursor);  // the pointer: drag the map, wheel to zoom
                    if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                        queue->AddMessage(RE::CursorMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                    }
                    return result;
                }
                if (g_open && !g_letGo && Map::Asking()) {
                    // the phrase never written: nothing to erase; Esc closes it as any note, with the
                    // menu's own closing
                    const auto* events = RE::UserEvents::GetSingleton();
                    const bool  cancel = type == RE::UI_MESSAGE_TYPE::kUserEvent && a_msg.data && events &&
                                        static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr == events->cancel;
                    if (cancel || type == RE::UI_MESSAGE_TYPE::kHide) {
                        g_letGo = true;
                        Map::DropNote();
                        return _original(a_this, a_msg);
                    }
                }
                if (g_open && !g_letGo) {
                    if (type == RE::UI_MESSAGE_TYPE::kHide) {
                        StartClosing();
                        return RE::UI_MESSAGE_RESULTS::kHandled;
                    }
                    if (type == RE::UI_MESSAGE_TYPE::kUserEvent && a_msg.data) {
                        const auto* events = RE::UserEvents::GetSingleton();
                        const auto& name = static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr;
                        if (events && name == events->cancel) {
                            StartClosing();
                            return RE::UI_MESSAGE_RESULTS::kHandled;
                        }
                        if (Map::Asking()) {  // writing the phrase: the keys are letters, not the menu's
                            return RE::UI_MESSAGE_RESULTS::kHandled;
                        }
                        // the mouse buttons drag the map: no page turns on a one-page note
                        if (events && (name == events->prevPage || name == events->nextPage || name == events->leftEquip || name == events->rightEquip)) {
                            return RE::UI_MESSAGE_RESULTS::kHandled;
                        }
                    }
                }
                return _original(a_this, a_msg);
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };

        struct AdvanceMovie
        {
            static void Thunk(RE::BookMenu* a_this, float a_interval, std::uint32_t a_time)
            {
                _original(a_this, a_interval, a_time);
                if (Ours()) {
                    TurnNote(a_this, a_interval);
                    if (g_barTries < 90 && HideBar(a_this)) {
                        g_barTries = 90;
                    } else if (g_barTries < 90) {
                        ++g_barTries;
                    }
                }
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };

        class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!a_event || a_event->menuName != RE::BookMenu::MENU_NAME) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event->opening) {
                    if (Ours()) {
                        g_open = true;
                        g_letGo = false;
                        g_closing = false;
                        Map::OpenNote();
                    }
                } else if (g_open || g_posed) {
                    Unpose();
                    if (g_toMap.exchange(false)) {
                        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                            queue->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                        }
                    }
                    g_turnNode.reset();
                    g_turnedModel = nullptr;
                    g_open = false;
                    g_letGo = false;
                    g_closing = false;
                    Map::NoteGone();
                    // the pointer, shown over the note: hidden again unless a menu under it uses one (the inventory)
                    if (auto* ui = RE::UI::GetSingleton()) {
                        const bool wanted = std::ranges::any_of(ui->menuStack, [](const auto& a_menu) { return a_menu && a_menu->UsesCursor(); });
                        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                            queue->AddMessage(RE::CursorMenu::MENU_NAME, wanted ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
                        }
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    bool Connect()
    {
        DBF_API::Request request;
        request.version = 1;  // CreateBook and SetAccess: any Dynamic Book Framework 2
        SKSE::GetMessagingInterface()->Dispatch(DBF_API::kRequestMessage, &request, sizeof(request), DBF_API::kPluginName);
        g_dbf = request.api;
        if (g_dbf) {
            logger::info("Note: Dynamic Book Framework API v{}", g_dbf->Version());
        } else {
            logger::error("Note: Dynamic Book Framework not found: no note (the map opens over the HUD)");
        }
        return g_dbf != nullptr;
    }

    void Install()
    {
        if (!g_dbf) {
            return;
        }
        // the look: a plain vanilla note (read on the plain note paper); a note mod (Book Covers Skyrim...)
        // gives it its own look. If it is missing: Skyrim.esm's first note
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            g_look = data->LookupForm<RE::TESObjectBOOK>(kLookID, "Skyrim.esm");
            if (!g_look) {
                for (auto* book : data->GetFormArray<RE::TESObjectBOOK>()) {
                    const auto* file = book ? book->GetFile(0) : nullptr;
                    std::string model = book && book->GetModel() ? book->GetModel() : "";
                    std::ranges::transform(model, model.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
                    if (file && file->GetFilename() == "Skyrim.esm" && model.find("note") != std::string::npos) {
                        g_look = book;
                        break;
                    }
                }
            }
        }
        if (!g_look) {
            logger::error("Note: no note in Skyrim.esm to look like: no note (the map opens over the HUD)");
            return;
        }
        logger::info("Note: it looks like {:08X} ({})", g_look->GetFormID(), g_look->GetModel() ? g_look->GetModel() : "");
        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_BookMenu[0] };
        ProcessMessage::_original = vtable.write_vfunc(0x4, ProcessMessage::Thunk);
        AdvanceMovie::_original = vtable.write_vfunc(0x5, AdvanceMovie::Thunk);
        static MenuSink sink;
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        }
        logger::info("Note: ready");
    }

    void Give()
    {
        if (!g_dbf || !g_look) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([] {  // making books: main thread
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            if (!g_note.load()) {
                const auto id = g_dbf->CreateBook(g_look->GetFormID(), kTitle);
                auto*      note = id ? RE::TESForm::LookupByID<RE::TESObjectBOOK>(id) : nullptr;
                if (!note) {
                    logger::error("Note: Dynamic Book Framework could not make the note");
                    return;
                }
                g_dbf->SetAccess(id, DBF_API::Access::kReadOnly);  // the map's page: nothing to write in it
                g_note = note;
                logger::info("Note: made ({:08X})", id);
            }
            auto*      note = g_note.load();
            const auto counts = player->GetInventoryCounts([note](RE::TESBoundObject& a_object) { return &a_object == note; });
            if (counts.empty()) {
                player->AddObjectToContainer(note, nullptr, 1, nullptr);
                logger::info("Note: given to the player");
            }
        });
    }

    bool Available() { return g_dbf && g_look; }

    void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type)
    {
        auto*            note = g_note.load();
        const RE::FormID id = note ? note->GetFormID() : 0;
        const auto       phrase = Settings::Get().lastPhrase;
        const auto       len = static_cast<std::uint16_t>(std::min<std::size_t>(phrase.size(), 0xFFFF));
        if (!a_intfc->OpenRecord(a_type, kVersion) || !a_intfc->WriteRecordData(&id, sizeof(id)) || !a_intfc->WriteRecordData(&len, sizeof(len)) ||
            (len && !a_intfc->WriteRecordData(phrase.data(), len))) {
            logger::error("Note: could not save the note and the phrase");
        }
    }

    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
    {
        RE::FormID old = 0, id = 0;
        if ((a_version != 1 && a_version != 2) || a_intfc->ReadRecordData(&old, sizeof(old)) != sizeof(old)) {
            return;
        }
        if (old && a_intfc->ResolveFormID(old, id)) {
            auto* note = RE::TESForm::LookupByID<RE::TESObjectBOOK>(id);
            g_note = note;
            logger::info("Note: this save's note {:08X}{}", id, note ? "" : " is gone (a new one is made)");
        }
        std::uint16_t len = 0;
        if (a_version >= 2 && a_intfc->ReadRecordData(&len, sizeof(len)) == sizeof(len) && len) {
            std::string phrase(len, '\0');
            if (a_intfc->ReadRecordData(phrase.data(), len) == len) {
                Settings::Get().lastPhrase = phrase;
            }
        }
    }

    void Revert()
    {
        g_note = nullptr;
        Settings::Get().lastPhrase.clear();  // each character writes their own
    }

    void Open()
    {
        if (!g_note.load()) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([] {
            auto* ui = RE::UI::GetSingleton();
            if (auto* note = g_note.load(); note && ui && !ui->IsMenuOpen(RE::BookMenu::MENU_NAME)) {
                RE::BookMenu::OpenMenuFromBaseForm(note);
            }
        });
    }

    void Close()
    {
        if (!g_open) {
            return;
        }
        if (Map::Asking()) {  // the phrase never written: as Esc on any note, the menu closes its own way
            SKSE::GetTaskInterface()->AddUITask([] {
                if (const auto* events = RE::UserEvents::GetSingleton()) {
                    RE::BSUIMessageData::SendUIStringMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kUserEvent, events->cancel);
                }
            });
            return;
        }
        SKSE::GetTaskInterface()->AddUITask([] {
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
            }
        });
    }

    bool IsOpen() { return g_open; }

    RE::GFxMovieView* Movie()
    {
        if (!g_open) {
            return nullptr;
        }
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return nullptr;
        }
        const auto menu = ui->GetMenu<RE::BookMenu>();
        return menu ? menu->GetRuntimeData().book.get() : nullptr;
    }

    void ToGameMap()
    {
        SKSE::GetTaskInterface()->AddUITask([] {
            if (!g_open) {
                return;
            }
            g_toMap = true;
            LetGoNow();  // no erasing: straight to the game's map
        });
    }

    void LetGo(bool a_unturn)
    {
        if (!g_open) {
            return;
        }
        if (g_turnNode && a_unturn) {
            g_unturning = true;  // back upright first (AdvanceMovie), then it goes
        } else {
            LetGoNow();
        }
    }
}
