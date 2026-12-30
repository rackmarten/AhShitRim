// Grove Street's turf, the game-free half: Skyrim cut into zones, which places take one, taking it by clearing
// a place, who held the place before, and the co-save record. Header-only and free of game types, so the protocol
// tests cover it. Skyrim's half is skse/src/player/Turf.cpp (the places, the clears, the homies standing at them, the
// cleared places kept cleared), the radar draws the green ones (PaintedZones, radar.h's AreaOnRadar,
// skse/src/hud/SaHud.cpp).
//
// Counter-attacks are here too (the clock, who is hit, the waves, the deadline and what losing a zone is); Turf.cpp
// runs them in Skyrim and brings the waves through the spawner it shares with the wanted level.
//
// Positions are Skyrim units in the Tamriel worldspace. Times are game days (Skyrim's GameDaysPassed).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "pose.h"

namespace AhShitRim::Turf
{
    // ---- Zones ----

    // A zone is 6 x 6 of Tamriel's exterior cells (4096 units each, about 350 m a side), counted from cell 0,0:
    // zone 0,0 holds cells 0..5 both ways. Skyrim has about a hundred with a place to take in them.
    inline constexpr float kCellUnits = 4096.0f;
    inline constexpr int   kCellsPerZone = 6;
    inline constexpr float kZoneUnits = kCellUnits * kCellsPerZone;

    struct Zone
    {
        std::int32_t x = 0;
        std::int32_t y = 0;

        friend bool operator==(const Zone&, const Zone&) = default;
    };

    inline Zone ZoneOf(float a_x, float a_y)
    {
        if (!std::isfinite(a_x) || !std::isfinite(a_y)) {
            return {};
        }
        return { static_cast<std::int32_t>(std::floor(a_x / kZoneUnits)), static_cast<std::int32_t>(std::floor(a_y / kZoneUnits)) };
    }

    // Who a zone belongs to, for its colour on the radar and the map (TerritoryMap::ColourOf): Grove Street, or whoever
    // lives in its places (GangOf, GangOfZone).
    enum class Gang : std::uint8_t
    {
        Grove,
        Bandits,
        Undead,    // draugr, skeletons, dragon priests
        Warlocks,
        Vampires,
        Forsworn,  // with the hagravens they serve
        Falmer,    // with the Dwarven machines whose ruins they live in
        Beasts,    // animals, giants, spriggans
        Law,       // the capitals' guards, the Vigilants of Stendarr
    };
    inline constexpr std::array<std::string_view, 9> kGangNames = { "Grove Street", "Bandits", "The undead", "Warlocks", "Vampires", "Forsworn", "Falmer and automatons", "Beasts", "Skyrim's law" };

    // A zone's square in world units: west, south, east and north edges. attacked: a counter-attack is on it (the radar
    // blinks it; Turf::Squares() sets it, SquareOf never). gang: whose colour it has.
    struct Square
    {
        float left = 0.0f, bottom = 0.0f, right = 0.0f, top = 0.0f;
        bool  attacked = false;
        Gang  gang = Gang::Grove;
    };

    inline Square SquareOf(Zone a_zone)
    {
        const float left = static_cast<float>(a_zone.x) * kZoneUnits, bottom = static_cast<float>(a_zone.y) * kZoneUnits;
        return { left, bottom, left + kZoneUnits, bottom + kZoneUnits };
    }

    // ---- Places ----

    // Skyrim.esm's keywords on a location (BGSLocation's KWDA). Skyrim.esm always loads first, so these ids are as the
    // game has them.
    inline constexpr std::uint32_t kTamriel = 0x0000003C;
    inline constexpr std::uint32_t kLocTypeClearable = 0x000F5E80;   // a place that's cleared once its enemies are dead
    inline constexpr std::uint32_t kLocTypeDragonLair = 0x000130E0;  // a word wall a dragon comes back to: not ours
    inline constexpr std::uint32_t kCWFort = 0x0001C4A7;             // the civil war's forts: the war's, not Grove Street's

    // A place Grove Street can take: clearable, not a dragon's lair or a civil war fort, its map marker in Tamriel.
    // About 180 of them in Skyrim and Dawnguard; a mod's own clearable places count too.
    inline bool Takeable(std::span<const std::uint32_t> a_keywords, std::uint32_t a_markerWorld)
    {
        if (a_markerWorld != kTamriel) {
            return false;
        }
        const auto has = [&](std::uint32_t a_keyword) { return std::find(a_keywords.begin(), a_keywords.end(), a_keyword) != a_keywords.end(); };
        return has(kLocTypeClearable) && !has(kLocTypeDragonLair) && !has(kCWFort);
    }

    // How many homies stand at each place Grove Street took ([Crew] TurfHomies), at its map marker.
    inline constexpr int kTurfHomies = 4;

    // ---- Whose it was ----

    // The bases that died in a place while CJ cleared it: who comes back for it (counter-attacks).
    // Skyrim's leveled lists where the dead were leveled, so the attackers level with the player as they did.
    inline constexpr std::size_t kMaxBases = 12;

    // a_id, a base the place lost, kept once; a temporary form (0xFF...) is never kept, nor past kMaxBases.
    inline void AddBase(std::vector<std::uint32_t>& a_bases, std::uint32_t a_id)
    {
        if (a_id == 0 || (a_id >> 24) == 0xFF || a_bases.size() >= kMaxBases || std::find(a_bases.begin(), a_bases.end(), a_id) != a_bases.end()) {
            return;
        }
        a_bases.push_back(a_id);
    }

