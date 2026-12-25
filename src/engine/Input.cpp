#include "engine/Input.h"

#include "Settings.h"
#include "engine/Cursor.h"
#include "engine/Map.h"
#include "engine/Note.h"

namespace engine::Input
{
    namespace
    {
        constexpr float kHoldSecs = 0.3f;  // the map key held this long (map open): the cursor

        // only out in the world: no menu that takes the keys (console, inventory, a book...)
        bool InGame()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && !ui->GameIsPaused() && !ui->IsMenuOpen(RE::Console::MENU_NAME);
        }

        // where the cursor is, as fractions of the screen
        bool CursorAt(float& a_x, float& a_y)
        {
            auto* cursor = RE::MenuCursor::GetSingleton();
            if (!cursor) {
                return false;
            }
            const auto& data = cursor->GetRuntimeData();
            const float w = data.screenWidthX > 1.0f ? data.screenWidthX : 1920.0f;
            const float h = data.screenWidthY > 1.0f ? data.screenWidthY : 1080.0f;
            a_x = data.cursorPosX / w;
            a_y = data.cursorPosY / h;
            return true;
        }

        // the keyboard key the game's map is on (M by default)
        std::uint32_t MapKey()
        {
            const auto* events = RE::UserEvents::GetSingleton();
            const auto* controls = RE::ControlMap::GetSingleton();
            return events && controls ? controls->GetMappedKey(events->quickMap.c_str(), RE::INPUT_DEVICE::kKeyboard) : 0xFF;
        }

        // the game's map key, out in the world: the ink map instead. Taken out of the input before the
        // game's menu controls see it (with the ink map open over the HUD: that closes, and the key goes
        // on to open the game's map as usual)
        struct MenuInput
        {
            static bool Ours(const RE::InputEvent* a_event)
            {
                const auto* button = a_event ? a_event->AsButtonEvent() : nullptr;
                const auto* events = RE::UserEvents::GetSingleton();
                return button && events && button->QUserEvent() == events->quickMap;
            }

            static RE::BSEventNotifyControl Thunk(RE::MenuControls* a_this, RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>* a_source)
            {
                auto* ui = RE::UI::GetSingleton();
                if (!a_event || !*a_event || !Settings::Get().useMapKey || !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME)) {
                    return _original(a_this, a_event, a_source);
                }
                bool       found = false;
                const bool wasOpen = Map::IsOpen();  // the ink map over the HUD
                for (auto* e = *a_event; e; e = e->next) {
                    if (Ours(e)) {
                        found = true;
                        if (e->AsButtonEvent()->IsDown()) {
                            if (Settings::Get().debug) {
                                logger::info("Input: the map key: {}", wasOpen ? "the game's map" : "the ink map");
                            }
                            Map::Toggle();
                        }
                    }
                }
                if (!found || wasOpen) {  // the ink map over the HUD closing: the game's map opens too
                    return _original(a_this, a_event, a_source);
                }
                // the rest of the input, without the map key
                std::vector<std::pair<RE::InputEvent*, RE::InputEvent*>> links;  // event, its next
                RE::InputEvent* head = nullptr;
                RE::InputEvent* tail = nullptr;
                for (auto* e = *a_event; e; e = e->next) {
                    links.emplace_back(e, e->next);
                }
                for (auto& [e, next] : links) {
                    if (Ours(e)) {
                        continue;
                    }
                    if (tail) {
                        tail->next = e;
                    } else {
                        head = e;
                    }
                    tail = e;
                }
                if (tail) {
                    tail->next = nullptr;
                }
                auto result = RE::BSEventNotifyControl::kContinue;
                if (head) {
                    RE::InputEvent* const list = head;
                    result = _original(a_this, &list, a_source);
                }
                for (auto& [e, next] : links) {  // as it was
                    e->next = next;
                }
                return result;
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };

        class Sink final : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
            {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                // writing the phrase on the blank note: the keys are its letters only. Nothing else hears
                // them (this sink is first in line): no game or mod shortcut fires while typing
                const bool typing = Note::IsOpen() && Map::Asking();
                bool       keys = false;
                for (auto* event = *a_event; event; event = event->next) {
                    if (typing && (event->GetDevice() == RE::INPUT_DEVICE::kKeyboard || event->GetEventType() == RE::INPUT_EVENT_TYPE::kChar)) {
                        keys = true;
                        if (const auto* key = event->AsButtonEvent(); key && key->IsDown() && key->GetIDCode() == 0x01) {
                            Note::Close();  // Esc: put the note away
                            continue;
                        }
                    }
                    if (Note::IsOpen() && Map::Asking()) {  // the blank note: writing the phrase
                        if (const auto* ch = event->AsCharEvent(); ch && event->GetEventType() == RE::INPUT_EVENT_TYPE::kChar) {
                            Map::TypeChar(ch->keyCode);
                            continue;
                        }
                        if (const auto* key = event->AsButtonEvent(); key && key->IsDown() && event->GetDevice() == RE::INPUT_DEVICE::kKeyboard) {
                            if (key->GetIDCode() == 0x1C || key->GetIDCode() == 0x9C) {  // Enter
                                Map::TypeEnter();
                                continue;
                            }
                            if (key->GetIDCode() == 0x0E) {  // Backspace
                                Map::TypeBack();
                                continue;
                            }
                        }
                        if (event->GetDevice() == RE::INPUT_DEVICE::kKeyboard) {
                            continue;  // the keys write; the map key too
                        }
                    }
                    if (event->GetEventType() == RE::INPUT_EVENT_TYPE::kMouseMove) {
                        Moved();
                        continue;
                    }
                    const auto* button = event->AsButtonEvent();
                    if (!button) {
                        continue;
                    }
                    if (Note::IsOpen()) {  // reading the note: the map key puts it away; the mouse is the map's
                        if (event->GetDevice() == RE::INPUT_DEVICE::kKeyboard && Settings::Get().useMapKey && button->GetIDCode() == MapKey() &&
                            button->IsDown()) {
                            Note::ToGameMap();  // the game's own map, from the ink one
                        } else if (event->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->GetIDCode() == Settings::Get().toggleKey && button->IsDown()) {
                            Map::Toggle();
                        } else if (event->GetDevice() == RE::INPUT_DEVICE::kMouse) {
                            Mouse(button);
                        }
                        continue;
                    }
                    if (event->GetDevice() == RE::INPUT_DEVICE::kKeyboard) {
                        Key(button);
                    } else if (event->GetDevice() == RE::INPUT_DEVICE::kMouse && cursorOn) {
                        Mouse(button);
                    }
                }
                return keys ? RE::BSEventNotifyControl::kStop : RE::BSEventNotifyControl::kContinue;
            }

