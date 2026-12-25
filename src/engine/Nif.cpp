#include "engine/Nif.h"

#include "Settings.h"

#include <bit>

// The NIF layout read here (Skyrim SE: version 20.2.0.7, user version 12, stream version 100) follows
// the public format description of the NifTools project (nif.xml); no code from it is used.
namespace engine::Nif
{
    namespace
    {
        struct Reader
        {
            const std::vector<std::uint8_t>& data;
            std::size_t                      at;

            void Need(std::size_t a_n) const
            {
                if (at + a_n > data.size()) {
                    throw std::out_of_range("nif: past the end");
                }
            }
            template <class T>
            T Get()
            {
                Need(sizeof(T));
                T v;
                std::memcpy(&v, data.data() + at, sizeof(T));
                at += sizeof(T);
                return v;
            }
            void Skip(std::size_t a_n)
            {
                Need(a_n);
                at += a_n;
            }
            std::string Sized()  // uint32 length, then the characters
            {
                const auto n = Get<std::uint32_t>();
                Need(n);
                std::string s(reinterpret_cast<const char*>(data.data() + at), n);
                at += n;
                return s;
            }
            void ShortString()  // uint8 length (with its terminating zero), then the characters
            {
                Skip(Get<std::uint8_t>());
            }
        };

        float Half(std::uint16_t a_h)
        {
            const std::uint32_t sign = (a_h & 0x8000u) << 16;
            std::uint32_t       exp = (a_h >> 10) & 0x1F, man = a_h & 0x3FF, bits;
            if (exp == 0) {
                bits = sign;  // zero (subnormals: too small to matter here)
            } else if (exp == 31) {
                bits = sign | 0x7F800000u | (man << 13);
            } else {
                bits = sign | ((exp + 127 - 15) << 23) | (man << 13);
            }
            return std::bit_cast<float>(bits);
        }

        struct Xf  // a node's transform: p' = t + r * (s * p)
        {
            float r[3][3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
            float t[3]{ 0, 0, 0 };
            float s{ 1 };

            [[nodiscard]] std::array<float, 3> Apply(const std::array<float, 3>& p) const
            {
                std::array<float, 3> o{};
                for (int i = 0; i < 3; ++i) {
                    o[i] = t[i] + s * (r[i][0] * p[0] + r[i][1] * p[1] + r[i][2] * p[2]);
                }
                return o;
            }
            [[nodiscard]] Xf Then(const Xf& c) const  // this (parent) after c (child)
            {
                Xf o;
                for (int i = 0; i < 3; ++i) {
                    for (int j = 0; j < 3; ++j) {
                        o.r[i][j] = r[i][0] * c.r[0][j] + r[i][1] * c.r[1][j] + r[i][2] * c.r[2][j];
                    }
                }
                o.t[0] = c.t[0];
                o.t[1] = c.t[1];
                o.t[2] = c.t[2];
                const auto moved = Apply({ c.t[0], c.t[1], c.t[2] });
                o.t[0] = moved[0];
                o.t[1] = moved[1];
                o.t[2] = moved[2];
                o.s = s * c.s;
                return o;
            }
        };

        struct Block
        {
            std::string           type;
            std::size_t           start{ 0 }, size{ 0 };
            bool                  node{ false }, shape{ false }, hidden{ false };
            Xf                    xf;
            std::vector<std::int32_t> children;
            std::size_t           shapeData{ 0 };  // where a shape's own part starts
        };

        // NiObjectNET + NiAVObject (stream version 100); returns false if hidden
        void AvObject(Reader& r, Block& b)
        {
            r.Get<std::int32_t>();  // name
            const auto extra = r.Get<std::uint32_t>();
            r.Skip(static_cast<std::size_t>(extra) * 4);
            r.Get<std::int32_t>();  // controller
            const auto flags = r.Get<std::uint32_t>();
            b.hidden = (flags & 1) != 0;
            for (float& v : b.xf.t) {
                v = r.Get<float>();
            }
            for (auto& row : b.xf.r) {
                for (float& v : row) {
                    v = r.Get<float>();
                }
            }
            b.xf.s = r.Get<float>();
            r.Get<std::int32_t>();  // collision object
        }

        std::vector<std::uint8_t> ReadFile(const std::string& a_path)
        {
            std::vector<std::uint8_t> out;
            RE::BSResourceNiBinaryStream stream(a_path);
            if (!stream.good()) {
                return out;
            }
            std::vector<char> chunk(65536);
            while (true) {
                const auto before = stream.tell();
                static_cast<void>(stream.read(chunk.data(), static_cast<std::uint32_t>(chunk.size())));  // short at the end: false
                const auto got = stream.tell() - before;
                if (got == 0) {
                    break;
                }
                out.insert(out.end(), chunk.begin(), chunk.begin() + got);
                if (got < chunk.size() || out.size() > (64u << 20)) {
                    break;
                }
            }
            return out;
        }

