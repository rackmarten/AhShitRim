// Grove Street's turf, the game-free half: Skyrim cut into zones, which places take one, taking it by clearing
// a place, who held the place before, and the co-save record. Header-only and free of game types, so the protocol
// tests cover it. Skyrim's half is skse/src/player/Turf.cpp (the places, the clears, the homies standing at them, the
// cleared places kept cleared), the radar draws the held zones (radar.h's AreaOnRadar,
// skse/src/hud/SaHud.cpp).
//
// Positions are Skyrim units in the Tamriel worldspace. Times are game days (Skyrim's GameDaysPassed).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <unordered_map>
#include <vector>

namespace AhShitRim::Turf
{
    // ---- Zones ----

    // A zone is 12 x 12 of Tamriel's exterior cells (4096 units each, about 700 m a side), counted from cell 0,0:
    // zone 0,0 holds cells 0..11 both ways. Skyrim has about forty with a place to take in them.
    inline constexpr float kCellUnits = 4096.0f;
    inline constexpr int   kCellsPerZone = 12;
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

    // A zone's square in world units: west, south, east and north edges.
    struct Square
    {
        float left = 0.0f, bottom = 0.0f, right = 0.0f, top = 0.0f;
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

    // The bases that died in a place while CJ cleared it: who comes back for it (counter-attacks, a later change).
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
    };

    inline constexpr std::array<Fallback, 11> kFallbacks = { {
        { 0x000130DF, { 0x00039CFC, 0x0001E770, 0x0003DF16 } },  // LocTypeBanditCamp: LCharBanditMelee1H, LCharBanditMissile, LCharBanditBoss
        { 0x000130E2, { 0x00055936, 0x0001E7AA, 0x00042480 } },  // LocTypeDraugrCrypt: LCharDraugrMelee1HMale, LCharDraugrMissile, LCharDraugrBoss
        { 0x000130EE, { 0x0001E792, 0x0001E794, 0x0001E795 } },  // LocTypeForswornCamp: LCharForswornMelee1H, LCharForswornMissile, LCharForswornShaman
        { 0x000130E4, { 0x0001E77D, 0x0001E77E, 0x0001E77F } },  // LocTypeFalmerHive: LCharFalmerMelee, LCharFalmerMissile, LCharFalmerShaman
        { 0x000130EB, { 0x00033973, 0x000339A9, 0 } },           // LocTypeVampireLair: LCharVampire, LCharVampireBoss
        { 0x000130EC, { 0x0001E777, 0x0001E7D1, 0x0001E7D2 } },  // LocTypeWarlockLair: LCharWarlockNecromancer, LCharWarlockFire, LCharWarlockIce
        { 0x000130E6, { 0x000640C0, 0x0001E795, 0 } },           // LocTypeHagravenNest: LCharHagravenCompanion, LCharForswornShaman
        { 0x000130E5, { 0x00030529, 0, 0 } },                    // LocTypeGiantCamp: LCharGiant
        { 0x000130E3, { 0x0001E783, 0, 0 } },                    // LocTypeDwarvenAutomatons: LCharDwarvenAutomaton
        { 0x000130EA, { 0x0010EC84, 0, 0 } },                    // LocTypeSprigganGrove: LCharSpriggan
        { 0x000130DE, { 0x0001E78F, 0x00042266, 0 } },           // LocTypeAnimalDen: LCharAnimalHills, LCharBearAll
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
        float              attackAt = 0.0f;  // game days, when the zone's owners come back for it; 0 none (counter-attacks)
        std::vector<Place> places;        // every place cleared in it, the taker first; each one homies stand at
    };

    struct Record
    {
        std::vector<Held> zones;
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
        Held held{ a_zone, a_place.location, a_days, 0.0f, {} };
        held.places.push_back(std::move(a_place));
        a_record.zones.push_back(std::move(held));
        return Taken::Zone;
    }

    // ---- The co-save record ----

    // ASGT version 1: the zone count, then each zone: x, y (int32), taker (form id), since and attackAt (game days,
    // float), the place count, then each place: its location (form id), its base count and the bases. Little-endian,
    // the form ids as the save had them (Turf.cpp resolves them for the load order).
    inline constexpr std::uint32_t kRecordType = 0x54475341;  // "ASGT"
    inline constexpr std::uint32_t kVersion = 1;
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
            put(held.attackAt);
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
            if (!get(held.zone.x) || !get(held.zone.y) || !get(held.taker) || !get(held.since) || !get(held.attackAt) || !get(places) || places > kMaxPlaces) {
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
        if (at != a_size) {
            return false;
        }
        a_out = std::move(record);
        return true;
    }
}
