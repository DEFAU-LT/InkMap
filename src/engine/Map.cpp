#include "engine/Map.h"

#include "Settings.h"
#include "engine/Atlas.h"
#include "engine/Cursor.h"
#include "engine/Note.h"
#include "engine/Scan.h"

namespace engine::Map
{
    namespace
    {
        constexpr const char* kSwf = "InkMap/InkMap.swf";  // under Data/Interface
        constexpr const char* kHolder = "_root.inkMap";
        constexpr int         kTilesPerUpdate = 2;  // built and sent per update (150 ms): no hitch

        std::atomic<bool> g_open{ false };   // asked to be open (the key)
        bool              g_shown{ false };  // the movie was told to open
        std::atomic<bool> g_note{ false };   // drawn on the note's page (the book menu), not over the HUD
        std::atomic<bool> g_asking{ false };   // the note is blank, waiting for the phrase
        std::string       g_typed;                // what has been written (UTF-8)
        bool              g_textInput{ false };    // the game told to send letters (ControlMap)
        std::atomic<bool> g_erasing{ false };  // on the note: closing, waiting for the map to erase itself
        int               g_eraseTicks{ 0 };
        int               g_placeTicks{ 7 };  // updates since the places were sent

        // what the movie has: tile -> the revisions it was sent at
        struct Sent
        {
            std::uint32_t rev{ 0 }, self{ 0 };
            std::uint64_t shown{ 0 };  // its squares shown
        };
        std::uint32_t g_seenRev{ ~0u };  // Atlas::SeenRevision when the squares shown were last sent
        std::unordered_map<Atlas::Key, Sent> g_sent;
        std::uint64_t                        g_space{ 0 };
        double                               g_epoch{ -1 };

        RE::GFxMovieView* Movie()
        {
            if (g_note) {
                return Note::Movie();
            }
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return nullptr;
            }
            const auto hud = ui->GetMenu<RE::HUDMenu>();
            return hud ? hud->uiMovie.get() : nullptr;
        }

        // our clip in the HUD (made and loaded the first time); true: its functions are there
        bool Holder(RE::GFxMovieView* a_movie, RE::GFxValue& a_holder)
        {
            if (a_movie->GetVariable(&a_holder, kHolder) && a_holder.IsObject()) {
                RE::GFxValue open;
                return a_holder.GetMember("Open", &open) && !open.IsUndefined();  // still loading: undefined
            }
            RE::GFxValue root;
            if (!a_movie->GetVariable(&root, "_root") || !root.IsObject()) {
                return false;
            }
            RE::GFxValue args[2];
            a_movie->CreateString(&args[0], "inkMap");
            args[1].SetNumber(30000);  // over the HUD's own clips
            if (!root.Invoke("createEmptyMovieClip", &a_holder, args, 2) || !a_holder.IsObject()) {
                logger::error("Map: no clip in the HUD");
                return false;
            }
            RE::GFxValue path, result;
            a_movie->CreateString(&path, kSwf);
            a_holder.Invoke("loadMovie", &result, &path, 1);
            logger::info("Map: loading Interface/{}", kSwf);
            return false;
        }

        void SetString(RE::GFxMovieView* a_movie, RE::GFxValue& a_obj, const char* a_name, const std::string& a_text)
        {
            RE::GFxValue v;
            a_movie->CreateString(&v, a_text.c_str());
            a_obj.SetMember(a_name, v);
        }

        void SetNumber(RE::GFxValue& a_obj, const char* a_name, double a_value) { a_obj.SetMember(a_name, RE::GFxValue(a_value)); }

        double Number(RE::GFxValue& a_obj, const char* a_name, double a_default)
        {
            RE::GFxValue v;
            return a_obj.GetMember(a_name, &v) && v.IsNumber() ? v.GetNumber() : a_default;
        }

        void Numbers(RE::GFxMovieView* a_movie, RE::GFxValue& a_obj, const char* a_name, const std::vector<float>& a_list)
        {
            RE::GFxValue list;
            a_movie->CreateArray(&list);
            for (const float v : a_list) {
                list.PushBack(RE::GFxValue(std::round(v)));
            }
            a_obj.SetMember(a_name, list);
        }

