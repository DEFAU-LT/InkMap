#include "engine/Cursor.h"

namespace engine::Cursor
{
    namespace
    {
        std::atomic<bool> g_shown{ false };

        class Menu final : public RE::IMenu
        {
        public:
            Menu()
            {
                menuFlags.set(Flag::kUsesCursor, Flag::kUsesMenuContext, Flag::kAllowSaving);
                inputContext = Context::kMenuMode;
                if (auto* scaleform = RE::BSScaleformManager::GetSingleton()) {
                    scaleform->LoadMovie(this, uiMovie, "InkMap/InkMapCursor");
                }
            }

            static RE::IMenu* Create() { return new Menu(); }

            RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& a_message) override
            {
                switch (*a_message.type) {
                case RE::UI_MESSAGE_TYPE::kShow:
                    g_shown = true;
                    return RE::UI_MESSAGE_RESULTS::kHandled;
                case RE::UI_MESSAGE_TYPE::kHide:
                case RE::UI_MESSAGE_TYPE::kForceHide:
                    g_shown = false;
                    return RE::UI_MESSAGE_RESULTS::kHandled;
                default:
                    return RE::IMenu::ProcessMessage(a_message);
                }
            }
        };
    }

    void Register()
    {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->Register(kMenuName, Menu::Create);
            logger::info("Cursor: menu registered");
        }
    }

    void Show()
    {
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(kMenuName, RE::UI_MESSAGE_TYPE::kShow, nullptr);
        }
    }

    void Hide()
    {
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(kMenuName, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
    }

    bool IsShown() { return g_shown; }
}
