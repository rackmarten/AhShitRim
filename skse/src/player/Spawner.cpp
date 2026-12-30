#include "player/Spawner.h"

#include <cmath>
#include <vector>

namespace AhShitRim::Spawner
{
    namespace
    {
        constexpr float      kSnapFar = 600.0f;     // a spawn spot's navmesh further than this from it is somewhere else: not used
        constexpr float      kSpawnRise = 300.0f;   // a spawn spot more than this above or below the reference is a tower or a ledge: not used
        constexpr int        kSpawnTries = 6;       // spots tried per call
        constexpr RE::FormID kXMarker = 0x0000003B;  // XMarker: probes the ground for a spawn spot

        // A ground probe, taken out a step a frame: 0 disabled, 1 deleted. Actors are never deleted (deleting them left
        // dangling ones in Skyrim's AI that crashed a load); the probes are no actors.
        struct Probe
        {
            RE::ObjectRefHandle ref;
            int                 step = 0;
        };
        std::vector<Probe> g_probes;

        Point Flat(const RE::NiPoint3& a_at) { return { a_at.x, a_at.y }; }

        // The nearest navmesh to a_at, found with a marker (it has no AI, so it can go at once; an actor created only to be
        // taken out again left a dangling one in Skyrim's AI that crashed the next load).
        bool GroundAt(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_at, RE::NiPoint3& a_out, bool a_byPosition)
        {
            auto marker = Create(a_player, RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker), a_at, a_byPosition);
            if (!marker) {
                return false;
            }
            const bool found = marker->MoveToNearestNavmesh();
            a_out = marker->GetPosition();
            g_probes.push_back({ marker->CreateRefHandle(), 0 });
            // The nearest navmesh may be far off (another island of it) or in a cell that isn't loaded: Skyrim's path
            // search to and from such a spot is what crashed. Only a spot on loaded navmesh close to the one asked for.
            auto*       cell = marker->GetParentCell();
            const float off = std::hypot(a_out.x - a_at.x, a_out.y - a_at.y);
            if (found && (off > kSnapFar || !cell || !cell->IsAttached())) {
                SKSE::log::info("spawner: a spawn spot given up (its navmesh {:.0f} units off{})", off, cell && cell->IsAttached() ? "" : ", in a cell not loaded");
                return false;
            }
            return found;
        }
    }

    bool Unique(RE::TESBoundObject* a_base)
    {
        auto* npc = a_base ? a_base->As<RE::TESNPC>() : nullptr;
        return npc && npc->IsUnique();
    }

    RE::TESBoundObject* Resolve(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base)
    {
        static unsigned roll = 0;
        for (int depth = 0; depth < 4 && a_base; depth++) {
            auto* list = a_base->As<RE::TESLevCharacter>();
            if (!list) {
                return a_base->Is(RE::FormType::NPC) ? a_base : nullptr;
            }
            std::vector<std::uint16_t> levels;
            for (const auto& entry : list->entries) {
                levels.push_back(entry.level);
            }
            const int i = PickLeveled(levels.data(), static_cast<int>(levels.size()), a_player->GetLevel(), roll++);
            a_base = i >= 0 && list->entries[static_cast<std::size_t>(i)].form ? list->entries[static_cast<std::size_t>(i)].form->As<RE::TESBoundObject>() : nullptr;
        }
        return a_base && a_base->Is(RE::FormType::NPC) ? a_base : nullptr;
    }

    RE::NiPointer<RE::TESObjectREFR> Create(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base, const RE::NiPoint3& a_at, bool a_byPosition)
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* cell = a_player->GetParentCell();
        if (a_byPosition && cell && cell->IsExteriorCell()) {
            auto* tes = RE::TES::GetSingleton();
            cell = tes ? tes->GetCell(a_at) : nullptr;
            cell = cell && cell->IsAttached() ? cell : nullptr;  // none loaded there: nothing is made (Skyrim's path search from one crashed)
        }
        if (!data || !a_base || !cell) {
            return {};
        }
        return data
            ->CreateReferenceAtLocation(a_base, a_at, RE::NiPoint3(0.0f, 0.0f, a_player->GetAngleZ()), cell, a_player->GetWorldspace(), nullptr, nullptr,
                RE::ObjectRefHandle(), false, true)
            .get();
    }

    RE::TESObjectREFR* Place(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base, const RE::NiPoint3& a_at, bool a_snap, bool a_anyHeight, float a_referenceZ,
        bool a_byPosition, float a_seenWithin)
    {
        const auto   feet = a_player->GetPosition();
        RE::NiPoint3 at = a_at;
        if (a_snap && !GroundAt(a_player, a_at, at, a_byPosition)) {
            SKSE::log::info("spawner: a spawn spot given up (no navmesh)");
            return nullptr;
        }
        const bool tooHigh = !a_anyHeight && std::abs(at.z - a_referenceZ) > kSpawnRise;
        const bool seen = Seen(CameraOf(Flat(feet), a_player->GetAngleZ()), a_player->GetAngleZ(), Flat(at), a_seenWithin);
        if (tooHigh || seen) {
            SKSE::log::info("spawner: a spawn spot given up ({})", tooHigh ? "a tower or a ledge" : "in view");
            return nullptr;
        }
        return Create(a_player, a_base, at, a_byPosition).get();
    }

    RE::TESObjectREFR* PlaceRound(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base, const RE::NiPoint3& a_centre, float a_heading, int& a_tries, bool a_byPosition,
        float a_seenWithin)
    {
        const auto  feet = a_player->GetPosition();
        const float seeing = a_player->GetAngleZ();
        for (int i = 0; i < kSpawnTries; ++i) {
            const auto spot = SpawnSpot(Flat(a_centre), a_heading, a_tries++);
            if (Seen(CameraOf(Flat(feet), seeing), seeing, spot, a_seenWithin)) {
                continue;
            }
            if (auto* ref = Place(a_player, a_base, RE::NiPoint3(spot.x, spot.y, a_centre.z + 50.0f), true, false, a_centre.z, a_byPosition, a_seenWithin)) {
                return ref;
            }
        }
        return nullptr;
    }

    bool Move(RE::PlayerCharacter* a_player, RE::Actor* a_actor, const RE::NiPoint3& a_at)
    {
        auto marker = Create(a_player, RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker), a_at, true);
        if (!marker) {
            return false;
        }
        a_actor->MoveTo(marker.get());  // into the marker's cell, which SetPosition wouldn't change
        g_probes.push_back({ marker->CreateRefHandle(), 0 });
        return true;
    }

    void Unlink(RE::Actor* a_gone)
    {
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!a_gone || !lists) {
            return;
        }
        std::vector<RE::NiPointer<RE::Actor>> fighting;
        lists->ForEachHighActor([&](RE::Actor* a_actor) {
            if (a_actor && a_actor != a_gone && a_actor->GetActorRuntimeData().currentCombatTarget.get().get() == a_gone) {
                fighting.emplace_back(a_actor);
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        for (const auto& actor : fighting) {
            actor->StopCombat();
        }
        if (!a_gone->IsDead()) {
            a_gone->StopCombat();
        }
        if (!fighting.empty()) {
            SKSE::log::info("spawner: {} stop fighting {:08X} before it goes", fighting.size(), a_gone->GetFormID());
        }
    }

    void Sweep()
    {
        if (g_probes.empty()) {
            return;
        }
        auto& probe = g_probes.front();
        if (auto ref = probe.ref.get()) {
            if (probe.step == 0) {
                ref->Disable();
            } else if (!ref->As<RE::Actor>()) {
                ref->SetDelete(true);
            }
        }
        if (++probe.step >= 2) {
            g_probes.erase(g_probes.begin());
        }
    }

    void Reset() { g_probes.clear(); }
}