        void Lines(RE::GFxMovieView* a_movie, RE::GFxValue& a_obj, const char* a_name, const std::vector<std::vector<float>>& a_lines)
        {
            RE::GFxValue list;
            a_movie->CreateArray(&list);
            for (const auto& line : a_lines) {
                RE::GFxValue one;
                a_movie->CreateArray(&one);
                for (const float v : line) {
                    one.PushBack(RE::GFxValue(std::round(v)));
                }
                list.PushBack(one);
            }
            a_obj.SetMember(a_name, list);
        }

        std::string TileID(Atlas::Key a_key) { return std::format("{}_{}", Atlas::KeyX(a_key), Atlas::KeyY(a_key)); }

        void SendTile(RE::GFxMovieView* a_movie, RE::GFxValue& a_holder, Atlas::Key a_key, bool a_ink)
        {
            const auto   geo = Atlas::Build(g_space, a_key);
            RE::GFxValue d;
            a_movie->CreateObject(&d);
            SetString(a_movie, d, "id", TileID(a_key));
            SetNumber(d, "ink", a_ink ? 1 : 0);  // 1: drawn by the pen; 0: at once (a neighbour changed)
            Lines(a_movie, d, "b", geo.built);
            Lines(a_movie, d, "r", geo.rock);
            Lines(a_movie, d, "w", geo.water);
            Lines(a_movie, d, "o", geo.overhead);
            Numbers(a_movie, d, "t", geo.trees);
            Lines(a_movie, d, "k", geo.rings);
            Numbers(a_movie, d, "rd", geo.rockDots);
            Numbers(a_movie, d, "wd", geo.waterDots);
            Lines(a_movie, d, "f", geo.forest);
            Lines(a_movie, d, "st", geo.stairs);
            Lines(a_movie, d, "ro", geo.roads);
            const auto shown = Atlas::ShownMask(g_space, a_key);
            SetNumber(d, "s0", static_cast<double>(shown & 0xFFFFFFFFull));  // the squares shown (bits)
            SetNumber(d, "s1", static_cast<double>(shown >> 32));
            RE::GFxValue labels;
            a_movie->CreateArray(&labels);
            for (const auto& label : geo.labels) {
                RE::GFxValue o;
                a_movie->CreateObject(&o);
                SetNumber(o, "x", std::round(label.x));
                SetNumber(o, "y", std::round(label.y));
                SetString(a_movie, o, "n", label.name);
                SetNumber(o, "c", label.cell);
                labels.PushBack(o);
            }
            d.SetMember("l", labels);
            RE::GFxValue result;
            a_holder.Invoke("Tile", &result, &d, 1);
        }

        // a new space (the player went through a door): the movie starts over there
        void SendSpace(RE::GFxMovieView* a_movie, RE::GFxValue& a_holder, const std::string& a_name)
        {
            auto*        player = RE::PlayerCharacter::GetSingleton();
            const auto   pos = player ? player->GetPosition() : RE::NiPoint3{};
            RE::GFxValue d;
            a_movie->CreateObject(&d);
            SetString(a_movie, d, "name", a_name);
            SetNumber(d, "x", pos.x);
            SetNumber(d, "y", pos.y);
            SetNumber(d, "zoom", (g_space >> 32) ? Settings::Get().interiorZoom : Settings::Get().startZoom);
            RE::GFxValue result;
            a_holder.Invoke("Space", &result, &d, 1);
            g_sent.clear();
        }