    // Who held a place nobody died in while CJ cleared it (taken by the kit's command, or cleared by a quest): Skyrim.esm's
    // leveled lists by the place's kind, the first kind it has; bandits for any other.
    struct Fallback
    {
        std::uint32_t                keyword = 0;
        std::array<std::uint32_t, 3> bases{};
        Gang                         gang = Gang::Bandits;
    };

    inline constexpr std::array<Fallback, 11> kFallbacks = { {
        { 0x000130DF, { 0x00039CFC, 0x0001E770, 0x0003DF16 }, Gang::Bandits },  // LocTypeBanditCamp: LCharBanditMelee1H, LCharBanditMissile, LCharBanditBoss
        { 0x000130E2, { 0x00055936, 0x0001E7AA, 0x00042480 }, Gang::Undead },  // LocTypeDraugrCrypt: LCharDraugrMelee1HMale, LCharDraugrMissile, LCharDraugrBoss
        { 0x000130EE, { 0x0001E792, 0x0001E794, 0x0001E795 }, Gang::Forsworn },  // LocTypeForswornCamp: LCharForswornMelee1H, LCharForswornMissile, LCharForswornShaman
        { 0x000130E4, { 0x0001E77D, 0x0001E77E, 0x0001E77F }, Gang::Falmer },  // LocTypeFalmerHive: LCharFalmerMelee, LCharFalmerMissile, LCharFalmerShaman
        { 0x000130EB, { 0x00033973, 0x000339A9, 0 }, Gang::Vampires },           // LocTypeVampireLair: LCharVampire, LCharVampireBoss
        { 0x000130EC, { 0x0001E777, 0x0001E7D1, 0x0001E7D2 }, Gang::Warlocks },  // LocTypeWarlockLair: LCharWarlockNecromancer, LCharWarlockFire, LCharWarlockIce
        { 0x000130E6, { 0x000640C0, 0x0001E795, 0 }, Gang::Forsworn },           // LocTypeHagravenNest: LCharHagravenCompanion, LCharForswornShaman
        { 0x000130E5, { 0x00030529, 0, 0 }, Gang::Beasts },                    // LocTypeGiantCamp: LCharGiant
        { 0x000130E3, { 0x0001E783, 0, 0 }, Gang::Falmer },                    // LocTypeDwarvenAutomatons: LCharDwarvenAutomaton
        { 0x000130EA, { 0x0010EC84, 0, 0 }, Gang::Beasts },                    // LocTypeSprigganGrove: LCharSpriggan
        { 0x000130DE, { 0x0001E78F, 0x00042266, 0 }, Gang::Beasts },           // LocTypeAnimalDen: LCharAnimalHills, LCharBearAll
    } };

    inline std::vector<std::uint32_t> FallbackFor(std::span<const std::uint32_t> a_keywords)
    {
        const auto* pick = &kFallbacks[0];
        for (const auto& fallback : kFallbacks) {
            if (std::find(a_keywords.begin(), a_keywords.end(), fallback.keyword) != a_keywords.end()) {
                pick = &fallback;
                break;
            }
        }
        std::vector<std::uint32_t> out;
        for (const auto id : pick->bases) {
            AddBase(out, id);
        }
        return out;
    }

    // The places of Skyrim.esm whose keywords don't say who lives there, by who the plugin puts in them. The rest of those
    // are bandits', as a mod's place without a keyword is.
    struct Tenant
    {
        std::uint32_t location = 0;
        Gang          gang = Gang::Bandits;
    };
    inline constexpr std::uint32_t kLocTypeDragonPriestLair = 0x000130E1;
    inline constexpr std::array<Tenant, 19> kTenants = { {
        { 0x000ECF4C, Gang::Undead },    // Abandoned Prison
        { 0x000FD685, Gang::Undead },    // Arcwind Point
        { 0x000EF0A2, Gang::Undead },    // Hamvir's Rest
        { 0x000FDBDF, Gang::Undead },    // Northwind Mine
        { 0x000A828B, Gang::Undead },    // Rebel's Cairn
        { 0x000EF0B0, Gang::Undead },    // Skytemple Ruins
        { 0x000C3428, Gang::Undead },    // Yorgrim Overlook
        { 0x000E66AB, Gang::Warlocks },  // Drelas' Cottage
        { 0x00019296, Gang::Warlocks },  // Rimerock Burrow
        { 0x000D5667, Gang::Forsworn },  // Rkund
        { 0x00018EEF, Gang::Beasts },    // Bloated Man's Grotto
        { 0x000192A0, Gang::Beasts },    // Brinehammer
        { 0x000EF0BC, Gang::Beasts },    // Pinefrost Tower
        { 0x000ECF4D, Gang::Beasts },    // Riverside Shack
        { 0x000EAA62, Gang::Beasts },    // Valkygg
        { 0x000BC0AC, Gang::Beasts },    // Weynon Stones
        { 0x000C2EED, Gang::Beasts },    // Windward Ruins
        { 0x000C342D, Gang::Law },       // Hall of the Vigilant
        { 0x00108A5A, Gang::Law },       // Stendarr's Beacon
    } };

