#include "player/Ground.h"

#include <chrono>
#include <cmath>
#include <unordered_map>

namespace AhShitRim::Ground
{
    namespace
    {
        constexpr float         kCell = 4096.0f;
        constexpr std::uint16_t kNoTriangle = 0xFFFF;
        constexpr std::uint16_t kWater = 1 << 9;  // a triangle's water flag, which the library doesn't name

        std::vector<RE::TESObjectCELL*> Cells(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_centre)
        {
            std::vector<RE::TESObjectCELL*> out;
            auto*                           tes = RE::TES::GetSingleton();
            auto*                           own = a_player->GetParentCell();
            if (!tes || !own || own->IsInteriorCell()) {
                return out;
            }
            for (const int y : { 0, -1, 1 }) {
                for (const int x : { 0, -1, 1 }) {
                    auto* cell = tes->GetCell(a_centre + RE::NiPoint3(kCell * static_cast<float>(x), kCell * static_cast<float>(y), 0.0f));
                    if (cell && cell->IsAttached() && !cell->IsInteriorCell() && cell->GetRuntimeData().worldSpace == a_player->GetWorldspace()) {
                        out.push_back(cell);
                    } else if (x == 0 && y == 0) {
                        return {};
                    }
                }
            }
            return out;
        }

        std::uint64_t Key(RE::FormID a_mesh, std::uint32_t a_triangle) { return (static_cast<std::uint64_t>(a_mesh) << 16) | a_triangle; }
    }

    int Loaded(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_centre) { return static_cast<int>(Cells(a_player, a_centre).size()); }

    Map Read(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_centre)
    {
        const auto began = std::chrono::steady_clock::now();
        const auto cells = Cells(a_player, a_centre);
        Map        map;
        map.cells = static_cast<int>(cells.size());

        // Every triangle near enough first, then what each leads to: a neighbour in its own mesh, or over the edge of the
        // cell in another's (a portal). Ledges to drop from or climb aren't walked.
        struct From
        {
            const RE::NavMesh* mesh;
            std::uint32_t      triangle;
        };
        std::vector<Walk::Triangle>            mesh;
        std::vector<From>                      from;
        std::unordered_map<std::uint64_t, int> index;
        for (auto* cell : cells) {
            const auto* meshes = cell->GetRuntimeData().navMeshes;
            if (!meshes) {
                continue;
            }
            for (const auto& nav : meshes->navMeshes) {
                if (!nav) {
                    continue;
                }
                for (std::uint32_t i = 0; i < nav->triangles.size(); i++) {
                    const auto&    t = nav->triangles[i];
                    Walk::Triangle out;
                    bool           valid = t.triangleFlags.none(RE::BSNavmeshTriangle::TriangleFlag::kDeleted);
                    for (std::size_t c = 0; c < 3 && valid; c++) {
                        valid = t.vertices[c] < nav->vertices.size();
                        if (valid) {
                            const auto& at = nav->vertices[t.vertices[c]].location;
                            out.corners[c] = { at.x, at.y, at.z };
                        }
                    }
                    if (!valid || Walk::Flat(Walk::Middle(out), { a_centre.x, a_centre.y, a_centre.z }) > Walk::kReach) {
                        continue;
                    }
                    out.dry = (t.triangleFlags.underlying() & kWater) == 0;
                    index[Key(nav->GetFormID(), i)] = static_cast<int>(mesh.size());
                    mesh.push_back(out);
                    from.push_back({ nav.get(), i });
                }
            }
        }
        for (std::size_t n = 0; n < mesh.size(); n++) {
            const auto& [nav, i] = from[n];
            const auto& t = nav->triangles[i];
            for (std::size_t e = 0; e < 3; e++) {
                if (t.triangles[e] == kNoTriangle) {
                    continue;
                }
                auto key = Key(nav->GetFormID(), t.triangles[e]);
                if (t.triangleFlags.underlying() & (1u << e)) {
                    if (t.triangles[e] >= nav->extraEdgeInfo.size()) {
                        continue;
                    }
                    const auto& extra = nav->extraEdgeInfo[t.triangles[e]];
                    if (extra.type.get() != RE::EDGE_EXTRA_INFO_TYPE::kPortal) {
                        continue;
                    }
                    key = Key(extra.portal.otherMeshID, extra.portal.triangle);
                }
                if (const auto it = index.find(key); it != index.end()) {
                    mesh[n].next[e] = it->second;
                }
            }
        }
        map.spots = Walk::Reach(mesh, { a_centre.x, a_centre.y, a_centre.z }, Walk::kReach);
        map.mesh = std::move(mesh);
        SKSE::log::info("ground: {} spots to walk to within {:.0f} m of ({:.0f},{:.0f},{:.0f}), from {} triangles in {} cells, {:.1f} ms", map.spots.size(),
            Walk::kReach / Walk::kMeter, a_centre.x, a_centre.y, a_centre.z, map.mesh.size(), map.cells,
            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count());
        return map;
    }

    namespace
    {
        // The first solid thing from a_from to a_to, as a share of the way (1: nothing); people and clutter are looked
        // through, and trees if asked. Nothing without a world.
        std::optional<float> Solid(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, bool a_throughTrees)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            auto* world = bhk ? bhk->GetWorld1() : nullptr;
            if (!world) {
                return std::nullopt;
            }
            RE::BSReadLockGuard lock(bhk->worldLock);
            const float         scale = RE::bhkWorld::GetWorldScale();
            const float         past = 1.0f / (std::max)(1.0f, a_from.GetDistance(a_to));  // a unit on
            const auto          way = a_to - a_from;
            float               share = 0.0f;
            for (int pass = 0; pass < 8 && share < 1.0f; pass++) {
                const auto               from = a_from + way * share;
                RE::hkpWorldRayCastInput input;
                input.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
                input.from = RE::hkVector4(from.x * scale, from.y * scale, from.z * scale, 0.0f);
                input.to = RE::hkVector4(a_to.x * scale, a_to.y * scale, a_to.z * scale, 0.0f);
                RE::hkpWorldRayCastOutput output;
                world->CastRay(input, output);
                if (!output.HasHit()) {
                    return 1.0f;
                }
                share += (1.0f - share) * output.hitFraction;
                switch (output.rootCollidable ? output.rootCollidable->GetCollisionLayer() : RE::COL_LAYER::kUnidentified) {
                case RE::COL_LAYER::kTrees:
                    if (!a_throughTrees) {
                        return share;
                    }
                    share += past;
                    continue;
                case RE::COL_LAYER::kClutter:
                case RE::COL_LAYER::kProps:
                case RE::COL_LAYER::kDebrisSmall:
                case RE::COL_LAYER::kDebrisLarge:
                case RE::COL_LAYER::kBiped:
                case RE::COL_LAYER::kDeadBip:
                case RE::COL_LAYER::kCharController:
                case RE::COL_LAYER::kTransparent:
                case RE::COL_LAYER::kTransparentSmall:
                    share += past;
                    continue;
                default: return share;
                }
            }
            return 1.0f;
        }
    }

    std::optional<float> Under(const RE::NiPoint3& a_at, float a_above, float a_below)
    {
        const auto share = Solid(a_at + RE::NiPoint3(0.0f, 0.0f, a_above), a_at - RE::NiPoint3(0.0f, 0.0f, a_below), true);
        return share && *share < 1.0f ? std::optional(a_at.z + a_above - (a_above + a_below) * *share) : std::nullopt;
    }

    bool Clear(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to)
    {
        const auto share = Solid(a_from, a_to, false);
        return share && *share >= 1.0f;
    }
}