        Plan Parse(const std::vector<std::uint8_t>& a_data)
        {
            Reader r{ a_data, 0 };
            // header line, up to its newline
            while (r.Get<std::uint8_t>() != '\n') {}
            const auto version = r.Get<std::uint32_t>();
            r.Get<std::uint8_t>();  // endian
            const auto user = r.Get<std::uint32_t>();
            const auto count = r.Get<std::uint32_t>();
            if (version != 0x14020007 || user < 10) {
                throw std::runtime_error("nif: not a Skyrim model");
            }
            const auto bsver = r.Get<std::uint32_t>();
            if (bsver != 100) {
                throw std::runtime_error("nif: not a Skyrim SE model");  // LE (83): its shapes differ
            }
            r.ShortString();  // author
            r.ShortString();  // process script
            r.ShortString();  // export script
            const auto typeCount = r.Get<std::uint16_t>();
            std::vector<std::string> types(typeCount);
            for (auto& t : types) {
                t = r.Sized();
            }
            std::vector<Block> blocks(count);
            for (auto& b : blocks) {
                const auto index = static_cast<std::uint16_t>(r.Get<std::uint16_t>() & 0x7FFF);
                if (index >= types.size()) {
                    throw std::runtime_error("nif: bad block type");
                }
                b.type = types[index];
            }
            for (auto& b : blocks) {
                b.size = r.Get<std::uint32_t>();
            }
            const auto strings = r.Get<std::uint32_t>();
            r.Get<std::uint32_t>();  // longest
            for (std::uint32_t i = 0; i < strings; ++i) {
                r.Sized();
            }
            const auto groups = r.Get<std::uint32_t>();
            r.Skip(static_cast<std::size_t>(groups) * 4);
            std::size_t at = r.at;
            for (auto& b : blocks) {
                b.start = at;
                at += b.size;
            }
            if (at > a_data.size()) {
                throw std::runtime_error("nif: blocks past the end");
            }
            // the nodes and shapes: their transforms and children
            for (auto& b : blocks) {
                const bool node = b.type.ends_with("Node") && b.type != "NiBillboardNode";
                const bool shape = b.type == "BSTriShape" || b.type == "BSMeshLODTriShape" || b.type == "BSSubIndexTriShape";
                if (!node && !shape) {
                    continue;
                }
                Reader br{ a_data, b.start };
                AvObject(br, b);
                if (node) {
                    b.node = true;
                    const auto n = br.Get<std::uint32_t>();
                    for (std::uint32_t i = 0; i < n && i < 4096; ++i) {
                        b.children.push_back(br.Get<std::int32_t>());
                    }
                } else {
                    b.shape = true;
                    b.shapeData = br.at;
                }
            }
            // walk from the root, gathering each shape's level triangles in the model's space
            std::vector<std::array<float, 9>> all;  // every triangle, in the model's space
            std::vector<bool> seen(blocks.size(), false);
            std::function<void(std::int32_t, const Xf&, int)> walk = [&](std::int32_t a_i, const Xf& a_parent, int a_depth) {
                if (a_i < 0 || static_cast<std::size_t>(a_i) >= blocks.size() || seen[a_i] || a_depth > 64) {
                    return;
                }
                seen[a_i] = true;
                const Block& b = blocks[a_i];
                if (b.hidden || (!b.node && !b.shape)) {
                    return;
                }
                const Xf xf = a_parent.Then(b.xf);
                if (b.node) {
                    for (const auto c : b.children) {
                        walk(c, xf, a_depth + 1);
                    }
                    return;
                }
                Reader sr{ a_data, b.shapeData };
                sr.Skip(16);                      // bounding sphere
                sr.Skip(12);                      // skin, shader, alpha properties
                const auto desc = sr.Get<std::uint64_t>();
                const auto tris = sr.Get<std::uint16_t>();
                const auto verts = sr.Get<std::uint16_t>();
                const auto dataSize = sr.Get<std::uint32_t>();
                const std::uint32_t stride = static_cast<std::uint32_t>(desc & 0xF) * 4;
                const std::uint32_t offset = static_cast<std::uint32_t>((desc >> 4) & 0xF) * 4;
                const auto          flags = static_cast<std::uint16_t>(desc >> 44);
                const bool          full = true;  // SE files keep positions as floats whatever the flags say (halves: Fallout 4)
                if (dataSize == 0 || stride == 0 || !(flags & 1) || (flags & 0x40)) {
                    return;  // no data here, no positions, or skinned
                }
                std::vector<std::array<float, 3>> pos(verts);
                const std::size_t                 base = sr.at;
                sr.Skip(static_cast<std::size_t>(verts) * stride);
                for (std::uint16_t v = 0; v < verts; ++v) {
                    const std::uint8_t* p = a_data.data() + base + static_cast<std::size_t>(v) * stride + offset;
                    std::array<float, 3> local{};
                    if (full) {
                        std::memcpy(local.data(), p, 12);
                    } else {
                        std::uint16_t h[3];
                        std::memcpy(h, p, 6);
                        local = { Half(h[0]), Half(h[1]), Half(h[2]) };
                    }
                    pos[v] = xf.Apply(local);
                }
                for (std::uint16_t t = 0; t < tris && all.size() < 60000; ++t) {
                    const auto i0 = sr.Get<std::uint16_t>(), i1 = sr.Get<std::uint16_t>(), i2 = sr.Get<std::uint16_t>();
                    if (i0 >= verts || i1 >= verts || i2 >= verts) {
                        continue;
                    }
                    const auto& a = pos[i0];
                    const auto& bb = pos[i1];
                    const auto& c = pos[i2];
                    all.push_back({ a[0], a[1], a[2], bb[0], bb[1], bb[2], c[0], c[1], c[2] });
                }
            };
            walk(0, Xf{}, 0);
            // where the slice goes: above the model's main floor (the level surface with the most area in
            // its lower part: a house on stilts has its floor well above its base), else above its base
            Plan  out;
            float zmin = 1e9f, zmax = -1e9f, xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f;
            for (const auto& t : all) {
                for (int k = 0; k < 3; ++k) {
                    xmin = std::min(xmin, t[k * 3]);
                    xmax = std::max(xmax, t[k * 3]);
                    ymin = std::min(ymin, t[k * 3 + 1]);
                    ymax = std::max(ymax, t[k * 3 + 1]);
                    zmin = std::min(zmin, t[k * 3 + 2]);
                    zmax = std::max(zmax, t[k * 3 + 2]);
                }
            }
            out.floor = 0.0f;
            out.hasFloor = false;
            if (all.empty()) {
                return out;
            }
            // its main floor: the level surface with the most area in its lower part
            std::map<int, float> levels;
            const float          lowPart = zmin + (zmax - zmin) * 0.65f;
            for (const auto& t : all) {
                const float ux = t[3] - t[0], uy = t[4] - t[1], uz = t[5] - t[2];
                const float vx = t[6] - t[0], vy = t[7] - t[1], vz = t[8] - t[2];
                const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
                const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                const float cz = (t[2] + t[5] + t[8]) / 3.0f;
                if (len > 0.0f && std::abs(nz) / len > 0.9f && cz <= lowPart) {
                    levels[static_cast<int>(std::floor(cz / 32.0f))] += len * 0.5f;
                }
            }
            float best = 0.0f;
            for (const auto& [band, area] : levels) {
                if (area > best) {
                    best = area;
                    out.floor = band * 32.0f + 16.0f;
                }
            }
            if (best < 0.15f * (xmax - xmin) * (ymax - ymin)) {
                out.floor = 0.0f;
            } else {
                out.hasFloor = true;
            }
            out.tris.reserve(all.size());
            for (const auto& t : all) {
                out.tris.push_back({ t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8] });
            }
            return out;
        }

        std::mutex                                                               g_lock;
        std::unordered_map<std::string, std::shared_ptr<const Plan>> g_cache;
    }

    std::shared_ptr<const Plan> Footprint(const std::string& a_model)
    {
        std::string key = a_model;
        std::ranges::transform(key, key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::ranges::replace(key, '/', '\\');
        if (key.starts_with("meshes\\")) {
            key.erase(0, 7);
        }
        {
            std::lock_guard lock(g_lock);
            if (const auto it = g_cache.find(key); it != g_cache.end()) {
                return it->second;
            }
            if (g_cache.size() > 300) {
                g_cache.clear();  // a long journey: let the old ones go
            }
        }
        std::shared_ptr<const Plan> result;
        try {
            const auto data = ReadFile("meshes\\" + key);
            if (!data.empty()) {
                auto plan = std::make_shared<Plan>(Parse(data));
                if (!plan->tris.empty()) {
                    result = std::move(plan);
                }
            }
        } catch (const std::exception& e) {
            if (Settings::Get().debug) {
                logger::info("Nif {}: {}", key, e.what());
            }
        }
        std::lock_guard lock(g_lock);
        g_cache[key] = result;
        return result;
    }
}