    // Who lives in a place.
    inline Gang GangOf(std::uint32_t a_location, std::span<const std::uint32_t> a_keywords)
    {
        const auto has = [&](std::uint32_t a_keyword) { return std::find(a_keywords.begin(), a_keywords.end(), a_keyword) != a_keywords.end(); };
        for (const auto& fallback : kFallbacks) {
            if (has(fallback.keyword)) {
                return fallback.gang;
            }
        }
        if (has(kLocTypeDragonPriestLair)) {
            return Gang::Undead;
        }
        const auto it = std::find_if(kTenants.begin(), kTenants.end(), [&](const Tenant& a_tenant) { return a_tenant.location == a_location; });
        return it != kTenants.end() ? it->gang : Gang::Bandits;
    }

    // Whose a zone is, from who lives in each of its places: the most of them, and of as many the rarer in Skyrim, so its
    // small gangs keep some land. Bandits with no place at all.
    inline Gang GangOfZone(std::span<const Gang> a_places)
    {
        constexpr std::array<Gang, 8> kRarest = { Gang::Vampires, Gang::Forsworn, Gang::Falmer, Gang::Warlocks, Gang::Undead, Gang::Beasts, Gang::Bandits, Gang::Law };
        Gang           best = Gang::Bandits;
        std::ptrdiff_t most = 0;
        for (const auto gang : kRarest) {
            if (const auto count = std::count(a_places.begin(), a_places.end(), gang); count > most) {
                most = count;
                best = gang;
            }
        }
        return best;
    }

    // ---- Taking ----

    // Whether CJ cleared a place: its cleared flag going from off to on while he has the player. The first look at a
    // place only remembers it, so a place the Dragonborn cleared before (or CJ before the save he loaded) never counts.
    class Clears
    {
    public:
        // True once, the look that finds a_location cleared after a look that found it not.
        bool Cleared(std::uint32_t a_location, bool a_cleared)
        {
            auto [it, fresh] = seen.try_emplace(a_location, a_cleared);
            const bool was = it->second;
            it->second = a_cleared;
            return !fresh && !was && a_cleared;
        }

        // Notes a_location as last seen so, unless a look already did: a place seen only from afar (a death in it) whose
        // clear then comes counts even though no look found it not cleared.
        void Saw(std::uint32_t a_location, bool a_cleared) { seen.try_emplace(a_location, a_cleared); }

        void Forget() { seen.clear(); }

    private:
        std::unordered_map<std::uint32_t, bool> seen;
    };

    struct Place
    {
        std::uint32_t              location = 0;  // the BGSLocation
        std::vector<std::uint32_t> bases;         // whose it was (AddBase, FallbackFor)
    };

    struct Held
    {
        Zone               zone;
        std::uint32_t      taker = 0;     // the place whose clear took the zone; the zone is named after it
        float              since = 0.0f;  // game days, when it was taken
        std::vector<Place> places;        // every place cleared in it, the taker first; each one homies stand at
    };

    // ---- Counter-attacks ----

    // No attacks until Grove Street holds kAttackFromZones zones. Then one at a time, on a random zone at the edge of its
    // turf (PickZone; the ones attacked lately get their peace, kRecent of them when there are others), after a random wait that averages kWaitSlowDays at kAttackFromZones, falling in a line to
    // kWaitFastDays at kFullPaceZones and more, and never under kWaitMinDays (12 game hours). The attack's deadline is a
    // fixed kDeadlineDays (12 game hours). All of it runs on game time while CJ has the player.
    inline constexpr int   kAttackFromZones = 3;
    inline constexpr int   kFullPaceZones = 10;
    inline constexpr float kWaitSlowDays = 2.0f;
    inline constexpr float kWaitFastDays = 1.0f;
    inline constexpr float kWaitMinDays = 0.5f;
    inline constexpr float kDeadlineDays = 0.5f;
    // Fast travel and waiting spend game days in a moment, so the next attack also waits for this much play (real seconds
    // with CJ) since the last one was over: time for a mission, or to take more turf.
    inline constexpr float       kRestSeconds = 20.0f * 60.0f;
    inline constexpr std::size_t kRecent = 4;

    // Once CJ is within kAttackRange of the place before the deadline, its old owners come in waves; 2 of them, plus one
    // for every kZonesPerWave zones held, at most kWavesMost, of kWaveLeast to kWaveMost each. Past kAttackLeave (or
    // out of Tamriel) the fight is off until he comes back (the attack itself stays on until its deadline).
    inline constexpr float kAttackRange = 200.0f * Pose::kUnitsPerMeter;
    inline constexpr float kAttackLeave = 400.0f * Pose::kUnitsPerMeter;
    inline constexpr int   kWavesLeast = 2;
    inline constexpr int   kWavesMost = 5;
    inline constexpr int   kZonesPerWave = 10;
    inline constexpr int   kWaveLeast = 3;
    inline constexpr int   kWaveMost = 5;

    // How long the wait for the next attack averages, in game days, with a_zones held: none under kAttackFromZones.
    inline float MeanWaitDays(int a_zones)
    {
        if (a_zones < kAttackFromZones) {
            return 0.0f;
        }
        const float t = (std::min)(1.0f, static_cast<float>(a_zones - kAttackFromZones) / static_cast<float>(kFullPaceZones - kAttackFromZones));
        return kWaitSlowDays + (kWaitFastDays - kWaitSlowDays) * t;
    }

