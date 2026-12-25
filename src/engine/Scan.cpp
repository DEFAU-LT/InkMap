#include "engine/Scan.h"

namespace engine::Scan
{
    namespace
    {
        std::string Lower(std::string a_text)
        {
            std::ranges::transform(a_text, a_text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return a_text;
        }

        std::string ModelOf(RE::TESForm* a_base)
        {
            auto*       model = a_base ? a_base->As<RE::TESModel>() : nullptr;
            const char* path = model ? model->GetModel() : nullptr;
            return path ? Lower(path) : std::string();
        }

        bool Any(const std::string& a_text, std::initializer_list<std::string_view> a_words)
        {
            return std::ranges::any_of(a_words, [&](std::string_view w) { return a_text.contains(w); });
        }

        // the small things of a town: not part of a building's outline
        bool Clutter(const std::string& a_model)
        {
            // by the file's own name, not its folders; a building named after a thing ("The Bannered
            // Mare": wrbanneredmare) is not that thing
            std::string name = a_model.substr(a_model.find_last_of("\\/") + 1);
            for (const char* word : { "bannered", "lighthouse" }) {
                if (const auto at = name.find(word); at != std::string::npos) {
                    name.erase(at, std::strlen(word));
                }
            }
            return Any(name, { "fence", "barrel", "crate", "sack", "cart", "sign", "lantern", "lamp", "candle", "torch", "banner",
                                    "flag", "rug", "bench", "table", "chair", "shelf", "bed", "planter", "basket", "bucket", "pole",
                                    "post", "plank", "scaffold", "rope", "chain", "chimney", "smoke", "light", "fx", "debris", "rubble",
                                    "hay", "woodpile", "anvil", "grindstone", "tanning", "smelter", "clutter", "trim", "beam",
                                    "railing", "rail", "lattice", "awning", "drape", "cloth", "web" });
        }

        // where a reference's box sits, and how big it is: its bounds, scaled and turned
        bool Box(RE::TESObjectREFR* a_ref, Footprint& a_out)
        {
            const RE::NiPoint3 lo = a_ref->GetBoundMin();
            const RE::NiPoint3 hi = a_ref->GetBoundMax();
            const float        scale = a_ref->GetScale();
            const float        w = (hi.x - lo.x) * scale, h = (hi.y - lo.y) * scale;
            if (!(w > 1.0f) || !(h > 1.0f) || !std::isfinite(w) || !std::isfinite(h)) {
                return false;
            }
            const float        z = a_ref->GetAngleZ();
            const float        cx = (lo.x + hi.x) * 0.5f * scale, cy = (lo.y + hi.y) * 0.5f * scale;
            const float        c = std::cos(z), s = std::sin(z);
            const RE::NiPoint3 pos = a_ref->GetPosition();
            a_out.x = pos.x + cx * c + cy * s;
            a_out.y = pos.y - cx * s + cy * c;
            a_out.w = w;
            a_out.h = h;
            a_out.angle = z;
            return std::isfinite(a_out.x) && std::isfinite(a_out.y);
        }
    }

    std::string Model(RE::TESObjectREFR* a_ref)
    {
        return a_ref ? ModelOf(a_ref->GetBaseObject()) : std::string();
    }