        void SendOpen(RE::GFxMovieView* a_movie, RE::GFxValue& a_holder)
        {
            const auto&  s = Settings::Get();
            auto*        player = RE::PlayerCharacter::GetSingleton();
            const auto   pos = player ? player->GetPosition() : RE::NiPoint3{};
            std::string  spaceName;
            g_space = Atlas::CurrentSpace(&spaceName);
            std::string  title = Scan::PlaceName();
            RE::GFxValue data;
            a_movie->CreateObject(&data);
            SetString(a_movie, data, "title", title.empty() ? (spaceName.empty() ? std::string("Here") : spaceName) : title);
            SetString(a_movie, data, "sub", s.subtitle);
            SetString(a_movie, data, "phrase", s.openPhrase);
            SetString(a_movie, data, "closePhrase", s.closePhrase);
            SetString(a_movie, data, "script", s.scriptFont);
            SetString(a_movie, data, "names", s.nameFont);
            SetString(a_movie, data, "hand", s.handFont);
            SetString(a_movie, data, "banners", s.bannerFont);
            SetNumber(data, "zoom", (g_space >> 32) ? s.interiorZoom : s.startZoom);
            SetNumber(data, "hideHud", s.hideHud && !g_note ? 1 : 0);
            SetNumber(data, "note", g_note ? 1 : 0);
            SetNumber(data, "ask", g_asking ? 1 : 0);
            // the phrase known already: the note writes it itself
            const bool written = g_note && s.askPhrase && s.rememberPhrase && !s.lastPhrase.empty();
            SetString(a_movie, data, "auto", written ? s.lastPhrase : std::string());
            g_placeTicks = 7;  // the places sent with the first update
            SetNumber(data, "turn", g_note ? s.noteTurn : 0.0);
            SetNumber(data, "spin", s.rotateMap ? 1 : 0);
            SetNumber(data, "radius", s.radius);
            SetNumber(data, "x", pos.x);
            SetNumber(data, "y", pos.y);
            RE::GFxValue result;
            a_holder.Invoke("Open", &result, &data, 1);
            g_sent.clear();
            g_epoch = -1;
        }

        void SendTiles(RE::GFxMovieView* a_movie, RE::GFxValue& a_holder)
        {
            const double epoch = Number(a_holder, "viewEpoch", 0);
            if (epoch != g_epoch) {  // the movie started its drawing over
                g_epoch = epoch;
                g_sent.clear();
            }
            const float x = static_cast<float>(Number(a_holder, "viewX", 0));
            const float y = static_cast<float>(Number(a_holder, "viewY", 0));
            const float r = static_cast<float>(Number(a_holder, "viewR", 9000));
            const auto  nearby = Atlas::TilesNear(g_space, x, y, r + Atlas::kTileUnits);
            int         sent = 0;
            std::set<Atlas::Key> wanted;
            for (const auto& tile : nearby) {
                wanted.insert(tile.key);
                auto& had = g_sent[tile.key];
                if (had.rev == tile.rev || sent >= kTilesPerUpdate) {
                    continue;
                }
                const bool ink = had.self != tile.self;  // its own content is new: the pen draws it
                SendTile(a_movie, a_holder, tile.key, ink);
                had = { tile.rev, tile.self, Atlas::ShownMask(g_space, tile.key) };
                ++sent;
            }
            // the player has seen more: the tiles' newly shown squares, inked in by the pen
            if (const auto rev = Atlas::SeenRevision(); rev != g_seenRev) {
                g_seenRev = rev;
                for (auto& [key, had] : g_sent) {
                    const auto shown = Atlas::ShownMask(g_space, key);
                    if (shown == had.shown) {
                        continue;
                    }
                    had.shown = shown;
                    RE::GFxValue args[3], result;
                    a_movie->CreateString(&args[0], TileID(key).c_str());
                    args[1].SetNumber(static_cast<double>(shown & 0xFFFFFFFFull));
                    args[2].SetNumber(static_cast<double>(shown >> 32));
                    a_holder.Invoke("Seen", &result, args, 3);
                }
            }
            // tiles far off: the movie lets them go (sent again if it comes back)
            const float dropAt = r + Atlas::kTileUnits * 3.0f;
            for (auto it = g_sent.begin(); it != g_sent.end();) {
                const float dx = (Atlas::KeyX(it->first) + 0.5f) * Atlas::kTileUnits - x;
                const float dy = (Atlas::KeyY(it->first) + 0.5f) * Atlas::kTileUnits - y;
                if (!wanted.contains(it->first) && dx * dx + dy * dy > dropAt * dropAt) {
                    RE::GFxValue id, result;
                    a_movie->CreateString(&id, TileID(it->first).c_str());
                    a_holder.Invoke("Drop", &result, &id, 1);
                    it = g_sent.erase(it);
                } else {
                    ++it;
                }
            }
        }

