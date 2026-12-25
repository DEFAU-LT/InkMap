#include "engine/Atlas.h"

#include <fstream>
#include <unordered_set>

#include "Settings.h"
#include "engine/Nif.h"
#include "engine/Note.h"
#include "engine/Scan.h"

namespace engine::Atlas
{
    namespace
    {
        constexpr std::uint32_t kUniqueID = 'INKM';
        constexpr std::uint32_t kRecord = 'SPCE';
        constexpr std::uint32_t kNoteRecord = 'NOTE';  // this save's Ink Map note (engine/Note)
        constexpr std::uint32_t kVersion = 12;  // 12: treads from the navmesh; 10 - 11 still read; older maps: read again
        constexpr std::uint64_t kInterior = 1ull << 32;  // space ids: an interior cell's form id, marked

        enum Bit : std::uint8_t
        {
            kBuilt = 1,
            kRock = 2,
            kWater = 4,
            kOverhead = 8,  // roofs, bridges: over the walls
            kWalk = 16,     // the navmesh: somewhere people walk (on any level)
            kRoad = 32      // the navmesh's preferred paths: the roads and streets people keep to
        };

        // one edge of where people can walk: a wall, a house's side, a cliff's foot. Units from the
        // tile's corner; the blocked side is on the left going a -> b
        struct Edge
        {
            std::int16_t ax, ay, bx, by, z;
            std::int16_t upper;  // 1: over another walkable level (a bridge, a walkway over a street)
        };
        static_assert(sizeof(Edge) == 12);

        // a building's box (its bounds, turned): closes a house where no one walks (its back, its
        // sides against the rock); drawn only where a door is. Units from the tile's corner
        struct Box
        {
            std::int16_t x, y, hw, hh, angle;  // angle: radians x 10000
        };
        static_assert(sizeof(Box) == 10);

        std::atomic<std::uint32_t> g_seenRev{ 0 };
        constexpr int kSeenCells = 8;  // where the player has been: 8 x 8 squares a tile (512 units)
        constexpr float kSeenUnits = kTileUnits / kSeenCells;

        struct Tile
        {
            std::array<std::uint8_t, kTilePx * kTilePx> px{};
            std::vector<std::uint8_t>                   trees;  // x, y pairs: units in the tile / 16
            std::vector<Edge>                           edges;  // the navmesh's edges whose middle is in the tile
            std::vector<Box>                            boxes;
            std::vector<Box>                            stairs;  // flights of steps (by their model): drawn as treads
            std::vector<Edge>                           treads;  // where the walkable floor climbs like stairs: a line a step
            std::uint64_t                               seen{ 0 };  // a bit a square (kSeenCells x kSeenCells)
        };

        struct Marker
        {
            float       x, y;
            int         type;
            std::string name;
        };

        struct Space
        {
            std::string                            name;
            std::unordered_map<Key, Tile>          tiles;
            std::set<std::int64_t>                 cells;  // read: exterior cell x, y (MakeKey); an interior: 0
            std::vector<Label>                     labels;
            std::unordered_map<Key, std::uint32_t> rev, self;
            // the places on the world map (map markers) read here: reference -> where, kind, name (not
            // saved: read again with the references)
            std::unordered_map<RE::FormID, Marker> markers;
            // houses' walls, found by rays from inside them (FindWalls; not saved: found again when near):
            // a door's label (x, y) -> its door's height, the wall points round it, the doors tried
            std::map<std::pair<int, int>, float>                             doorZ;
            std::map<std::pair<int, int>, std::vector<std::array<float, 2>>> walls;
            std::set<std::pair<int, int>>                                    wallsTried;
        };

        std::pair<int, int> LabelKey(const Label& a_l) { return { static_cast<int>(a_l.x), static_cast<int>(a_l.y) }; }

        std::mutex                                                          g_lock;
        std::unordered_map<std::uint64_t, Space>                            g_spaces;
        std::uint32_t                                                       g_counter = 0;
        std::uint64_t                                                       g_lastSpace = 0;
        std::unordered_set<RE::FormID>                                      g_seen;  // references read (this space, since the load)

        int FloorDiv(int a_value, int a_by) { return a_value >= 0 ? a_value / a_by : -((-a_value + a_by - 1) / a_by); }
        int Pix(float a_units) { return static_cast<int>(std::floor(a_units / kPxUnits)); }

        Key TileOf(float a_x, float a_y) { return MakeKey(static_cast<int>(std::floor(a_x / kTileUnits)), static_cast<int>(std::floor(a_y / kTileUnits))); }

        std::uint8_t Get(const Space& a_space, int a_gx, int a_gy)
        {
            const int tx = FloorDiv(a_gx, kTilePx), ty = FloorDiv(a_gy, kTilePx);
            const auto it = a_space.tiles.find(MakeKey(tx, ty));
            if (it == a_space.tiles.end()) {
                return 0;
            }
            return it->second.px[(a_gy - ty * kTilePx) * kTilePx + (a_gx - tx * kTilePx)];
        }

