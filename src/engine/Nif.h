#pragma once

// A building's real shape, from its model file (meshes\...nif, read through the game's own file
// system, so BSAs and loose files alike), cut like a floor plan: the triangles crossing a slice at
// about chest height above the model's main floor (its walls; a house on stilts: above its floor, not
// its base), and those wholly above it (roofs, bridges,
// anything overhead), flattened onto the ground, in the model's own space (its nodes' transforms
// applied). Floors and ground slabs below the slice are left out. Skyrim SE models only (BSTriShape); anything else, or a file
// that does not read cleanly: none, and the caller falls back to the reference's box. Cached by path.
namespace engine::Nif
{
    struct Tri
    {
        float ax, ay, az, bx, by, bz, cx, cy, cz;
    };

    struct Plan
    {
        std::vector<Tri> tris;   // all of them, in the model's space
        float            floor;  // its main floor's height (the largest level surface low in it), else its base
        bool             hasFloor;  // a floor was found (a house), not just its base (a wall, a rock)
    };

    inline constexpr float kCutLow = 40.0f;   // the slice: this far above the ground (or the floor)...
    inline constexpr float kCutHigh = 200.0f;  // ...to this

    // a_model: as the form gives it (relative to meshes\), any case. nullptr: not readable
    [[nodiscard]] std::shared_ptr<const Plan> Footprint(const std::string& a_model);
}
