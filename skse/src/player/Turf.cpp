#include "player/Turf.h"

#include "Ini.h"
#include "hud/SaHud.h"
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
        constexpr int   kEmptyRoundsRelax = 2;   // waves that found no spot round the place: the ring is put round CJ instead

        // A takeable place as the data has it.
        struct Known
        {
            RE::BGSLocation*                   location = nullptr;
            std::string                        name;
            RE::NiPoint3                       marker;
            float                              heading = 0.0f;
            Zone                               zone;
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
            float                 retry = 0.0f;   // seconds to the next try
            float                 cool = 0.0f;    // seconds before a wave that found no spot is tried again
            int                   tries = 0;      // the next spot of the ring round the place
            std::vector<Attacker> out;            // made in this fight, alive or not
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
            std::optional<UnderAttack> attacked;  // under squaresLock too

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

        void Refresh()
        {
            std::vector<Square> squares;
            const auto&         attack = state.record.clock.attack;
            for (const auto& painted : PaintedZones(state.record, state.takeable, Cities())) {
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
                Settle();  // the save loads first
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

        // Attackers whose reference is gone (their cell went) or who are lost (far off, never come back) are let go, and
        // the wave sends one more for each, so the defence never waits on one that can't be found.
        void PruneLost(RE::PlayerCharacter* a_player)
        {
            auto& fight = state.fight;
            for (auto it = fight.out.begin(); it != fight.out.end();) {
                auto  ref = it->actor.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (actor && actor->IsDead()) {
                    ++it;
                    continue;
                }
                if (actor && actor->GetPosition().GetDistance(a_player->GetPosition()) <= kLostRange) {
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
            // Round the place, turned behind where CJ looks and never within sight of him (a spot over 100 m off is out of
            // view whichever way he looks: the cone has no end, and the place can be in front of him). A place with no
            // ground to stand on (a steep camp, a ledge) is given up on for the ring round CJ, as the police use.
            const auto  feet = a_player->GetPosition();
            const bool  roundCj = state.fight.emptyRounds >= kEmptyRoundsRelax;
            auto*       ref = Spawner::PlaceRound(a_player, base, roundCj ? feet : a_place.marker, a_player->GetAngleZ(), state.fight.tries, !roundCj, kSeenWithin);
            auto*       actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor) {
                if (ref) {
                    LetGo(ref->CreateRefHandle());  // made, but no actor: it goes again
                }
                return false;
            }
            state.fight.out.push_back({ actor->CreateRefHandle(), 0.0f, false, kTryCombatEvery });
            const auto at = actor->GetPosition();
            SKSE::log::info("turf: one of {} ({:08X}, base {:08X}) comes in at ({:.0f},{:.0f},{:.0f}), {:.0f} units from CJ", a_place.name, actor->GetFormID(),
                base->GetFormID(), at.x, at.y, at.z, at.GetDistance(feet));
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
            PruneLost(a_player);
            for (auto& attacker : fight.out) {
                auto  ref = attacker.actor.get();
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (!actor || actor->IsDead() || !actor->Is3DLoaded()) {
                    continue;
                }
                attacker.age += a_delta;
                attacker.sinceTry += a_delta;
                // Set on CJ half a second after it is in, and again every few seconds while it isn't in a fight (one that
                // won't, or whose fight was dropped, doesn't just stand there and hold up the wave).
                if (attacker.age >= kFightAfter && attacker.sinceTry >= kTryCombatEvery && !actor->IsInCombat()) {
                    attacker.sinceTry = 0.0f;
                    const bool fights = actor->StartCombat(a_player);
                    if (!attacker.fighting) {
                        SKSE::log::info("turf: {:08X} goes for CJ ({})", actor->GetFormID(), fights ? "fighting" : "won't fight");
                    }
                    attacker.fighting = true;
                }
            }
            fight.retry -= a_delta;
            fight.cool -= a_delta;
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
                            fight.emptyRounds++;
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
                // Never the player's own: a homie (his soldier's base), a follower, a summon.
                if (!location || actor->IsPlayerTeammate() || actor->IsCommandedActor()) {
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

    int Attackers()
    {
        const bool recently = std::chrono::duration<float>(std::chrono::steady_clock::now() - state.goneAt).count() < kQuickAfterGone;
        return Alive() + static_cast<int>(state.leaving.size()) + (recently ? 1 : 0);
    }

    bool IsAttacker(const RE::Actor* a_actor)
    {
        return std::any_of(state.fight.out.begin(), state.fight.out.end(), [&](const Attacker& a_attacker) { return a_attacker.actor.get().get() == a_actor; });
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
