#pragma once

// The map: open / close (the key), its movie in the HUD, and while it is open, a few times a second:
// the tiles around what it shows (engine::Atlas), the walkers, the place's name. The surveying of the
// cells around the player runs every second, open or not. UI thread, except the calls below (any
// thread: they queue).
namespace engine::Map
{
    void Install();  // kDataLoaded: the clock
    void Toggle();
    [[nodiscard]] bool IsOpen();

    // on the note (engine::Note): its menu opened; asked to close (the map erases itself, then
    // Note::LetGo); the menu is gone
    void OpenNote();
    void CloseNote();
    void NoteSettled();
    void DropNote();     // the note closed before the phrase was written: nothing to erase  // the note has finished opening (turned, grown)
    void NoteGone();

    // the note opened blank: the phrase being written (engine::Input), Enter wakes the map
    [[nodiscard]] bool Asking();
    void               TypeChar(std::uint32_t a_char);
    void               TypeBack();
    void               TypeEnter();

    // from the cursor (engine::Input): a_x, a_y, a_dx, a_dy are fractions of the screen
    void Pan(float a_dx, float a_dy);
    void Zoom(int a_steps, float a_x, float a_y);
    void Follow();  // back to following the player
}