        void Bump(Space& a_space, Key a_key, bool a_self)
        {
            ++g_counter;
            const int x = KeyX(a_key), y = KeyY(a_key);
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    a_space.rev[MakeKey(x + dx, y + dy)] = g_counter;
                }
            }
            if (a_self) {
                a_space.self[a_key] = g_counter;
            }
        }

        // a footprint into the pixels: those whose centre falls inside it, grown by a_grow units (so
        // thin walls still mark a line of pixels)
        void Mark(Space& a_space, const Scan::Footprint& a_f, std::uint8_t a_bit, float a_grow, std::set<Key>& a_touched)
        {
            const float c = std::cos(a_f.angle), s = std::sin(a_f.angle);
            const float hw = a_f.w * 0.5f + a_grow, hh = a_f.h * 0.5f + a_grow;
            const float ex = std::abs(c) * hw + std::abs(s) * hh, ey = std::abs(s) * hw + std::abs(c) * hh;
            const int   gx0 = Pix(a_f.x - ex), gx1 = Pix(a_f.x + ex), gy0 = Pix(a_f.y - ey), gy1 = Pix(a_f.y + ey);
            for (int gy = gy0; gy <= gy1; ++gy) {
                for (int gx = gx0; gx <= gx1; ++gx) {
                    const float dx = (gx + 0.5f) * kPxUnits - a_f.x, dy = (gy + 0.5f) * kPxUnits - a_f.y;
                    const float lx = dx * c - dy * s, ly = dx * s + dy * c;
                    if (std::abs(lx) > hw || std::abs(ly) > hh) {
                        continue;
                    }
                    const int tx = FloorDiv(gx, kTilePx), ty = FloorDiv(gy, kTilePx);
                    const Key key = MakeKey(tx, ty);
                    auto&     px = a_space.tiles[key].px[(gy - ty * kTilePx) * kTilePx + (gx - tx * kTilePx)];
                    if (!(px & a_bit)) {
                        px |= a_bit;
                        a_touched.insert(key);
                    }
                }
            }
        }

        void AddTree(Space& a_space, float a_x, float a_y, std::set<Key>& a_touched)
        {
            const Key key = TileOf(a_x, a_y);
            auto&     tile = a_space.tiles[key];
            const int lx = std::clamp(static_cast<int>((a_x - KeyX(key) * kTileUnits) / 16.0f), 0, 255);
            const int ly = std::clamp(static_cast<int>((a_y - KeyY(key) * kTileUnits) / 16.0f), 0, 255);
            for (std::size_t i = 0; i + 1 < tile.trees.size(); i += 2) {
                if (std::abs(tile.trees[i] - lx) <= 1 && std::abs(tile.trees[i + 1] - ly) <= 1) {
                    return;  // already there (read again after a load)
                }
            }
            tile.trees.push_back(static_cast<std::uint8_t>(lx));
            tile.trees.push_back(static_cast<std::uint8_t>(ly));
            a_touched.insert(key);
        }

        std::uint64_t SpaceOf(RE::TESObjectCELL* a_cell)
        {
            if (!a_cell) {
                return 0;
            }
            if (a_cell->IsInteriorCell()) {
                return kInterior | a_cell->GetFormID();
            }
            auto* world = a_cell->GetRuntimeData().worldSpace;
            return world ? world->GetFormID() : 0;
        }

        std::string SpaceName(RE::TESObjectCELL* a_cell)
        {
            if (a_cell->IsInteriorCell()) {
                const char* name = a_cell->GetFullName();
                return name ? name : "";
            }
            auto*       world = a_cell->GetRuntimeData().worldSpace;
            const char* name = world ? world->GetFullName() : nullptr;
            return name ? name : "";
        }

        // --- a building's real shape: its 3D model's triangles seen from above -------------------------
        void MarkPixel(Space& a_space, int a_gx, int a_gy, std::uint8_t a_bit, std::set<Key>& a_touched)
        {
            const int tx = FloorDiv(a_gx, kTilePx), ty = FloorDiv(a_gy, kTilePx);
            const Key key = MakeKey(tx, ty);
            auto&     px = a_space.tiles[key].px[(a_gy - ty * kTilePx) * kTilePx + (a_gx - tx * kTilePx)];
            if (!(px & a_bit)) {
                px |= a_bit;
                a_touched.insert(key);
            }
        }

        // a triangle, flat on the ground: the pixels whose centre it covers, and those of its corners
        // (a thin one still leaves a mark)
        void MarkTriangle(Space& a_space, const RE::NiPoint3& a, const RE::NiPoint3& b, const RE::NiPoint3& c, std::uint8_t a_bit, std::set<Key>& a_touched)
        {
            const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            const int gx0 = Pix(std::min({ a.x, b.x, c.x })), gx1 = Pix(std::max({ a.x, b.x, c.x }));
            const int gy0 = Pix(std::min({ a.y, b.y, c.y })), gy1 = Pix(std::max({ a.y, b.y, c.y }));
            if ((gx1 - gx0) * (gy1 - gy0) > 400 * 400) {
                return;  // something enormous: not a building
            }
            const float s = area > 0 ? 1.0f : -1.0f;
            for (int gy = gy0; gy <= gy1 && std::abs(area) >= 1.0f; ++gy) {
                for (int gx = gx0; gx <= gx1; ++gx) {
                    const float px = (gx + 0.5f) * kPxUnits, py = (gy + 0.5f) * kPxUnits;
                    const float w0 = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) * s;
                    const float w1 = ((c.x - b.x) * (py - b.y) - (c.y - b.y) * (px - b.x)) * s;
                    const float w2 = ((a.x - c.x) * (py - c.y) - (a.y - c.y) * (px - c.x)) * s;
                    if (w0 >= 0 && w1 >= 0 && w2 >= 0) {
                        MarkPixel(a_space, gx, gy, a_bit, a_touched);
                    }
                }
            }
            // its edges too: a wall seen from above is only a line
            for (const auto& [p, q] : { std::pair{ &a, &b }, std::pair{ &b, &c }, std::pair{ &c, &a } }) {
                const float dx = q->x - p->x, dy = q->y - p->y;
                const int   n = std::max(1, static_cast<int>(std::ceil(std::max(std::abs(dx), std::abs(dy)) / (kPxUnits * 0.5f))));
                for (int i = 0; i <= n; ++i) {
                    MarkPixel(a_space, Pix(p->x + dx * i / n), Pix(p->y + dy * i / n), a_bit, a_touched);
                }
            }
        }

        // the reference's model file: its level triangles, placed like the reference (position, turn,
        // scale), marked as built. Only those within the reference's own bounds (grown a little): a
        // stray far piece of a model would otherwise spread over the whole map. false: no readable model
        // the ground's height outside (the terrain), cached in 256-unit squares for the survey
        std::unordered_map<std::int64_t, float> g_land;

        // where people walk: the loaded navmeshes, sampled every 64 units, each sample the heights of the
        // walkable surfaces over it (a street, a porch above it, a wall's walk above that). The cut is
        // taken above the surface a wall stands on, so a house on a stone base, the square, the city
        // wall's walk and a porch's roof all come out right whatever the terrain or the model's floor
        constexpr float kWalkStep = 64.0f;
        std::unordered_map<std::int64_t, std::vector<float>> g_walk;
        std::unordered_set<RE::FormID>                        g_walkRead;

        void AddWalkTriangle(const RE::NiPoint3& a_a, const RE::NiPoint3& a_b, const RE::NiPoint3& a_c)
        {
            const float d = (a_b.y - a_c.y) * (a_a.x - a_c.x) + (a_c.x - a_b.x) * (a_a.y - a_c.y);
            if (std::abs(d) < 1.0f) {
                return;  // on edge: no area seen from above
            }
            const int x0 = static_cast<int>(std::floor(std::min({ a_a.x, a_b.x, a_c.x }) / kWalkStep));
            const int x1 = static_cast<int>(std::floor(std::max({ a_a.x, a_b.x, a_c.x }) / kWalkStep));
            const int y0 = static_cast<int>(std::floor(std::min({ a_a.y, a_b.y, a_c.y }) / kWalkStep));
            const int y1 = static_cast<int>(std::floor(std::max({ a_a.y, a_b.y, a_c.y }) / kWalkStep));
            if ((x1 - x0) * (y1 - y0) > 4000) {
                return;
            }
            const float tol = 0.35f;  // samples a little outside count too: thin triangles still mark their cells
            for (int j = y0; j <= y1; ++j) {
                for (int i = x0; i <= x1; ++i) {
                    const float px = (i + 0.5f) * kWalkStep, py = (j + 0.5f) * kWalkStep;
                    const float u = ((a_b.y - a_c.y) * (px - a_c.x) + (a_c.x - a_b.x) * (py - a_c.y)) / d;
                    const float v = ((a_c.y - a_a.y) * (px - a_c.x) + (a_a.x - a_c.x) * (py - a_c.y)) / d;
                    const float w = 1.0f - u - v;
                    if (u < -tol || v < -tol || w < -tol) {
                        continue;
                    }
                    const float z = u * a_a.z + v * a_b.z + w * a_c.z;
                    auto&       list = g_walk[MakeKey(i, j)];
                    bool        close = false;
                    for (float h : list) {
                        if (std::abs(h - z) < 24.0f) {
                            close = true;
                            break;
                        }
                    }
                    if (!close && list.size() < 8) {
                        list.push_back(z);
                    }
                }
            }
        }

        // debug: every navmesh read, written out for a look at it outside the game
        // (My Games\...\SKSE\InkMapNavmesh.txt): "m id", "v x y z", "t a b c n0 n1 n2" (n: the
        // neighbour across each edge, 65535 none), "p x y z" where the player was
        void DumpNavmesh(RE::NavMesh* a_mesh)
        {
            static bool started = false;
            const auto  dir = SKSE::log::log_directory();
            if (!dir) {
                return;
            }
            std::ofstream out(*dir / "InkMapNavmesh.txt", started ? std::ios::app : std::ios::trunc);
            started = true;
            if (!out) {
                return;
            }
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                const auto p = player->GetPosition();
                out << "p " << p.x << ' ' << p.y << ' ' << p.z << '\n';
            }
            out << "m " << std::hex << a_mesh->GetFormID() << std::dec << '\n';
            for (const auto& v : a_mesh->vertices) {
                out << "v " << v.location.x << ' ' << v.location.y << ' ' << v.location.z << '\n';
            }
            for (const auto& t : a_mesh->triangles) {
                out << "t " << t.vertices[0] << ' ' << t.vertices[1] << ' ' << t.vertices[2] << ' ' << t.triangles[0] << ' '
                    << t.triangles[1] << ' ' << t.triangles[2] << '\n';
            }
        }

        // the navmeshes read in this space, for the tests below: triangles, by 256-unit squares
        std::vector<std::array<float, 9>>                        g_tris;
        std::unordered_map<std::int64_t, std::vector<std::uint32_t>> g_triGrid;
        constexpr float                                          kTriCell = 256.0f;

        void AddTri(const RE::NiPoint3& a_a, const RE::NiPoint3& a_b, const RE::NiPoint3& a_c)
        {
            const auto id = static_cast<std::uint32_t>(g_tris.size());
            g_tris.push_back({ a_a.x, a_a.y, a_a.z, a_b.x, a_b.y, a_b.z, a_c.x, a_c.y, a_c.z });
            const int x0 = static_cast<int>(std::floor(std::min({ a_a.x, a_b.x, a_c.x }) / kTriCell));
            const int x1 = static_cast<int>(std::floor(std::max({ a_a.x, a_b.x, a_c.x }) / kTriCell));
            const int y0 = static_cast<int>(std::floor(std::min({ a_a.y, a_b.y, a_c.y }) / kTriCell));
            const int y1 = static_cast<int>(std::floor(std::max({ a_a.y, a_b.y, a_c.y }) / kTriCell));
            if ((x1 - x0 + 1) * (y1 - y0 + 1) > 400) {
                return;
            }
            for (int j = y0; j <= y1; ++j) {
                for (int i = x0; i <= x1; ++i) {
                    g_triGrid[MakeKey(i, j)].push_back(id);
                }
            }
        }

        // the walkable heights over (a_x, a_y): calls a_each(z) for each triangle there
        template <class F>
        void WalkHeights(float a_x, float a_y, F&& a_each)
        {
            const auto it = g_triGrid.find(MakeKey(static_cast<int>(std::floor(a_x / kTriCell)), static_cast<int>(std::floor(a_y / kTriCell))));
            if (it == g_triGrid.end()) {
                return;
            }
            for (const auto id : it->second) {
                const auto& t = g_tris[id];
                const float d = (t[4] - t[7]) * (t[0] - t[6]) + (t[6] - t[3]) * (t[1] - t[7]);
                if (std::abs(d) < 1e-3f) {
                    continue;
                }
                const float u = ((t[4] - t[7]) * (a_x - t[6]) + (t[6] - t[3]) * (a_y - t[7])) / d;
                const float v = ((t[7] - t[1]) * (a_x - t[6]) + (t[0] - t[6]) * (a_y - t[7])) / d;
                if (u < 0.0f || v < 0.0f || u + v > 1.0f) {
                    continue;
                }
                a_each(u * t[2] + v * t[5] + (1.0f - u - v) * t[8]);
            }
        }

        bool WalkableAt(float a_x, float a_y, float a_z, float a_tol)
        {
            bool found = false;
            WalkHeights(a_x, a_y, [&](float z) { found = found || std::abs(z - a_z) < a_tol; });
            return found;
        }

        // an edge with walkable ground on its blocked side too is no wall: the seam between two navmeshes
        bool Seam(float a_ax, float a_ay, float a_bx, float a_by, float a_z)
        {
            const float dx = a_bx - a_ax, dy = a_by - a_ay;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len < 1.0f) {
                return true;
            }
            const float nx = -dy / len * 10.0f, ny = dx / len * 10.0f;  // to the left: the blocked side
            return WalkableAt((a_ax + a_bx) * 0.5f + nx, (a_ay + a_by) * 0.5f + ny, a_z, 64.0f);
        }

        bool Upper(float a_x, float a_y, float a_z)
        {
            bool below = false;
            WalkHeights(a_x, a_y, [&](float z) { below = below || z < a_z - 150.0f; });
            return below;
        }

        // the walkable pixels of a triangle into the tiles
        void PaintWalk(Space& a_space, const RE::NiPoint3& a_a, const RE::NiPoint3& a_b, const RE::NiPoint3& a_c, std::set<Key>& a_touched, std::uint8_t a_bits = kWalk)
        {
            const float d = (a_b.y - a_c.y) * (a_a.x - a_c.x) + (a_c.x - a_b.x) * (a_a.y - a_c.y);
            if (std::abs(d) < 1.0f) {
                return;
            }
            const int gx0 = Pix(std::min({ a_a.x, a_b.x, a_c.x })), gx1 = Pix(std::max({ a_a.x, a_b.x, a_c.x }));
            const int gy0 = Pix(std::min({ a_a.y, a_b.y, a_c.y })), gy1 = Pix(std::max({ a_a.y, a_b.y, a_c.y }));
            if ((gx1 - gx0 + 1) * (gy1 - gy0 + 1) > 40000) {
                return;
            }
            for (int gy = gy0; gy <= gy1; ++gy) {
                for (int gx = gx0; gx <= gx1; ++gx) {
                    const float px = (gx + 0.5f) * kPxUnits, py = (gy + 0.5f) * kPxUnits;
                    const float u = ((a_b.y - a_c.y) * (px - a_c.x) + (a_c.x - a_b.x) * (py - a_c.y)) / d;
                    const float v = ((a_c.y - a_a.y) * (px - a_c.x) + (a_a.x - a_c.x) * (py - a_c.y)) / d;
                    if (u < 0.0f || v < 0.0f || u + v > 1.0f) {
                        continue;
                    }
                    const int tx = FloorDiv(gx, kTilePx), ty = FloorDiv(gy, kTilePx);
                    const Key key = MakeKey(tx, ty);
                    auto&     px8 = a_space.tiles[key].px[(gy - ty * kTilePx) * kTilePx + (gx - tx * kTilePx)];
                    if ((px8 & a_bits) != a_bits) {
                        px8 |= a_bits;
                        a_touched.insert(key);
                    }
                }
            }
        }

        // stairs, whatever they are made of: the walkable floor climbing as steeply as steps (about 25 -
        // 55 degrees) is crossed by a line at every step's height (contour lines of the slope)
        void Treads(Space& a_space, const RE::NiPoint3& a_a, const RE::NiPoint3& a_b, const RE::NiPoint3& a_c, bool a_inside, std::set<Key>& a_touched)
        {
            const float ux = a_b.x - a_a.x, uy = a_b.y - a_a.y, uz = a_b.z - a_a.z;
            const float vx = a_c.x - a_a.x, vy = a_c.y - a_a.y, vz = a_c.z - a_a.z;
            const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len < 1.0f) {
                return;
            }
            const float slope = std::acos(std::min(1.0f, std::abs(nz) / len)) * 180.0f / std::numbers::pi_v<float>;
            const float z0 = std::min({ a_a.z, a_b.z, a_c.z }), z1 = std::max({ a_a.z, a_b.z, a_c.z });
            if (slope < 25.0f || slope > 55.0f || z1 - z0 < 12.0f) {
                return;
            }
            if (!a_inside) {  // outside, a steep hillside isn't a staircase: only small, built-looking ramps
                const float x0 = std::min({ a_a.x, a_b.x, a_c.x }), x1 = std::max({ a_a.x, a_b.x, a_c.x });
                const float y0 = std::min({ a_a.y, a_b.y, a_c.y }), y1 = std::max({ a_a.y, a_b.y, a_c.y });
                if (x1 - x0 > 400.0f || y1 - y0 > 400.0f || z1 - z0 > 250.0f) {
                    return;
                }
            }
            constexpr float kStep = 16.0f;  // a step's height, about
            const RE::NiPoint3* p[3] = { &a_a, &a_b, &a_c };
            for (float level = std::ceil(z0 / kStep) * kStep; level < z1; level += kStep) {
                float pts[4];
                int   n = 0;
                for (int e = 0; e < 3 && n < 4; ++e) {
                    const auto& s = *p[e];
                    const auto& t = *p[(e + 1) % 3];
                    if ((s.z - level) * (t.z - level) < 0.0f) {
                        const float k = (level - s.z) / (t.z - s.z);
                        pts[n++] = s.x + (t.x - s.x) * k;
                        pts[n++] = s.y + (t.y - s.y) * k;
                    }
                }
                if (n < 4) {
                    continue;
                }
                const Key   key = TileOf((pts[0] + pts[2]) * 0.5f, (pts[1] + pts[3]) * 0.5f);
                const float bx = KeyX(key) * kTileUnits, by = KeyY(key) * kTileUnits;
                const auto  q = [](float a_v) { return static_cast<std::int16_t>(std::clamp(std::lround(a_v), -32000l, 32000l)); };
                const Edge e{ q(pts[0] - bx), q(pts[1] - by), q(pts[2] - bx), q(pts[3] - by), q(level), 0 };
                auto&      treads = a_space.tiles[key].treads;
                if (std::ranges::none_of(treads, [&](const Edge& o) { return o.ax == e.ax && o.ay == e.ay && o.bx == e.bx && o.by == e.by; })) {
                    treads.push_back(e);  // read again after a load: kept once
                    a_touched.insert(key);
                }
            }
        }

        struct WorldEdge
        {
            float ax, ay, bx, by, z;
        };

        // the navmeshes newly read: their triangles kept for the tests, painted, and their edges (those
        // not shared inside the mesh) kept as walls, unless walkable ground lies past them (a seam). The
        // edges kept before near them are tested again: a neighbour read now may show them to be seams
        void AddNavmeshes(Space& a_space, const std::vector<RE::NavMesh*>& a_meshes, bool a_inside, std::set<Key>& a_touched)
        {
            if (a_meshes.empty()) {
                return;
            }
            std::vector<WorldEdge> found;
            std::set<Key>          around;
            for (auto* mesh : a_meshes) {
                const auto& verts = mesh->vertices;
                std::map<std::pair<std::uint16_t, std::uint16_t>, int> shared;
                for (const auto& tri : mesh->triangles) {
                    const auto* v = tri.vertices;
                    if (v[0] >= verts.size() || v[1] >= verts.size() || v[2] >= verts.size()) {
                        continue;
                    }
                    AddTri(verts[v[0]].location, verts[v[1]].location, verts[v[2]].location);
                    Treads(a_space, verts[v[0]].location, verts[v[1]].location, verts[v[2]].location, a_inside, a_touched);
                    // the triangle's flags: a road (the paths people prefer), water (where they swim)
                    const auto flags = static_cast<std::uint16_t>(tri.triangleFlags.underlying());
                    std::uint8_t bits = kWalk;
                    if (flags & (1u << 6)) {
                        bits |= kRoad;
                    }
                    if (!a_inside && (flags & (1u << 9))) {
                        bits |= kWater;
                    }
                    PaintWalk(a_space, verts[v[0]].location, verts[v[1]].location, verts[v[2]].location, a_touched, bits);
                    for (int e = 0; e < 3; ++e) {
                        ++shared[std::minmax(v[e], v[(e + 1) % 3])];
                    }
                }
                for (const auto& tri : mesh->triangles) {
                    const auto* v = tri.vertices;
                    if (v[0] >= verts.size() || v[1] >= verts.size() || v[2] >= verts.size()) {
                        continue;
                    }
                    for (int e = 0; e < 3; ++e) {
                        if (shared[std::minmax(v[e], v[(e + 1) % 3])] != 1) {
                            continue;
                        }
                        RE::NiPoint3 a = verts[v[e]].location, b = verts[v[(e + 1) % 3]].location;
                        const auto&  c = verts[v[(e + 2) % 3]].location;
                        if ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) > 0.0f) {
                            std::swap(a, b);  // the triangle on the right, the blocked side on the left
                        }
                        found.push_back({ a.x, a.y, b.x, b.y, (a.z + b.z) * 0.5f });
                        const Key key = TileOf((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
                        for (int dy = -1; dy <= 1; ++dy) {
                            for (int dx = -1; dx <= 1; ++dx) {
                                around.insert(MakeKey(KeyX(key) + dx, KeyY(key) + dy));
                            }
                        }
                    }
                }
            }
            // the walls kept before, near the new meshes: seams now?
            for (const Key key : around) {
                const auto it = a_space.tiles.find(key);
                if (it == a_space.tiles.end() || it->second.edges.empty()) {
                    continue;
                }
                const float bx = KeyX(key) * kTileUnits, by = KeyY(key) * kTileUnits;
                auto&       edges = it->second.edges;
                const auto  before = edges.size();
                std::erase_if(edges, [&](const Edge& e) { return Seam(bx + e.ax, by + e.ay, bx + e.bx, by + e.by, e.z); });
                if (edges.size() != before) {
                    a_touched.insert(key);
                }
            }
            // outside, a navmesh ends at its cell's edge: an edge along it is the seam to a cell not read
            const auto onBorder = [&](const WorldEdge& w) {
                if (a_inside) {
                    return false;
                }
                const auto on = [](float a_v) {
                    const float r = std::fmod(std::abs(a_v), kTileUnits);
                    return r < 2.0f || r > kTileUnits - 2.0f;
                };
                return (on(w.ax) && on(w.bx) && std::abs(w.ax - w.bx) < 2.0f) || (on(w.ay) && on(w.by) && std::abs(w.ay - w.by) < 2.0f);
            };
            for (const auto& w : found) {
                if (onBorder(w) || Seam(w.ax, w.ay, w.bx, w.by, w.z)) {
                    continue;
                }
                const Key   key = TileOf((w.ax + w.bx) * 0.5f, (w.ay + w.by) * 0.5f);
                const float bx = KeyX(key) * kTileUnits, by = KeyY(key) * kTileUnits;
                const auto  q = [](float a_v) { return static_cast<std::int16_t>(std::clamp(std::lround(a_v), -32000l, 32000l)); };
                Edge        e{ q(w.ax - bx), q(w.ay - by), q(w.bx - bx), q(w.by - by), q(w.z),
                    static_cast<std::int16_t>(Upper((w.ax + w.bx) * 0.5f, (w.ay + w.by) * 0.5f, w.z) ? 1 : 0) };
                auto&       edges = a_space.tiles[key].edges;
                const bool  dup = std::ranges::any_of(edges, [&](const Edge& o) {
                    return o.ax == e.ax && o.ay == e.ay && o.bx == e.bx && o.by == e.by;
                });
                if (!dup) {
                    edges.push_back(e);
                    a_touched.insert(key);
                }
            }
        }

        void ReadNavmeshes(RE::TESObjectCELL* a_cell, std::vector<RE::NavMesh*>* a_new = nullptr)
        {
            if (!a_cell || !a_cell->IsAttached()) {
                return;
            }
            auto* array = a_cell->GetRuntimeData().navMeshes;
            if (!array) {
                return;
            }
            for (auto& ptr : array->navMeshes) {
                RE::NavMesh* mesh = ptr.get();
                if (!mesh || !g_walkRead.insert(mesh->GetFormID()).second) {
                    continue;
                }
                if (a_new) {
                    a_new->push_back(mesh);
                }
                if (Settings::Get().debug) {
                    DumpNavmesh(mesh);
                }
                const auto& verts = mesh->vertices;
                for (const auto& tri : mesh->triangles) {
                    if (tri.vertices[0] >= verts.size() || tri.vertices[1] >= verts.size() || tri.vertices[2] >= verts.size()) {
                        continue;
                    }
                    AddWalkTriangle(verts[tri.vertices[0]].location, verts[tri.vertices[1]].location, verts[tri.vertices[2]].location);
                }
            }
        }

        // the walkable surface a thing at height a_z stands on: the highest one not above it (a little
        // slack), at the point or, under a house (no navmesh inside it), the nearest around it
        bool Walk(float a_x, float a_y, float a_z, float& a_out)
        {
            const int cx = static_cast<int>(std::floor(a_x / kWalkStep)), cy = static_cast<int>(std::floor(a_y / kWalkStep));
            for (int r = 0; r <= 10; ++r) {
                bool  found = false;
                float best = -1e9f;
                for (int j = cy - r; j <= cy + r; ++j) {
                    for (int i = cx - r; i <= cx + r; ++i) {
                        if (r > 0 && std::abs(i - cx) != r && std::abs(j - cy) != r) {
                            continue;  // only the ring
                        }
                        const auto it = g_walk.find(MakeKey(i, j));
                        if (it == g_walk.end()) {
                            continue;
                        }
                        for (float h : it->second) {
                            if (h <= a_z + 48.0f && h > best) {
                                best = h;
                                found = true;
                            }
                        }
                    }
                }
                if (found) {
                    a_out = best;
                    return true;
                }
            }
            return false;
        }

        bool Land(float a_x, float a_y, float a_z, float& a_out)
        {
            const auto key = MakeKey(static_cast<int>(std::floor(a_x / 256.0f)), static_cast<int>(std::floor(a_y / 256.0f)));
            if (const auto it = g_land.find(key); it != g_land.end()) {
                a_out = it->second;
                return a_out > -1e8f;
            }
            float h = -1e9f;
            auto* tes = RE::TES::GetSingleton();
            if (!tes || !tes->GetLandHeight(RE::NiPoint3(a_x, a_y, a_z + 2000.0f), h)) {
                h = -1e9f;
            }
            g_land[key] = h;
            a_out = h;
            return h > -1e8f;
        }

        // the reference's model, cut like a floor plan: what crosses a slice at chest height above the
        // ground under it (outside) or its own floor (inside: no terrain) is wall; what is wholly above
        // it is overhead (roofs, bridges); below it, floors and ground, left out. A rock: all of it.
        // Only parts within the reference's bounds (grown a little). false: no readable model
        bool MarkModel(Space& a_space, RE::TESObjectREFR* a_ref, bool a_rock, bool a_inside, std::set<Key>& a_touched)
        {
            const auto plan = Nif::Footprint(Scan::Model(a_ref));
            if (!plan) {
                return false;
            }
            const RE::NiPoint3 lo = a_ref->GetBoundMin(), hi = a_ref->GetBoundMax();
            const float        gx = (hi.x - lo.x) * 0.15f + 150.0f, gy = (hi.y - lo.y) * 0.15f + 150.0f;
            const float        scale = a_ref->GetScale(), z = a_ref->GetAngleZ();
            const float        c = std::cos(z), sn = std::sin(z);
            const RE::NiPoint3 pos = a_ref->GetPosition();
            const float        floor = pos.z + plan->floor * scale;
            const auto place = [&](float a_x, float a_y) {
                return RE::NiPoint3(pos.x + (a_x * c + a_y * sn) * scale, pos.y + (-a_x * sn + a_y * c) * scale, 0.0f);
            };
            int used = 0;
            std::size_t cut = 0, over = 0, walked = 0;
            for (const auto& t : plan->tris) {
                const float mx = (t.ax + t.bx + t.cx) / 3.0f, my = (t.ay + t.by + t.cy) / 3.0f;
                if (mx < lo.x - gx || mx > hi.x + gx || my < lo.y - gy || my > hi.y + gy) {
                    continue;
                }
                const auto  a = place(t.ax, t.ay), b = place(t.bx, t.by), cc = place(t.cx, t.cy);
                std::uint8_t bit = kRock;
                if (!a_rock) {
                    // the ground: the terrain under it, but a house standing on a stone base or a
                    // raised plaza is cut above its own floor (else it is all "overhead")
                    const float zl = pos.z + std::min({ t.az, t.bz, t.cz }) * scale;
                    const float zh = pos.z + std::max({ t.az, t.bz, t.cz }) * scale;
                    const float mxw = (a.x + b.x + cc.x) / 3.0f, myw = (a.y + b.y + cc.y) / 3.0f;
                    float       ground = floor;
                    float       land = 0.0f;
                    if (Walk(mxw, myw, zl, ground)) {
                        ++walked;
                    } else if (!a_inside && Land(mxw, myw, pos.z, land)) {
                        ground = plan->hasFloor ? std::max(land, floor) : land;
                    }
                    if (zh >= ground + Nif::kCutLow && zl <= ground + Nif::kCutHigh) {
                        bit = kBuilt;
                        ++cut;
                    } else if (zl > ground + Nif::kCutHigh) {
                        bit = kOverhead;
                        ++over;
                    } else {
                        continue;  // floor, ground
                    }
                }
                MarkTriangle(a_space, a, b, cc, bit, a_touched);
                ++used;
            }
            if (Settings::Get().debug && !a_rock) {
                float land = 0.0f;
                const bool hasLand = !a_inside && Land(pos.x, pos.y, pos.z, land);
                SKSE::log::info("  model {} at ({:.0f}, {:.0f}, {:.0f}) floor {:.0f}{} land {}: {} wall, {} overhead, {} on the navmesh",
                    Scan::Model(a_ref), pos.x, pos.y, pos.z, floor, plan->hasFloor ? "" : " (base)",
                    hasLand ? std::to_string(static_cast<int>(land)) : std::string("none"), cut, over, walked);
            }
            return used > 0;
        }

        // one reference into the map: its shape (its model's, else its box), a tree, or a door's name.
        // true: something was drawn
        bool Read(Space& a_space, RE::TESObjectREFR* a_ref, bool a_inside, std::set<Key>& a_touched, int& a_models)
        {
            if (const auto* marker = a_ref->extraList.GetByType<RE::ExtraMapMarker>(); marker && marker->mapData) {
                const auto  pos = a_ref->GetPosition();
                const char* title = marker->mapData->locationName.GetFullName();
                a_space.markers[a_ref->GetFormID()] = { pos.x, pos.y, static_cast<int>(marker->mapData->type.underlying()), title ? title : "" };
                return false;
            }
            std::string name;
            if (Scan::DoorName(a_ref, name)) {
                const auto pos = a_ref->GetPosition();
                const bool known = std::ranges::any_of(a_space.labels, [&](const Label& l) {
                    const float dx = l.x - pos.x, dy = l.y - pos.y;
                    return l.name == name && dx * dx + dy * dy < 2500.0f * 2500.0f;
                });
                for (const auto& l : a_space.labels) {  // its height, for the rays that find its walls
                    const float dx = l.x - pos.x, dy = l.y - pos.y;
                    if (l.name == name && dx * dx + dy * dy < 2500.0f * 2500.0f) {
                        a_space.doorZ.try_emplace(LabelKey(l), pos.z);
                    }
                }
                if (!known) {
                    a_space.doorZ.try_emplace(std::pair<int, int>{ static_cast<int>(pos.x), static_cast<int>(pos.y) }, pos.z);
                    a_space.labels.push_back({ pos.x, pos.y, name });
                    a_touched.insert(TileOf(pos.x, pos.y));
                }
                return true;
            }
            Scan::Footprint f;
            if (!Scan::Classify(a_ref, f)) {
                return false;
            }
            const bool models = Settings::Get().useModels;
            if (f.kind == Scan::Kind::kStairs) {
                if (Settings::Get().debug) {
                    logger::info("  stairs {} ({:.0f} x {:.0f})", Scan::Model(a_ref), f.w, f.h);
                }
                {
                    const Key   key = TileOf(f.x, f.y);
                    const float bx = KeyX(key) * kTileUnits, by = KeyY(key) * kTileUnits;
                    const Box   box{ static_cast<std::int16_t>(std::lround(f.x - bx)), static_cast<std::int16_t>(std::lround(f.y - by)),
                        static_cast<std::int16_t>(std::lround(f.w * 0.5f)), static_cast<std::int16_t>(std::lround(f.h * 0.5f)),
                        static_cast<std::int16_t>(std::lround(std::remainder(f.angle, 2.0f * std::numbers::pi_v<float>) * 10000.0f)) };
                    auto&       stairs = a_space.tiles[key].stairs;
                    if (std::ranges::none_of(stairs, [&](const Box& o) { return o.x == box.x && o.y == box.y; })) {
                        stairs.push_back(box);
                        a_touched.insert(key);
                    }
                    return true;
                }
            }
            if (f.kind == Scan::Kind::kBuilt && Settings::Get().useNavmesh) {
                // the navmesh's edges draw it; a building's box closes it where no one walks
                if (std::min(f.w, f.h) < 250.0f || std::max(f.w, f.h) > 6000.0f) {
                    return false;
                }
                const Key   key = TileOf(f.x, f.y);
                const float bx = KeyX(key) * kTileUnits, by = KeyY(key) * kTileUnits;
                const Box   box{ static_cast<std::int16_t>(std::lround(f.x - bx)), static_cast<std::int16_t>(std::lround(f.y - by)),
                    static_cast<std::int16_t>(std::lround(f.w * 0.5f)), static_cast<std::int16_t>(std::lround(f.h * 0.5f)),
                    static_cast<std::int16_t>(std::lround(std::remainder(f.angle, 2.0f * std::numbers::pi_v<float>) * 10000.0f)) };
                auto&       boxes = a_space.tiles[key].boxes;
                if (std::ranges::none_of(boxes, [&](const Box& o) { return o.x == box.x && o.y == box.y && o.hw == box.hw && o.hh == box.hh; })) {
                    boxes.push_back(box);
                    a_touched.insert(key);
                }
                return true;
            }
            switch (f.kind) {
            case Scan::Kind::kBuilt:
                if (models && MarkModel(a_space, a_ref, false, a_inside, a_touched)) {
                    ++a_models;
                } else {
                    Mark(a_space, f, kBuilt, 10.0f, a_touched);
                }
                break;
            case Scan::Kind::kRock:
                if (models && MarkModel(a_space, a_ref, true, a_inside, a_touched)) {
                    ++a_models;
                } else {
                    Mark(a_space, f, kRock, 0.0f, a_touched);
                }
                break;
            case Scan::Kind::kWater:
                Mark(a_space, f, kWater, 0.0f, a_touched);
                break;
            case Scan::Kind::kTree:
                AddTree(a_space, f.x, f.y, a_touched);
                break;
            default:
                return false;
            }
            return true;
        }

        // --- tracing ---------------------------------------------------------------------------------
        void Grow(std::vector<std::uint8_t>& a_mask, int a_w, bool a_dilate)
        {
            std::vector<std::uint8_t> out(a_mask.size(), 0);
            for (int j = 0; j < a_w; ++j) {
                for (int i = 0; i < a_w; ++i) {
                    bool any = false, all = true;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int  x = i + dx, y = j + dy;
                            const bool v = x >= 0 && y >= 0 && x < a_w && y < a_w && a_mask[y * a_w + x];
                            any = any || v;
                            all = all && v;
                        }
                    }
                    out[j * a_w + i] = (a_dilate ? any : all) ? 1 : 0;
                }
            }
            a_mask.swap(out);
        }

        using Pt = std::pair<int, int>;  // doubled pixel coordinates in the window

        float SegDist(const Pt& p, const Pt& a, const Pt& b)
        {
            const float dx = static_cast<float>(b.first - a.first), dy = static_cast<float>(b.second - a.second);
            const float px = static_cast<float>(p.first - a.first), py = static_cast<float>(p.second - a.second);
            const float l2 = dx * dx + dy * dy;
            if (l2 <= 0.0f) {
                return std::sqrt(px * px + py * py);
            }
            const float t = std::clamp((px * dx + py * dy) / l2, 0.0f, 1.0f);
            const float ex = px - t * dx, ey = py - t * dy;
            return std::sqrt(ex * ex + ey * ey);
        }

        void Simplify(const std::vector<Pt>& a_in, std::size_t a_lo, std::size_t a_hi, float a_eps, std::vector<bool>& a_keep)
        {
            if (a_hi <= a_lo + 1) {
                return;
            }
            float       best = -1.0f;
            std::size_t at = a_lo;
            for (std::size_t i = a_lo + 1; i < a_hi; ++i) {
                const float d = SegDist(a_in[i], a_in[a_lo], a_in[a_hi]);
                if (d > best) {
                    best = d;
                    at = i;
                }
            }
            if (best > a_eps) {
                a_keep[at] = true;
                Simplify(a_in, a_lo, at, a_eps, a_keep);
                Simplify(a_in, at, a_hi, a_eps, a_keep);
            }
        }

        // the outlines of a mask (a_w x a_w window, a_pad pixels of neighbours around the tile): marching
        // squares over the tile's own cells, chained into lines, simplified. a_ox, a_oy: the window's
        // first pixel, global
        std::vector<std::vector<float>> Trace(const std::vector<std::uint8_t>& a_mask, int a_w, int a_pad, int a_ox, int a_oy)
        {
            std::vector<std::pair<Pt, Pt>> segs;
            const auto at = [&](int i, int j) { return a_mask[j * a_w + i] ? 1 : 0; };
            for (int j = a_pad; j < a_pad + kTilePx; ++j) {
                for (int i = a_pad; i < a_pad + kTilePx; ++i) {
                    const int idx = at(i, j) | (at(i + 1, j) << 1) | (at(i + 1, j + 1) << 2) | (at(i, j + 1) << 3);
                    if (idx == 0 || idx == 15) {
                        continue;
                    }
                    const Pt B{ 2 * i + 1, 2 * j }, R{ 2 * i + 2, 2 * j + 1 }, T{ 2 * i + 1, 2 * j + 2 }, L{ 2 * i, 2 * j + 1 };
                    switch (idx) {
                    case 1: case 14: segs.push_back({ L, B }); break;
                    case 2: case 13: segs.push_back({ B, R }); break;
                    case 3: case 12: segs.push_back({ L, R }); break;
                    case 4: case 11: segs.push_back({ R, T }); break;
                    case 6: case 9:  segs.push_back({ B, T }); break;
                    case 7: case 8:  segs.push_back({ L, T }); break;
                    case 5:
                        segs.push_back({ L, B });
                        segs.push_back({ R, T });
                        break;
                    case 10:
                        segs.push_back({ B, R });
                        segs.push_back({ T, L });
                        break;
                    default: break;
                    }
                }
            }
            const auto pk = [](const Pt& p) { return (static_cast<std::int64_t>(p.first) << 32) ^ static_cast<std::uint32_t>(p.second); };
            std::unordered_map<std::int64_t, std::vector<std::size_t>> adj;
            for (std::size_t s = 0; s < segs.size(); ++s) {
                adj[pk(segs[s].first)].push_back(s);
                adj[pk(segs[s].second)].push_back(s);
            }
            std::vector<bool>               used(segs.size(), false);
            std::vector<std::vector<float>> lines;
            const auto walk = [&](std::size_t a_first, const Pt& a_start) {
                std::vector<Pt> pts{ a_start };
                std::size_t     s = a_first;
                Pt              cur = a_start;
                while (true) {
                    used[s] = true;
                    cur = segs[s].first == cur ? segs[s].second : segs[s].first;
                    pts.push_back(cur);
                    std::size_t next = SIZE_MAX;
                    for (const std::size_t n : adj[pk(cur)]) {
                        if (!used[n]) {
                            next = n;
                            break;
                        }
                    }
                    if (next == SIZE_MAX) {
                        break;
                    }
                    s = next;
                }
                float length = 0.0f;
                for (std::size_t i = 1; i < pts.size(); ++i) {
                    const float dx = static_cast<float>(pts[i].first - pts[i - 1].first), dy = static_cast<float>(pts[i].second - pts[i - 1].second);
                    length += std::sqrt(dx * dx + dy * dy);
                }
                const bool closed = pts.front() == pts.back();
                if (length < (closed ? 9.0f : 2.0f)) {
                    return;  // a speck
                }
                std::vector<bool> keep(pts.size(), false);
                keep.front() = keep.back() = true;
                if (closed && pts.size() > 3) {
                    keep[pts.size() / 2] = true;  // a loop: split it so it keeps its shape
                    Simplify(pts, 0, pts.size() / 2, 1.7f, keep);
                    Simplify(pts, pts.size() / 2, pts.size() - 1, 1.7f, keep);
                } else {
                    Simplify(pts, 0, pts.size() - 1, 1.7f, keep);
                }
                std::vector<float> line;
                for (std::size_t i = 0; i < pts.size(); ++i) {
                    if (keep[i]) {
                        line.push_back((a_ox + pts[i].first * 0.5f + 0.5f) * kPxUnits);
                        line.push_back((a_oy + pts[i].second * 0.5f + 0.5f) * kPxUnits);
                    }
                }
                lines.push_back(std::move(line));
            };
            for (std::size_t s = 0; s < segs.size(); ++s) {  // open lines first (they end at the tile's edge)
                if (used[s]) {
                    continue;
                }
                for (const Pt& end : { segs[s].first, segs[s].second }) {
                    if (!used[s] && adj[pk(end)].size() == 1) {
                        walk(s, end);
                    }
                }
            }
            for (std::size_t s = 0; s < segs.size(); ++s) {
                if (!used[s]) {
                    walk(s, segs[s].first);
                }
            }
            return lines;
        }

        // --- the navmesh's edges into lines ------------------------------------------------------------
        using FPt = std::pair<float, float>;

        void SimplifyF(const std::vector<FPt>& a_in, std::size_t a_lo, std::size_t a_hi, float a_eps, std::vector<bool>& a_keep)
        {
            if (a_hi <= a_lo + 1) {
                return;
            }
            const auto [ax, ay] = a_in[a_lo];
            const auto [bx, by] = a_in[a_hi];
            const float dx = bx - ax, dy = by - ay, len = std::sqrt(dx * dx + dy * dy);
            float       worst = -1.0f;
            std::size_t at = a_lo;
            for (std::size_t i = a_lo + 1; i < a_hi; ++i) {
                const float px = a_in[i].first - ax, py = a_in[i].second - ay;
                const float d = len > 1e-3f ? std::abs(px * dy - py * dx) / len : std::sqrt(px * px + py * py);
                if (d > worst) {
                    worst = d;
                    at = i;
                }
            }
            if (worst > a_eps) {
                a_keep[at] = true;
                SimplifyF(a_in, a_lo, at, a_eps, a_keep);
                SimplifyF(a_in, at, a_hi, a_eps, a_keep);
            }
        }

        // a tile's edges joined end to end (the blocked side stays on the left), specks and the gaps
        // around barrels and tables left out, simplified
        std::vector<std::vector<FPt>> Chain(const std::vector<std::array<float, 4>>& a_edges)
        {
            const auto pk = [](float a_x, float a_y) { return MakeKey(static_cast<int>(std::lround(a_x)), static_cast<int>(std::lround(a_y))); };
            std::unordered_map<Key, std::vector<std::size_t>> from;
            std::unordered_map<Key, int>                      into;
            for (std::size_t i = 0; i < a_edges.size(); ++i) {
                from[pk(a_edges[i][0], a_edges[i][1])].push_back(i);
                ++into[pk(a_edges[i][2], a_edges[i][3])];
            }
            std::vector<bool>             used(a_edges.size(), false);
            std::vector<std::vector<FPt>> out;
            const auto walk = [&](std::size_t a_first) {
                std::vector<FPt> pts{ { a_edges[a_first][0], a_edges[a_first][1] } };
                std::size_t      cur = a_first;
                while (true) {
                    used[cur] = true;
                    pts.emplace_back(a_edges[cur][2], a_edges[cur][3]);
                    std::size_t next = SIZE_MAX;
                    if (const auto it = from.find(pk(a_edges[cur][2], a_edges[cur][3])); it != from.end()) {
                        for (const auto n : it->second) {
                            if (!used[n]) {
                                next = n;
                                break;
                            }
                        }
                    }
                    if (next == SIZE_MAX) {
                        break;
                    }
                    cur = next;
                }
                float length = 0.0f;
                for (std::size_t i = 1; i < pts.size(); ++i) {
                    length += std::hypot(pts[i].first - pts[i - 1].first, pts[i].second - pts[i - 1].second);
                }
                const bool closed = std::hypot(pts.front().first - pts.back().first, pts.front().second - pts.back().second) < 2.0f;
                if (length < (closed ? 220.0f : 40.0f)) {
                    return;  // a post, a barrel's gap, a speck
                }
                std::vector<bool> keep(pts.size(), false);
                keep.front() = keep.back() = true;
                if (closed && pts.size() > 3) {
                    keep[pts.size() / 2] = true;
                    SimplifyF(pts, 0, pts.size() / 2, 8.0f, keep);
                    SimplifyF(pts, pts.size() / 2, pts.size() - 1, 8.0f, keep);
                } else {
                    SimplifyF(pts, 0, pts.size() - 1, 8.0f, keep);
                }
                std::vector<FPt> line;
                for (std::size_t i = 0; i < pts.size(); ++i) {
                    if (keep[i]) {
                        line.push_back(pts[i]);
                    }
                }
                out.push_back(std::move(line));
            };
            for (std::size_t i = 0; i < a_edges.size(); ++i) {  // open lines first: from where none leads in
                if (!used[i] && !into.contains(pk(a_edges[i][0], a_edges[i][1]))) {
                    walk(i);
                }
            }
            for (std::size_t i = 0; i < a_edges.size(); ++i) {
                if (!used[i]) {
                    walk(i);
                }
            }
            return out;
        }

        bool SeenCell(const Space& a_space, int a_cx, int a_cy)
        {
            const int  tx = FloorDiv(a_cx, kSeenCells), ty = FloorDiv(a_cy, kSeenCells);
            const auto it = a_space.tiles.find(MakeKey(tx, ty));
            return it != a_space.tiles.end() && (it->second.seen & (1ull << ((a_cy - ty * kSeenCells) * kSeenCells + (a_cx - tx * kSeenCells))));
        }

        // outside, the map shows only near where the player has been: a seen square, or one next to it
        // (under the fog that softens the edge)
        bool Shown(const Space& a_space, float a_x, float a_y)
        {
            const int cx = static_cast<int>(std::floor(a_x / kSeenUnits)), cy = static_cast<int>(std::floor(a_y / kSeenUnits));
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (SeenCell(a_space, cx + dx, cy + dy)) {
                        return true;
                    }
                }
            }
            return false;
        }

        // lines cut where they pass from one square of the tile to another, each piece starting with its
        // square (then a_skip values: a ring's depth, then the points). Pieces share their end points
        void Tag(std::vector<std::vector<float>>& a_lines, std::size_t a_skip, const std::function<int(float, float)>& a_cell)
        {
            std::vector<std::vector<float>> out;
            for (const auto& line : a_lines) {
                std::vector<float> cur;
                int                cell = -2;
                for (std::size_t i = a_skip; i + 1 < line.size(); i += 2) {
                    const int c = a_cell(line[i], line[i + 1]);
                    if (c != cell && !cur.empty()) {
                        cur.push_back(line[i]);  // to here: no gap between the pieces
                        cur.push_back(line[i + 1]);
                        if (cur.size() >= a_skip + 5) {
                            out.push_back(std::move(cur));
                        }
                        cur.clear();
                    }
                    if (cur.empty()) {
                        cell = c;
                        cur.push_back(static_cast<float>(c));
                        cur.insert(cur.end(), line.begin(), line.begin() + static_cast<std::ptrdiff_t>(a_skip));
                        if (i > a_skip) {  // from the last point
                            cur.push_back(line[i - 2]);
                            cur.push_back(line[i - 1]);
                        }
                    }
                    cur.push_back(line[i]);
                    cur.push_back(line[i + 1]);
                }
                if (cur.size() >= a_skip + 5) {
                    out.push_back(std::move(cur));
                }
            }
            a_lines = std::move(out);
        }

        // where a house's name goes: the middle of the building its door belongs to, else at the door
        Label Placed(const Space& a_space, const Label& a_label)
        {
            // drawn from the navmesh: the house is the blocked ground the door opens from
            const bool nav = Settings::Get().useNavmesh;
            const auto inBuilding = [&](int a_x, int a_y) {
                const auto v = Get(a_space, a_x, a_y);
                if (!nav) {
                    return (v & kBuilt) != 0;
                }
                const bool known = a_space.tiles.contains(MakeKey(FloorDiv(a_x, kTilePx), FloorDiv(a_y, kTilePx)));
                return known && !(v & kWalk);
            };
            const int gx = Pix(a_label.x), gy = Pix(a_label.y);
            int       sx = 0, sy = 0;
            bool      found = false;
            for (int r = 0; r <= 4 && !found; ++r) {
                for (int dy = -r; dy <= r && !found; ++dy) {
                    for (int dx = -r; dx <= r && !found; ++dx) {
                        if ((std::abs(dx) == r || std::abs(dy) == r) && inBuilding(gx + dx, gy + dy)) {
                            sx = gx + dx;
                            sy = gy + dy;
                            found = true;
                        }
                    }
                }
            }
            if (!found) {
                return a_label;
            }
            std::set<std::int64_t> seen;
            std::deque<Pt>         todo{ { sx, sy } };
            seen.insert(MakeKey(sx, sy));
            double cx = 0, cy = 0;
            int    n = 0;
            while (!todo.empty()) {
                const auto [x, y] = todo.front();
                todo.pop_front();
                cx += x;
                cy += y;
                if (++n > 6000) {
                    return a_label;  // a whole town joined up: keep it at the door
                }
                for (const auto& [dx, dy] : { Pt{ 1, 0 }, Pt{ -1, 0 }, Pt{ 0, 1 }, Pt{ 0, -1 } }) {
                    if (inBuilding(x + dx, y + dy) && seen.insert(MakeKey(x + dx, y + dy)).second) {
                        todo.push_back({ x + dx, y + dy });
                    }
                }
            }
            return { static_cast<float>((cx / n + 0.5) * kPxUnits), static_cast<float>((cy / n + 0.5) * kPxUnits), a_label.name };
        }

        // --- saving -----------------------------------------------------------------------------------
        template <class T>
        bool Read(SKSE::SerializationInterface* a_intfc, T& a_value)
        {
            return a_intfc->ReadRecordData(std::addressof(a_value), sizeof(T)) == sizeof(T);
        }

        bool ReadString(SKSE::SerializationInterface* a_intfc, std::string& a_text)
        {
            std::uint16_t len = 0;
            if (!Read(a_intfc, len)) {
                return false;
            }
            a_text.resize(len);
            return len == 0 || a_intfc->ReadRecordData(a_text.data(), len) == len;
        }

        void Put(std::vector<std::uint8_t>& a_buf, const void* a_data, std::size_t a_size)
        {
            const auto* p = static_cast<const std::uint8_t*>(a_data);
            a_buf.insert(a_buf.end(), p, p + a_size);
        }

        template <class T>
        void Put(std::vector<std::uint8_t>& a_buf, const T& a_value)
        {
            Put(a_buf, std::addressof(a_value), sizeof(T));
        }

        void PutString(std::vector<std::uint8_t>& a_buf, const std::string& a_text)
        {
            const auto len = static_cast<std::uint16_t>(std::min<std::size_t>(a_text.size(), 0xFFFF));
            Put(a_buf, len);
            Put(a_buf, a_text.data(), len);
        }

        void OnSave(SKSE::SerializationInterface* a_intfc)
        {
            Note::Save(a_intfc, kNoteRecord);
            std::lock_guard lock(g_lock);
            std::size_t     bytes = 0;
            for (const auto& [id, space] : g_spaces) {
                std::vector<std::uint8_t> buf;
                Put(buf, id);
                PutString(buf, space.name);
                Put(buf, static_cast<std::uint32_t>(space.cells.size()));
                for (const auto cell : space.cells) {
                    Put(buf, cell);
                }
                Put(buf, static_cast<std::uint32_t>(space.tiles.size()));
                for (const auto& [key, tile] : space.tiles) {
                    Put(buf, static_cast<std::int32_t>(KeyX(key)));
                    Put(buf, static_cast<std::int32_t>(KeyY(key)));
                    std::vector<std::uint8_t> rle;  // runs: count, value
                    for (std::size_t i = 0; i < tile.px.size();) {
                        std::size_t n = 1;
                        while (i + n < tile.px.size() && n < 255 && tile.px[i + n] == tile.px[i]) {
                            ++n;
                        }
                        rle.push_back(static_cast<std::uint8_t>(n));
                        rle.push_back(tile.px[i]);
                        i += n;
                    }
                    Put(buf, static_cast<std::uint32_t>(rle.size()));
                    Put(buf, rle.data(), rle.size());
                    Put(buf, static_cast<std::uint32_t>(tile.trees.size()));
                    Put(buf, tile.trees.data(), tile.trees.size());
                    Put(buf, static_cast<std::uint32_t>(tile.edges.size()));
                    Put(buf, tile.edges.data(), tile.edges.size() * sizeof(Edge));
                    Put(buf, static_cast<std::uint32_t>(tile.boxes.size()));
                    Put(buf, tile.boxes.data(), tile.boxes.size() * sizeof(Box));
                    Put(buf, tile.seen);
                    Put(buf, static_cast<std::uint32_t>(tile.stairs.size()));
                    Put(buf, tile.stairs.data(), tile.stairs.size() * sizeof(Box));
                    Put(buf, static_cast<std::uint32_t>(tile.treads.size()));
                    Put(buf, tile.treads.data(), tile.treads.size() * sizeof(Edge));
                }
                Put(buf, static_cast<std::uint32_t>(space.labels.size()));
                for (const auto& label : space.labels) {
                    Put(buf, label.x);
                    Put(buf, label.y);
                    PutString(buf, label.name);
                }
                if (!a_intfc->WriteRecord(kRecord, kVersion, buf.data(), static_cast<std::uint32_t>(buf.size()))) {
                    logger::error("Atlas: could not save '{}'", space.name);
                }
                bytes += buf.size();
            }
            logger::info("Atlas: saved {} places ({} KB)", g_spaces.size(), bytes / 1024);
        }

        bool LoadSpace(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
        {
            std::uint64_t id = 0;
            Space         space;
            std::uint32_t cells = 0, tiles = 0, labels = 0;
            if (!Read(a_intfc, id) || !ReadString(a_intfc, space.name) || !Read(a_intfc, cells)) {
                return false;
            }
            for (std::uint32_t i = 0; i < cells; ++i) {
                std::int64_t cell = 0;
                if (!Read(a_intfc, cell)) {
                    return false;
                }
                space.cells.insert(cell);
            }
            if (!Read(a_intfc, tiles)) {
                return false;
            }
            for (std::uint32_t t = 0; t < tiles; ++t) {
                std::int32_t  x = 0, y = 0;
                std::uint32_t len = 0, trees = 0;
                if (!Read(a_intfc, x) || !Read(a_intfc, y) || !Read(a_intfc, len) || len > 2 * kTilePx * kTilePx) {
                    return false;
                }
                std::vector<std::uint8_t> rle(len);
                if (len && a_intfc->ReadRecordData(rle.data(), len) != len) {
                    return false;
                }
                Tile        tile;
                std::size_t at = 0;
                for (std::size_t i = 0; i + 1 < rle.size(); i += 2) {
                    for (std::size_t n = 0; n < rle[i] && at < tile.px.size(); ++n) {
                        tile.px[at++] = rle[i + 1];
                    }
                }
                if (!Read(a_intfc, trees) || trees > 1u << 20) {
                    return false;
                }
                tile.trees.resize(trees);
                if (trees && a_intfc->ReadRecordData(tile.trees.data(), trees) != trees) {
                    return false;
                }
                std::uint32_t edges = 0;
                if (!Read(a_intfc, edges) || edges > 1u << 20) {
                    return false;
                }
                tile.edges.resize(edges);
                const auto edgeBytes = static_cast<std::uint32_t>(edges * sizeof(Edge));
                if (edges && a_intfc->ReadRecordData(tile.edges.data(), edgeBytes) != edgeBytes) {
                    return false;
                }
                std::uint32_t boxes = 0;
                if (!Read(a_intfc, boxes) || boxes > 1u << 16) {
                    return false;
                }
                tile.boxes.resize(boxes);
                const auto boxBytes = static_cast<std::uint32_t>(boxes * sizeof(Box));
                if ((boxes && a_intfc->ReadRecordData(tile.boxes.data(), boxBytes) != boxBytes) || !Read(a_intfc, tile.seen)) {
                    return false;
                }
                if (a_version >= 11) {
                    std::uint32_t stairs = 0;
                    if (!Read(a_intfc, stairs) || stairs > 1u << 16) {
                        return false;
                    }
                    tile.stairs.resize(stairs);
                    const auto stairBytes = static_cast<std::uint32_t>(stairs * sizeof(Box));
                    if (stairs && a_intfc->ReadRecordData(tile.stairs.data(), stairBytes) != stairBytes) {
                        return false;
                    }
                }
                if (a_version >= 12) {
                    std::uint32_t treads = 0;
                    if (!Read(a_intfc, treads) || treads > 1u << 20) {
                        return false;
                    }
                    tile.treads.resize(treads);
                    const auto treadBytes = static_cast<std::uint32_t>(treads * sizeof(Edge));
                    if (treads && a_intfc->ReadRecordData(tile.treads.data(), treadBytes) != treadBytes) {
                        return false;
                    }
                }
                space.tiles.emplace(MakeKey(x, y), std::move(tile));
            }
            if (!Read(a_intfc, labels)) {
                return false;
            }
            for (std::uint32_t i = 0; i < labels; ++i) {
                Label label;
                if (!Read(a_intfc, label.x) || !Read(a_intfc, label.y) || !ReadString(a_intfc, label.name)) {
                    return false;
                }
                space.labels.push_back(std::move(label));
            }
            // the form id may have moved (load order)
            RE::FormID newID = 0;
            if (!a_intfc->ResolveFormID(static_cast<RE::FormID>(id & 0xFFFFFFFFu), newID)) {
                return true;  // its plugin is gone: forget it
            }
            id = (id & kInterior) | newID;
            for (const auto& [key, tile] : space.tiles) {
                Bump(space, key, true);
            }
            g_spaces[id] = std::move(space);
            return true;
        }

        void OnLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::lock_guard lock(g_lock);
            g_spaces.clear();
            g_seen.clear();
            g_walk.clear();
            g_walkRead.clear();
            g_tris.clear();
            g_triGrid.clear();
            g_lastSpace = 0;
            std::uint32_t type = 0, version = 0, length = 0;
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (type == kNoteRecord) {
                    Note::Load(a_intfc, version);
                } else if (type == kRecord && (version >= 10 && version <= kVersion) && !LoadSpace(a_intfc, version)) {
                    logger::error("Atlas: a saved place could not be read");
                }
            }
            logger::info("Atlas: loaded {} places", g_spaces.size());
        }

        void OnRevert(SKSE::SerializationInterface*)
        {
            Note::Revert();
            std::lock_guard lock(g_lock);
            g_spaces.clear();
            g_seen.clear();
            g_walk.clear();
            g_walkRead.clear();
            g_tris.clear();
            g_triGrid.clear();
            g_lastSpace = 0;
        }
    }

    Key MakeKey(int a_x, int a_y) { return (static_cast<std::int64_t>(a_x) << 32) | static_cast<std::uint32_t>(a_y); }
    int KeyX(Key a_key) { return static_cast<int>(a_key >> 32); }
    int KeyY(Key a_key) { return static_cast<int>(static_cast<std::int32_t>(a_key & 0xFFFFFFFF)); }

    void Install()
    {
        auto* intfc = SKSE::GetSerializationInterface();
        if (!intfc) {
            return;
        }
        intfc->SetUniqueID(kUniqueID);
        intfc->SetSaveCallback(OnSave);
        intfc->SetLoadCallback(OnLoad);
        intfc->SetRevertCallback(OnRevert);
    }

    namespace
    {
        // A house's walls, all round, by rays from inside it: the navmesh only says where people walk, and
        // where nobody walks (a house's back against a hill, a gap only the player uses) a house and
        // what is behind it ran together into one shape. From a point just inside the door (the side of
        // it no one walks), 48 rays go out level, at waist height; each stops at the first wall: the
        // house's own, from inside. Their ends, in turn round, are its outline. Main thread (Survey).
        bool FindWalls(const Space& a_space, RE::TESObjectCELL* a_cell, float a_x, float a_y, float a_z, std::vector<std::array<float, 2>>& a_out)
        {
            auto* world = a_cell ? a_cell->GetbhkWorld() : nullptr;
            if (!world) {
                return false;
            }
            // inside: of the points round the door, the one furthest into ground no one walks
            float sx = 0, sy = 0;
            int   bestScore = -1;
            for (int k = 0; k < 8; ++k) {
                const float a = k * std::numbers::pi_v<float> / 4.0f;
                const float px = a_x + std::cos(a) * 260.0f, py = a_y + std::sin(a) * 260.0f;
                if (Get(a_space, Pix(px), Pix(py)) & kWalk) {
                    continue;
                }
                int score = 0;  // how much round it is not walked either
                for (int j = 0; j < 8; ++j) {
                    const float b = j * std::numbers::pi_v<float> / 4.0f;
                    score += (Get(a_space, Pix(px + std::cos(b) * 160.0f), Pix(py + std::sin(b) * 160.0f)) & kWalk) ? 0 : 1;
                }
                if (score > bestScore) {
                    bestScore = score;
                    sx = px;
                    sy = py;
                }
            }
            if (bestScore < 5) {
                return false;  // no inside to stand in
            }
            const float sz = a_z + 110.0f;
            const float scale = RE::bhkWorld::GetWorldScale();
            constexpr int   kRays = 48;
            constexpr float kReach = 2600.0f;
            int             hits = 0;
            a_out.clear();
            RE::BSReadLockGuard lock(world->worldLock);
            for (int k = 0; k < kRays; ++k) {
                const float a = k * 2.0f * std::numbers::pi_v<float> / kRays;
                const float ex = sx + std::cos(a) * kReach, ey = sy + std::sin(a) * kReach;
                RE::bhkPickData pick;
                pick.rayInput.from = RE::hkVector4(sx * scale, sy * scale, sz * scale, 0.0f);
                pick.rayInput.to = RE::hkVector4(ex * scale, ey * scale, sz * scale, 0.0f);
                pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
                if (!world->PickObject(pick) || !pick.rayOutput.HasHit()) {
                    continue;
                }
                const float f = pick.rayOutput.hitFraction;
                if (f * kReach < 30.0f) {
                    continue;  // started inside something
                }
                a_out.push_back({ sx + (ex - sx) * f, sy + (ey - sy) * f });
                ++hits;
            }
            return hits >= kRays * 3 / 4;  // open on too many sides: not inside a house
        }
    }

    void Survey()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* tes = RE::TES::GetSingleton();
        auto* here = player ? player->GetParentCell() : nullptr;
        if (!tes || !here) {
            return;
        }
        const std::uint64_t id = SpaceOf(here);
        if (!id) {
            return;
        }
        std::lock_guard lock(g_lock);
        auto&           space = g_spaces[id];
        if (space.name.empty()) {
            space.name = SpaceName(here);
        }
        if (id != g_lastSpace) {
            g_seen.clear();  // through a door: its references are new
            g_walk.clear();
            g_walkRead.clear();
            g_tris.clear();
            g_triGrid.clear();
            g_lastSpace = id;
        }
        // everything loaded around the player (the cells' own references and the persistent ones: walls,
        // towers and doors are often those), each reference once; a few hundred a time, so no hitch
        std::set<Key> touched;
        int           read = 0, drawn = 0, models = 0;
        g_land.clear();
        // the walkable surfaces first: what is read below is cut above them
        std::vector<RE::NavMesh*> fresh;
        if (here->IsInteriorCell()) {
            ReadNavmeshes(here, &fresh);
        } else if (tes->gridCells) {
            const std::uint32_t n = tes->gridCells->length;
            for (std::uint32_t gx = 0; gx < n; ++gx) {
                for (std::uint32_t gy = 0; gy < n; ++gy) {
                    ReadNavmeshes(tes->gridCells->GetCell(gx, gy), &fresh);
                }
            }
        }
        if (Settings::Get().useNavmesh) {
            AddNavmeshes(space, fresh, here->IsInteriorCell(), touched);
        }
        tes->ForEachReferenceInRange(player, 12000.0f, [&](auto&& a_each) {
            auto* ref = Scan::Ref(a_each);
            if (!ref || !g_seen.insert(ref->GetFormID()).second) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            if (Read(space, ref, here->IsInteriorCell(), touched, models)) {
                ++drawn;
            }
            return ++read >= 400 ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
        });
        // houses near: their walls, by rays (two a time, each door once a visit)
        if (Settings::Get().useNavmesh && !here->IsInteriorCell()) {
            const auto pos = player->GetPosition();
            int        tried = 0;
            for (const auto& l : space.labels) {
                const auto key = LabelKey(l);
                const auto z = space.doorZ.find(key);
                if (tried >= 2 || z == space.doorZ.end() || space.wallsTried.contains(key) || std::hypot(l.x - pos.x, l.y - pos.y) > 4000.0f) {
                    continue;
                }
                space.wallsTried.insert(key);
                ++tried;
                std::vector<std::array<float, 2>> pts;
                const bool                        found = FindWalls(space, here, l.x, l.y, z->second, pts);
                if (found) {
                    for (const auto& p : pts) {
                        touched.insert(TileOf(p[0], p[1]));
                    }
                    space.walls[key] = std::move(pts);
                }
                if (Settings::Get().debug) {
                    logger::info("  walls of '{}': {}", l.name, found ? "found by rays" : "not found (no inside, or open on too many sides)");
                }
            }
        }
        for (const Key key : touched) {
            Bump(space, key, true);
        }
        // where the player has been: what the map may show (outside; an interior shows all of itself)
        if (!here->IsInteriorCell()) {
            const auto  pos = player->GetPosition();
            const float reach = 2500.0f;
            const int   c0x = static_cast<int>(std::floor((pos.x - reach) / kSeenUnits)), c1x = static_cast<int>(std::floor((pos.x + reach) / kSeenUnits));
            const int   c0y = static_cast<int>(std::floor((pos.y - reach) / kSeenUnits)), c1y = static_cast<int>(std::floor((pos.y + reach) / kSeenUnits));
            std::set<Key> grew;
            for (int cy = c0y; cy <= c1y; ++cy) {
                for (int cx = c0x; cx <= c1x; ++cx) {
                    const float dx = (cx + 0.5f) * kSeenUnits - pos.x, dy = (cy + 0.5f) * kSeenUnits - pos.y;
                    if (dx * dx + dy * dy > reach * reach) {
                        continue;
                    }
                    const int  tx = FloorDiv(cx, kSeenCells), ty = FloorDiv(cy, kSeenCells);
                    const Key  key = MakeKey(tx, ty);
                    const auto bit = 1ull << ((cy - ty * kSeenCells) * kSeenCells + (cx - tx * kSeenCells));
                    auto&      tile = space.tiles[key];
                    if (!(tile.seen & bit)) {
                        tile.seen |= bit;
                        grew.insert(key);
                    }
                }
            }
            if (!grew.empty()) {
                ++g_seenRev;  // the map shows more: Map sends the tiles' squares to show
            }
        }
        if (Settings::Get().debug && read > 0) {
            logger::info("Atlas: '{}': {} new references, {} drawn ({} by their models), {} tiles", space.name, read, drawn, models, touched.size());
        }
    }

    std::uint64_t CurrentSpace(std::string* a_name)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* here = player ? player->GetParentCell() : nullptr;
        if (!here) {
            return 0;
        }
        if (a_name) {
            *a_name = SpaceName(here);
        }
        return SpaceOf(here);
    }

    std::vector<TileState> TilesNear(std::uint64_t a_space, float a_x, float a_y, float a_radius)
    {
        std::vector<std::pair<float, TileState>> found;
        {
            std::lock_guard lock(g_lock);
            const auto      it = g_spaces.find(a_space);
            if (it == g_spaces.end()) {
                return {};
            }
            const auto& space = it->second;
            const float reach = a_radius + kTileUnits * 0.71f;
            for (const auto& [key, rev] : space.rev) {
                const float dx = (KeyX(key) + 0.5f) * kTileUnits - a_x, dy = (KeyY(key) + 0.5f) * kTileUnits - a_y;
                const float d2 = dx * dx + dy * dy;
                if (d2 > reach * reach) {
                    continue;
                }
                const auto  self = space.self.find(key);
                TileState   state{ key, rev, self == space.self.end() ? 0u : self->second };
                found.emplace_back(d2, state);
            }
        }
        std::ranges::sort(found, {}, &std::pair<float, TileState>::first);
        std::vector<TileState> out;
        out.reserve(found.size());
        for (const auto& [d, state] : found) {
            out.push_back(state);
        }
        return out;
    }

    std::uint32_t SeenRevision() { return g_seenRev; }

    std::vector<Place> Places(std::uint64_t a_space, float a_x, float a_y, float a_radius)
    {
        std::vector<Place> out;
        std::lock_guard    lock(g_lock);
        const auto         sit = g_spaces.find(a_space);
        if (sit == g_spaces.end()) {
            return out;
        }
        for (const auto& [id, m] : sit->second.markers) {
            const float dx = m.x - a_x, dy = m.y - a_y;
            if (dx * dx + dy * dy > a_radius * a_radius) {
                continue;
            }
            bool known = false;  // found: the player can travel there
            if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id)) {
                if (const auto* marker = ref->extraList.GetByType<RE::ExtraMapMarker>(); marker && marker->mapData) {
                    known = marker->mapData->flags.all(RE::MapMarkerData::Flag::kCanTravelTo);
                }
            }
            out.push_back({ id, m.x, m.y, m.type, known, m.name });
        }
        return out;
    }

    std::uint64_t ShownMask(std::uint64_t a_space, Key a_key)
    {
        if (a_space & kInterior) {
            return ~0ull;
        }
        std::lock_guard lock(g_lock);
        const auto      sit = g_spaces.find(a_space);
        if (sit == g_spaces.end()) {
            return 0;
        }
        std::uint64_t mask = 0;
        for (int j = 0; j < kSeenCells; ++j) {
            for (int i = 0; i < kSeenCells; ++i) {
                const float x = ((KeyX(a_key) * kSeenCells + i) + 0.5f) * kSeenUnits, y = ((KeyY(a_key) * kSeenCells + j) + 0.5f) * kSeenUnits;
                if (Shown(sit->second, x, y)) {
                    mask |= 1ull << (j * kSeenCells + i);
                }
            }
        }
        return mask;
    }

    Geometry Build(std::uint64_t a_space, Key a_key)
    {
        Geometry        geo;
        std::lock_guard lock(g_lock);
        const auto      sit = g_spaces.find(a_space);
        if (sit == g_spaces.end()) {
            return geo;
        }
        const Space& space = sit->second;
        const int    tx = KeyX(a_key), ty = KeyY(a_key);
        constexpr int kPad = 7;  // room for the walls grown around a room (interiors) and the closing
        constexpr int kW = kTilePx + 2 * kPad;
        const int     ox = tx * kTilePx - kPad, oy = ty * kTilePx - kPad;
        std::vector<std::uint8_t> window(kW * kW, 0);
        for (int j = 0; j < kW; ++j) {
            for (int i = 0; i < kW; ++i) {
                window[j * kW + i] = Get(space, ox + i, oy + j);
            }
        }
        const auto outline = [&](std::uint8_t a_bit, bool a_close) {
            std::vector<std::uint8_t> mask(window.size());
            for (std::size_t i = 0; i < window.size(); ++i) {
                mask[i] = (window[i] & a_bit) ? 1 : 0;
            }
            if (a_close) {  // join pieces with small gaps between them
                Grow(mask, kW, true);
                Grow(mask, kW, false);
            }
            return Trace(mask, kW, kPad, ox, oy);
        };
        // buildings, like a floor plan: the walls (cut at chest height) a little thickened, outlined, and
        // written in rings of script inside them, one ring a line of writing (32 units) further in: a thin
        // wall has one, the city's walls several. Rooms and yards stay empty. Over them, roofs, bridges
        // and arches as outlines of their own (drawn dashed)
        {
            std::vector<std::uint8_t> mask(window.size());
            for (std::size_t i = 0; i < window.size(); ++i) {
                mask[i] = (window[i] & kBuilt) ? 1 : 0;
            }
            Grow(mask, kW, true);
            Grow(mask, kW, false);
            Grow(mask, kW, true);  // the wall's thickness: a line of writing either side of the cut
            geo.built = Trace(mask, kW, kPad, ox, oy);
            std::vector<std::uint8_t> level = mask;
            for (int depth = 1; depth <= 4; ++depth) {
                Grow(level, kW, false);
                auto lines = Trace(level, kW, kPad, ox, oy);
                if (lines.empty()) {
                    break;
                }
                for (auto& line : lines) {
                    line.insert(line.begin(), static_cast<float>(depth));
                    geo.rings.push_back(std::move(line));
                }
            }
            geo.overhead = outline(kOverhead, true);
        }
        // drawn from the navmesh: its edges are the walls (over another level: dashed), and the writing
        // runs along them on the blocked side, a line of it every 32 units further in, stopping where
        // people walk again (a thin wall: one line, a house: rings to an empty heart)
        const bool inside = (a_space & kInterior) != 0;
        // the buildings with a door: their boxes, from this tile and its neighbours (world: centre, half
        // sizes, angle)
        struct WBox
        {
            float x, y, hw, hh, a;
        };
        std::vector<WBox>                                     houses, named;  // named: houses whose walls the rays found
        std::vector<const std::vector<std::array<float, 2>>*> wallLines;
        if (Settings::Get().useNavmesh) {
            // a house: the one box whose wall the door is on (each door picks the box whose edge is
            // nearest it), house-sized, and not walked inside. Any box merely near a door was taken
            // before: stalls, porches, crates, the town's walls and ground pieces drew squares over
            // everything
            std::vector<WBox> boxes, all;  // all: every box, for the log
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const auto it = space.tiles.find(MakeKey(tx + dx, ty + dy));
                    if (it == space.tiles.end()) {
                        continue;
                    }
                    const float bx = (tx + dx) * kTileUnits, by = (ty + dy) * kTileUnits;
                    for (const auto& b : it->second.boxes) {
                        all.push_back({ bx + b.x, by + b.y, static_cast<float>(b.hw), static_cast<float>(b.hh), b.angle / 10000.0f });
                        if (std::min(b.hw, b.hh) < 200 || std::max(b.hw, b.hh) > 1500) {
                            continue;  // 400 - 3000 across: a house, not a stall or a town wall
                        }
                        boxes.push_back({ bx + b.x, by + b.y, static_cast<float>(b.hw), static_cast<float>(b.hh), b.angle / 10000.0f });
                    }
                }
            }
            // how much of a box is ground people walk on (5 x 5 points inside it)
            const auto walkedPart = [&](const WBox& a_b) {
                const float c = std::cos(a_b.a), s = std::sin(a_b.a);
                int         walked = 0;
                for (int i = 1; i <= 5; ++i) {
                    for (int j = 1; j <= 5; ++j) {
                        const float u = (i / 6.0f * 2.0f - 1.0f) * a_b.hw, v = (j / 6.0f * 2.0f - 1.0f) * a_b.hh;
                        const float x = a_b.x + u * c + v * s, y = a_b.y - u * s + v * c;
                        walked += (Get(space, Pix(x), Pix(y)) & kWalk) ? 1 : 0;
                    }
                }
                return walked / 25.0f;
            };
            const auto gapTo = [](const WBox& a_w, float a_x, float a_y) {  // from a point to a box's outline (inside or out)
                const float c = std::cos(a_w.a), s = std::sin(a_w.a);
                const float lx = a_x - a_w.x, ly = a_y - a_w.y;
                const float u = std::abs(lx * c - ly * s), v = std::abs(lx * s + ly * c);
                return (u <= a_w.hw && v <= a_w.hh) ? std::min(a_w.hw - u, a_w.hh - v) : std::hypot(std::max(0.0f, u - a_w.hw), std::max(0.0f, v - a_w.hh));
            };
            constexpr float   kDoorGap = 400.0f;    // the door on the wall (or behind a porch, up steps)
            constexpr float   kWalkedMax = 0.36f;   // more walked than this: ground, a yard, a square; not a house
            std::vector<bool> taken(boxes.size(), false);
            const float       x0 = tx * kTileUnits - kTileUnits, y0 = ty * kTileUnits - kTileUnits;
            for (const auto& l : space.labels) {
                if (l.x < x0 - 1000.0f || l.x > x0 + 3 * kTileUnits + 1000.0f || l.y < y0 - 1000.0f || l.y > y0 + 3 * kTileUnits + 1000.0f) {
                    continue;
                }
                // the nearest house-sized box to the door that is not walked inside (a street piece or
                // the ground round a house can be nearer: it is passed over, not taken for the house)
                std::vector<std::pair<float, std::size_t>> byGap;
                for (std::size_t k = 0; k < boxes.size(); ++k) {
                    if (const float g = gapTo(boxes[k], l.x, l.y); g < kDoorGap) {
                        byGap.emplace_back(g, k);
                    }
                }
                std::sort(byGap.begin(), byGap.end());
                std::size_t best = SIZE_MAX;
                for (const auto& [g, k] : byGap) {
                    if (!taken[k] && walkedPart(boxes[k]) <= kWalkedMax) {
                        best = k;
                        break;
                    }
                }
                if (const auto w = space.walls.find(LabelKey(l)); w != space.walls.end()) {
                    wallLines.push_back(&w->second);  // its walls, found by rays: they, not its box
                    if (best != SIZE_MAX) {
                        taken[best] = true;
                        named.push_back(boxes[best]);  // its name still at the box's middle
                    }
                } else if (best != SIZE_MAX) {
                    taken[best] = true;
                    houses.push_back(boxes[best]);
                }
                // extra logging: once per door, the boxes round it and what was made of them
                static std::set<std::string> logged;
                if (Settings::Get().debug && logged.insert(l.name + std::to_string(static_cast<int>(l.x)) + std::to_string(static_cast<int>(l.y))).second) {
                    logger::info("  house '{}' at {:.0f}, {:.0f}: {}", l.name, l.x, l.y,
                        best != SIZE_MAX ? std::format("closed by the box at {:.0f}, {:.0f}", boxes[best].x, boxes[best].y) :
                        byGap.empty()     ? std::string("no house-sized box near its door") :
                                           std::string("every box near its door is walked inside"));
                    for (const auto& w : all) {
                        if (std::hypot(l.x - w.x, l.y - w.y) < std::max(w.hw, w.hh) + 800.0f) {
                            const bool sized = std::min(w.hw, w.hh) >= 200 && std::max(w.hw, w.hh) <= 1500;
                            logger::info("    box {:.0f} x {:.0f} at {:.0f}, {:.0f} turned {:.0f}: {:.0f} from the door, {:.0f}% walked{}", w.hw * 2, w.hh * 2, w.x, w.y, w.a * 57.29578f,
                                gapTo(w, l.x, l.y), walkedPart(w) * 100.0f, sized ? "" : " (not house-sized)");
                        }
                    }
                }
            }
        }
        if (const auto tile = space.tiles.find(a_key); Settings::Get().useNavmesh && tile != space.tiles.end()) {
            const float bx = tx * kTileUnits, by = ty * kTileUnits;
            std::vector<std::array<float, 4>> ground, upper;
            // the walls the rays found (round each house in turn: its inside on the left, as the navmesh's
            // edges have it); a ray that went out through a door or a window leaves a gap
            std::vector<std::array<float, 4>> wallSegs;
            for (const auto* w : wallLines) {
                const auto& pts = *w;
                for (std::size_t k = 0; k < pts.size(); ++k) {
                    const auto& a = pts[k];
                    const auto& b = pts[(k + 1) % pts.size()];
                    if (std::hypot(b[0] - a[0], b[1] - a[1]) <= 700.0f) {
                        wallSegs.push_back({ a[0], a[1], b[0], b[1] });
                    }
                }
            }
            const auto byWall = [&](float a_x, float a_y) {  // the navmesh's own line along a wall: the wall drawn instead
                for (const auto& w : wallSegs) {
                    const float dx = w[2] - w[0], dy = w[3] - w[1];
                    const float len2 = dx * dx + dy * dy;
                    const float t = len2 > 0 ? std::clamp(((a_x - w[0]) * dx + (a_y - w[1]) * dy) / len2, 0.0f, 1.0f) : 0.0f;
                    if (std::hypot(a_x - (w[0] + dx * t), a_y - (w[1] + dy * t)) < 140.0f) {
                        return true;
                    }
                }
                return false;
            };
            for (const auto& e : tile->second.edges) {
                const float ax = bx + e.ax, ay = by + e.ay, ex = bx + e.bx, ey = by + e.by;
                if (!e.upper && !wallSegs.empty() && byWall((ax + ex) * 0.5f, (ay + ey) * 0.5f)) {
                    continue;
                }
                (e.upper ? upper : ground).push_back({ ax, ay, ex, ey });
            }
            // a house's sides where no one walks (its back): its box, kept where the ground is not walked,
            // the inside on the left like the navmesh's edges
            for (const auto& h : houses) {
                const float c = std::cos(h.a), s = std::sin(h.a);
                const float lx[4] = { -h.hw, h.hw, h.hw, -h.hw }, ly[4] = { -h.hh, -h.hh, h.hh, h.hh };
                for (int k = 0; k < 4; ++k) {
                    const int   n = (k + 1) % 4;
                    const float ax = h.x + lx[k] * c + ly[k] * s, ay = h.y - lx[k] * s + ly[k] * c;
                    const float ex = h.x + lx[n] * c + ly[n] * s, ey = h.y - lx[n] * s + ly[n] * c;
                    const int   steps = std::max(1, static_cast<int>(std::hypot(ex - ax, ey - ay) / 24.0f));
                    for (int i = 0; i < steps; ++i) {
                        const float x0 = ax + (ex - ax) * i / steps, y0 = ay + (ey - ay) * i / steps;
                        const float x1 = ax + (ex - ax) * (i + 1) / steps, y1 = ay + (ey - ay) * (i + 1) / steps;
                        const float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f;
                        if (TileOf(mx, my) != a_key || (Get(space, Pix(mx), Pix(my)) & kWalk)) {
                            continue;
                        }
                        ground.push_back({ x0, y0, x1, y1 });
                    }
                }
            }
            // the walls the rays found: all of them (the navmesh's line beside them was left out above)
            for (const auto& w : wallSegs) {
                const float ax = w[0], ay = w[1], ex = w[2], ey = w[3];
                const int   steps = std::max(1, static_cast<int>(std::hypot(ex - ax, ey - ay) / 24.0f));
                for (int i = 0; i < steps; ++i) {
                    const float x0 = ax + (ex - ax) * i / steps, y0 = ay + (ey - ay) * i / steps;
                    const float x1 = ax + (ex - ax) * (i + 1) / steps, y1 = ay + (ey - ay) * (i + 1) / steps;
                    if (TileOf((x0 + x1) * 0.5f, (y0 + y1) * 0.5f) == a_key) {
                        ground.push_back({ x0, y0, x1, y1 });
                    }
                }
            }
            const auto flat = [](const std::vector<FPt>& a_pts) {
                std::vector<float> line;
                for (const auto& [x, y] : a_pts) {
                    line.push_back(x);
                    line.push_back(y);
                }
                return line;
            };
            const auto walkable = [&](float a_x, float a_y) {
                return (Get(space, Pix(a_x), Pix(a_y)) & kWalk) != 0;
            };
            for (const auto& pts : Chain(upper)) {
                geo.overhead.push_back(flat(pts));
            }
            // a small closed loop of edges is a hole cut in the navmesh round a tree trunk, a rock or a
            // post: not a wall (it drew a square round every tree)
            const auto obstacle = [](const std::vector<FPt>& a_pts) {
                if (a_pts.size() < 3 || std::hypot(a_pts.front().first - a_pts.back().first, a_pts.front().second - a_pts.back().second) > 40.0f) {
                    return false;
                }
                float x0 = a_pts[0].first, x1 = x0, y0 = a_pts[0].second, y1 = y0;
                for (const auto& [x, y] : a_pts) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                }
                return std::max(x1 - x0, y1 - y0) < 420.0f;
            };
            for (const auto& pts : Chain(ground)) {
                if (obstacle(pts)) {
                    continue;
                }
                geo.built.push_back(flat(pts));
                const std::size_t n = pts.size();
                std::vector<FPt>  normal(n);
                for (std::size_t i = 0; i < n; ++i) {
                    float nx = 0.0f, ny = 0.0f;
                    for (const std::size_t s : { i == 0 ? SIZE_MAX : i - 1, i + 1 < n ? i : SIZE_MAX }) {
                        if (s == SIZE_MAX) {
                            continue;
                        }
                        const float dx = pts[s + 1].first - pts[s].first, dy = pts[s + 1].second - pts[s].second;
                        const float len = std::hypot(dx, dy);
                        if (len > 1e-3f) {
                            nx += -dy / len;  // left: the blocked side
                            ny += dx / len;
                        }
                    }
                    const float len = std::hypot(nx, ny);
                    normal[i] = len > 1e-3f ? FPt{ nx / len, ny / len } : FPt{ 0.0f, 0.0f };
                }
                for (int depth = 1; depth <= (inside ? 10 : 4); ++depth) {  // inside: the writing fills what is not the rooms
                    const float      off = depth * kPxUnits - 8.0f;  // clear of the edge's own pixels
                    std::vector<FPt> ring;
                    const auto       flush = [&]() {
                        if (ring.size() >= 2) {
                            auto line = flat(ring);
                            line.insert(line.begin(), static_cast<float>(depth));
                            geo.rings.push_back(std::move(line));
                        }
                        ring.clear();
                    };
                    for (std::size_t i = 0; i < n; ++i) {
                        const FPt p{ pts[i].first + normal[i].first * off, pts[i].second + normal[i].second * off };
                        if (walkable(p.first, p.second)) {
                            flush();  // people walk here again: the wall ended
                            continue;
                        }
                        if (!ring.empty()) {
                            const float mx = (ring.back().first + p.first) * 0.5f, my = (ring.back().second + p.second) * 0.5f;
                            if (walkable(mx, my)) {
                                flush();
                            }
                        }
                        ring.push_back(p);
                    }
                    flush();
                }
            }
        }
        geo.rock = outline(kRock, true);
        geo.water = outline(kWater, true);
        if (!(a_space & kInterior)) {
            geo.roads = outline(kRoad, true);  // a road's sides, drawn dashed
        }

        // stipple for rock, ripples for water: a few of their pixels
        for (int j = 0; j < kTilePx; ++j) {
            for (int i = 0; i < kTilePx; ++i) {
                const int  gx = tx * kTilePx + i, gy = ty * kTilePx + j;
                const auto v = window[(j + kPad) * kW + i + kPad];
                const auto h = static_cast<unsigned>(gx * 73856093 ^ gy * 19349663);
                if ((v & kRock) && !(v & kBuilt) && h % 20 == 0) {
                    geo.rockDots.push_back((gx + 0.5f) * kPxUnits);
                    geo.rockDots.push_back((gy + 0.5f) * kPxUnits);
                } else if ((v & kWater) && !(v & kBuilt) && h % 36 == 0) {
                    geo.waterDots.push_back((gx + 0.5f) * kPxUnits);
                    geo.waterDots.push_back((gy + 0.5f) * kPxUnits);
                }
            }
        }
        if (const auto tile = space.tiles.find(a_key); tile != space.tiles.end()) {
            const auto&       trees = tile->second.trees;
            const std::size_t count = trees.size() / 2;
            const std::size_t every = count > 120 ? (count + 119) / 120 : 1;
            for (std::size_t i = 0; i < count; i += every) {
                geo.trees.push_back(tx * kTileUnits + trees[i * 2] * 16.0f + 8.0f);
                geo.trees.push_back(ty * kTileUnits + trees[i * 2 + 1] * 16.0f + 8.0f);
            }
        }
        houses.insert(houses.end(), named.begin(), named.end());  // all named houses, for their labels
        for (const auto& label : space.labels) {
            if (TileOf(label.x, label.y) != a_key) {
                continue;
            }
            const WBox* best = nullptr;
            for (const auto& h : houses) {
                const float c = std::cos(h.a), s = std::sin(h.a);
                const float lx = label.x - h.x, ly = label.y - h.y;
                const float u = lx * c - ly * s, v = lx * s + ly * c;
                if (std::abs(u) < h.hw + 250.0f && std::abs(v) < h.hh + 250.0f && (!best || h.hw * h.hh < best->hw * best->hh)) {
                    best = &h;
                }
            }
            geo.labels.push_back(best ? Label{ best->x, best->y, label.name } : Placed(space, label));
        }
        // trees standing close together: a wood, outlined; a few of its trees drawn in it, the lone ones
        // all drawn
        if (!geo.trees.empty()) {
            std::vector<std::uint8_t> mask(window.size(), 0);
            std::vector<FPt>          all;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const auto it = space.tiles.find(MakeKey(tx + dx, ty + dy));
                    if (it == space.tiles.end()) {
                        continue;
                    }
                    const auto& t = it->second.trees;
                    for (std::size_t i = 0; i + 1 < t.size(); i += 2) {
                        all.emplace_back((tx + dx) * kTileUnits + t[i] * 16.0f + 8.0f, (ty + dy) * kTileUnits + t[i + 1] * 16.0f + 8.0f);
                    }
                }
            }
            constexpr int kR = 5;  // 160 units around a tree
            for (const auto& [x, y] : all) {
                const int gx = Pix(x) - ox, gy = Pix(y) - oy;
                for (int j = -kR; j <= kR; ++j) {
                    for (int i = -kR; i <= kR; ++i) {
                        if (i * i + j * j <= kR * kR && gx + i >= 0 && gy + j >= 0 && gx + i < kW && gy + j < kW) {
                            mask[(gy + j) * kW + gx + i] = 1;
                        }
                    }
                }
            }
            // its pieces, and how many trees each holds
            std::vector<int> comp(mask.size(), -1);
            std::vector<int> count;
            for (std::size_t s = 0; s < mask.size(); ++s) {
                if (!mask[s] || comp[s] >= 0) {
                    continue;
                }
                const int        id = static_cast<int>(count.size());
                std::deque<int> todo{ static_cast<int>(s) };
                comp[s] = id;
                while (!todo.empty()) {
                    const int at = todo.front();
                    todo.pop_front();
                    const int x = at % kW, y = at / kW;
                    for (const auto& [dx, dy] : { Pt{ 1, 0 }, Pt{ -1, 0 }, Pt{ 0, 1 }, Pt{ 0, -1 } }) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && ny >= 0 && nx < kW && ny < kW && mask[ny * kW + nx] && comp[ny * kW + nx] < 0) {
                            comp[ny * kW + nx] = id;
                            todo.push_back(ny * kW + nx);
                        }
                    }
                }
                count.push_back(0);
            }
            for (const auto& [x, y] : all) {
                const int gx = Pix(x) - ox, gy = Pix(y) - oy;
                if (gx >= 0 && gy >= 0 && gx < kW && gy < kW && comp[gy * kW + gx] >= 0) {
                    ++count[comp[gy * kW + gx]];
                }
            }
            std::vector<std::uint8_t> wood(mask.size(), 0);
            for (std::size_t s = 0; s < mask.size(); ++s) {
                wood[s] = comp[s] >= 0 && count[comp[s]] >= 5 ? 1 : 0;
            }
            geo.forest = Trace(wood, kW, kPad, ox, oy);
            std::vector<float> kept;
            for (std::size_t i = 0; i + 1 < geo.trees.size(); i += 2) {
                const int gx = Pix(geo.trees[i]) - ox, gy = Pix(geo.trees[i + 1]) - oy;
                const bool inWood = gx >= 0 && gy >= 0 && gx < kW && gy < kW && wood[gy * kW + gx];
                const auto h = static_cast<unsigned>(static_cast<int>(geo.trees[i]) * 73856093 ^ static_cast<int>(geo.trees[i + 1]) * 19349663);
                if (!inWood || h % 3 == 0) {
                    kept.push_back(geo.trees[i]);
                    kept.push_back(geo.trees[i + 1]);
                }
            }
            geo.trees = std::move(kept);
        }
        // stairs: a line at every step, where the walkable floor climbs like a staircase
        if (const auto tile = space.tiles.find(a_key); tile != space.tiles.end()) {
            const float bx = tx * kTileUnits, by = ty * kTileUnits;
            for (const auto& e : tile->second.treads) {
                geo.stairs.push_back({ bx + e.ax, by + e.ay, bx + e.bx, by + e.by });
            }
            // (stairs found by their model are no longer drawn: their boxes often weren't the flight you
            // walk, or lay the wrong way; the treads above come from the floor itself)
        }
        // each piece tagged with the square of the tile it lies in (outside; -1 inside: always shown),
        // so the map can show a square, and ink it in, when the player first comes near it
        const auto cellOf = [&](float a_x, float a_y) {
            if (inside) {
                return -1;
            }
            const int i = std::clamp(static_cast<int>(std::floor(a_x / kSeenUnits)) - tx * kSeenCells, 0, kSeenCells - 1);
            const int j = std::clamp(static_cast<int>(std::floor(a_y / kSeenUnits)) - ty * kSeenCells, 0, kSeenCells - 1);
            return j * kSeenCells + i;
        };
        for (auto* lines : { &geo.built, &geo.rock, &geo.water, &geo.overhead, &geo.forest, &geo.stairs, &geo.roads }) {
            Tag(*lines, 0, cellOf);
        }
        Tag(geo.rings, 1, cellOf);
        for (auto* points : { &geo.trees, &geo.rockDots, &geo.waterDots }) {
            std::vector<float> tagged;
            for (std::size_t i = 0; i + 1 < points->size(); i += 2) {
                tagged.push_back((*points)[i]);
                tagged.push_back((*points)[i + 1]);
                tagged.push_back(static_cast<float>(cellOf((*points)[i], (*points)[i + 1])));
            }
            *points = std::move(tagged);
        }
        for (auto& label : geo.labels) {
            label.cell = cellOf(label.x, label.y);
        }
        return geo;
    }
}
