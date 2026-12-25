#include "Settings.h"

#include "SimpleIni.h"

namespace
{
    constexpr auto kPath = "Data/SKSE/Plugins/InkMap.ini";

    std::uint32_t Key(long a_value, std::uint32_t a_default, bool a_zeroOk)
    {
        if (a_zeroOk && a_value == 0) {
            return 0;
        }
        return a_value > 0 && a_value < 0x100 ? static_cast<std::uint32_t>(a_value) : a_default;
    }
}

void Settings::Load()
{
    CSimpleIniA ini;
    ini.SetUnicode();
    ini.LoadFile(kPath);
    debug = ini.GetBoolValue("General", "bDebug", debug);
    toggleKey = Key(ini.GetLongValue("General", "iToggleKey", static_cast<long>(toggleKey)), toggleKey, false);
    cursorKey = Key(ini.GetLongValue("General", "iCursorKey", static_cast<long>(cursorKey)), cursorKey, true);
    radius = std::clamp(static_cast<float>(ini.GetDoubleValue("General", "fRadius", radius)), 1000.0f, 40000.0f);
    startZoom = std::clamp(static_cast<float>(ini.GetDoubleValue("General", "fZoomOutside", startZoom)), 0.3f, 12.0f);
    interiorZoom = std::clamp(static_cast<float>(ini.GetDoubleValue("General", "fZoomInside", interiorZoom)), 0.3f, 12.0f);
    hideHud = ini.GetBoolValue("General", "bHideHUD", hideHud);
    useNote = ini.GetBoolValue("General", "bUseNote", useNote);
    askPhrase = ini.GetBoolValue("General", "bAskPhrase", askPhrase);
    useMapKey = ini.GetBoolValue("General", "bUseMapKey", useMapKey);
    rememberPhrase = ini.GetBoolValue("General", "bRememberPhrase", rememberPhrase);
    showPlaces = ini.GetBoolValue("General", "bShowPlaces", showPlaces);
    exactPhrase = ini.GetBoolValue("General", "bExactPhrase", exactPhrase);
    rotateMap = ini.GetBoolValue("General", "bRotateMap", rotateMap);
    noteTurn = std::clamp(static_cast<float>(ini.GetDoubleValue("General", "fNoteTurn", noteTurn)), -180.0f, 180.0f);
    noteAxis = std::clamp(static_cast<int>(ini.GetLongValue("General", "iNoteAxis", noteAxis)), 0, 2);
    noteScale = std::clamp(static_cast<float>(ini.GetDoubleValue("General", "fNoteScale", noteScale)), 0.3f, 6.0f);
    useNavmesh = ini.GetBoolValue("General", "bUseNavmesh", useNavmesh);
    useModels = ini.GetBoolValue("General", "bUseModels", useModels);
    scriptFont = ini.GetValue("Look", "sScriptFont", scriptFont.c_str());
    handFont = ini.GetValue("Look", "sCursiveFont", handFont.c_str());
    nameFont = ini.GetValue("Look", "sNameFont", nameFont.c_str());
    bannerFont = ini.GetValue("Look", "sRibbonFont", bannerFont.c_str());
    openPhrase = ini.GetValue("Text", "sOpenPhrase", openPhrase.c_str());
    closePhrase = ini.GetValue("Text", "sClosePhrase", closePhrase.c_str());
    subtitle = ini.GetValue("Text", "sSubtitle", subtitle.c_str());
    Save();
    logger::info("Settings: key 0x{:X}, cursor key 0x{:X}, radius {:.0f}", toggleKey, cursorKey, radius);
}

