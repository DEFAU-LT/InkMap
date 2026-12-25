#pragma once

// The Ink Map note: a book made by Dynamic Book Framework in each save (it looks like the game's plain
// note; kept in our co-save). Reading it opens the map on its page, in the game's book menu. The
// map is drawn into the menu's page movie (book.swf, rendered onto the note), so it lies on the paper.
// Closing (Esc, the map key) lets the map erase itself first; then the menu closes.
namespace engine::Note
{
    bool Connect();  // kPostPostLoad: Dynamic Book Framework (it makes the note)
    void Install();  // kDataLoaded: the note's look, the book menu hook, the menu events
    void Give();     // after a load or a new game: the note made if this save has none, one for the player

    void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type);
    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
    void Revert();

    [[nodiscard]] bool Available();  // Dynamic Book Framework is there to make the note
    void               Open();       // read the note (from the map key)
    void               Close();      // close the note's menu (the map erases itself first)
    [[nodiscard]] bool IsOpen();     // the note's menu is up

    // the page movie of the open note (nullptr: none)
    [[nodiscard]] RE::GFxMovieView* Movie();
    void                            LetGo(bool a_unturn = true);  // the map is erased: the menu may close now (false: as a plain note, still on its side)
    void                            ToGameMap();  // the map key on the note: put it away, the game's map instead
}
