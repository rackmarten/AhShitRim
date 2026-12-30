#include "player/Turf.h"

#include "Ini.h"
#include "hud/SaHud.h"
#include "player/Ground.h"
#include "player/Homies.h"
#include "player/Spawner.h"
#include "wanted.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>
#include <random>
#include <unordered_map>

namespace AhShitRim::Turf
{
    namespace
    {
        constexpr float kLookEvery = 1.0f;  // seconds between looks at the player's location
        constexpr float kFightAfter = 0.5f;  // seconds after one of the attackers is in before it goes for CJ
        constexpr float kBringEvery = 1.5f;  // seconds between tries to bring in the next of a wave
        constexpr int   kGiveUpAfter = 12;   // spots given up for a wave: it comes with the ones that found a spot (or, with none, tries again later)
        constexpr float kWaveCool = 5.0f;    // seconds before a wave that found no spot at all is tried again
        constexpr float kGoneRange = 4000.0f;  // an attacker let go leaves once this far, or out of the player's sight
        constexpr float kGoneAfter = 10.0f;    // or once let go this long, in sight or not
        constexpr float kLostRange = 20000.0f; // an attacker this far from CJ (285 m, past where a wave can be put: 200 m and a ring of 40 m, and then some) is lost: let go, and the wave sends another
        constexpr float kSeenWithin = 100.0f * Pose::kUnitsPerMeter;  // a spot further than this from CJ is out of view whichever way he looks
        constexpr float kTryCombatEvery = 3.0f;  // seconds between telling one that isn't fighting to go for CJ
        constexpr float kQuickAfterGone = 2.0f;  // seconds after the last was let go that a quick save still waits (Wanted::kQuickAfterGone)
        constexpr float kOutOfReach = 10.0f;     // seconds one may be past the loaded cells before another comes in its place
        constexpr float kSeenWithinLater[] = { kSeenWithin, 60.0f * Pose::kUnitsPerMeter, 35.0f * Pose::kUnitsPerMeter };  // with CJ looking over the whole place: they come in further off in his view
        constexpr int   kSeenTries = 4;          // tries at each
        constexpr float kSeenWithinLast = 20.0f * Pose::kUnitsPerMeter;  // and after a whole round of tries with CJ in the only way in
        constexpr float kHiddenFrom = 12.0f * Pose::kUnitsPerMeter;  // behind a rock or under a ledge they come in this far from CJ at least
        constexpr float kLooks = 120.0f;         // spots in his view looked at for that, a try
        constexpr float kGroundEvery = 2.0f;     // seconds between looks at whether more of the place's cells are loaded
        constexpr float kBackNear = 10.0f * Pose::kUnitsPerMeter;  // one who had lost his way is put back this far from the place...
        constexpr float kBackFar = 35.0f * Pose::kUnitsPerMeter;   // ...to this far, to walk
        constexpr int   kEmptyRoundsRelax = 2;   // waves that found no spot round the place: the ring is put round CJ instead

        // A takeable place as the data has it.
        struct Known
        {
            RE::BGSLocation*                   location = nullptr;
            std::string                        name;
            RE::NiPoint3                       marker;
            float                              heading = 0.0f;
            Zone                               zone;
            Gang                               gang = Gang::Bandits;  // who lives there
            std::vector<std::uint32_t>         keywords;
            std::vector<RE::BGSEncounterZone*> encounters;  // its own and those of the places inside it
        };

        // A death the sink saw: where, whose base, and whether each location holding it was cleared yet as it died.
        struct Death
        {
            std::uint32_t                                  location = 0;
            std::uint32_t                                  base = 0;
            std::vector<std::pair<std::uint32_t, bool>> cleared;
        };

        // A place just taken: its dead are counted a while longer (Skyrim's death event comes as the death ends, after the
        // place reads cleared), and the first of them replaces the bases guessed from its keywords.
        struct Lately
        {
            float left = 0.0f;
            bool  guessed = false;
        };
        constexpr float kLateDeaths = 10.0f;  // seconds

        // One of the attackers made.
        struct Attacker
        {
            RE::ObjectRefHandle actor;
            float               age = 0.0f;  // seconds since its 3D loaded
            bool                fighting = false;
            float               sinceTry = 0.0f;  // seconds since it was last told to fight
            Walk::Stray         stray;            // whether it still comes on
            float               outOfReach = 0.0f;  // seconds without its 3D, past the loaded cells
        };

        // The fight of the attack on now: CJ is near the place, the waves come.
        struct Fight
        {
            bool                  on = false;
            int                   launched = 0;   // waves sent
            int                   toBring = 0;    // of the one being sent, not in yet
            int                   failed = 0;     // spots given up for it
            int                   cameIn = 0;     // of it, made so far
            int                   emptyRounds = 0;  // waves given up with nobody in
            bool                  blocked = false;  // the last of them had ways in, all in CJ's view
            float                 retry = 0.0f;   // seconds to the next try
            float                 sinceIn = 0.0f;  // seconds since the last of them came in
            float                 cool = 0.0f;    // seconds before a wave that found no spot is tried again
            int                   tries = 0;      // the next spot of the ring round the place
            std::vector<Attacker> out;            // made in this fight, alive or not
            Ground::Map           ground;         // what can be walked to round the place
            float                 groundIn = 0.0f;  // seconds to the next look at it
            bool                  ways = false;     // it has somewhere for them to come in (Walk::Comes), seen from CJ or not
            std::optional<Walk::Vec3> side;       // where the wave's first came in: the rest come in beside him
            int                   broughtBack = 0;
            float                 farthest = 0.0f;
        };

        // An attacker let go: its fights end and it's disabled once out of the player's sight (step 0), a stray reference
        // that was no actor is deleted (step 1). Actors are never deleted (Police's leaving, the same).
        struct Leaving
        {
            RE::ObjectRefHandle ref;
            int                 step = 0;
            float               waited = 0.0f;
        };

        struct State
        {
            std::unordered_map<std::uint32_t, Known> places;  // by location form id
            bool                                     scanned = false;
            Record                                   record;
            std::vector<Zone>                        takeable;  // the zones with a place to take in them
            std::optional<std::uint16_t>             thanes;    // the holds whose capitals are painted; nothing until they're read
            std::uint16_t                            unsaid = 0;  // of them, the ones the player hasn't been told of
            Clears                                   clears;
            std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> dead;  // whose each place is, as CJ clears it
            std::vector<RE::BGSEncounterZone*>       flagged;  // the encounter zones we gave NeverResets
            std::unordered_map<std::uint32_t, Lately> lately;  // places just taken, by location form id
            bool                                     applyDue = true;
            float                                    sinceLook = 0.0f;

            std::mutex         deathsLock;  // the sink may run off the main thread
            std::vector<Death> deaths;
            std::mutex          squaresLock;  // the HUD reads them
            std::vector<Square> squares;
            std::vector<Square> rivals;            // under squaresLock too, as is
            std::optional<UnderAttack> attacked;