    bool Classify(RE::TESObjectREFR* a_ref, Footprint& a_out)
    {
        if (!a_ref || a_ref->IsDisabled() || a_ref->IsDeleted()) {
            return false;
        }
        auto* base = a_ref->GetBaseObject();
        if (!base) {
            return false;
        }
        const auto type = base->GetFormType();
        if (type != RE::FormType::Static && type != RE::FormType::MovableStatic && type != RE::FormType::Tree) {
            return false;
        }
        if (!Box(a_ref, a_out)) {
            return false;
        }
        const float big = std::max(a_out.w, a_out.h);
        if (big > 14000.0f) {
            return false;  // landscape-sized pieces
        }
        const std::string model = ModelOf(base);
        if (type == RE::FormType::Tree) {
            if (big < 250.0f || Any(model, { "shrub", "bush", "plant", "fern", "grass", "flower" })) {
                return false;
            }
            a_out.kind = Kind::kTree;
            return true;
        }
        if (model.empty()) {
            return false;
        }
        // stairs (a flight of steps to walk up; the railings along them are not): whatever their folder
        if ((model.contains("stair") || model.contains("steps")) && !model.contains("rail") && big > 100.0f && big < 4000.0f) {
            a_out.kind = Kind::kStairs;
            return true;
        }
        if (model.contains("water") || model.contains("river")) {
            if (big < 300.0f || model.contains("bucket") || model.contains("fx")) {
                return false;
            }
            a_out.kind = Kind::kWater;
            return true;
        }
        if (model.contains("trees\\") || model.contains("\\tree")) {
            if (big < 250.0f || Any(model, { "shrub", "bush", "stump", "log", "branch", "root" })) {
                return false;
            }
            a_out.kind = Kind::kTree;
            return true;
        }
        if (Any(model, { "mountain", "cliff", "glacier", "iceberg", "snowdrift" })) {
            return false;
        }
        if (model.contains("rock") || model.contains("boulder")) {
            if (big < 160.0f || big > 2600.0f) {
                return false;
            }
            a_out.kind = Kind::kRock;
            return true;
        }
        if (model.contains("architecture\\") || model.contains("dungeons\\")) {
            if (big < 160.0f || Clutter(model)) {
                return false;
            }
            a_out.kind = Kind::kBuilt;
            return true;
        }
        return false;  // plants, effects, landscape...
    }

    bool DoorName(RE::TESObjectREFR* a_ref, std::string& a_name)
    {
        auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
        if (!base || base->GetFormType() != RE::FormType::Door || a_ref->IsDisabled()) {
            return false;
        }
        const auto linked = a_ref->extraList.GetTeleportLinkedDoor().get();
        auto*      cell = linked ? linked->GetParentCell() : nullptr;
        if (!cell || !cell->IsInteriorCell() || !cell->GetFullName() || !*cell->GetFullName()) {
            return false;
        }
        a_name = cell->GetFullName();
        return true;
    }

    std::vector<Step> Walkers(float a_x, float a_y, float a_reach)
    {
        std::vector<Step> steps;
        auto*             player = RE::PlayerCharacter::GetSingleton();
        auto*             lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists) {
            return steps;
        }
        const auto add = [&](RE::Actor* a_actor, Walker a_kind) {
            const auto  pos = a_actor->GetPosition();
            const float dx = pos.x - a_x, dy = pos.y - a_y;
            if (a_kind != Walker::kPlayer && dx * dx + dy * dy > a_reach * a_reach) {
                return;
            }
            Step s;
            s.id = a_actor->GetFormID();
            s.x = pos.x;
            s.y = pos.y;
            s.heading = a_actor->GetAngleZ();
            s.kind = a_kind;
            s.sneaking = a_actor->IsSneaking();
            const char* name = a_actor->GetDisplayFullName();
            s.name = name && *name ? name : "Someone";
            steps.push_back(std::move(s));
        };
        add(player, Walker::kPlayer);
        for (auto& handle : lists->highActorHandles) {
            const auto ptr = handle.get();
            auto*      actor = ptr.get();
            if (!actor || actor->IsDisabled() || actor->IsDead() || !actor->Is3DLoaded()) {
                continue;
            }
            Walker kind = Walker::kPerson;
            if (!actor->HasKeywordString("ActorTypeNPC")) {
                kind = Walker::kAnimal;
            } else if (actor->IsHostileToActor(player)) {
                kind = Walker::kHostile;
            } else if (actor->IsGuard()) {
                kind = Walker::kGuard;
            }
            add(actor, kind);
        }
        return steps;
    }

    std::string PlaceName()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return {};
        }
        if (auto* location = player->GetCurrentLocation(); location && location->GetFullName() && *location->GetFullName()) {
            return location->GetFullName();
        }
        if (auto* cell = player->GetParentCell(); cell && cell->GetFullName() && *cell->GetFullName()) {
            return cell->GetFullName();
        }
        return {};
    }
}