        // the world map's places in view: "?" until found, then their sign (InkView.Places)
        void SendPlaces(RE::GFxMovieView* a_movie, RE::GFxValue& a_holder)
        {
            RE::GFxValue list, result;
            a_movie->CreateArray(&list);
            if (Settings::Get().showPlaces) {
                const float x = static_cast<float>(Number(a_holder, "viewX", 0));
                const float y = static_cast<float>(Number(a_holder, "viewY", 0));
                const float r = static_cast<float>(Number(a_holder, "viewR", 9000));
                for (const auto& p : Atlas::Places(g_space, x, y, r + 2000.0f)) {
                    RE::GFxValue o;
                    a_movie->CreateObject(&o);
                    SetNumber(o, "id", static_cast<double>(p.id));
                    SetNumber(o, "x", std::round(p.x));
                    SetNumber(o, "y", std::round(p.y));
                    SetNumber(o, "k", p.type);
                    SetNumber(o, "f", p.known ? 1 : 0);
                    SetString(a_movie, o, "n", p.known ? p.name : std::string());
                    list.PushBack(o);
                }
            }
            a_holder.Invoke("Places", &result, &list, 1);
        }

        void SendWalkers(RE::GFxMovieView* a_movie, RE::GFxValue& a_holder)
        {
            const float  x = static_cast<float>(Number(a_holder, "viewX", 0));
            const float  y = static_cast<float>(Number(a_holder, "viewY", 0));
            const float  r = static_cast<float>(Number(a_holder, "viewR", 9000));
            const auto   walkers = Scan::Walkers(x, y, r + 1500.0f);
            RE::GFxValue args[2];
            a_movie->CreateArray(&args[0]);
            for (const auto& w : walkers) {
                RE::GFxValue o;
                a_movie->CreateObject(&o);
                SetNumber(o, "id", static_cast<double>(w.id));
                SetNumber(o, "x", w.x);
                SetNumber(o, "y", w.y);
                SetNumber(o, "h", w.heading);
                SetNumber(o, "k", static_cast<int>(w.kind));
                SetNumber(o, "s", w.sneaking ? 1 : 0);
                SetString(a_movie, o, "n", w.name);
                args[0].PushBack(o);
            }
            a_movie->CreateString(&args[1], Scan::PlaceName().c_str());
            RE::GFxValue result;
            a_holder.Invoke("Walkers", &result, args, 2);
        }

        // UI thread, every 150 ms while open or closing
        void Update()
        {
            auto* movie = Movie();
            if (!movie) {
                return;
            }
            RE::GFxValue holder;
            const bool   ready = Holder(movie, holder);
            if (g_erasing) {  // on the note: the map erasing itself; then the menu may close
                RE::GFxValue done;
                if (!ready || ++g_eraseTicks > 60 || (holder.GetMember("done", &done) && done.IsBool() && done.GetBool())) {
                    g_erasing = false;
                    Note::LetGo();
                }
                return;
            }
            if (g_open && !g_shown) {
                if (!ready) {
                    return;  // loading: next time
                }
                SendOpen(movie, holder);
                g_shown = true;
                if (RE::GFxValue rect; g_note && holder.GetMember("noteRect", &rect) && rect.IsString()) {
                    logger::info("Map: on the note, its page: {} (x, y, w, h)", rect.GetString());
                }
                logger::info("Map: open");
            } else if (!g_open && g_shown) {
                if (ready) {
                    RE::GFxValue result;
                    holder.Invoke("Close", &result, nullptr, 0);
                }
                g_shown = false;
                if (Cursor::IsShown()) {
                    Cursor::Hide();
                }
                logger::info("Map: closed");
            }
            if (!g_shown || !ready) {
                return;
            }
            std::string name;
            const auto  space = Atlas::CurrentSpace(&name);
            if (space && space != g_space) {
                g_space = space;
                SendSpace(movie, holder, name);
            }
            SendTiles(movie, holder);
            SendWalkers(movie, holder);
            if (++g_placeTicks >= 7) {  // about a second
                g_placeTicks = 0;
                SendPlaces(movie, holder);
            }
        }

