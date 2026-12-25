#pragma once

// Reading the game: what a reference is on the map (a piece of a building, a rock, water, a tree) and
// where its footprint lies, and the people and animals walking about. World coordinates (game units,
// north +y). Main / UI thread.
namespace engine::Scan
{
    enum class Kind : int
    {
        kNone,
        kBuilt,  // buildings, walls, ruins: their pieces merge into outlines
        kRock,
        kWater,
        kTree,
        kStairs  // a flight of steps: drawn with its treads
    };

    // a reference's footprint: a turned rectangle
    struct Footprint
    {
        Kind  kind{ Kind::kNone };
        float x{ 0 }, y{ 0 };  // centre
        float w{ 0 }, h{ 0 };  // size along its own axes
        float angle{ 0 };      // radians, clockwise from north (the reference's own Z angle)
    };

    // the reference's model path (lower case, relative to meshes\\); empty: none
    [[nodiscard]] std::string Model(RE::TESObjectREFR* a_ref);

    // false: not drawn (clutter, plants, mountains, effects...)
    [[nodiscard]] bool Classify(RE::TESObjectREFR* a_ref, Footprint& a_out);

    // a door into an interior: the name of the house, shop or inn behind it. false: not such a door
    [[nodiscard]] bool DoorName(RE::TESObjectREFR* a_ref, std::string& a_name);

    enum class Walker : int
    {
        kPerson,
        kPlayer,
        kGuard,
        kHostile,
        kAnimal
    };

    struct Step
    {
        RE::FormID  id{ 0 };
        float       x{ 0 }, y{ 0 };
        float       heading{ 0 };  // radians, 0 = north, clockwise
        Walker      kind{ Walker::kPerson };
        bool        sneaking{ false };
        std::string name;
    };

    // everyone loaded within a_reach of (a_x, a_y), the player first
    [[nodiscard]] std::vector<Step> Walkers(float a_x, float a_y, float a_reach);

    // the name of where the player is: the location, else the cell or world
    [[nodiscard]] std::string PlaceName();

    // the callback of ForEachReference / ForEachReferenceInRange takes a pointer or a reference, by
    // CommonLib version
    template <class T>
    RE::TESObjectREFR* Ref(T&& a_ref)
    {
        if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>) {
            return a_ref;
        } else {
            return std::addressof(a_ref);
        }
    }
}
