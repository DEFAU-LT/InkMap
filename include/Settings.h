#pragma once

// InkMap.ini (Data/SKSE/Plugins). Rewritten with all keys on every start, so new settings appear with
// their defaults.
struct Settings
{
    static Settings& Get()
    {
        static Settings instance;
        return instance;
    }

    void Load();
    void Save() const;

    bool          debug = false;
    std::uint32_t toggleKey = 0x31;  // N: open / close the map (tap); held while open: the cursor
    std::uint32_t cursorKey = 0;     // 0: hold the map key for the cursor; else hold this key instead
    float         radius = 4500.0f;  // world units from the centre to the top / bottom edge at zoom 1
    float         startZoom = 3.0f;     // the zoom it opens at, outside
    float         interiorZoom = 6.0f;  // and inside
    bool          hideHud = true;    // the rest of the HUD hidden while the map is open
    bool          rotateMap = false;  // the map turns with the player: where they face is up
    float         noteTurn = 90.0f;   // the note turned on its side (degrees; 0: upright), the map with it
    int           noteAxis = 2;       // the note model's own axis it turns about (0 x, 1 y, 2 z)
    float         noteScale = 1.35f;  // the note's size, times the game's
    bool          showPlaces = true;  // the world map's places: "?" until found, then their sign
    bool          useMapKey = true;   // the game's map key (M) opens the ink map; pressed again there: the game's map
    bool          rememberPhrase = true;  // the phrase asked once; then the note writes it itself
    std::string   lastPhrase;             // this character's phrase (kept in the save: engine/Note)
    bool          askPhrase = true;   // the note opens blank: write a phrase, Enter, and the map shows
    bool          exactPhrase = false;  // only the opening phrase (sOpenPhrase) wakes it; else any words
    bool          useNote = true;     // the map is drawn on a note, read in the book menu (made by Dynamic Book Framework); false: over the HUD
    bool          useNavmesh = true;  // the map drawn from where people can walk (the navmesh); false: from the buildings' models
    bool          useModels = true;  // buildings drawn from their 3D models' shape (else their boxes)
    std::string   scriptFont = "$DragonFont";   // the walls' writing: script...
    std::string   handFont = "$HandwrittenFont";  // ...mixed with cursive
    std::string   nameFont = "$SkyrimBooks";    // the names of houses
    std::string   bannerFont = "$SkyrimBooks";  // names on the ribbons
    std::string   openPhrase = "Ink, wake. Show me who walks here.";
    std::string   closePhrase = "Ink, sleep. Forget what you saw.";
    std::string   subtitle = "Every step that falls here, set down in ink";
};