        private:
            bool  keyDown{ false };     // the map key is down
            bool  openAtPress{ false }; // the map was open when it went down
            bool  cursorOn{ false };
            bool  dragging{ false };
            float lastX{ 0 }, lastY{ 0 };

            void CursorOn()
            {
                if (!cursorOn) {
                    Cursor::Show();
                    cursorOn = true;
                }
            }

            void CursorOff()
            {
                if (cursorOn) {
                    Cursor::Hide();
                    cursorOn = false;
                    dragging = false;
                }
            }

            void Key(const RE::ButtonEvent* a_button)
            {
                const auto& s = Settings::Get();
                const auto  id = a_button->GetIDCode();
                if (s.cursorKey != 0 && id == s.cursorKey) {  // a key of its own for the cursor
                    if (a_button->IsDown() && Map::IsOpen() && InGame()) {
                        CursorOn();
                    } else if (a_button->IsUp()) {
                        CursorOff();
                    }
                    return;
                }
                if (id != s.toggleKey) {
                    return;
                }
                if (a_button->IsDown()) {
                    if (!InGame() && !cursorOn) {
                        return;
                    }
                    keyDown = true;
                    openAtPress = Map::IsOpen();
                    if (!openAtPress) {
                        Map::Toggle();  // opens at once
                    }
                } else if (a_button->IsUp()) {
                    if (!keyDown) {
                        return;
                    }
                    keyDown = false;
                    if (cursorOn && s.cursorKey == 0) {
                        CursorOff();  // held for the cursor: the map stays
                    } else if (openAtPress) {
                        Map::Toggle();  // a tap on an open map: close it
                    }
                } else if (keyDown && openAtPress && s.cursorKey == 0 && a_button->HeldDuration() >= kHoldSecs && Map::IsOpen()) {
                    CursorOn();
                }
            }

            void Mouse(const RE::ButtonEvent* a_button)
            {
                const auto id = a_button->GetIDCode();
                float      x = 0, y = 0;
                if (!CursorAt(x, y)) {
                    return;
                }
                if (id == 0) {  // left: drag
                    if (a_button->IsDown()) {
                        dragging = true;
                        lastX = x;
                        lastY = y;
                    } else if (a_button->IsUp()) {
                        dragging = false;
                    }
                } else if (id == 1 && a_button->IsDown()) {  // right: follow the player again
                    Map::Follow();
                } else if ((id == 8 || id == 9) && a_button->IsPressed()) {  // the wheel
                    Map::Zoom(id == 8 ? 1 : -1, x, y);
                }
            }

            void Moved()
            {
                if (!(cursorOn || Note::IsOpen()) || !dragging) {
                    return;
                }
                float x = 0, y = 0;
                if (!CursorAt(x, y)) {
                    return;
                }
                if (x != lastX || y != lastY) {
                    Map::Pan(x - lastX, y - lastY);
                    lastX = x;
                    lastY = y;
                }
            }
        };
        Sink g_sink;
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> controls{ RE::VTABLE_MenuControls[0] };
        MenuInput::_original = controls.write_vfunc(0x1, MenuInput::Thunk);
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink<RE::InputEvent*>(&g_sink);
            // first in line: while the phrase is typed, the keys stop here
            auto* source = static_cast<RE::BSTEventSource<RE::InputEvent*>*>(input);
            RE::BSSpinLockGuard guard(source->lock);
            std::vector<RE::BSTEventSink<RE::InputEvent*>*> others;
            for (auto* sink : source->sinks) {
                if (sink != &g_sink) {
                    others.push_back(sink);
                }
            }
            if (others.size() + 1 == source->sinks.size()) {
                source->sinks.clear();
                source->sinks.push_back(&g_sink);
                for (auto* sink : others) {
                    source->sinks.push_back(sink);
                }
            }
            logger::info("Input: map key 0x{:X}", Settings::Get().toggleKey);
        }
    }
}