            Fight                fight;
            std::vector<Leaving> leaving;
            std::chrono::steady_clock::time_point goneAt;  // when the last let go was taken out
            float                clockAt = 0.0f;  // game days, the last frame CJ had the player
            bool                 clockSeen = false;
            float                debugWait = 0.0f;  // [Debug] TurfAttackHours in game days; 0 for the curve
            std::mt19937         rng{ std::random_device{}() };
        } state;

        // The holds whose capitals are Grove Street's (Crew::ThaneMask).
        std::uint16_t Cities() { return state.thanes.value_or(0); }

        float Roll() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(state.rng); }

        float Now()
        {
            const auto* calendar = RE::Calendar::GetSingleton();
            return calendar ? calendar->GetCurrentGameTime() : 0.0f;
        }

        bool Temporary(std::uint32_t a_id) { return (a_id >> 24) == 0xFF; }

        // The base to bring back for a_actor: a leveled actor's leveled list, else its own base.
        std::uint32_t BaseOf(RE::Actor* a_actor)
        {
            if (const auto* leveled = a_actor->extraList.GetByType<RE::ExtraLeveledCreature>()) {
                for (const auto* base : { leveled->originalBase, leveled->templateBase }) {
                    if (base && base->GetFormID() && !Temporary(base->GetFormID())) {
                        return base->GetFormID();
                    }
                }
            }
            const auto* base = a_actor->GetActorBase();
            return base && !Temporary(base->GetFormID()) ? base->GetFormID() : 0;
        }

        const Known* KnownOf(std::uint32_t a_location);

        // The place the attack on now is on: the zone's taker, or the first of its places the data still has.
        const Known* AttackKnown()
        {
            const auto& attack = state.record.clock.attack;
            const auto* held = attack.on ? HeldAt(state.record, attack.zone) : nullptr;
            if (!held) {
                return nullptr;
            }
            if (const auto* known = KnownOf(held->taker)) {
                return known;
            }
            for (const auto& place : held->places) {
                if (const auto* known = KnownOf(place.location)) {
                    return known;
                }
            }
            return nullptr;
        }

        // Whose a_zone is while it isn't Grove Street's; nothing for one with neither a place nor a capital.
        std::optional<Gang> RivalOf(Zone a_zone)
        {
            if (HoldOf(a_zone) >= 0) {
                return Gang::Law;
            }
            std::vector<Gang> gangs;
            for (const auto& [id, known] : state.places) {
                if (known.zone == a_zone) {
                    gangs.push_back(known.gang);
                }
            }
            return gangs.empty() ? std::nullopt : std::optional(GangOfZone(gangs));
        }

        void Refresh()
        {
            std::vector<Square> squares, rivals;
            const auto&         attack = state.record.clock.attack;
            const auto          green = PaintedZones(state.record, state.takeable, Cities());
            auto                others = state.takeable;
            for (const auto& city : kCityZones) {
                if (state.scanned && std::find(others.begin(), others.end(), city.zone) == others.end()) {
                    others.push_back(city.zone);
                }
            }
            for (const auto& zone : others) {
                const auto gang = RivalOf(zone);
                if (gang && std::none_of(green.begin(), green.end(), [&](const Painted& a_painted) { return a_painted.zone == zone; })) {
                    auto square = SquareOf(zone);
                    square.gang = *gang;
                    rivals.push_back(square);
                }
            }
            for (const auto& painted : green) {
                auto square = SquareOf(painted.zone);
                square.attacked = painted.why == Paint::Held && attack.on && attack.zone == painted.zone;
                squares.push_back(square);
            }
            std::optional<UnderAttack> attacked;
            if (const auto* known = AttackKnown()) {
                attacked = UnderAttack{ known->marker, known->name };
            }
            std::scoped_lock guard(state.squaresLock);
            state.squares = std::move(squares);
            state.rivals = std::move(rivals);
            state.attacked = std::move(attacked);
        }

        // ---- The places ----

        // The record's places in the zones they stand in, once both are read (Turf::Regroup).
        void Settle()
        {
            const auto before = state.record.zones.size();
            const bool moved = Regroup(state.record, [](std::uint32_t a_location) -> std::optional<Zone> {
                const auto* known = KnownOf(a_location);
                return known ? std::optional(known->zone) : std::nullopt;
            });
            if (moved) {
                SKSE::log::info("turf: the save's {} zone(s) were cut another way, now {}", before, state.record.zones.size());
                Refresh();
            }
        }

