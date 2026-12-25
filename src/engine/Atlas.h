#pragma once

// What the map remembers: every place the player has been, drawn into a coarse picture (one pixel per
// 32 game units: built, rock, water) and a few lists (trees, the names of houses), kept per worldspace
// or interior and saved with the game (the SKSE co-save). The cells around the player are read once
// each (Survey), whether the map is open or not. A tile is one exterior cell (4096 units, 128 x 128
// pixels); Build turns a tile into what the map draws: outlines traced around the built, rock and water
// pixels, smoothed and simplified, so a house of a dozen pieces becomes one shape.
// UI / main thread (Survey, Build, the lists); the save callbacks lock the same mutex.
namespace engine::Atlas
{
    inline constexpr float kTileUnits = 4096.0f;
    inline constexpr int   kTilePx = 128;  // 32 units a pixel: a house keeps its corners
    inline constexpr float kPxUnits = kTileUnits / kTilePx;

    using Key = std::int64_t;  // a tile: its x and y (cell coordinates)
    [[nodiscard]] Key MakeKey(int a_x, int a_y);
    [[nodiscard]] int KeyX(Key a_key);
    [[nodiscard]] int KeyY(Key a_key);

    struct Label
    {
        float       x{ 0 }, y{ 0 };
        std::string name;
        int         cell{ -1 };  // its square of the tile (Build)
    };

    // one tile, ready to draw; world coordinates. Lines: the square of the tile it lies in (0 - 63; -1:
    // always shown), then x, y, x, y... (rings: square, depth, points); points: x, y, square
    struct Geometry
    {
        std::vector<std::vector<float>> built, rock, water, overhead;
        std::vector<float>              trees, rockDots, waterDots;
        std::vector<std::vector<float>> rings;  // the walls' writing: depth (1 - 10), then x, y, x, y...
        std::vector<std::vector<float>> forest;  // around trees standing close together
        std::vector<std::vector<float>> stairs;  // flights of steps: outline and treads
        std::vector<std::vector<float>> roads;   // the sides of the roads and streets (outside)
        std::vector<Label>              labels;
    };

    struct TileState
    {
        Key           key{ 0 };
        std::uint32_t rev{ 0 };   // changes when it or a neighbour changes (its outlines may)
        std::uint32_t self{ 0 };  // changes when its own pixels or names change
    };

    void Install();  // SKSE serialization callbacks (plugin load)
    void Survey();   // the cells around the player not read yet

    // the space the player is in (0: none yet), and its name
    [[nodiscard]] std::uint64_t CurrentSpace(std::string* a_name = nullptr);
    // the tiles of a space within a_radius of (a_x, a_y), nearest first
    [[nodiscard]] std::vector<TileState> TilesNear(std::uint64_t a_space, float a_x, float a_y, float a_radius);
    [[nodiscard]] Geometry               Build(std::uint64_t a_space, Key a_key);
    // the squares of a tile (8 x 8, bit j * 8 + i) near where the player has been: shown; all inside
    [[nodiscard]] std::uint64_t ShownMask(std::uint64_t a_space, Key a_key);
    [[nodiscard]] std::uint32_t SeenRevision();  // changes when the player has seen more

    // the places on the world map near (a_x, a_y): known (found, can travel there) or not yet
    struct Place
    {
        RE::FormID  id{ 0 };
        float       x{ 0 }, y{ 0 };
        int         type{ 0 };  // RE::MARKER_TYPE
        bool        known{ false };
        std::string name;
    };
    [[nodiscard]] std::vector<Place> Places(std::uint64_t a_space, float a_x, float a_y, float a_radius);
}