    // The wait for a_roll (0 to 1): from kWaitMinDays to as far over the mean as the minimum is under it, so the
    // average is the mean and it's never under 12 hours.
    inline float WaitDays(int a_zones, float a_roll)
    {
        const float mean = MeanWaitDays(a_zones);
        const float most = (std::max)(kWaitMinDays, 2.0f * mean - kWaitMinDays);
        return kWaitMinDays + (most - kWaitMinDays) * std::clamp(a_roll, 0.0f, 1.0f);
    }

    inline int Waves(int a_zones) { return (std::min)(kWavesMost, kWavesLeast + (std::max)(0, a_zones) / kZonesPerWave); }

    inline int WaveSize(float a_roll) { return kWaveLeast + (std::min)(kWaveMost - kWaveLeast, static_cast<int>(std::clamp(a_roll, 0.0f, 1.0f) * (kWaveMost - kWaveLeast + 1))); }

    // The next wave comes once the last is down: a_launched waves so far of a_total, a_alive of the last still standing.
    enum class Next : std::uint8_t
    {
        Hold,      // someone of the wave is up
        Launch,    // send the next wave
        Defended,  // every wave came and is down
    };

    inline Next NextWave(int a_launched, int a_total, int a_alive)
    {
        if (a_alive > 0) {
            return Next::Hold;
        }
        return a_launched < a_total ? Next::Launch : Next::Defended;
    }

    // Whether the fight is on for CJ at a_distance from the place (units, in Tamriel); a_fighting whether it was on.
    inline bool InRange(bool a_fighting, float a_distance) { return a_distance <= (a_fighting ? kAttackLeave : kAttackRange); }

    // The attack under way: on a held zone, with a_left days to its deadline.
    struct Attack
    {
        bool  on = false;
        Zone  zone;
        float left = 0.0f;  // game days to the deadline
    };

    struct Clock
    {
        float  wait = -1.0f;  // game days to the next attack; under 0 none is waited for yet
        float  rest = 0.0f;   // seconds of play before one may come (kRestSeconds)
        std::vector<Zone> recent;  // the zones attacked lately, the last one first, at most kRecent
        Attack attack;

        void Attacked(Zone a_zone)
        {
            std::erase(recent, a_zone);
            recent.insert(recent.begin(), a_zone);
            if (recent.size() > kRecent) {
                recent.resize(kRecent);
            }
        }
    };

    struct Record
    {
        std::vector<Held> zones;
        Clock             clock;
    };

    inline const Held* HeldAt(const Record& a_record, Zone a_zone)
    {
        const auto it = std::find_if(a_record.zones.begin(), a_record.zones.end(), [&](const Held& a_held) { return a_held.zone == a_zone; });
        return it == a_record.zones.end() ? nullptr : &*it;
    }

    inline bool Holds(const Record& a_record, std::uint32_t a_location)
    {
        return std::any_of(a_record.zones.begin(), a_record.zones.end(), [&](const Held& a_held) {
            return std::any_of(a_held.places.begin(), a_held.places.end(), [&](const Place& a_place) { return a_place.location == a_location; });
        });
    }

    // The place a_location in a_record, or null.
    inline Place* HeldPlace(Record& a_record, std::uint32_t a_location)
    {
        for (auto& held : a_record.zones) {
            for (auto& place : held.places) {
                if (place.location == a_location) {
                    return &place;
                }
            }
        }
        return nullptr;
    }

    enum class Taken : std::uint8_t
    {
        Zone,     // the zone is Grove Street's now
        Place,    // the zone was already; the place is one more spot of homies in it
        Already,  // the place was already Grove Street's
    };

    // CJ cleared a_place in a_zone on a_days: one cleared place takes the whole zone, more clears in a held zone add
    // homies, not zones.
    inline Taken Take(Record& a_record, Zone a_zone, Place a_place, float a_days)
    {
        if (Holds(a_record, a_place.location)) {
            return Taken::Already;
        }
        for (auto& held : a_record.zones) {
            if (held.zone == a_zone) {
                held.places.push_back(std::move(a_place));
                return Taken::Place;
            }
        }
        Held held{ a_zone, a_place.location, a_days, {} };
        held.places.push_back(std::move(a_place));
        a_record.zones.push_back(std::move(held));
        return Taken::Zone;
    }

