#pragma once

// While the map key is held (the map open): a small menu of our own that only brings up the mouse
// cursor and takes the controls from the game (no looking around), so the map can be dragged and
// zoomed. Its movie is empty (InkMap/InkMapCursor.swf); the mouse is read in engine::Input.
namespace engine::Cursor
{
    inline constexpr std::string_view kMenuName = "InkMap Cursor";

    void Register();  // kDataLoaded
    void Show();      // any thread (queued)
    void Hide();
    [[nodiscard]] bool IsShown();
}
