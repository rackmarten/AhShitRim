#include "player/Turf.h"

#include "hud/SaHud.h"
#include "wanted.h"

#include <algorithm>
#include <format>
#include <mutex>
#include <unordered_map>

namespace AhShitRim::Turf
{
    namespace
    {
        constexpr float kLookEvery = 1.0f;  // seconds between looks at the player's location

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

        struct State
        {
            std::unordered_map<std::uint32_t, Known> places;  // by location form id
            bool                                     scanned = false;
            Record                                   record;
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
        } state;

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

        void Refresh()
        {
            std::vector<Square> squares;
            for (const auto& held : state.record.zones) {
                squares.push_back(SquareOf(held.zone));
            }
            std::scoped_lock guard(state.squaresLock);
            state.squares = std::move(squares);
        }

        // ---- The places ----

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
            std::vector<std::pair<int, int>> zones;
            for (const auto& [id, known] : state.places) {
                zones.emplace_back(known.zone.x, known.zone.y);
            }
            std::sort(zones.begin(), zones.end());
            zones.erase(std::unique(zones.begin(), zones.end()), zones.end());
            state.scanned = !state.places.empty();
            SKSE::log::info("turf: {} places to take in {} zones ({} clearable ones without a map marker left out)", state.places.size(), zones.size(), noMarker);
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
                SaHud::ShowHelp(std::format("Grove Street took {}.", a_known.name));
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
        state.sinceLook += a_delta;
        if (state.sinceLook < kLookEvery) {
            return;
        }
        state.sinceLook = 0.0f;
        Look(a_cjHasPlayer);
    }

    void OnGameLoad()
    {
        state.clears.Forget();
        state.dead.clear();
        state.lately.clear();
        state.applyDue = true;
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

    int DebugPlaceCount() { return static_cast<int>(state.places.size()); }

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
        LetGoAll();
        state.record = {};
        state.lately.clear();
        Refresh();
        SKSE::log::info("turf: every zone let go (the test kit)");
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
            KeepAll();  // now, before the loaded cells get a chance to reset; Update does it again for a first load
        }
        Refresh();
        SKSE::log::info("turf: loaded {} zone(s){}", state.record.zones.size(), dropped ? std::format(", {} place(s) of a plugin no longer loaded dropped", dropped) : "");
    }

    void Revert()
    {
        LetGoAll();
        state.record = {};
        state.dead.clear();
        state.lately.clear();
        state.clears.Forget();
        state.applyDue = true;
        Refresh();
    }
}