    // Puts each place of a_record in the zone it stands in now, for a save from before the zones were the size they are
    // (12 x 12 cells once) or before a mod moved a marker. a_zoneOf gives a location's zone, or nullopt for one the data
    // doesn't know, which stays with the rest of its zone. A zone that comes apart keeps its date in every piece, an
    // attack on it goes with the place it's named after, and zones that fall together are one, named after the first of
    // them. True if anything moved.
    template <class F>
    bool Regroup(Record& a_record, F&& a_zoneOf)
    {
        std::vector<Held>   zones;
        std::optional<Zone> attacked;
        std::vector<Zone>   recent;  // in a_record's order once all are placed
        std::vector<std::pair<Zone, Zone>> homes;
        bool                moved = false;
        for (const auto& held : a_record.zones) {
            std::optional<Zone> home = a_zoneOf(held.taker);
            for (auto it = held.places.begin(); !home && it != held.places.end(); ++it) {
                home = a_zoneOf(it->location);
            }
            if (!home) {
                home = held.zone;
            }
            if (a_record.clock.attack.on && a_record.clock.attack.zone == held.zone) {
                attacked = home;
            }
            homes.emplace_back(held.zone, *home);
            for (const auto& place : held.places) {
                const std::optional<Zone> known = a_zoneOf(place.location);
                const Zone                zone = known ? *known : *home;
                moved = moved || !(zone == held.zone);
                auto it = std::find_if(zones.begin(), zones.end(), [&](const Held& a_other) { return a_other.zone == zone; });
                if (it == zones.end()) {
                    zones.push_back({ zone, place.location, held.since, {} });
                    it = std::prev(zones.end());
                } else if (place.location == held.taker && *home == zone && it->since == held.since) {
                    it->taker = place.location;  // still named after the clear that took it, wherever that is in the list
                }
                it->since = (std::min)(it->since, held.since);
                it->places.push_back(place);
            }
        }
        if (!moved) {
            return false;
        }
        a_record.zones = std::move(zones);
        auto& clock = a_record.clock;
        if (attacked) {
            clock.attack.zone = *attacked;
        } else {
            clock.attack = {};
        }
        // One lost since it was attacked has no place to go by, and its old numbers would be another zone's now.
        for (const auto& zone : clock.recent) {
            const auto it = std::find_if(homes.begin(), homes.end(), [&](const auto& a_home) { return a_home.first == zone; });
            if (it != homes.end() && std::find(recent.begin(), recent.end(), it->second) == recent.end()) {
                recent.push_back(it->second);
            }
        }
        clock.recent = std::move(recent);
        return true;
    }

    // ---- What's painted ----

    // Tamriel's zones that are mostly land inside the border Skyrim lets the player walk to (BorderRegionSkyrim), by row,
    // west to east, both ends in. Those with nothing to take in them are the gaps PaintedZones fills.
    struct LandRow
    {
        std::int32_t y, from, to;
    };
    inline constexpr std::array<LandRow, 13> kLand = { {
        { 5, -4, -3 },
        { 4, -7, -3 }, { 4, -1, 4 },
        { 3, -7, 5 },
        { 2, -7, 6 },
        { 1, -8, 6 },
        { 0, -8, 6 },
        { -1, -8, 7 },
        { -2, -6, 7 },
        { -3, -3, 7 },
        { -4, -3, 7 },
        { -5, -1, 0 }, { -5, 3, 8 },
    } };

    // The zones each hold's capital stands in, by the hold's index in Crew::kThaneHolds: where a walled city's doors are,
    // and its stables, or an open town's map marker.
    struct CityZone
    {
        int  hold;
        Zone zone;
    };
    inline constexpr std::array<CityZone, 14> kCityZones = { {
        { 0, { 0, -1 } }, { 0, { 1, -1 } }, { 0, { 1, 0 } },  // Whiterun
        { 1, { 5, 1 } },                                      // Windhelm
        { 2, { 7, -4 } }, { 2, { 7, -5 } },                   // Riften
        { 3, { -8, 0 } }, { 3, { -7, 0 } },                   // Markarth
        { 4, { -3, 4 } }, { 4, { -4, 3 } },                   // Solitude
        { 5, { -2, 2 } },                                     // Morthal
        { 6, { 1, 4 } },                                      // Dawnstar
        { 7, { 4, 4 } },                                      // Winterhold
        { 8, { -2, -4 } },                                    // Falkreath
    } };
    inline constexpr std::array<std::string_view, 9> kCityNames = { "Whiterun", "Windhelm", "Riften", "Markarth", "Solitude", "Morthal", "Dawnstar", "Winterhold", "Falkreath" };

    // Whether a_zone is a capital's of a hold in a_thanes (Crew::ThaneMask). A place cleared in such a zone is held like any
    // other, homies and all, but the city is safe: nobody attacks it, and it's no zone for the clock or the waves.
    inline bool IsCity(Zone a_zone, std::uint16_t a_thanes)
    {
        return std::any_of(kCityZones.begin(), kCityZones.end(), [&](const CityZone& a_city) { return ((a_thanes >> a_city.hold) & 1) && a_city.zone == a_zone; });
    }

    // How many held zones the old owners can come back for.
    inline int Contested(const Record& a_record, std::uint16_t a_thanes)
    {
        return static_cast<int>(std::count_if(a_record.zones.begin(), a_record.zones.end(), [&](const Held& a_held) { return !IsCity(a_held.zone, a_thanes); }));
    }

    enum class Paint : std::uint8_t
    {
        Held,  // taken by a clear, and lost to a counter-attack
        City,  // the capital of a hold the player is Thane of: never attacked, no zone for the clock
        Gap,   // nothing to take in it, but most of what's around it is Grove Street's
    };

    struct Painted
    {
        Zone  zone;
        Paint why = Paint::Held;
    };