        void Scan()
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return;
            }
            state.places.clear();
            int noMarker = 0;
            for (auto* location : data->GetFormArray<RE::BGSLocation>()) {
                if (!location) {
                    continue;
                }
                std::vector<std::uint32_t> keywords;
                for (std::uint32_t i = 0; i < location->numKeywords; i++) {
                    if (location->keywords && location->keywords[i]) {
                        keywords.push_back(location->keywords[i]->GetFormID());
                    }
                }
                if (std::find(keywords.begin(), keywords.end(), kLocTypeClearable) == keywords.end()) {
                    continue;
                }
                const auto marker = location->worldLocMarker.get();
                const auto* world = marker ? marker->GetWorldspace() : nullptr;
                if (!marker) {
                    noMarker++;
                    continue;
                }
                if (!Takeable(keywords, world ? world->GetFormID() : 0)) {
                    continue;
                }
                Known known;
                known.location = location;
                known.name = location->GetName() && *location->GetName() ? location->GetName() : std::format("{:08X}", location->GetFormID());
                known.marker = marker->GetPosition();
                known.heading = marker->GetAngleZ();
                known.zone = ZoneOf(known.marker.x, known.marker.y);
                known.gang = GangOf(location->GetFormID(), keywords);
                known.keywords = std::move(keywords);
                state.places.emplace(location->GetFormID(), std::move(known));
            }
            // There is no way from a location to its encounter zones: each zone names its location.
            for (auto* zone : data->GetFormArray<RE::BGSEncounterZone>()) {
                auto* of = zone ? zone->data.location : nullptr;
                if (!of) {
                    continue;
                }
                for (auto& [id, known] : state.places) {
                    if (of == known.location || known.location->IsChild(of)) {
                        known.encounters.push_back(zone);
                    }
                }
            }
            auto& zones = state.takeable;
            zones.clear();
            for (const auto& [id, known] : state.places) {
                if (std::find(zones.begin(), zones.end(), known.zone) == zones.end()) {
                    zones.push_back(known.zone);
                }
            }
            state.scanned = !state.places.empty();
            SKSE::log::info("turf: {} places to take in {} zones ({} clearable ones without a map marker left out)", state.places.size(), zones.size(), noMarker);
            if (state.scanned) {
                Settle();   // the save loads first
                Refresh();  // everyone else's squares
            }
        }

        const Known* KnownOf(std::uint32_t a_location)
        {
            const auto it = state.places.find(a_location);
            return it == state.places.end() ? nullptr : &it->second;
        }

        // The first takeable place a_location is, or is inside.
        const Known* PlaceOf(const RE::BGSLocation* a_location)
        {
            for (auto* at = a_location; at; at = at->parentLoc) {
                if (const auto* known = KnownOf(at->GetFormID())) {
                    return known;
                }
            }
            return nullptr;
        }

        // ---- No reset ----

        void Keep(RE::BGSEncounterZone* a_zone)
        {
            if (!a_zone || a_zone->data.flags.all(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets)) {
                return;
            }
            a_zone->data.flags.set(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets);
            state.flagged.push_back(a_zone);
        }

        void KeepAll()
        {
            for (const auto& held : state.record.zones) {
                for (const auto& place : held.places) {
                    if (const auto* known = KnownOf(place.location)) {
                        for (auto* zone : known->encounters) {
                            Keep(zone);
                        }
                    }
                }
            }
        }

        void LetGoAll()
        {
            for (auto* zone : state.flagged) {
                zone->data.flags.reset(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets);
            }
            state.flagged.clear();
        }

        // ---- Taking ----

        Taken TakePlace(const Known& a_known)
        {
            const auto id = a_known.location->GetFormID();
            Place      place{ id, {} };
            if (auto it = state.dead.find(id); it != state.dead.end()) {
                place.bases = std::move(it->second);
                state.dead.erase(it);
            }
            const bool fallback = place.bases.empty();
            if (fallback) {
                place.bases = FallbackFor(a_known.keywords);
            }
            const auto bases = place.bases.size();
            const auto taken = Take(state.record, a_known.zone, std::move(place), Now());
            if (taken == Taken::Already) {
                return taken;
            }
            for (auto* zone : a_known.encounters) {
                Keep(zone);
            }
            state.lately[id] = { kLateDeaths, fallback };
            if (taken == Taken::Zone) {
                SaHud::ShowHelp(std::format("Grove Street took {}.", a_known.name), 6.0f, HudHelp::Kind::News);
                Refresh();
            }
            SKSE::log::info("turf: CJ cleared {} ({:08X}): {} zone {},{}; {} base(s) it was whose{}, {} encounter zone(s) never reset", a_known.name, id,
                taken == Taken::Zone ? "Grove Street took" : "one more spot in", a_known.zone.x, a_known.zone.y, bases,
                fallback ? " (by its keywords)" : "", a_known.encounters.size());
            return taken;
        }

        void Look(bool a_cjHasPlayer)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            // The places the player is in, and those where someone died while CJ had the player (a camp cleared from
            // afar, with a rifle or from a Hydra, is cleared with the player outside it).
            std::vector<const Known*> looks;
            for (auto* at = player->GetCurrentLocation(); at; at = at->parentLoc) {
                if (const auto* known = KnownOf(at->GetFormID())) {
                    looks.push_back(known);
                }
            }
            for (const auto& [id, bases] : state.dead) {
                const auto* known = KnownOf(id);
                if (known && std::find(looks.begin(), looks.end(), known) == looks.end()) {
                    looks.push_back(known);
                }
            }
            for (const auto* known : looks) {
                // Always looked at, so a clear while Skyrim's player has it is seen as such and never counts later.
                if (state.clears.Cleared(known->location->GetFormID(), known->location->IsCleared()) && a_cjHasPlayer) {
                    TakePlace(*known);
                }
            }
        }


        // ---- Counter-attacks ----

        float Hours(float a_days) { return a_days * 24.0f; }

        void Unkeep(RE::BGSEncounterZone* a_zone)
        {
            const auto it = std::find(state.flagged.begin(), state.flagged.end(), a_zone);
            if (it != state.flagged.end()) {
                a_zone->data.flags.reset(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets);
                state.flagged.erase(it);
            }
        }

        // One of ours made that was let go: out of every fight, then disabled once the player can't see it.
        void LetGo(RE::ObjectRefHandle a_ref) { state.leaving.push_back({ a_ref, 0, 0.0f }); }

        void SweepLeaving(float a_delta)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (auto& leaving : state.leaving) {
                leaving.waited += a_delta;
            }
            for (auto it = state.leaving.begin(); it != state.leaving.end(); ++it) {
                auto ref = it->ref.get();
                if (it->step == 0 && it->waited < kGoneAfter && ref && player && ref->Is3DLoaded() &&
                    ref->GetPosition().GetDistance(player->GetPosition()) <= kGoneRange) {
                    bool unused = false;
                    if (player->HasLineOfSight(ref.get(), unused)) {
                        continue;  // in sight: it stays until it isn't
                    }
                }
                if (ref) {
                    if (it->step == 0) {
                        Spawner::Unlink(ref->As<RE::Actor>());
                        ref->Disable();
                    } else if (!ref->As<RE::Actor>()) {
                        ref->SetDelete(true);
                    }
                }
                if (++it->step >= 2) {
                    state.leaving.erase(it);
                    state.goneAt = std::chrono::steady_clock::now();
                }
                break;
            }
        }

        int Alive()
        {
            int alive = 0;
            for (const auto& attacker : state.fight.out) {
                auto  ref = attacker.actor.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                alive += actor && !actor->IsDead() ? 1 : 0;
            }
            return alive;
        }

        // Attackers whose reference is gone (their cell went) or who are lost (far off or past the loaded cells, never come
        // back) are let go, and the wave sends one more for each, so the defence never waits on one that can't be found.
        void PruneLost(RE::PlayerCharacter* a_player, float a_delta)
        {
            auto& fight = state.fight;
            for (auto it = fight.out.begin(); it != fight.out.end();) {
                auto  ref = it->actor.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (actor && actor->IsDead()) {
                    ++it;
                    continue;
                }
                it->outOfReach = actor && actor->Is3DLoaded() ? 0.0f : it->outOfReach + a_delta;
                if (actor && it->outOfReach < kOutOfReach && actor->GetPosition().GetDistance(a_player->GetPosition()) <= kLostRange) {
                    ++it;
                    continue;
                }
                SKSE::log::info("turf: one of theirs ({}) is lost: another comes in its place", actor ? std::format("{:08X}, {:.0f} units off", actor->GetFormID(), actor->GetPosition().GetDistance(a_player->GetPosition())) : "its reference is gone");
                if (actor) {
                    actor->StopCombat();
                    LetGo(it->actor);
                }
                it = fight.out.erase(it);
                fight.toBring++;
            }
        }

        // The fight is off: the attackers left standing are let go, the waves start again if CJ comes back.
        void EndFight(const char* a_why)
        {
            auto& fight = state.fight;
            if (!fight.on && fight.out.empty()) {
                return;
            }
            int gone = 0;
            for (const auto& attacker : fight.out) {
                auto  ref = attacker.actor.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (actor && !actor->IsDead()) {
                    actor->StopCombat();
                    LetGo(attacker.actor);
                    gone++;
                }
            }
            SKSE::log::info("turf: the fight is off ({}): {} of theirs let go after {} wave(s)", a_why, gone, fight.launched);
            fight = {};
        }

        // Whether a_id can come back as someone: a game record that is an NPC or a levelled list of them, and no unique one
        // (a named boss). A place whose only dead were such falls back to its zone's, then its kind's.
        bool Usable(std::uint32_t a_id)
        {
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(a_id);
            return base && (base->Is(RE::FormType::NPC) || base->Is(RE::FormType::LeveledNPC)) && Spawner::Spawnable(a_id, Spawner::Unique(base));
        }

        // The bases the place's old owners come back as: the place's, else any of its zone's, else its kind's.
        std::vector<std::uint32_t> OwnersOf(const Held& a_held, const Known& a_place)
        {
            const auto usable = [](const std::vector<std::uint32_t>& a_from) {
                std::vector<std::uint32_t> out;
                for (const auto id : a_from) {
                    if (Usable(id)) {
                        out.push_back(id);
                    }
                }
                return out;
            };
            std::vector<std::uint32_t> bases;
            for (const auto& place : a_held.places) {
                if (place.location == a_place.location->GetFormID()) {
                    bases = usable(place.bases);
                }
            }
            for (const auto& place : a_held.places) {
                if (bases.empty()) {
                    bases = usable(place.bases);
                }
            }
            return bases.empty() ? usable(FallbackFor(a_place.keywords)) : bases;
        }

        Walk::Vec3   W(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y, a_p.z }; }
        RE::NiPoint3 N(const Walk::Vec3& a_p) { return { a_p.x, a_p.y, a_p.z }; }

        // A spot on a_ground out of CJ's view, between a_near and a_far to walk from a_centre, clear of everyone in already. With
        // a_hidden one he looks towards but can't see (Ground::Clear, from his head and from the camera) does too: a share of them
        // is looked at, as it takes rays.
        std::optional<Walk::Spot> SpotOn(RE::PlayerCharacter* a_player, const std::vector<Walk::Spot>& a_ground, const RE::NiPoint3& a_centre,
            const std::optional<Walk::Vec3>& a_side, float a_near, float a_far, float a_seenWithin, bool a_hidden)
        {
            const float             looking = a_player->GetAngleZ();
            const auto              feet = a_player->GetPosition();
            const auto              camera = Spawner::CameraOf({ feet.x, feet.y }, looking);
            std::vector<Walk::Vec3> taken;
            for (const auto& attacker : state.fight.out) {
                if (const auto ref = attacker.actor.get(); ref && !ref->IsDead()) {
                    taken.push_back(W(ref->GetPosition()));
                }
            }
            const float        share = kLooks / static_cast<float>((std::max)(a_ground.size(), std::size_t{ 1 }));
            const RE::NiPoint3 eyes[] = { feet + RE::NiPoint3(0.0f, 0.0f, 120.0f), { camera.x, camera.y, feet.z + 170.0f } };
            const auto         seen = [&](const Walk::Vec3& a_at) {
                if (!Spawner::Seen(camera, looking, { a_at.x, a_at.y }, a_seenWithin)) {
                    return false;
                }
                const auto at = N(a_at);
                if (!a_hidden || at.GetDistance(feet) < kHiddenFrom || Roll() > share) {
                    return true;
                }
                return std::any_of(std::begin(eyes), std::end(eyes), [&](const RE::NiPoint3& a_eye) {
                    return Ground::Clear(a_eye, at + RE::NiPoint3(0.0f, 0.0f, 130.0f)) || Ground::Clear(a_eye, at + RE::NiPoint3(0.0f, 0.0f, 50.0f));
                });
            };
            return Walk::PickComing(a_ground, W(a_centre), seen, a_side, taken, Roll(), a_near, a_far);
        }

        // The next of the wave comes in, out of view round the place. False when no spot turned up.
        bool BringOne(RE::PlayerCharacter* a_player, const Known& a_place, const Held& a_held)
        {
            const auto bases = OwnersOf(a_held, a_place);
            if (bases.empty()) {
                SKSE::log::info("turf: nobody to send back to {}", a_place.name);
                return false;
            }
            auto* base = Spawner::Resolve(a_player, RE::TESForm::LookupByID<RE::TESBoundObject>(bases[static_cast<std::size_t>(Roll() * static_cast<float>(bases.size())) % bases.size()]));
            if (!base || !Spawner::Spawnable(base->GetFormID(), Spawner::Unique(base))) {
                SKSE::log::info("turf: a list of {} came to {:08X}, no one to send back: tried again", a_place.name, base ? base->GetFormID() : 0);
                return false;
            }
            // On ground that can be walked from to the place, never within sight of CJ (a spot over 100 m off is out of view
            // whichever way he looks: the cone has no end, and the place can be in front of him). A place with no such ground
            // (a steep camp, a ledge) has the ring round its marker, and is given up on for the ring round CJ, as the police use.
            auto&               fight = state.fight;
            const auto          feet = a_player->GetPosition();
            const bool          roundCj = fight.emptyRounds >= kEmptyRoundsRelax;
            RE::TESObjectREFR*  ref = nullptr;
            float               walk = 0.0f;
            if (!roundCj && fight.ways) {
                const auto seenWithin = fight.blocked ? kSeenWithinLast : kSeenWithinLater[(std::min)(fight.failed / kSeenTries, static_cast<int>(std::size(kSeenWithinLater)) - 1)];
                if (const auto spot = SpotOn(a_player, fight.ground.spots, a_place.marker, fight.side, Walk::kComeNear, Walk::kComeFar, seenWithin, true)) {
                    ref = Spawner::Create(a_player, base, N(spot->at), true).get();
                    walk = spot->path / Pose::kUnitsPerMeter;
                    if (!ref) {
                        fight.side.reset();  // its cell isn't loaded: not the same spot again
                    } else if (!fight.side) {
                        fight.side = spot->at;
                    }
                    fight.farthest = (std::max)(fight.farthest, walk);
                }
            } else {
                ref = Spawner::PlaceRound(a_player, base, roundCj ? feet : a_place.marker, a_player->GetAngleZ(), fight.tries, !roundCj, kSeenWithin);
            }
            auto*       actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor) {
                if (ref) {
                    LetGo(ref->CreateRefHandle());  // made, but no actor: it goes again
                }
                return false;
            }
            // They came to take it back: none of them runs from a fight.
            actor->AsActorValueOwner()->SetActorValue(RE::ActorValue::kConfidence, 4.0f);
            fight.out.push_back({ actor->CreateRefHandle(), 0.0f, false, kTryCombatEvery });
            const auto at = actor->GetPosition();
            SKSE::log::info("turf: one of {} ({:08X}, base {:08X}) comes in at ({:.0f},{:.0f},{:.0f}), {:.0f} units from CJ{}", a_place.name, actor->GetFormID(),
                base->GetFormID(), at.x, at.y, at.z, at.GetDistance(feet), walk > 0.0f ? std::format(", {:.0f} m to walk to the place", walk) : "");
            return true;
        }

        void Say(std::string a_text) { SaHud::ShowHelp(std::move(a_text), 8.0f, HudHelp::Kind::News); }

        // The capitals of the holds the player is Thane of are Grove Street's. A title that comes while the game runs is
        // said, once CJ has the player; the ones a save came with aren't.
        void LookAtCities(bool a_cjHasPlayer)
        {
            if (const auto now = Homies::Thanes(); now && now != state.thanes) {
                if (state.thanes) {
                    state.unsaid |= static_cast<std::uint16_t>(*now & ~*state.thanes);
                }
                state.thanes = now;
                state.unsaid &= *now;
                Refresh();
            }
            if (!state.unsaid || !a_cjHasPlayer) {
                return;
            }
            std::string cities;
            for (std::size_t hold = 0; hold < kCityNames.size(); ++hold) {
                if ((state.unsaid >> hold) & 1) {
                    cities += std::format("{}{}", cities.empty() ? "" : ", ", kCityNames[hold]);
                }
            }
            state.unsaid = 0;
            Say(std::format("Grove Street runs {}.", cities));
            SKSE::log::info("turf: Thane now, Grove Street's: {}", cities);
        }

        void StartedAttack(const Known& a_place)
        {
            state.fight = {};
            Refresh();
            Say(std::format("Grove Street's turf at {} is under attack!", a_place.name));
            SKSE::log::info("turf: {} ({:08X}) is under attack: zone {},{}, {:.0f} game hours to defend it", a_place.name, a_place.location->GetFormID(), a_place.zone.x,
                a_place.zone.y, Hours(kDeadlineDays));
        }

        // Grove Street lost a_held: gone from the record, so its homies go; its places can reset, NeverResets comes off
        // them and they read not cleared, so Skyrim's next reset brings the old owners back and CJ can clear them again.
        void LoseZone(const Held& a_held)
        {
            const auto* named = KnownOf(a_held.taker);
            const auto  name = named ? named->name : std::string("a zone");
            for (const auto& place : a_held.places) {
                const auto* known = KnownOf(place.location);
                if (!known) {
                    continue;
                }
                for (auto* zone : known->encounters) {
                    // Another held place may still be inside the same encounter zone.
                    const bool shared = std::any_of(state.places.begin(), state.places.end(), [&](const auto& a_other) {
                        return a_other.second.location != known->location && Holds(state.record, a_other.first) &&
                               std::find(a_other.second.encounters.begin(), a_other.second.encounters.end(), zone) != a_other.second.encounters.end();
                    });
                    if (!shared) {
                        Unkeep(zone);
                    }
                }
                known->location->cleared = false;
                known->location->AddChange(RE::BGSLocation::ChangeFlags::kCleared);
                state.clears.Cleared(place.location, false);  // so its next clear counts again
                state.dead.erase(place.location);
                state.lately.erase(place.location);
            }
            Refresh();
            Say(std::format("Grove Street lost {}.", name));
            SKSE::log::info("turf: Grove Street lost {} (zone {},{}): {} place(s) not cleared again, no more NeverResets", name, a_held.zone.x, a_held.zone.y, a_held.places.size());
        }

        // Whom an attacker goes for: whoever is nearest, CJ or a homie of the place.
        RE::Actor* Nearest(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_at, float& a_metres)
        {
            auto* homie = Homies::Nearest(a_at);
            auto* nearest = homie && homie->GetPosition().GetDistance(a_at) < a_player->GetPosition().GetDistance(a_at) ? homie : a_player;
            a_metres = nearest->GetPosition().GetDistance(a_at) / Pose::kUnitsPerMeter;
            return nearest;
        }

        // Whether a_actor has a bow, a staff or a spell in hand: he fights from where he sees his target.
        bool Shoots(RE::Actor* a_actor)
        {
            for (const bool left : { false, true }) {
                const auto* object = a_actor->GetEquippedObject(left);
                const auto* weapon = object ? object->As<RE::TESObjectWEAP>() : nullptr;
                if (object && (object->Is(RE::FormType::Spell) || (weapon && (weapon->IsBow() || weapon->IsCrossbow() || weapon->IsStaff())))) {
                    return true;
                }
            }
            return false;
        }

        // An attacker, a frame: set on the nearest of CJ and the homies half a second after it is in, and again every few
        // seconds while it isn't in a fight. One who neither fights nor comes nearer (it lost sight of everyone and searches
        // about, stands where there is no way down, or under a ledge with a homie on it) is told again, then put back in near the place, out of view.
        void StepAttacker(RE::PlayerCharacter* a_player, const Known& a_place, Attacker& a_attacker, RE::Actor* a_actor, float a_delta)
        {
            auto& fight = state.fight;
            a_attacker.age += a_delta;
            a_attacker.sinceTry += a_delta;
            if (a_attacker.age < kFightAfter) {
                return;
            }
            float metres = 0.0f;
            auto* nearest = Nearest(a_player, a_actor->GetPosition(), metres);
            if (a_attacker.sinceTry >= kTryCombatEvery && !a_actor->IsInCombat()) {
                a_attacker.sinceTry = 0.0f;
                const bool fights = a_actor->StartCombat(nearest);
                if (!a_attacker.fighting) {
                    SKSE::log::info("turf: {:08X} goes for {} ({})", a_actor->GetFormID(), nearest == a_player ? "CJ" : "a homie", fights ? "fighting" : "won't fight");
                }
                a_attacker.fighting = true;
            }
            bool       unused = false;
            const auto target = a_actor->GetActorRuntimeData().currentCombatTarget.get();
            if (target) {
                metres = (std::min)(metres, target->GetPosition().GetDistance(a_actor->GetPosition()) / Pose::kUnitsPerMeter);  // one of CJ's followers, or a passer-by
            }
            const bool sees = target && a_actor->HasLineOfSight(target.get(), unused);
            switch (a_attacker.stray.Update(a_delta, metres, sees, Shoots(a_actor))) {
            case Walk::Stray::Do::Again:
                a_actor->StopCombat();  // and set on the nearest again half a second on: not in one frame, which Skyrim takes as nothing
                a_attacker.sinceTry = kTryCombatEvery - 0.5f;
                break;
            case Walk::Stray::Do::Back: {
                const auto was = a_actor->GetPosition();
                if (fight.ground.spots.empty() || a_player->HasLineOfSight(a_actor, unused)) {
                    break;  // nobody goes up in smoke before CJ's eyes: he can be shot there
                }
                const auto spot = SpotOn(a_player, fight.ground.spots, a_place.marker, std::nullopt, kBackNear, kBackFar, kSeenWithin, true);
                if (spot && Spawner::Move(a_player, a_actor, N(spot->at))) {
                    a_actor->StopCombat();
                    a_attacker.sinceTry = kTryCombatEvery - 0.5f;
                    fight.broughtBack++;
                    SKSE::log::info("turf: {:08X} had lost his way at ({:.0f},{:.0f},{:.0f}), {:.0f} m from anyone: back in {:.0f} m to walk from the place", a_actor->GetFormID(),
                        was.x, was.y, was.z, metres, spot->path / Pose::kUnitsPerMeter);
                }
                break;
            }
            default:
                break;
            }
        }

        // The wave fight, a frame: CJ near the place gets the waves, one once the last is down; the last down is the defence.
        void StepFight(RE::PlayerCharacter* a_player, float a_delta)
        {
            auto&       fight = state.fight;
            const auto* place = AttackKnown();
            const auto* held = place ? HeldAt(state.record, state.record.clock.attack.zone) : nullptr;
            if (!place || !held) {
                return;
            }
            // CJ's distance to the place: only in Tamriel's open air, where its marker is.
            const auto*  world = a_player->GetWorldspace();
            const auto*  cell = a_player->GetParentCell();
            float        distance = 1.0e9f;
            if (world && world->GetFormID() == kTamriel && cell && cell->IsExteriorCell()) {
                const auto feet = a_player->GetPosition();
                distance = std::hypot(feet.x - place->marker.x, feet.y - place->marker.y);
            }
            const bool inRange = InRange(fight.on, distance);
            if (fight.on && !inRange) {
                EndFight(distance > 1.0e8f ? "CJ is out of Tamriel's open air" : "CJ went too far");
                return;
            }
            if (!inRange) {
                return;
            }
            if (!fight.on) {
                fight.on = true;
                SKSE::log::info("turf: CJ is {:.0f} m from {}: the waves come", distance / Pose::kUnitsPerMeter, place->name);
            }
            // The ground about the place, read as its cells load. From 200 m off they aren't yet, and as CJ goes away again they
            // go: the fight waits for him then.
            const int loaded = Ground::Loaded(a_player, place->marker);
            if (loaded == 0) {
                return;
            }
            if ((fight.groundIn -= a_delta) <= 0.0f && loaded > fight.ground.cells) {
                fight.groundIn = kGroundEvery;
                fight.ground = Ground::Read(a_player, place->marker);
                fight.ways = std::any_of(fight.ground.spots.begin(), fight.ground.spots.end(), [&](const Walk::Spot& a_spot) { return Walk::Comes(a_spot, W(place->marker)); });
                fight.emptyRounds = fight.ways ? 0 : fight.emptyRounds;
            }
            PruneLost(a_player, a_delta);
            for (auto& attacker : fight.out) {
                auto  ref = attacker.actor.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (actor && !actor->IsDead() && actor->Is3DLoaded()) {
                    StepAttacker(a_player, *place, attacker, actor, a_delta);
                }
            }
            fight.retry -= a_delta;
            fight.cool -= a_delta;
            fight.sinceIn += a_delta;
            const int total = Waves(Contested(state.record, Cities()));
            const int standing = Alive() + fight.toBring;
            switch (NextWave(fight.launched, total, standing)) {
            case Next::Hold:
                if (fight.toBring > 0 && fight.retry <= 0.0f) {
                    fight.retry = kBringEvery;
                    const bool roundCj = fight.emptyRounds >= kEmptyRoundsRelax;  // as BringOne will put it
                    if (BringOne(a_player, *place, *held)) {
                        fight.toBring--;
                        fight.cameIn++;
                        fight.sinceIn = 0.0f;
                        fight.failed = 0;
                        fight.blocked = false;
                        if (!roundCj) {
                            fight.emptyRounds = 0;  // the place has ground; a ring round CJ keeps the ring there for the rest of the attack
                        }
                    } else if (++fight.failed >= kGiveUpAfter) {
                        // No more spots for it: it comes with the ones in (or, with none, it's tried again later, and
                        // after a few such rounds the ring is put round CJ).
                        SKSE::log::info("turf: wave {} of {}: no spot for {} of it, it comes with the rest", fight.launched, total, fight.toBring);
                        fight.toBring = 0;
                        fight.failed = 0;
                        if (fight.cameIn == 0) {
                            fight.launched--;
                            fight.cool = kWaveCool;
                            fight.emptyRounds += fight.ways ? 0 : 1;
                            fight.blocked = fight.ways;  // with a way in it was CJ in it or looking over it: next they come in nearer
                        }
                    }
                }
                break;
            case Next::Launch:
                if (fight.cool <= 0.0f) {
                    fight.launched++;
                    fight.toBring = WaveSize(Roll());
                    fight.failed = 0;
                    fight.cameIn = 0;
                    fight.side.reset();
                    fight.retry = 0.0f;
                    SKSE::log::info("turf: wave {} of {} at {}: {} of them", fight.launched, total, place->name, fight.toBring);
                }
                break;
            case Next::Defended: {
                const auto name = place->name;
                Defend(state.record);
                fight = {};
                Refresh();
                Say("Turf defended.");
                SKSE::log::info("turf: {} defended: all {} wave(s) down", name, total);
                break;
            }
            }
        }

        // The clock a frame: game time that passed while CJ had the player runs the wait and the deadline.
        void StepClock(bool a_cjHasPlayer, float a_delta)
        {
            const float now = Now();
            float       days = 0.0f;
            if (a_cjHasPlayer && state.clockSeen) {
                days = (std::max)(0.0f, now - state.clockAt);
            }
            state.clockAt = now;
            state.clockSeen = true;
            if (days >= 0.04f) {
                SKSE::log::info("turf: {:.1f} game hours went by (a wait or fast travel)", Hours(days));
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!a_cjHasPlayer) {
                EndFight("the Dragonborn has the player");
                return;
            }
            const auto before = state.record.clock.attack;
            const auto outcome = Tick(state.record, days, { Roll(), Roll() }, state.debugWait, Cities(), a_delta, state.takeable);
            if (outcome.step == Step::Started) {
                if (const auto* place = AttackKnown()) {
                    StartedAttack(*place);
                } else {
                    // A held zone none of whose places the data has any more (a mod gone): nothing to defend.
                    SKSE::log::warn("turf: zone {},{} has no place the data knows: the attack on it is called off", outcome.zone.x, outcome.zone.y);
                    Defend(state.record);
                }
            } else if (outcome.step == Step::Lost) {
                EndFight("the deadline passed");
                if (auto held = Lose(state.record, outcome.zone)) {
                    LoseZone(*held);
                }
            } else if (before.on && !state.record.clock.attack.on) {
                EndFight("the zone is gone, or a Thane's city now");
                Refresh();
            }
            if (state.record.clock.attack.on && player) {
                StepFight(player, a_delta);
            }
        }

        class DeathSink : public RE::BSTEventSink<RE::TESDeathEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                if (!a_event || !a_event->dead) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* dying = a_event->actorDying.get();
                auto* actor = dying ? dying->As<RE::Actor>() : nullptr;
                auto* location = actor ? actor->GetCurrentLocation() : nullptr;
                // Never the player's own: a homie (his soldier's base), a follower, a summon. Nor a passer-by (a courier, a
                // traveller): whose the place was is hostile to the player.
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!location || !player || actor->IsPlayerTeammate() || actor->IsCommandedActor() || !actor->IsHostileToActor(player)) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                Death death{ location->GetFormID(), BaseOf(actor), {} };
                if (!death.base || death.base == Wanted::kCaptainImperial) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                for (auto* at = location; at; at = at->parentLoc) {
                    death.cleared.emplace_back(at->GetFormID(), at->IsCleared());
                }
                std::scoped_lock guard(state.deathsLock);
                state.deaths.push_back(std::move(death));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        std::uint32_t Resolve(std::uint32_t a_id)
        {
            RE::FormID resolved = 0;
            const auto* serialization = SKSE::GetSerializationInterface();
            return a_id && serialization && serialization->ResolveFormID(a_id, resolved) ? resolved : 0;
        }

        DebugPlace Describe(const Known& a_known)
        {
            DebugPlace out;
            out.location = a_known.location->GetFormID();
            out.name = a_known.name;
            out.zone = a_known.zone;
            out.marker = a_known.marker;
            out.cleared = a_known.location->IsCleared();
            out.held = Holds(state.record, out.location);
            out.encounterZones = static_cast<int>(a_known.encounters.size());
            out.neverResets = !a_known.encounters.empty() && std::all_of(a_known.encounters.begin(), a_known.encounters.end(), [](auto* a_zone) {
                return a_zone->data.flags.all(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets);
            });
            for (const auto& held : state.record.zones) {
                for (const auto& place : held.places) {
                    if (place.location == out.location) {
                        out.bases = place.bases;
                    }
                }
            }
            return out;
        }
    }

    void OnDataLoaded()
    {
        static DeathSink deaths;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESDeathEvent>(&deaths);
        }
        // [Debug] TurfAttackHours: the wait for each attack in game hours, instead of the curve (2 days at 3 zones down to 1 at 10).
        if (const auto text = Ini::Value("Debug", "TurfAttackHours"); !text.empty()) {
            try {
                state.debugWait = (std::max)(0.0f, std::stof(text)) / 24.0f;
            } catch (...) {
                SKSE::log::warn("turf: [Debug] TurfAttackHours={} isn't a number, the wait stays as it is", text);
            }
        }
        if (state.debugWait > 0.0f) {
            SKSE::log::info("turf: [Debug] TurfAttackHours: each attack comes {:.2f} game hours after the last", Hours(state.debugWait));
        }
    }

    void Update(bool a_cjHasPlayer, float a_delta)
    {
        std::vector<Death> deaths;
        {
            std::scoped_lock guard(state.deathsLock);
            deaths.swap(state.deaths);
        }
        if (!state.scanned) {
            Scan();
            if (!state.scanned) {
                return;
            }
        }
        for (const auto& death : deaths) {
            const auto* place = PlaceOf(RE::TESForm::LookupByID<RE::BGSLocation>(death.location));
            const auto  id = place ? place->location->GetFormID() : 0;
            if (!place) {
                continue;
            }
            if (const auto late = state.lately.find(id); late != state.lately.end()) {
                if (auto* held = HeldPlace(state.record, id)) {
                    if (late->second.guessed) {
                        late->second.guessed = false;
                        held->bases.clear();
                        SKSE::log::info("turf: whose {} was comes from its dead now, not its keywords", place->name);
                    }
                    AddBase(held->bases, death.base);
                }
            } else if (a_cjHasPlayer && !Holds(state.record, id)) {
                AddBase(state.dead[id], death.base);
                for (const auto& [at, cleared] : death.cleared) {
                    if (at == id) {
                        state.clears.Saw(id, cleared);
                    }
                }
            }
        }
        for (auto it = state.lately.begin(); it != state.lately.end();) {
            it->second.left -= a_delta;
            it = it->second.left <= 0.0f ? state.lately.erase(it) : std::next(it);
        }
        if (state.applyDue) {
            state.applyDue = false;
            KeepAll();
            Refresh();
        }
        StepClock(a_cjHasPlayer, a_delta);
        SweepLeaving(a_delta);
        state.sinceLook += a_delta;
        if (state.sinceLook < kLookEvery) {
            return;
        }
        state.sinceLook = 0.0f;
        Look(a_cjHasPlayer);
        LookAtCities(a_cjHasPlayer);
    }

    void OnGameLoad()
    {
        state.clears.Forget();
        state.dead.clear();
        state.lately.clear();
        state.applyDue = true;
        state.fight = {};  // the actors are the load's now: nothing is done to them
        state.leaving.clear();
        state.clockSeen = false;
        state.thanes.reset();
        state.unsaid = 0;
        Homies::ForgetThanes();  // the loaded game's are read afresh
        Spawner::Reset();
        std::scoped_lock guard(state.deathsLock);
        state.deaths.clear();
    }

    std::vector<Spot> SpotsNear(const RE::NiPoint3& a_at, float a_radius)
    {
        std::vector<Spot> out;
        for (const auto& held : state.record.zones) {
            for (const auto& place : held.places) {
                const auto* known = KnownOf(place.location);
                if (known && std::hypot(known->marker.x - a_at.x, known->marker.y - a_at.y) <= a_radius) {
                    out.push_back({ place.location, known->marker, known->heading, known->name });
                }
            }
        }
        return out;
    }

    std::vector<Square> Squares()
    {
        std::scoped_lock guard(state.squaresLock);
        return state.squares;
    }

    std::vector<Square> Rivals()
    {
        std::scoped_lock guard(state.squaresLock);
        return state.rivals;
    }

    std::optional<About> AboutAt(float a_x, float a_y)
    {
        const auto zone = ZoneOf(a_x, a_y);
        const auto green = PaintedZones(state.record, state.takeable, Cities());
        const auto painted = std::find_if(green.begin(), green.end(), [&](const Painted& a_painted) { return a_painted.zone == zone; });
        const bool ours = painted != green.end();
        const auto rival = RivalOf(zone);
        if (!state.scanned || (!ours && !rival && !IsLand(zone))) {
            return std::nullopt;
        }
        About       out;
        const auto& attack = state.record.clock.attack;
        const auto* attacked = ours && attack.on && attack.zone == zone ? AttackKnown() : nullptr;
        out.square = SquareOf(zone);
        out.square.attacked = attacked != nullptr;
        out.square.gang = ours ? Gang::Grove : rival.value_or(Gang::Grove);
        std::vector<const Known*> places;
        for (const auto& [id, known] : state.places) {
            if (known.zone == zone) {
                places.push_back(&known);
            }
        }
        std::sort(places.begin(), places.end(), [](const Known* a_left, const Known* a_right) { return a_left->name < a_right->name; });
        std::vector<Sight> sights;
        for (const auto* known : places) {
            const bool held = Holds(state.record, known->location->GetFormID());
            const bool cleared = !held && known->location->IsCleared();
            sights.push_back({ known->name, held, cleared });
            out.spots.push_back({ known->marker, held, cleared });
        }
        out.caption = Describe(zone, ours ? std::optional(painted->why) : std::nullopt, out.square.gang, sights, attacked ? std::string_view(attacked->name) : std::string_view());
        return out;
    }

    bool Ours(const RE::Actor* a_actor)
    {
        const auto* world = a_actor ? a_actor->GetWorldspace() : nullptr;
        if (!world || (world->GetFormID() != kTamriel && (!world->parentWorld || world->parentWorld->GetFormID() != kTamriel))) {
            return false;
        }
        const auto       at = a_actor->GetPosition();
        std::scoped_lock guard(state.squaresLock);
        return std::any_of(state.squares.begin(), state.squares.end(),
            [&](const Square& a_s) { return at.x >= a_s.left && at.x < a_s.right && at.y >= a_s.bottom && at.y < a_s.top; });
    }

    int Attackers()
    {
        const bool recently = std::chrono::duration<float>(std::chrono::steady_clock::now() - state.goneAt).count() < kQuickAfterGone;
        return Alive() + static_cast<int>(state.leaving.size()) + (recently ? 1 : 0);
    }

    bool IsAttacker(const RE::Actor* a_actor)
    {
        return std::any_of(state.fight.out.begin(), state.fight.out.end(), [&](const Attacker& a_attacker) { return a_attacker.actor.get().get() == a_actor; });
    }

    std::optional<Battle> Fighting()
    {
        const auto* place = state.fight.on ? AttackKnown() : nullptr;
        if (!place) {
            return std::nullopt;
        }
        Battle battle{ place->marker, {} };
        for (const auto& attacker : state.fight.out) {
            auto  ref = attacker.actor.get();
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (actor && !actor->IsDead() && actor->Is3DLoaded()) {
                battle.attackers.push_back(actor);
            }
        }
        battle.press = battle.attackers.empty() ? 0.0f : Walk::Press(state.fight.sinceIn);
        return battle;
    }

    std::optional<UnderAttack> Attacked()
    {
        std::scoped_lock guard(state.squaresLock);
        return state.attacked;
    }

    int DebugPainted(Paint a_why)
    {
        const auto painted = PaintedZones(state.record, state.takeable, Cities());
        return static_cast<int>(std::count_if(painted.begin(), painted.end(), [&](const Painted& a_painted) { return a_painted.why == a_why; }));
    }

    int DebugPlaceCount() { return static_cast<int>(state.places.size()); }

    DebugAttack DebugAttackNow()
    {
        DebugAttack out;
        const auto& clock = state.record.clock;
        out.hoursToNext = clock.wait < 0.0f ? -1.0f : Hours(clock.wait);
        for (const auto& attacker : state.fight.out) {
            if (const auto ref = attacker.actor.get(); ref && !ref->IsDead()) {
                out.standing.push_back(ref->GetFormID());
            }
        }
        out.recent = clock.recent;
        out.rest = clock.rest;
        out.on = clock.attack.on;
        out.zone = clock.attack.zone;
        out.hoursLeft = clock.attack.on ? Hours(clock.attack.left) : 0.0f;
        out.waves = Waves(Contested(state.record, Cities()));
        if (const auto* place = AttackKnown()) {
            out.location = place->location->GetFormID();
            out.name = place->name;
        }
        out.fighting = state.fight.on;
        out.launched = state.fight.launched;
        out.alive = Alive();
        out.toBring = state.fight.toBring;
        out.made = static_cast<int>(state.fight.out.size());
        out.ground = static_cast<int>(state.fight.ground.spots.size());
        out.broughtBack = state.fight.broughtBack;
        out.farthest = state.fight.farthest;
        return out;
    }

    bool DebugStartAttack(std::uint32_t a_location)
    {
        const auto* known = KnownOf(a_location);
        if (!known || !Holds(state.record, a_location) || !HeldAt(state.record, known->zone)) {
            return false;
        }
        EndFight("the kit starts another");
        state.record.clock.attack = { true, known->zone, kDeadlineDays };
        state.record.clock.Attacked(known->zone);
        state.record.clock.wait = -1.0f;
        StartedAttack(*known);
        return true;
    }

    std::vector<DebugPlace> DebugHeld()
    {
        std::vector<DebugPlace> out;
        for (const auto& held : state.record.zones) {
            for (const auto& place : held.places) {
                if (const auto* known = KnownOf(place.location)) {
                    out.push_back(Describe(*known));
                }
            }
        }
        return out;
    }

    bool DebugFind(std::uint32_t a_location, DebugPlace& a_out)
    {
        if (!state.scanned) {
            Scan();
        }
        const auto* known = KnownOf(a_location);
        if (!known) {
            return false;
        }
        a_out = Describe(*known);
        return true;
    }

    bool DebugTake(std::uint32_t a_location, Taken& a_taken)
    {
        if (!state.scanned) {
            Scan();
        }
        const auto* known = KnownOf(a_location);
        if (!known) {
            return false;
        }
        a_taken = TakePlace(*known);
        return true;
    }

    void DebugClear()
    {
        EndFight("the kit lets every zone go");
        LetGoAll();
        state.record = {};
        state.lately.clear();
        Homies::DebugThanes(0);
        state.thanes = std::uint16_t{ 0 };
        state.unsaid = 0;
        Refresh();
        SKSE::log::info("turf: every zone and title let go (the test kit)");
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        const auto bytes = Write(state.record);
        if (!a_intfc->WriteRecord(kRecordType, kVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
            SKSE::log::error("turf: the co-save record could not be written");
            return;
        }
        SKSE::log::info("turf: saved {} zone(s)", state.record.zones.size());
    }

    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size)
    {
        Record record;
        if (!Read(a_version, a_data, a_size, record)) {
            SKSE::log::warn("turf: the co-save record (version {}, {} bytes) doesn't read, Grove Street holds nothing", a_version, a_size);
            return;
        }
        // The form ids as the save had them, for this load order; a place whose plugin is gone is dropped.
        int dropped = 0;
        for (auto& held : record.zones) {
            held.taker = Resolve(held.taker);
            std::erase_if(held.places, [&](Place& a_place) {
                a_place.location = Resolve(a_place.location);
                if (!a_place.location) {
                    dropped++;
                    return true;
                }
                std::vector<std::uint32_t> bases;
                for (const auto base : a_place.bases) {
                    AddBase(bases, Resolve(base));
                }
                a_place.bases = std::move(bases);
                return false;
            });
            if (!held.taker && !held.places.empty()) {
                held.taker = held.places.front().location;
            }
        }
        std::erase_if(record.zones, [](const Held& a_held) { return a_held.places.empty(); });
        state.record = std::move(record);
        state.applyDue = true;
        if (state.scanned) {
            Settle();
            KeepAll();  // now, before the loaded cells get a chance to reset; Update does it again for a first load
        }
        Refresh();
        SKSE::log::info("turf: loaded {} zone(s){}", state.record.zones.size(), dropped ? std::format(", {} place(s) of a plugin no longer loaded dropped", dropped) : "");
    }

    void Revert()
    {
        state.fight = {};
        state.leaving.clear();
        state.clockSeen = false;
        LetGoAll();
        state.record = {};
        state.dead.clear();
        state.lately.clear();
        state.clears.Forget();
        state.applyDue = true;
        state.thanes.reset();
        state.unsaid = 0;
        Refresh();
    }
}
