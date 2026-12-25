#include "engine/SettingsMenu.h"

#include "Settings.h"

// SKSEMenuFramework.h includes <windows.h>: keep it in this file only, after the game headers.
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#include <cfloat>  // FLT_MAX / FLT_MIN, used by the header

#include "../../external/SKSEMenuFramework/SKSEMenuFramework.h"

namespace engine::SettingsMenu
{
    namespace
    {
        namespace ImGui = ImGuiMCP;

        constexpr float kWidth = 320.0f;

        std::atomic<std::uint32_t*>           g_capturing{ nullptr };  // the key waiting for a press
        SKSEMenuFramework::Model::InputEvent* g_inputHook = nullptr;

        void Changed() { Settings::Get().Save(); }

        // a scan code as the player's keyboard labels it (keys are places on the keyboard: on AZERTY the
        // key at QWERTY's A is labelled Q)
        std::string KeyName(std::uint32_t a_code)
        {
            DWORD thread = 0;
            if (HWND window = ::GetForegroundWindow()) {
                thread = ::GetWindowThreadProcessId(window, nullptr);
            }
            const UINT vk = ::MapVirtualKeyExW(a_code, MAPVK_VSC_TO_VK, ::GetKeyboardLayout(thread));
            if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
                return std::string(1, static_cast<char>(vk));
            }
            static const std::unordered_map<std::uint32_t, const char*> names = {
                { 0x01, "Esc" }, { 0x0E, "Backspace" }, { 0x0F, "Tab" }, { 0x1C, "Enter" }, { 0x1D, "Left Ctrl" }, { 0x2A, "Left Shift" },
                { 0x36, "Right Shift" }, { 0x38, "Left Alt" }, { 0x39, "Space" }, { 0x3A, "Caps Lock" }, { 0x3B, "F1" }, { 0x3C, "F2" },
                { 0x3D, "F3" }, { 0x3E, "F4" }, { 0x3F, "F5" }, { 0x40, "F6" }, { 0x41, "F7" }, { 0x42, "F8" }, { 0x43, "F9" },
                { 0x44, "F10" }, { 0x57, "F11" }, { 0x58, "F12" }, { 0x9C, "Numpad Enter" }, { 0x9D, "Right Ctrl" }, { 0xB8, "Right Alt" },
                { 0xC7, "Home" }, { 0xC8, "Up" }, { 0xC9, "Page Up" }, { 0xCB, "Left" }, { 0xCD, "Right" }, { 0xCF, "End" },
                { 0xD0, "Down" }, { 0xD1, "Page Down" }, { 0xD2, "Insert" }, { 0xD3, "Delete" },
            };
            const auto it = names.find(a_code);
            return it != names.end() ? it->second : std::format("Key {}", a_code);
        }

        bool __stdcall OnInput(RE::InputEvent* a_event)
        {
            auto* target = g_capturing.load();
            if (!target || !a_event || a_event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                return false;
            }
            const auto* button = a_event->AsButtonEvent();
            if (!button || !button->IsDown()) {
                return true;  // swallow the rest while waiting for a key
            }
            const auto code = button->GetIDCode();
            g_capturing = nullptr;
            if (code != 0x01) {  // Esc cancels
                *target = code;
                Changed();
                logger::info("Settings menu: the map key is now 0x{:X}", code);
            }
            return true;
        }