void Settings::Save() const
{
    CSimpleIniA ini;
    ini.SetUnicode();
    ini.SetBoolValue("General", "bDebug", debug, "; detailed logging in My Games\\Skyrim Special Edition\\SKSE\\InkMap.log");
    ini.SetLongValue("General", "iToggleKey", static_cast<long>(toggleKey),
        "; tap to open / close the map; hold it while the map is open for the cursor (drag to move the map, wheel to zoom,\n"
        "; right click to follow you again). A DirectX scan code (https://www.creationkit.com/index.php?title=Input_Script#DXScanCodes). Default 49 = N");
    ini.SetLongValue("General", "iCursorKey", static_cast<long>(cursorKey), "; 0: hold the map key for the cursor; else hold this key instead");
    ini.SetDoubleValue("General", "fRadius", radius, "; how far the map reaches at zoom 1, in game units from you to its top edge");
    ini.SetDoubleValue("General", "fZoomOutside", startZoom, "; the zoom it opens at outside (0.3 - 12)");
    ini.SetDoubleValue("General", "fZoomInside", interiorZoom, "; and in interiors");
    ini.SetBoolValue("General", "bHideHUD", hideHud, "; the compass and bars hidden while the map is open");
    ini.SetBoolValue("General", "bRotateMap", rotateMap, "; the map turns with you: the way you face is always up (the compass shows north)");
    ini.SetDoubleValue("General", "fNoteTurn", noteTurn, "; the note held on its side, in degrees (90: landscape; 0: upright)");
    ini.SetDoubleValue("General", "fNoteScale", noteScale, "; the note's size on screen, times the game's own");
    ini.SetLongValue("General", "iNoteAxis", noteAxis, "; the note model's axis it is turned about (0, 1, 2): change it if the note turns the wrong way");
    ini.SetBoolValue("General", "bShowPlaces", showPlaces, "; places on the world map drawn on the map: a \"?\" until you find them, then a little drawing of what they are");
    ini.SetBoolValue("General", "bUseMapKey", useMapKey, "; the game's map key (M) opens the ink map; pressed with the ink map open, the game's own map");
    ini.SetBoolValue("General", "bRememberPhrase", rememberPhrase, "; the phrase is asked once: afterwards the note writes it itself (kept with each character, in the save; Forget the phrase in the settings to be asked again)");
    ini.SetBoolValue("General", "bAskPhrase", askPhrase, "; the note opens blank: write a phrase and press Enter for the map to show (0: it shows at once)");
    ini.SetBoolValue("General", "bExactPhrase", exactPhrase, "; only sOpenPhrase (below, [Text]) wakes the map; 0: any words do");
    ini.SetBoolValue("General", "bUseNote", useNote, "; the map is drawn on a note (the Ink Map, in your inventory): the map key or reading it opens it like a book (0: over the HUD, you can walk with it)");
    ini.SetBoolValue("General", "bUseNavmesh", useNavmesh, "; the map drawn from where people can walk (the game's navmesh): streets, rooms and corridors, every level apart (0: the older drawing, from the buildings' 3D models)");
    ini.SetBoolValue("General", "bUseModels", useModels, "; buildings drawn in their real shape, from their 3D models (0: from their boxes, rougher)");
    ini.SetValue("Look", "sScriptFont", scriptFont.c_str(), "; the writing the walls are traced in (a font name from Interface\\fontconfig.txt)");
    ini.SetValue("Look", "sCursiveFont", handFont.c_str(), "; mixed into the walls' writing");
    ini.SetValue("Look", "sNameFont", nameFont.c_str(), "; the names of houses and shops");
    ini.SetValue("Look", "sRibbonFont", bannerFont.c_str(), "; names on the ribbons over people");
    ini.SetValue("Text", "sOpenPhrase", openPhrase.c_str(), "; written on the folded map before it opens");
    ini.SetValue("Text", "sClosePhrase", closePhrase.c_str(), "; written as it folds up again");
    ini.Delete("Text", "sLastPhrase");  // the phrase is kept with each character now (the save)
    ini.SetValue("Text", "sSubtitle", subtitle.c_str(), "; under the place's name");
    ini.SaveFile(kPath);
}