    // The zones to paint green, each once: the capitals of a_thanes, the other held ones, then the gaps: land
    // with nothing to take in it goes green while Grove Street has more than half of the zones touching it that can be
    // taken (a_takeable) or are a city's. Worked out afresh from what's held, so a gap goes with its neighbours.
    inline std::vector<Painted> PaintedZones(const Record& a_record, std::span<const Zone> a_takeable, std::uint16_t a_thanes)
    {
        std::vector<Painted> out;
        const auto painted = [&](Zone a_zone) { return std::any_of(out.begin(), out.end(), [&](const Painted& a_other) { return a_other.zone == a_zone; }); };
        for (const auto& city : kCityZones) {
            if ((a_thanes >> city.hold) & 1) {
                out.push_back({ city.zone, Paint::City });
            }
        }
        for (const auto& held : a_record.zones) {
            if (!painted(held.zone)) {
                out.push_back({ held.zone, Paint::Held });
            }
        }
        if (a_takeable.empty()) {
            return out;  // the places aren't read yet: everything would look like a gap
        }
        const auto ours = [&](Zone a_zone) {
            return std::find(a_takeable.begin(), a_takeable.end(), a_zone) != a_takeable.end() ||
                   std::any_of(kCityZones.begin(), kCityZones.end(), [&](const CityZone& a_city) { return a_city.zone == a_zone; });
        };
        std::vector<Painted> gaps;
        for (const auto& row : kLand) {
            for (auto x = row.from; x <= row.to; ++x) {
                const Zone zone{ x, row.y };
                if (ours(zone) || painted(zone)) {
                    continue;
                }
                int around = 0, green = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const Zone next{ zone.x + dx, zone.y + dy };
                        if (!(next == zone) && ours(next)) {
                            around++;
                            green += painted(next) ? 1 : 0;
                        }
                    }
                }
                if (2 * green > around) {
                    gaps.push_back({ zone, Paint::Gap });
                }
            }
        }
        out.insert(out.end(), gaps.begin(), gaps.end());
        return out;
    }

    // ---- What the map says about a zone ----

    // The hold whose capital a_zone is, or -1.
    inline int HoldOf(Zone a_zone)
    {
        const auto it = std::find_if(kCityZones.begin(), kCityZones.end(), [&](const CityZone& a_city) { return a_city.zone == a_zone; });
        return it == kCityZones.end() ? -1 : it->hold;
    }

    // One of a zone's places. cleared: Skyrim has it cleared and Grove Street doesn't hold it (the Dragonborn did it), so
    // it can't be taken until its enemies are back.
    struct Sight
    {
        std::string name;
        bool        held = false;
        bool        cleared = false;
    };

    struct Caption
    {
        std::string title;  // whose the zone is
        std::string line;   // how to take it, or why it's green
    };

    // "A", "A or B", "A, B or C"; past a_most names "A, B, C or 2 more".
    inline std::string ListOf(std::span<const std::string> a_names, std::string_view a_last, std::size_t a_most = 3)
    {
        std::string       out;
        const std::size_t shown = a_names.size() > a_most ? a_most : a_names.size();
        const std::size_t items = shown + (a_names.size() > a_most ? 1 : 0);
        for (std::size_t i = 0; i < items; ++i) {
            if (i > 0) {
                out += i + 1 == items ? " " + std::string(a_last) + " " : std::string(", ");
            }
            out += i < shown ? a_names[i] : std::to_string(a_names.size() - shown) + " more";
        }
        return out;
    }

    // What the map says about a_zone under its cursor. a_painted: why it's green, if it is; a_gang: whose it is otherwise;
    // a_underAttack: the place a counter-attack is on, empty for none.
    inline Caption Describe(Zone a_zone, std::optional<Paint> a_painted, Gang a_gang, std::span<const Sight> a_places, std::string_view a_underAttack = {})
    {
        std::vector<std::string> held, open, cleared;
        for (const auto& place : a_places) {
            (place.held ? held : place.cleared ? cleared : open).push_back(place.name);
        }
        const int  hold = HoldOf(a_zone);
        const auto city = hold >= 0 ? std::string(kCityNames[static_cast<std::size_t>(hold)]) : std::string();
        if (a_painted) {
            const std::string title(kGangNames[static_cast<std::size_t>(Gang::Grove)]);
            if (!a_underAttack.empty()) {
                return { title, std::string(a_underAttack) + " is under attack!" };
            }
            switch (*a_painted) {
            case Paint::City: return { title, "Yours as Thane of " + city + "." };
            case Paint::Gap: return { title, "Nothing to clear here. It's yours while you hold most squares around it." };
            case Paint::Held: return { title, held.empty() ? std::string() : "Taken at " + ListOf(held, "and") + "." };
            }
        }
        if (!city.empty()) {
            return { city, "Become Thane of " + city + (open.empty() ? std::string() : " or clear " + ListOf(open, "or")) + " to take this square." };
        }
        if (a_places.empty()) {
            return { "Nobody's", "Nothing to clear here. It turns green once you hold most squares around it." };
        }
        const std::string title(kGangNames[static_cast<std::size_t>(a_gang)]);
        if (open.empty()) {
            return { title, ListOf(cleared, "and") + (cleared.size() == 1 ? " is" : " are") + " already cleared. Once enemies are back, clear it again to take this square." };
        }
        return { title, "Clear " + ListOf(open, "or") + " to take this square." };
    }

    // ---- The clock ----

    inline bool IsLand(Zone a_zone)
    {
        return std::any_of(kLand.begin(), kLand.end(), [&](const LandRow& a_row) { return a_row.y == a_zone.y && a_zone.x >= a_row.from && a_zone.x <= a_row.to; });
    }

    // Whether a_zone is at the edge of what a_painted has green: land that isn't lies on one of its four sides, for the
    // old owners to come from. The sea and what's past Skyrim's border are no such side.
    inline bool AtEdge(Zone a_zone, std::span<const Painted> a_painted, std::span<const Zone> a_takeable)
    {
        constexpr std::array<Zone, 4> kSides{ { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } } };
        return std::any_of(kSides.begin(), kSides.end(), [&](Zone a_side) {
            const Zone next{ a_zone.x + a_side.x, a_zone.y + a_side.y };
            return (IsLand(next) || std::find(a_takeable.begin(), a_takeable.end(), next) != a_takeable.end()) &&
                   std::none_of(a_painted.begin(), a_painted.end(), [&](const Painted& a_other) { return a_other.zone == next; });
        });
    }

    // The zone to hit, a_roll (0 to 1) picking among the held ones at the edge of Grove Street's turf (AtEdge) but a Thane's
    // cities. Never the one attacked last, and none of those attacked lately while there's another: they take turns. None
    // when nothing is left: all of Skyrim green, or the only one was attacked last (peace until the turf changes).
    inline std::optional<Zone> PickZone(const Record& a_record, float a_roll, std::span<const Zone> a_takeable = {}, std::uint16_t a_thanes = 0)
    {
        const auto        painted = PaintedZones(a_record, a_takeable, a_thanes);
        const auto&       recent = a_record.clock.recent;
        std::vector<Zone> from;
        for (const auto& held : a_record.zones) {
            if (!IsCity(held.zone, a_thanes) && AtEdge(held.zone, painted, a_takeable)) {
                from.push_back(held.zone);
            }
        }
        for (std::size_t i = 0; i < recent.size() && (i == 0 || from.size() > 1); ++i) {
            std::erase(from, recent[i]);
        }
        if (from.empty()) {
            return std::nullopt;
        }
        const auto at = static_cast<std::size_t>(std::clamp(a_roll, 0.0f, 1.0f) * static_cast<float>(from.size()));
        return from[(std::min)(at, from.size() - 1)];
    }

    struct Rolls
    {
        float wait = 0.5f;  // 0 to 1: how long the wait is
        float pick = 0.5f;  // 0 to 1: which zone
    };

    enum class Step : std::uint8_t
    {
        None,
        Started,  // an attack began on Outcome::zone
        Lost,     // its deadline passed unbeaten: Lose that zone
    };

    struct Outcome
    {
        Step step = Step::None;
        Zone zone;
    };

    // a_days of game time passed while CJ had the player. a_debugWait, when over 0, is the wait in game days instead of
    // the curve's ([Debug] TurfAttackHours). Under kAttackFromZones nothing is waited for: a clock that was running
    // starts again when the third zone is held. a_thanes: the holds whose cities are safe; an attack on a zone that
    // becomes one is off. a_seconds: the play that took, for kRestSeconds (which a_debugWait does without).
    inline Outcome Tick(Record& a_record, float a_days, Rolls a_rolls, float a_debugWait = 0.0f, std::uint16_t a_thanes = 0, float a_seconds = 0.0f,
        std::span<const Zone> a_takeable = {})
    {
        auto& clock = a_record.clock;
        const int zones = Contested(a_record, a_thanes);
        if (clock.attack.on) {
            if (!HeldAt(a_record, clock.attack.zone) || IsCity(clock.attack.zone, a_thanes)) {
                clock.attack = {};  // the zone went some other way, or the city's Thane has it now
                clock.rest = kRestSeconds;
                return {};
            }
            clock.attack.left -= a_days;
            if (clock.attack.left <= 0.0f) {
                const auto zone = clock.attack.zone;
                clock.attack = {};
                clock.wait = -1.0f;
                clock.rest = kRestSeconds;
                return { Step::Lost, zone };
            }
            return {};
        }
        clock.rest = (std::max)(0.0f, clock.rest - a_seconds);
        if (zones < kAttackFromZones) {
            clock.wait = -1.0f;
            return {};
        }
        if (clock.wait < 0.0f) {
            clock.wait = a_debugWait > 0.0f ? a_debugWait : WaitDays(zones, a_rolls.wait);
            return {};
        }
        clock.wait = (std::max)(0.0f, clock.wait - a_days);
        if (clock.wait > 0.0f || (clock.rest > 0.0f && !(a_debugWait > 0.0f))) {
            return {};
        }
        clock.wait = -1.0f;
        const auto zone = PickZone(a_record, a_rolls.pick, a_takeable, a_thanes);
        if (!zone) {
            return {};
        }
        clock.attack = { true, *zone, kDeadlineDays };
        clock.Attacked(*zone);
        return { Step::Started, *zone };
    }

    // The wave's last one fell: the attack is beaten, and the next waits its turn.
    inline void Defend(Record& a_record)
    {
        a_record.clock.attack = {};
        a_record.clock.wait = -1.0f;
        a_record.clock.rest = kRestSeconds;
    }

    // Grove Street loses a_zone: gone from the record, with what it held, for the caller to take the homies and the
    // no reset off its places. Nothing if it wasn't held.
    inline std::optional<Held> Lose(Record& a_record, Zone a_zone)
    {
        const auto it = std::find_if(a_record.zones.begin(), a_record.zones.end(), [&](const Held& a_held) { return a_held.zone == a_zone; });
        if (it == a_record.zones.end()) {
            return std::nullopt;
        }
        auto held = std::move(*it);
        a_record.zones.erase(it);
        if (a_record.clock.attack.on && a_record.clock.attack.zone == a_zone) {
            a_record.clock.attack = {};
        }
        return held;
    }

    // ---- The co-save record ----

    // ASGT version 3: the zone count, then each zone: x, y (int32), taker (form id), since (game days, float), the place
    // count, then each place: its location (form id), its base count and the bases; then the clock: the days to the next
    // attack (float, under 0 none), the seconds of play before it may come (float), how many zones were attacked lately
    // (uint32) and each one's x and y (int32), the last one first, whether an attack is on (uint32), its zone x and y (int32) and the days left to its deadline (float). Little-endian, the form ids as the
    // save had them (Turf.cpp resolves them for the load order). Version 1 had each zone's attackAt (float, unused) after
    // since and no clock; it reads, the clock starting afresh. Version 2 had no seconds, and in place of the zones attacked
    // lately whether there was a last one (uint32) and its x and y, there or not.
    inline constexpr std::uint32_t kRecordType = 0x54475341;  // "ASGT"
    inline constexpr std::uint32_t kVersion = 3;
    inline constexpr std::size_t   kMaxZones = 1024;  // a damaged record can't ask for more
    inline constexpr std::size_t   kMaxPlaces = 64;

    inline std::vector<std::uint8_t> Write(const Record& a_record)
    {
        std::vector<std::uint8_t> out;
        const auto put = [&](const auto& a_value) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(&a_value);
            out.insert(out.end(), bytes, bytes + sizeof(a_value));
        };
        const auto zones = (std::min)(a_record.zones.size(), kMaxZones);
        put(static_cast<std::uint32_t>(zones));
        for (std::size_t z = 0; z < zones; ++z) {
            const auto& held = a_record.zones[z];
            put(held.zone.x);
            put(held.zone.y);
            put(held.taker);
            put(held.since);
            const auto places = (std::min)(held.places.size(), kMaxPlaces);
            put(static_cast<std::uint32_t>(places));
            for (std::size_t p = 0; p < places; ++p) {
                const auto& place = held.places[p];
                put(place.location);
                const auto bases = (std::min)(place.bases.size(), kMaxBases);
                put(static_cast<std::uint32_t>(bases));
                for (std::size_t b = 0; b < bases; ++b) {
                    put(place.bases[b]);
                }
            }
        }
        const auto& clock = a_record.clock;
        put(clock.wait);
        put(clock.rest);
        const auto recent = (std::min)(clock.recent.size(), kRecent);
        put(static_cast<std::uint32_t>(recent));
        for (std::size_t i = 0; i < recent; ++i) {
            put(clock.recent[i].x);
            put(clock.recent[i].y);
        }
        put(static_cast<std::uint32_t>(clock.attack.on ? 1 : 0));
        put(clock.attack.zone.x);
        put(clock.attack.zone.y);
        put(clock.attack.left);
        return out;
    }

    // False, and a_out empty, for a record that doesn't read: too new, cut short or past the limits.
    inline bool Read(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size, Record& a_out)
    {
        a_out = {};
        if (a_version == 0 || a_version > kVersion || (a_size && !a_data)) {
            return false;
        }
        std::size_t at = 0;
        const auto get = [&](auto& a_value) {
            if (a_size - at < sizeof(a_value)) {
                return false;
            }
            std::memcpy(&a_value, a_data + at, sizeof(a_value));
            at += sizeof(a_value);
            return true;
        };
        Record        record;
        std::uint32_t zones = 0;
        if (!get(zones) || zones > kMaxZones) {
            return false;
        }
        for (std::uint32_t z = 0; z < zones; ++z) {
            Held          held;
            std::uint32_t places = 0;
            float unused = 0.0f;  // version 1's attackAt
            if (!get(held.zone.x) || !get(held.zone.y) || !get(held.taker) || !get(held.since) || (a_version < 2 && !get(unused)) || !get(places) ||
                places > kMaxPlaces) {
                return false;
            }
            for (std::uint32_t p = 0; p < places; ++p) {
                Place         place;
                std::uint32_t bases = 0;
                if (!get(place.location) || !get(bases) || bases > kMaxBases) {
                    return false;
                }
                place.bases.resize(bases);
                for (auto& base : place.bases) {
                    if (!get(base)) {
                        return false;
                    }
                }
                held.places.push_back(std::move(place));
            }
            record.zones.push_back(std::move(held));
        }
        if (a_version >= 2) {
            auto&         clock = record.clock;
            std::uint32_t recent = 0, on = 0;
            if (!get(clock.wait) || (a_version >= 3 && !get(clock.rest)) || !get(recent) || (a_version >= 3 && recent > kRecent)) {
                return false;
            }
            for (std::uint32_t i = 0; i < (a_version >= 3 ? recent : 1u); ++i) {
                Zone zone;
                if (!get(zone.x) || !get(zone.y)) {
                    return false;
                }
                if (recent) {
                    clock.recent.push_back(zone);
                }
            }
            if (!get(on) || !get(clock.attack.zone.x) || !get(clock.attack.zone.y) || !get(clock.attack.left)) {
                return false;
            }
            // What a damaged record could ask for is held to what the rules give: no negative or endless waits.
            clock.wait = std::isfinite(clock.wait) ? std::clamp(clock.wait, -1.0f, 30.0f) : -1.0f;
            clock.rest = std::isfinite(clock.rest) ? std::clamp(clock.rest, 0.0f, kRestSeconds) : 0.0f;
            clock.attack.on = on != 0 && std::isfinite(clock.attack.left);
            clock.attack.left = std::isfinite(clock.attack.left) ? std::clamp(clock.attack.left, 0.0f, kDeadlineDays) : 0.0f;
            if (!clock.attack.on) {
                clock.attack = {};
            }
        }
        if (at != a_size) {
            return false;
        }
        a_out = std::move(record);
        return true;
    }
}