        void Tooltip(const char* a_text)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", a_text);
            }
        }

        void KeyButton(const char* a_label, std::uint32_t& a_key, const char* a_tip)
        {
            ImGui::Text("%s", a_label);
            ImGui::SameLine(260.0f);
            const bool        waiting = g_capturing.load() == &a_key;
            const std::string text = waiting ? std::string("Press a key... (Esc cancels)") : KeyName(a_key);
            ImGui::PushID(a_label);
            if (ImGui::Button(text.c_str(), ImGui::ImVec2(200.0f, 0.0f))) {
                g_capturing = &a_key;
            }
            ImGui::PopID();
            Tooltip(a_tip);
        }

        bool Slider(const char* a_label, float& a_value, float a_min, float a_max, const char* a_format)
        {
            ImGui::SetNextItemWidth(kWidth);
            return ImGui::SliderFloat(a_label, &a_value, a_min, a_max, a_format);
        }

        bool SliderInt(const char* a_label, int& a_value, int a_min, int a_max)
        {
            ImGui::SetNextItemWidth(kWidth);
            return ImGui::SliderInt(a_label, &a_value, a_min, a_max);
        }

        void __stdcall RenderSettings()
        {
            auto& s = Settings::Get();

            ImGui::SeparatorText("Opening the map");
            KeyButton("Map key", s.toggleKey, "Opens and closes the map.");
            if (ImGui::Checkbox("The game's map key opens the ink map", &s.useMapKey)) {
                Changed();
            }
            Tooltip("M (or wherever your map is) opens the ink map; pressed with the ink map open, the game's own map.");
            if (ImGui::Checkbox("Draw the map on a note", &s.useNote)) {
                Changed();
            }
            Tooltip("On: the map is the Ink Map note in your inventory, read like a book (the game pauses).\nOff: it opens over the HUD and you can walk with it.");
            if (Slider("Note turned (degrees)", s.noteTurn, -180.0f, 180.0f, "%.0f")) {
                Changed();
            }
            Tooltip("90: held on its side, wide. 0: upright. Next time the note opens.");
            if (Slider("Note size", s.noteScale, 0.5f, 6.0f, "%.2f")) {
                Changed();
            }
            Tooltip("1: the size the game gives a note. Next time the note opens.");
            if (ImGui::Checkbox("Write a phrase to wake the map", &s.askPhrase)) {
                Changed();
            }
            Tooltip("The note opens blank: write, press Enter, and the map draws itself.");
            if (ImGui::Checkbox("Ask the phrase only once", &s.rememberPhrase)) {
                Changed();
            }
            Tooltip("After the first time the note writes your phrase itself. Each character has their own.");
            if (!s.lastPhrase.empty() && ImGui::Button("Forget the phrase")) {
                s.lastPhrase.clear();
                Changed();
            }
            if (!s.lastPhrase.empty()) {
                Tooltip("This character's phrase (each character has their own, kept in the save): the note asks again.");
            }
            if (ImGui::Checkbox("Only the opening phrase wakes it", &s.exactPhrase)) {
                Changed();
            }
            Tooltip("Off: any words do. On: the phrase set in InkMap.ini (sOpenPhrase); case and punctuation do not matter.");

            ImGui::SeparatorText("Finding your way");
            if (ImGui::Checkbox("Places: \"?\" until found", &s.showPlaces)) {
                Changed();
            }
            Tooltip("The world map's places near you drawn on the map: a question mark until you find them, then a little drawing of what they are (cave, fort, town...).");
            if (ImGui::Checkbox("The map turns with you", &s.rotateMap)) {
                Changed();
            }
            Tooltip("The way you face is always up; the compass rose shows where north is. Next time the map opens.");
            if (Slider("Zoom outside", s.startZoom, 0.3f, 12.0f, "%.1f")) {
                Changed();
            }
            if (Slider("Zoom inside", s.interiorZoom, 0.3f, 12.0f, "%.1f")) {
                Changed();
            }

            ImGui::SeparatorText("Drawing");
            if (ImGui::Checkbox("Draw from where people walk (navmesh)", &s.useNavmesh)) {
                Changed();
            }
            Tooltip("Off: the older drawing from the buildings' 3D models. New places only.");
            if (ImGui::Checkbox("Hide the HUD while the map is open", &s.hideHud)) {
                Changed();
            }

            ImGui::SeparatorText("Troubleshooting");
            if (ImGui::Checkbox("Extra logging", &s.debug)) {
                Changed();
            }
            Tooltip("More detail in InkMap.log.");
            ImGui::TextDisabled("Changes are saved to InkMap.ini at once.");
        }
    }

    void Register()
    {
        if (!SKSEMenuFramework::IsInstalled()) {
            logger::info("SKSE Menu Framework not installed: no in-game settings page (the ini still works)");
            return;
        }
        SKSEMenuFramework::SetSection("Ink Map");
        SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
        g_inputHook = SKSEMenuFramework::AddInputEvent(OnInput);
        logger::info("In-game settings added to SKSE Menu Framework");
    }
}