        void Survey()
        {
            auto* ui = RE::UI::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!ui || !player || !player->Is3DLoaded() || ui->GameIsPaused()) {
                return;
            }
            Atlas::Survey();
        }

        void Clock()
        {
            int tick = 0;
            while (true) {
                std::this_thread::sleep_for(150ms);
                if (g_open || g_shown || g_erasing) {
                    SKSE::GetTaskInterface()->AddUITask([] { Update(); });
                }
                if (++tick % 7 == 0) {  // about a second
                    SKSE::GetTaskInterface()->AddTask([] { Survey(); });
                }
            }
        }

        void Call(const char* a_name, std::vector<double> a_args)
        {
            SKSE::GetTaskInterface()->AddUITask([name = std::string(a_name), args = std::move(a_args)] {
                auto* movie = Movie();
                if (!movie || !g_shown) {
                    return;
                }
                RE::GFxValue holder;
                if (!Holder(movie, holder)) {
                    return;
                }
                std::vector<RE::GFxValue> values;
                for (const double v : args) {
                    values.emplace_back(v);
                }
                RE::GFxValue result;
                holder.Invoke(name.c_str(), &result, values.data(), values.size());
            });
        }
    }

    void Install()
    {
        static std::once_flag once;
        std::call_once(once, [] { std::thread(Clock).detach(); });
    }

    namespace
    {
        void TextInput(bool a_on)
        {
            if (a_on == g_textInput) {
                return;
            }
            g_textInput = a_on;
            if (auto* controls = RE::ControlMap::GetSingleton()) {
                controls->AllowTextInput(a_on);
            }
        }

        void SendTyped()
        {
            auto* movie = Movie();
            RE::GFxValue holder;
            if (!movie || !g_shown || !Holder(movie, holder)) {
                return;
            }
            RE::GFxValue text, result;
            movie->CreateString(&text, g_typed.c_str());
            holder.Invoke("Typed", &result, &text, 1);
        }

        // letters and digits only, lower case: "Ink, wake!" and "ink wake" are the same phrase
        std::string Plain(const std::string& a_text)
        {
            std::string out;
            for (const char c : a_text) {
                if (std::isalnum(static_cast<unsigned char>(c))) {
                    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                }
            }
            return out;
        }

        void Utf8(std::string& a_out, std::uint32_t a_c)
        {
            if (a_c < 0x80) {
                a_out.push_back(static_cast<char>(a_c));
            } else if (a_c < 0x800) {
                a_out.push_back(static_cast<char>(0xC0 | (a_c >> 6)));
                a_out.push_back(static_cast<char>(0x80 | (a_c & 0x3F)));
            } else {
                a_out.push_back(static_cast<char>(0xE0 | (a_c >> 12)));
                a_out.push_back(static_cast<char>(0x80 | ((a_c >> 6) & 0x3F)));
                a_out.push_back(static_cast<char>(0x80 | (a_c & 0x3F)));
            }
        }
    }

    bool Asking() { return g_asking; }

    void TypeChar(std::uint32_t a_char)
    {
        if (a_char < 32 || a_char == 127 || a_char > 0xFFFF) {
            return;
        }
        SKSE::GetTaskInterface()->AddUITask([a_char] {
            if (!g_asking || g_typed.size() > 80) {
                return;
            }
            Utf8(g_typed, a_char);
            SendTyped();
        });
    }

    void TypeBack()
    {
        SKSE::GetTaskInterface()->AddUITask([] {
            if (!g_asking || g_typed.empty()) {
                return;
            }
            do {  // a whole letter, however many bytes
                g_typed.pop_back();
            } while (!g_typed.empty() && (static_cast<unsigned char>(g_typed.back()) & 0xC0) == 0x80);
            SendTyped();
        });
    }

    void TypeEnter()
    {
        SKSE::GetTaskInterface()->AddUITask([] {
            if (!g_asking || Plain(g_typed).empty()) {
                return;
            }
            auto* movie = Movie();
            RE::GFxValue holder, result;
            if (!movie || !g_shown || !Holder(movie, holder)) {
                return;
            }
            if (Settings::Get().exactPhrase && Plain(g_typed) != Plain(Settings::Get().openPhrase)) {
                g_typed.clear();
                holder.Invoke("Wrong", &result, nullptr, 0);  // the words sink into the paper: try again
                return;
            }
            g_asking = false;
            TextInput(false);
            if (auto& s = Settings::Get(); s.rememberPhrase) {
                s.lastPhrase = g_typed;  // next time the note writes it itself
                s.Save();
            }
            holder.Invoke("Unseal", &result, nullptr, 0);
        });
    }

    void OpenNote()
    {
        SKSE::GetTaskInterface()->AddUITask([] {
            const auto& s = Settings::Get();
            g_asking = s.askPhrase && !(s.rememberPhrase && !s.lastPhrase.empty());
            g_typed.clear();
            TextInput(g_asking);
            g_note = true;
            g_open = true;
            g_shown = false;
            g_erasing = false;
            g_space = 0;
            g_sent.clear();
            g_epoch = -1;
            logger::info("Map: on the note");
        });
    }

    void CloseNote()
    {
        SKSE::GetTaskInterface()->AddUITask([] {
            if (!g_note) {
                Note::LetGo();
                return;
            }
            const bool unwritten = g_asking;  // the phrase never written: no map to erase
            g_open = false;  // Update tells the movie to close
            g_eraseTicks = 0;
            g_asking = false;
            TextInput(false);
            if (!g_shown) {  // never opened: nothing to erase
                Note::LetGo();
                return;
            }
            auto* movie = Movie();
            RE::GFxValue holder;
            if (movie && Holder(movie, holder)) {
                RE::GFxValue result;
                holder.Invoke("Close", &result, nullptr, 0);
            }
            g_shown = false;
            if (unwritten) {  // closes as a plain note does, at once, the cover still on it
                Note::LetGo(false);
                return;
            }
            g_erasing = true;
        });
    }

    void DropNote()
    {
        SKSE::GetTaskInterface()->AddUITask([] {
            g_asking = false;
            TextInput(false);
            g_open = false;
            g_shown = false;
            g_erasing = false;
        });
    }

    void NoteGone()
    {
        SKSE::GetTaskInterface()->AddUITask([] {
            g_asking = false;
            TextInput(false);
            g_note = false;
            g_open = false;
            g_shown = false;
            g_erasing = false;
            g_sent.clear();
            g_epoch = -1;
            g_space = 0;
        });
    }

    void Toggle()
    {
        if (Settings::Get().useNote && Note::Available()) {  // the map is on the note: read it, or put it away
            if (Note::IsOpen()) {
                Note::Close();
            } else {
                Note::Open();
            }
            return;
        }
        g_open = !g_open;
        if (!g_open && Cursor::IsShown()) {
            Cursor::Hide();
        }
        if (Settings::Get().debug) {
            logger::info("Map: {}", g_open ? "opening" : "closing");
        }
    }

    bool IsOpen() { return g_open && !g_note; }  // over the HUD (the note has its own menu)

    void Pan(float a_dx, float a_dy) { Call("Pan", { a_dx, a_dy }); }
    void Zoom(int a_steps, float a_x, float a_y) { Call("Zoom", { static_cast<double>(a_steps), a_x, a_y }); }
    void Follow() { Call("Follow", {}); }
    void NoteSettled() { Call("Settled", {}); }
}
