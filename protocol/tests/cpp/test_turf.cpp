#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "../../cpp/radar.h"
#include "../../cpp/turf.h"

using namespace AhShitRim;

namespace
{
    constexpr std::uint32_t kEmbershard = 0x000B712C;
    constexpr std::uint32_t kBleakFalls = 0x000130D8;
    constexpr std::uint32_t kBanditCamp = 0x000130DF;
    constexpr std::uint32_t kDraugrCrypt = 0x000130E2;
}

TEST_CASE("turf: a zone is 6 by 6 exterior cells counted from cell 0,0")
{
    CHECK(Turf::kZoneUnits == 24576.0f);
    CHECK(Turf::ZoneOf(0.0f, 0.0f) == Turf::Zone{ 0, 0 });
    CHECK(Turf::ZoneOf(24575.0f, 24575.0f) == Turf::Zone{ 0, 0 });  // cell 5,5 is still zone 0,0
    CHECK(Turf::ZoneOf(24576.0f, 0.0f) == Turf::Zone{ 1, 0 });
    CHECK(Turf::ZoneOf(-1.0f, -1.0f) == Turf::Zone{ -1, -1 });  // west and south of 0,0 count down, not toward 0
    CHECK(Turf::ZoneOf(-24576.0f, 0.0f) == Turf::Zone{ -1, 0 });
    CHECK(Turf::ZoneOf(-24577.0f, 0.0f) == Turf::Zone{ -2, 0 });
    CHECK(Turf::ZoneOf(8249.0f, -57383.0f) == Turf::Zone{ 0, -3 });  // Embershard Mine's marker, by Riverwood
    CHECK(Turf::ZoneOf(NAN, 0.0f) == Turf::Zone{ 0, 0 });

    const auto square = Turf::SquareOf({ -1, 2 });
    CHECK(square.left == -24576.0f);
    CHECK(square.right == 0.0f);
    CHECK(square.bottom == 49152.0f);
    CHECK(square.top == 73728.0f);
}

TEST_CASE("turf: a place is takeable when it's clearable, in Tamriel, and neither a dragon's lair nor a civil war fort")
{
    const std::array<std::uint32_t, 3> mine = { kBanditCamp, 0x00018EF1, Turf::kLocTypeClearable };
    CHECK(Turf::Takeable(mine, Turf::kTamriel));
    CHECK_FALSE(Turf::Takeable(mine, 0x0001691D));  // its marker in another worldspace (Solstheim)
    const std::array<std::uint32_t, 1> town = { 0x00013166 };
    CHECK_FALSE(Turf::Takeable(town, Turf::kTamriel));
    const std::array<std::uint32_t, 2> lair = { Turf::kLocTypeClearable, Turf::kLocTypeDragonLair };
    CHECK_FALSE(Turf::Takeable(lair, Turf::kTamriel));
    const std::array<std::uint32_t, 2> fort = { Turf::kLocTypeClearable, Turf::kCWFort };  // as a mod might make Fort Amol
    CHECK_FALSE(Turf::Takeable(fort, Turf::kTamriel));
    CHECK_FALSE(Turf::Takeable({}, Turf::kTamriel));
}

TEST_CASE("turf: whose it was: the bases that died there once each, never a temporary one, and a fallback by the place's kind")
{
    std::vector<std::uint32_t> bases;
    Turf::AddBase(bases, 0x00039CFC);
    Turf::AddBase(bases, 0x00039CFC);
    Turf::AddBase(bases, 0xFF001234);  // a leveled actor's made-up base
    Turf::AddBase(bases, 0);
    Turf::AddBase(bases, 0x0003DF16);
    CHECK(bases == std::vector<std::uint32_t>{ 0x00039CFC, 0x0003DF16 });
    for (std::uint32_t i = 0; i < 40; ++i) {
        Turf::AddBase(bases, 0x00100000 + i);
    }
    CHECK(bases.size() == Turf::kMaxBases);

    const std::array<std::uint32_t, 2> crypt = { Turf::kLocTypeClearable, kDraugrCrypt };
    CHECK(Turf::FallbackFor(crypt) == std::vector<std::uint32_t>{ 0x00055936, 0x0001E7AA, 0x00042480 });
    const std::array<std::uint32_t, 1> giants = { 0x000130E5 };
    CHECK(Turf::FallbackFor(giants) == std::vector<std::uint32_t>{ 0x00030529 });  // the zeros of a short list aren't bases
    CHECK(Turf::FallbackFor({}) == std::vector<std::uint32_t>{ 0x00039CFC, 0x0001E770, 0x0003DF16 });  // bandits
}

TEST_CASE("turf: who lives in a place, by its keyword, by name for those without one, and bandits for the rest")
{
    using Turf::Gang;
    const auto of = [](std::uint32_t a_location, std::vector<std::uint32_t> a_keywords) { return Turf::GangOf(a_location, a_keywords); };
    CHECK(of(1, { Turf::kLocTypeClearable, 0x000130DF }) == Gang::Bandits);
    CHECK(of(1, { 0x000130E2 }) == Gang::Undead);
    CHECK(of(1, { Turf::kLocTypeDragonPriestLair }) == Gang::Undead);
    CHECK(of(1, { 0x000130E6 }) == Gang::Forsworn);  // hagravens
    CHECK(of(1, { 0x000130E3 }) == Gang::Falmer);    // Dwarven machines
    CHECK(of(0x00019296, { Turf::kLocTypeClearable }) == Gang::Warlocks);  // Rimerock Burrow
    CHECK(of(0x01019296, { Turf::kLocTypeClearable }) == Gang::Bandits);   // a mod's place
    CHECK(of(0x00019296, { 0x000130DE }) == Gang::Beasts);                 // the keyword goes first
}

TEST_CASE("turf: a zone is the gang's with most of its places, the rarer one's of as many")
{
    using Turf::Gang;
    const auto of = [](std::vector<Gang> a_places) { return Turf::GangOfZone(a_places); };
    CHECK(of({ Gang::Bandits, Gang::Bandits, Gang::Vampires }) == Gang::Bandits);
    CHECK(of({ Gang::Bandits, Gang::Vampires }) == Gang::Vampires);
    CHECK(of({ Gang::Vampires, Gang::Bandits }) == Gang::Vampires);
    CHECK(of({ Gang::Law }) == Gang::Law);
    CHECK(of({ Gang::Law, Gang::Bandits }) == Gang::Bandits);
    CHECK(of({}) == Gang::Bandits);
}

TEST_CASE("turf: the map says whose a square is and how to take it")
{
    using Turf::Gang;
    using Turf::Paint;
    using Sights = std::vector<Turf::Sight>;
    const Turf::Zone wild{ 0, -2 }, whiterun{ 0, -1 };
    const auto line = [](Turf::Zone a_zone, std::optional<Paint> a_paint, const Sights& a_places, std::string_view a_attack = {}) {
        return Turf::Describe(a_zone, a_paint, Gang::Undead, a_places, a_attack).line;
    };
    CHECK(Turf::Describe(wild, {}, Gang::Undead, Sights{ { "A" } }).title == "The undead");
    CHECK(line(wild, {}, { { "A" } }) == "Clear A to take this square.");
    CHECK(line(wild, {}, { { "A" }, { "B" } }) == "Clear A or B to take this square.");
    CHECK(line(wild, {}, { { "A" }, { "B" }, { "C" } }) == "Clear A, B or C to take this square.");
    CHECK(line(wild, {}, { { "A" }, { "B" }, { "C" }, { "D" }, { "E" } }) == "Clear A, B, C or 2 more to take this square.");
    // One the Dragonborn cleared can't be taken now: only the others are named, or why there's nothing to do yet.
    CHECK(line(wild, {}, { { "A", false, true }, { "B" } }) == "Clear B to take this square.");
    CHECK(line(wild, {}, { { "A", false, true } }) == "A is already cleared. Once enemies are back, clear it again to take this square.");
    CHECK(Turf::Describe(wild, {}, Gang::Grove, Sights{}).title == "Nobody's");
    // A capital without the title, with a place in its square and without.
    CHECK(Turf::Describe(whiterun, {}, Gang::Law, Sights{}).title == "Whiterun");
    CHECK(line(whiterun, {}, {}) == "Become Thane of Whiterun to take this square.");
    CHECK(line(whiterun, {}, { { "A" } }) == "Become Thane of Whiterun or clear A to take this square.");
    // Grove Street's.
    CHECK(Turf::Describe(wild, Paint::Held, Gang::Grove, Sights{ { "A", true } }).title == "Grove Street");
    CHECK(line(wild, Paint::Held, { { "A", true }, { "B" }, { "C", true } }) == "Taken at A and C.");
    CHECK(line(wild, Paint::Held, { { "A", true } }, "A") == "A is under attack!");
    CHECK(line(whiterun, Paint::City, {}) == "Yours as Thane of Whiterun.");
    CHECK_FALSE(line(wild, Paint::Gap, {}).empty());
}

TEST_CASE("turf: a clear counts only when CJ sees the place go from not cleared to cleared")
{
    Turf::Clears clears;
    CHECK_FALSE(clears.Cleared(kEmbershard, false));  // the first look only remembers
    CHECK_FALSE(clears.Cleared(kEmbershard, false));
    CHECK(clears.Cleared(kEmbershard, true));
    CHECK_FALSE(clears.Cleared(kEmbershard, true));  // once

    CHECK_FALSE(clears.Cleared(kBleakFalls, true));  // the Dragonborn cleared it before CJ came
    CHECK_FALSE(clears.Cleared(kBleakFalls, true));

    clears.Cleared(kBleakFalls, false);  // it reset
    clears.Forget();                     // the player went back to Skyrim's own, or a load
    CHECK_FALSE(clears.Cleared(kBleakFalls, true));

    // A camp CJ cleared from afar: its deaths saw it not cleared, so the first look that finds it cleared counts.
    Turf::Clears afar;
    afar.Saw(kEmbershard, false);
    afar.Saw(kEmbershard, true);  // a later death never overrides what was seen first
    CHECK(afar.Cleared(kEmbershard, true));
    CHECK_FALSE(afar.Cleared(kEmbershard, true));
    afar.Saw(kBleakFalls, true);  // a death in a place already cleared (a wolf wandering in) never makes it count
    CHECK_FALSE(afar.Cleared(kBleakFalls, true));
}

TEST_CASE("turf: one clear takes the whole zone, more in it add places, not zones")
{
    Turf::Record record;
    CHECK(Turf::Take(record, { 0, -2 }, { kEmbershard, { 0x00039CFC } }, 10.5f) == Turf::Taken::Zone);
    REQUIRE(record.zones.size() == 1);
    CHECK(record.zones[0].taker == kEmbershard);
    CHECK(record.zones[0].since == 10.5f);
    CHECK_FALSE(record.clock.attack.on);
    CHECK(Turf::Holds(record, kEmbershard));
    CHECK(Turf::HeldAt(record, { 0, -2 }) == &record.zones[0]);
    CHECK(Turf::HeldAt(record, { 0, -1 }) == nullptr);

    CHECK(Turf::Take(record, { 0, -2 }, { 0x00019188, {} }, 12.0f) == Turf::Taken::Place);  // another place in the same zone
    CHECK(record.zones.size() == 1);
    CHECK(record.zones[0].places.size() == 2);
    CHECK(record.zones[0].taker == kEmbershard);  // still named after the first
    CHECK(record.zones[0].since == 10.5f);

    CHECK(Turf::Take(record, { 0, -2 }, { kEmbershard, {} }, 13.0f) == Turf::Taken::Already);
    CHECK(Turf::Take(record, { 0, -1 }, { kBleakFalls, {} }, 14.0f) == Turf::Taken::Zone);
    CHECK(record.zones.size() == 2);

    // A held place found again by its location (its bases filled in from deaths that come after the take).
    REQUIRE(Turf::HeldPlace(record, kBleakFalls) != nullptr);
    CHECK(Turf::HeldPlace(record, kBleakFalls) == &record.zones[1].places[0]);
    CHECK(Turf::HeldPlace(record, 0x00019188) == &record.zones[0].places[1]);
    CHECK(Turf::HeldPlace(record, 0x12345678) == nullptr);
}

TEST_CASE("turf: a save with bigger zones is regrouped by where its places stand")
{
    constexpr std::uint32_t kFar = 0x00019188, kUnknown = 0x0001A2B3, kOther = 0x000192A9;
    const auto zoneOf = [](std::uint32_t a_location) -> std::optional<Turf::Zone> {
        switch (a_location) {
        case kEmbershard:
            return Turf::Zone{ 0, -3 };
        case kFar:
            return Turf::Zone{ 1, -4 };
        case kOther:
            return Turf::Zone{ 0, 0 };
        default:
            return std::nullopt;
        }
    };
    Turf::Record record;
    Turf::Take(record, { 0, -2 }, { kEmbershard, { 0x00039CFC } }, 10.5f);
    Turf::Take(record, { 0, -2 }, { kFar, {} }, 12.0f);
    Turf::Take(record, { 0, -2 }, { kUnknown, {} }, 13.0f);
    Turf::Take(record, { 0, 0 }, { kOther, {} }, 14.0f);
    record.clock.attack = { true, { 0, -2 }, 0.25f };
    record.clock.recent = { Turf::Zone{ 0, -2 } };

    REQUIRE(Turf::Regroup(record, zoneOf));
    REQUIRE(record.zones.size() == 3);
    const auto* mine = Turf::HeldAt(record, { 0, -3 });
    REQUIRE(mine != nullptr);
    CHECK(mine->taker == kEmbershard);
    CHECK(mine->since == 10.5f);
    REQUIRE(mine->places.size() == 2);  // the one nobody knows stays with the zone it was in
    CHECK(mine->places[0].bases == std::vector<std::uint32_t>{ 0x00039CFC });
    CHECK(mine->places[1].location == kUnknown);
    const auto* far = Turf::HeldAt(record, { 1, -4 });
    REQUIRE(far != nullptr);
    CHECK(far->taker == kFar);
    CHECK(far->since == 10.5f);
    CHECK(Turf::HeldAt(record, { 0, 0 }) != nullptr);
    CHECK(Turf::HeldAt(record, { 0, -2 }) == nullptr);
    // The attack goes on where the place it's named after is, with its time left.
    CHECK(record.clock.attack.on);
    CHECK(record.clock.attack.zone == Turf::Zone{ 0, -3 });
    CHECK(record.clock.attack.left == 0.25f);
    CHECK(record.clock.recent == std::vector{ Turf::Zone{ 0, -3 } });

    // Again nothing moves, not even a zone attacked last that was lost since.
    record.clock.recent = { Turf::Zone{ 5, 5 } };
    CHECK_FALSE(Turf::Regroup(record, zoneOf));
    CHECK(record.zones.size() == 3);
    CHECK(record.clock.recent == std::vector{ Turf::Zone{ 5, 5 } });
}

TEST_CASE("turf: regrouping puts zones that fall together in one, and forgets a last attack it can't place")
{
    Turf::Record record;
    Turf::Take(record, { 3, 3 }, { kBleakFalls, {} }, 9.0f);
    Turf::Take(record, { 4, 4 }, { kEmbershard, {} }, 5.0f);
    record.clock.recent = { Turf::Zone{ 7, 7 } };
    REQUIRE(Turf::Regroup(record, [](std::uint32_t) { return std::optional(Turf::Zone{ 1, 1 }); }));
    REQUIRE(record.zones.size() == 1);
    CHECK(record.zones[0].zone == Turf::Zone{ 1, 1 });
    CHECK(record.zones[0].taker == kBleakFalls);
    CHECK(record.zones[0].since == 5.0f);
    CHECK(record.zones[0].places.size() == 2);
    CHECK(record.clock.recent.empty());
    CHECK_FALSE(record.clock.attack.on);

    Turf::Record empty;
    CHECK_FALSE(Turf::Regroup(empty, [](std::uint32_t) { return std::optional<Turf::Zone>{}; }));
}

namespace
{
    int Count(const std::vector<Turf::Painted>& a_painted, Turf::Paint a_why)
    {
        return static_cast<int>(std::count_if(a_painted.begin(), a_painted.end(), [&](const Turf::Painted& a_zone) { return a_zone.why == a_why; }));
    }
    bool Has(const std::vector<Turf::Painted>& a_painted, Turf::Zone a_zone)
    {
        return std::any_of(a_painted.begin(), a_painted.end(), [&](const Turf::Painted& a_other) { return a_other.zone == a_zone; });
    }
}

TEST_CASE("turf: a Thane's capital is painted, and once if a zone in it is held")
{
    const std::vector<Turf::Zone> takeable{ { 1, -1 }, { 0, -3 } };
    Turf::Record                  record;
    CHECK(Turf::PaintedZones(record, takeable, 0).empty());
    auto painted = Turf::PaintedZones(record, takeable, 1);  // Whiterun
    CHECK(Count(painted, Turf::Paint::City) == 3);
    CHECK(Has(painted, { 0, -1 }));
    CHECK(Has(painted, { 1, -1 }));
    CHECK(Has(painted, { 1, 0 }));

    Turf::Take(record, { 1, -1 }, { kBleakFalls, {} }, 1.0f);
    painted = Turf::PaintedZones(record, takeable, 1);
    CHECK(Count(painted, Turf::Paint::Held) == 0);  // the city has it
    CHECK(Count(painted, Turf::Paint::City) == 3);
    CHECK(Turf::Contested(record, 1) == 0);
    CHECK(Turf::Contested(record, 0) == 1);
    CHECK(Turf::Contested(record, 2) == 1);  // Eastmarch's Thane has no say in Whiterun

    // Every hold has a city, on land, and a name.
    for (int hold = 0; hold < 9; ++hold) {
        CHECK(std::any_of(Turf::kCityZones.begin(), Turf::kCityZones.end(), [&](const Turf::CityZone& a_city) { return a_city.hold == hold; }));
        CHECK_FALSE(Turf::kCityNames[static_cast<std::size_t>(hold)].empty());
    }
    for (const auto& city : Turf::kCityZones) {
        CHECK(std::any_of(Turf::kLand.begin(), Turf::kLand.end(),
            [&](const Turf::LandRow& a_row) { return a_row.y == city.zone.y && a_row.from <= city.zone.x && city.zone.x <= a_row.to; }));
    }
}

TEST_CASE("turf: nobody attacks a Thane's city, and it doesn't count for the clock")
{
    Turf::Record record;
    Turf::Take(record, { 1, -1 }, { 1, {} }, 1.0f);  // White River Watch, in Whiterun's zones
    Turf::Take(record, { 0, -3 }, { 2, {} }, 1.0f);
    Turf::Take(record, { 0, 0 }, { 3, {} }, 1.0f);
    Turf::Tick(record, 0.0f, {}, 0.0f, 1);
    CHECK(record.clock.wait < 0.0f);  // two zones to come back for: no attack yet
    Turf::Tick(record, 0.0f, {}, 0.0f, 0);
    CHECK(record.clock.wait > 0.0f);  // without the title all three count

    Turf::Take(record, { 2, 2 }, { 4, {} }, 1.0f);
    for (float roll = 0.0f; roll <= 1.0f; roll += 0.05f) {
        const auto zone = Turf::PickZone(record, roll, {}, 1);
        REQUIRE(zone.has_value());
        CHECK_FALSE(*zone == Turf::Zone{ 1, -1 });
    }

    // The title comes while the zone is under attack: the attack is off, the zone still held.
    record.clock.attack = { true, { 1, -1 }, 0.25f };
    CHECK(Turf::Tick(record, 0.5f, {}, 0.0f, 1).step == Turf::Step::None);
    CHECK_FALSE(record.clock.attack.on);
    CHECK(record.clock.rest == Turf::kRestSeconds);  // over is over: the next takes its time as after a defence
    CHECK(Turf::HeldAt(record, { 1, -1 }) != nullptr);
}

TEST_CASE("turf: a gap fills once more than half of what can be taken around it is Grove Street's")
{
    // Round the gap at 1,-2, by Riverwood: Embershard, Bleak Falls Barrow, Orphan Rock and the caves to the east, with
    // Whiterun's two southern zones.
    const std::vector<Turf::Zone> takeable{ { 0, -3 }, { 0, -2 }, { 1, -3 }, { 1, -1 }, { 2, -1 }, { 5, -3 } };
    const Turf::Zone              gap{ 1, -2 };
    Turf::Record                  record;
    Turf::Take(record, { 0, -3 }, { 1, {} }, 1.0f);
    CHECK_FALSE(Has(Turf::PaintedZones(record, takeable, 1), gap));  // with Whiterun 3 of 6: half isn't enough
    Turf::Take(record, { 0, -2 }, { 2, {} }, 1.0f);
    CHECK(Has(Turf::PaintedZones(record, takeable, 1), gap));
    CHECK_FALSE(Has(Turf::PaintedZones(record, takeable, 0), gap));  // 2 of 6 without the city
    CHECK(record.zones.size() == 2);  // a gap is never held

    // Lose one and it goes; the places not read yet, nothing fills.
    Turf::Lose(record, { 0, -2 });
    CHECK_FALSE(Has(Turf::PaintedZones(record, takeable, 1), gap));
    Turf::Take(record, { 0, -2 }, { 2, {} }, 2.0f);
    CHECK(Count(Turf::PaintedZones(record, {}, 1), Turf::Paint::Gap) == 0);

    // A zone that can be taken never fills itself, a gap never helps fill another, and the sea stays the sea.
    const auto painted = Turf::PaintedZones(record, takeable, 1);
    CHECK_FALSE(Has(painted, { 1, -3 }));
    CHECK_FALSE(Has(painted, { 2, -1 }));
    Turf::Record                  north;
    const std::vector<Turf::Zone> coast{ { -2, 5 } };
    Turf::Take(north, { -2, 5 }, { 3, {} }, 1.0f);
    CHECK_FALSE(Has(Turf::PaintedZones(north, coast, 0), { -2, 4 }));
    CHECK_FALSE(Has(Turf::PaintedZones(north, coast, 0), { -2, 6 }));
}

TEST_CASE("turf: the co-save record round trips and refuses a damaged one")
{
    Turf::Record record;
    Turf::Take(record, { 0, -2 }, { kEmbershard, { 0x00039CFC, 0x0003DF16 } }, 10.5f);
    Turf::Take(record, { 0, -2 }, { 0x00019188, {} }, 12.0f);
    Turf::Take(record, { -3, 1 }, { 0x0001A2B3, { 0x00055936 } }, 20.25f);
    record.clock.wait = 1.25f;
    record.clock.rest = 300.0f;
    record.clock.recent = { Turf::Zone{ 0, -2 }, Turf::Zone{ 4, 4 } };
    record.clock.attack = { true, { -3, 1 }, 0.375f };

    const auto bytes = Turf::Write(record);
    Turf::Record back;
    REQUIRE(Turf::Read(Turf::kVersion, bytes.data(), bytes.size(), back));
    REQUIRE(back.zones.size() == 2);
    CHECK(back.zones[0].zone == Turf::Zone{ 0, -2 });
    CHECK(back.zones[0].taker == kEmbershard);
    CHECK(back.zones[0].since == 10.5f);
    REQUIRE(back.zones[0].places.size() == 2);
    CHECK(back.zones[0].places[0].bases == std::vector<std::uint32_t>{ 0x00039CFC, 0x0003DF16 });
    CHECK(back.zones[0].places[1].location == 0x00019188);
    CHECK(back.zones[0].places[1].bases.empty());
    CHECK(back.zones[1].zone == Turf::Zone{ -3, 1 });
    CHECK(back.clock.wait == 1.25f);
    CHECK(back.clock.rest == 300.0f);
    CHECK(back.clock.recent == std::vector{ Turf::Zone{ 0, -2 }, Turf::Zone{ 4, 4 } });
    CHECK(back.clock.attack.on);
    CHECK(back.clock.attack.zone == Turf::Zone{ -3, 1 });
    CHECK(back.clock.attack.left == 0.375f);

    Turf::Record empty;
    const auto none = Turf::Write(empty);
    CHECK(Turf::Read(Turf::kVersion, none.data(), none.size(), back));
    CHECK(back.zones.empty());

    CHECK_FALSE(Turf::Read(Turf::kVersion, bytes.data(), bytes.size() - 1, back));  // cut short
    CHECK(back.zones.empty());
    auto longer = bytes;
    longer.push_back(0);
    CHECK_FALSE(Turf::Read(Turf::kVersion, longer.data(), longer.size(), back));  // bytes left over
    CHECK_FALSE(Turf::Read(Turf::kVersion + 1, bytes.data(), bytes.size(), back));  // too new
    std::vector<std::uint8_t> huge = { 0xFF, 0xFF, 0xFF, 0x7F };
    CHECK_FALSE(Turf::Read(Turf::kVersion, huge.data(), huge.size(), back));
}

TEST_CASE("turf: a version 1 record reads, with a clock that starts afresh; a damaged clock is held to the rules")
{
    // Version 1: one zone (0,-2) with its taker, since, the unused attackAt, one place with one base.
    std::vector<std::uint8_t> v1;
    const auto                put = [&](const auto& a_value) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&a_value);
        v1.insert(v1.end(), bytes, bytes + sizeof(a_value));
    };
    put(std::uint32_t{ 1 });
    put(std::int32_t{ 0 });
    put(std::int32_t{ -2 });
    put(kEmbershard);
    put(10.5f);
    put(27.0f);
    put(std::uint32_t{ 1 });
    put(kEmbershard);
    put(std::uint32_t{ 1 });
    put(std::uint32_t{ 0x00039CFC });
    Turf::Record back;
    REQUIRE(Turf::Read(1, v1.data(), v1.size(), back));
    REQUIRE(back.zones.size() == 1);
    CHECK(back.zones[0].zone == Turf::Zone{ 0, -2 });
    CHECK(back.zones[0].since == 10.5f);
    CHECK(back.zones[0].places[0].bases == std::vector<std::uint32_t>{ 0x00039CFC });
    CHECK(back.clock.wait < 0.0f);
    CHECK_FALSE(back.clock.attack.on);
    CHECK_FALSE(Turf::Read(2, v1.data(), v1.size(), back));  // read as version 2 it has no clock: cut short

    // Version 2: the clock with the last zone attacked, no seconds of play.
    for (const std::uint32_t hasLast : { 1u, 0u }) {
        auto v2 = v1;
        v2.erase(v2.begin() + 20, v2.begin() + 24);  // version 1's attackAt
        const auto add = [&](const auto& a_value) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(&a_value);
            v2.insert(v2.end(), bytes, bytes + sizeof(a_value));
        };
        add(1.5f);
        add(hasLast);
        add(std::int32_t{ hasLast ? 3 : 0 });
        add(std::int32_t{ hasLast ? -4 : 0 });
        add(std::uint32_t{ 1 });
        add(std::int32_t{ 0 });
        add(std::int32_t{ -2 });
        add(0.25f);
        REQUIRE(Turf::Read(2, v2.data(), v2.size(), back));
        CHECK(back.clock.wait == 1.5f);
        CHECK(back.clock.rest == 0.0f);
        CHECK(back.clock.recent == (hasLast ? std::vector{ Turf::Zone{ 3, -4 } } : std::vector<Turf::Zone>{}));
        CHECK(back.clock.attack.on);
        CHECK(back.clock.attack.zone == Turf::Zone{ 0, -2 });
        CHECK(back.clock.attack.left == 0.25f);
    }

    Turf::Record record;
    Turf::Take(record, { 0, 0 }, { kEmbershard, {} }, 1.0f);
    record.clock.wait = 1.0e30f;
    record.clock.attack = { true, { 0, 0 }, 99.0f };
    auto bytes = Turf::Write(record);
    REQUIRE(Turf::Read(Turf::kVersion, bytes.data(), bytes.size(), back));
    CHECK(back.clock.wait == 30.0f);
    CHECK(back.clock.attack.left == Turf::kDeadlineDays);
    record.clock.wait = NAN;
    record.clock.attack.left = NAN;
    bytes = Turf::Write(record);
    REQUIRE(Turf::Read(Turf::kVersion, bytes.data(), bytes.size(), back));
    CHECK(back.clock.wait == -1.0f);
    CHECK_FALSE(back.clock.attack.on);
}

TEST_CASE("turf: the wait for an attack averages 2 days at 3 zones, 1 at 10 or more, and is never under 12 hours")
{
    CHECK(Turf::MeanWaitDays(0) == 0.0f);  // no attacks before 3 zones
    CHECK(Turf::MeanWaitDays(2) == 0.0f);
    CHECK(Turf::MeanWaitDays(3) == doctest::Approx(2.0f));
    CHECK(Turf::MeanWaitDays(10) == doctest::Approx(1.0f));
    CHECK(Turf::MeanWaitDays(20) == doctest::Approx(1.0f));  // flat from 10 on
    CHECK(Turf::MeanWaitDays(53) == doctest::Approx(1.0f));
    CHECK(Turf::MeanWaitDays(6) == doctest::Approx(2.0f - 3.0f / 7.0f));  // a line between

    for (const int zones : { 3, 5, 10, 20 }) {
        CHECK(Turf::WaitDays(zones, 0.0f) == doctest::Approx(Turf::kWaitMinDays));  // never under 12 hours
        float sum = 0.0f;
        constexpr int steps = 1001;
        for (int i = 0; i < steps; ++i) {
            const float wait = Turf::WaitDays(zones, static_cast<float>(i) / (steps - 1));
            CHECK(wait >= Turf::kWaitMinDays - 1.0e-5f);
            sum += wait;
        }
        CHECK(sum / steps == doctest::Approx(Turf::MeanWaitDays(zones)).epsilon(0.001));  // a roll spread evenly averages the mean
    }
    CHECK(Turf::WaitDays(3, 1.0f) == doctest::Approx(3.5f));
    CHECK(Turf::WaitDays(20, 1.0f) == doctest::Approx(1.5f));
    CHECK(Turf::WaitDays(20, -3.0f) == doctest::Approx(Turf::kWaitMinDays));  // a roll outside 0..1 is held to it
    CHECK(Turf::kWaitMinDays == 0.5f);  // 12 game hours
    CHECK(Turf::kDeadlineDays == 0.5f);
}

TEST_CASE("turf: the next wave comes once the last is down, 2 waves plus 1 per 10 zones, at most 5, of 3 to 5")
{
    CHECK(Turf::Waves(3) == 2);
    CHECK(Turf::Waves(9) == 2);
    CHECK(Turf::Waves(10) == 3);
    CHECK(Turf::Waves(20) == 4);
    CHECK(Turf::Waves(30) == 5);
    CHECK(Turf::Waves(53) == 5);  // as many as San Andreas has: never more than 5
    CHECK(Turf::WaveSize(0.0f) == 3);
    CHECK(Turf::WaveSize(0.5f) == 4);
    CHECK(Turf::WaveSize(0.999f) == 5);
    CHECK(Turf::WaveSize(1.0f) == 5);
    CHECK(Turf::WaveSize(-1.0f) == 3);

    CHECK(Turf::NextWave(0, 2, 0) == Turf::Next::Launch);  // none yet: the first
    CHECK(Turf::NextWave(1, 2, 3) == Turf::Next::Hold);    // three of it still up
    CHECK(Turf::NextWave(1, 2, 1) == Turf::Next::Hold);
    CHECK(Turf::NextWave(1, 2, 0) == Turf::Next::Launch);  // the last is down: the next
    CHECK(Turf::NextWave(2, 2, 2) == Turf::Next::Hold);
    CHECK(Turf::NextWave(2, 2, 0) == Turf::Next::Defended);  // all of them came and fell

    // 200 m to start, 400 m to give up, as the wave stands.
    CHECK(Turf::InRange(false, 199.0f * Pose::kUnitsPerMeter));
    CHECK_FALSE(Turf::InRange(false, 201.0f * Pose::kUnitsPerMeter));
    CHECK(Turf::InRange(true, 399.0f * Pose::kUnitsPerMeter));
    CHECK_FALSE(Turf::InRange(true, 401.0f * Pose::kUnitsPerMeter));
}

namespace
{
    Turf::Record Holding(int a_zones)
    {
        Turf::Record record;
        for (int i = 0; i < a_zones; ++i) {
            Turf::Take(record, { i, 0 }, { 0x00020000u + static_cast<std::uint32_t>(i), { 0x00039CFC } }, 1.0f);
        }
        return record;
    }
}

TEST_CASE("turf: no attack under 3 zones; then a wait, then one on a held zone but the one attacked last")
{
    auto two = Holding(2);
    for (int i = 0; i < 100; ++i) {
        CHECK(Turf::Tick(two, 1.0f, {}).step == Turf::Step::None);  // days pass, nothing comes
    }
    CHECK(two.clock.wait < 0.0f);

    auto record = Holding(3);
    CHECK(Turf::Tick(record, 0.0f, { 0.0f, 0.0f }).step == Turf::Step::None);  // the wait is drawn: the minimum, 12 hours
    CHECK(record.clock.wait == doctest::Approx(Turf::kWaitMinDays));
    CHECK(Turf::Tick(record, 0.4f, { 0.0f, 0.0f }).step == Turf::Step::None);
    const auto start = Turf::Tick(record, 0.2f, { 0.0f, 0.0f });  // 12 hours gone
    CHECK(start.step == Turf::Step::Started);
    CHECK(start.zone == Turf::Zone{ 0, 0 });
    CHECK(record.clock.attack.on);
    CHECK(record.clock.attack.left == Turf::kDeadlineDays);
    CHECK(record.clock.recent == std::vector{ Turf::Zone{ 0, 0 } });
    CHECK(record.clock.wait < 0.0f);

    // One at a time: while it's on, no other starts, however long it takes.
    CHECK(Turf::Tick(record, 0.1f, {}).step == Turf::Step::None);
    CHECK(record.clock.attack.zone == Turf::Zone{ 0, 0 });

    // Beaten: the next wait is drawn afresh, and the next attack is never on the one just attacked.
    Turf::Defend(record);
    CHECK_FALSE(record.clock.attack.on);
    CHECK(Turf::Tick(record, 0.0f, { 0.0f, 0.0f }).step == Turf::Step::None);
    // 12 hours of fast travel and waiting are over in a moment: the next one waits for 20 minutes of play too.
    CHECK(Turf::Tick(record, Turf::kWaitMinDays, { 0.0f, 0.0f }).step == Turf::Step::None);
    CHECK(Turf::Tick(record, 5.0f, { 0.0f, 0.0f }, 0.0f, 0, Turf::kRestSeconds - 1.0f).step == Turf::Step::None);
    const auto second = Turf::Tick(record, 0.0f, { 0.0f, 0.0f }, 0.0f, 0, 2.0f);  // the lowest pick again
    REQUIRE(second.step == Turf::Step::Started);
    CHECK(second.zone == Turf::Zone{ 1, 0 });  // not 0,0 again

    // Whatever the roll, never the last one.
    for (int i = 0; i < 20; ++i) {
        const float roll = static_cast<float>(i) / 19.0f;
        const auto  pick = Turf::PickZone(record, roll);
        REQUIRE(pick);
        CHECK_FALSE(*pick == record.clock.recent.front());
    }
    CHECK(Turf::PickZone(Holding(1), 0.5f)->x == 0);  // a lone zone is all there is (never reached: 3 are held)
    Turf::Record none;
    CHECK_FALSE(Turf::PickZone(none, 0.5f));
}

TEST_CASE("turf: the zones attacked lately have their peace while there are others")
{
    // Three zones: each once before any comes again, whatever the rolls.
    auto record = Holding(3);
    for (int i = 0; i < 9; ++i) {
        const auto pick = Turf::PickZone(record, static_cast<float>(i % 5) / 4.0f);
        REQUIRE(pick);
        const auto& recent = record.clock.recent;
        CHECK(std::find(recent.begin(), recent.begin() + (std::min)(recent.size(), std::size_t{ 2 }), *pick) == recent.begin() + (std::min)(recent.size(), std::size_t{ 2 }));
        record.clock.Attacked(*pick);
        CHECK(record.clock.recent.front() == *pick);
        CHECK(record.clock.recent.size() <= Turf::kRecent);
    }

    // The debug wait doesn't wait for the play.
    record.clock.rest = Turf::kRestSeconds;
    Turf::Tick(record, 0.0f, {}, 0.01f);
    CHECK(Turf::Tick(record, 0.02f, {}, 0.01f).step == Turf::Step::Started);
}

TEST_CASE("turf: only zones at the edge of the turf are attacked, never one in the middle")
{
    // A block of 3 by 3 inland: its middle one has Grove Street on all four sides.
    Turf::Record record;
    for (int y = 0; y < 3; ++y) {
        for (int x = 2; x < 5; ++x) {
            Turf::Take(record, { x, y }, { 0x00020000u + static_cast<std::uint32_t>(y * 10 + x), {} }, 1.0f);
        }
    }
    const auto edge = [&](Turf::Zone a_zone, std::uint16_t a_thanes = 0) { return Turf::AtEdge(a_zone, Turf::PaintedZones(record, {}, a_thanes), {}); };
    CHECK_FALSE(edge({ 3, 1 }));
    CHECK(edge({ 3, 2 }));
    CHECK(edge({ 2, 0 }));
    for (int i = 0; i <= 50; ++i) {
        const auto pick = Turf::PickZone(record, static_cast<float>(i) / 50.0f);
        REQUIRE(pick);
        CHECK_FALSE(*pick == Turf::Zone{ 3, 1 });
    }
    // Lose a side and the middle is open.
    Turf::Lose(record, { 3, 2 });
    CHECK(edge({ 3, 1 }));

    // A Thane's city covers a side like any green: Whiterun (1,0) west of (2,0).
    Turf::Record beside;
    for (const auto zone : { Turf::Zone{ 2, 0 }, Turf::Zone{ 3, 0 }, Turf::Zone{ 2, 1 }, Turf::Zone{ 2, -1 } }) {
        Turf::Take(beside, zone, { 0x00030000u + static_cast<std::uint32_t>(zone.x * 10 + zone.y + 5), {} }, 1.0f);
    }
    CHECK(Turf::AtEdge({ 2, 0 }, Turf::PaintedZones(beside, {}, 0), {}));
    CHECK_FALSE(Turf::AtEdge({ 2, 0 }, Turf::PaintedZones(beside, {}, 1), {}));

    // The sea and the land past the border are no side to come from: with all of Skyrim green nobody comes.
    Turf::Record all;
    std::uint32_t id = 0x00040000u;
    for (const auto& row : Turf::kLand) {
        for (auto x = row.from; x <= row.to; ++x) {
            Turf::Take(all, { x, row.y }, { id++, {} }, 1.0f);
        }
    }
    CHECK_FALSE(Turf::PickZone(all, 0.5f));
}

TEST_CASE("turf: an attack not beaten by its deadline loses the zone, with what it held, and can be taken again")
{
    auto record = Holding(3);
    Turf::Tick(record, 0.0f, { 0.0f, 0.5f });
    REQUIRE(Turf::Tick(record, 1.0f, { 0.0f, 0.5f }).step == Turf::Step::Started);
    const auto zone = record.clock.attack.zone;

    // 11 game hours: still on. 12: lost.
    CHECK(Turf::Tick(record, 11.0f / 24.0f, {}).step == Turf::Step::None);
    CHECK(record.clock.attack.on);
    const auto lost = Turf::Tick(record, 1.01f / 24.0f, {});
    REQUIRE(lost.step == Turf::Step::Lost);
    CHECK(lost.zone == zone);
    CHECK_FALSE(record.clock.attack.on);

    const auto held = Turf::Lose(record, lost.zone);
    REQUIRE(held);
    CHECK(held->zone == zone);
    CHECK(held->places.size() == 1);
    CHECK(held->places[0].bases == std::vector<std::uint32_t>{ 0x00039CFC });  // its homies and no reset, for the caller to undo
    CHECK(record.zones.size() == 2);
    CHECK(Turf::HeldAt(record, zone) == nullptr);
    CHECK_FALSE(Turf::Holds(record, held->places[0].location));
    CHECK_FALSE(Turf::Lose(record, zone));  // nothing twice

    // Clearing it again takes it back.
    CHECK(Turf::Take(record, zone, held->places[0], 5.0f) == Turf::Taken::Zone);
    CHECK(record.zones.size() == 3);

    // A big jump of game time (waiting, fast travel) past the deadline loses it in one tick.
    auto again = Holding(4);
    Turf::Tick(again, 0.0f, {});
    REQUIRE(Turf::Tick(again, 5.0f, {}).step == Turf::Step::Started);
    CHECK(Turf::Tick(again, 13.0f / 24.0f, {}).step == Turf::Step::Lost);

    // Losing the zone some other way (the kit lets it all go) ends the attack with no loss to report.
    auto gone = Holding(3);
    Turf::Tick(gone, 0.0f, {});
    REQUIRE(Turf::Tick(gone, 5.0f, {}).step == Turf::Step::Started);
    Turf::Lose(gone, gone.clock.attack.zone);
    CHECK_FALSE(gone.clock.attack.on);
    CHECK(Turf::Tick(gone, 1.0f, {}).step == Turf::Step::None);

    // The debug wait replaces the curve's.
    auto debug = Holding(3);
    Turf::Tick(debug, 0.0f, {}, 0.01f);
    CHECK(debug.clock.wait == doctest::Approx(0.01f));
    CHECK(Turf::Tick(debug, 0.02f, {}, 0.01f).step == Turf::Step::Started);
}

TEST_CASE("turf: a held zone on the radar is its square cut to the circle")
{
    const auto screen = HudLayout::ScreenOf(1920.0f, 1080.0f);
    const float range = Radar::kMinRange * Pose::kUnitsPerMeter;
    const Radar::View view{ { 0.0f, 0.0f }, 0.0f, range };
    const auto area = Radar::Area(screen);
    const auto inArea = [&](const Radar::Polygon& a_polygon) {
        for (const auto& corner : a_polygon.corners) {
            if (corner.x < area.x0 - 0.5f || corner.x > area.x1 + 0.5f || corner.y < area.y0 - 0.5f || corner.y > area.y1 + 0.5f) {
                return false;
            }
        }
        return true;
    };

    // CJ in the middle of a zone far bigger than the radar reaches: the whole circle, every corner on the rim.
    const auto all = Radar::AreaOnRadar(screen, view, -Turf::kZoneUnits, -Turf::kZoneUnits, Turf::kZoneUnits, Turf::kZoneUnits, Radar::kGroveTurf);
    // As much of the screen as the map's own circle of 64 pieces covers.
    const auto areaOf = [](const Radar::Polygon& a_polygon) {
        float twice = 0.0f;
        for (std::size_t i = 0; i < 4; ++i) {
            const auto& p = a_polygon.corners[i];
            const auto& q = a_polygon.corners[(i + 1) % 4];
            twice += p.x * q.y - q.x * p.y;
        }
        return std::abs(twice) / 2.0f;
    };
    float covered = 0.0f;
    for (const auto& polygon : all) {
        covered += areaOf(polygon);
    }
    const float halfW = (area.x1 - area.x0) / 2.0f, halfH = (area.y1 - area.y0) / 2.0f;
    const float circle = 32.0f * std::sin(2.0f * Pose::kPi / 64.0f) * halfW * halfH;
    CHECK(covered == doctest::Approx(circle).epsilon(0.001));
    CHECK(all.size() == 31);  // the 64 rim corners fanned from the first: 31 quads, the last a triangle
    for (const auto& polygon : all) {
        CHECK(inArea(polygon));
        CHECK(polygon.colour.r == 70);
        CHECK(polygon.colour.g == 200);
        CHECK(polygon.colour.b == 0);
        CHECK(polygon.colour.a == 120);
    }

    // A zone whose edge runs through CJ: half the circle, all of it on the east, the camera facing north.
    const auto east = Radar::AreaOnRadar(screen, view, 0.0f, -Turf::kZoneUnits, Turf::kZoneUnits, Turf::kZoneUnits, Radar::kGroveTurf);
    REQUIRE_FALSE(east.empty());
    const float middleX = (area.x0 + area.x1) / 2.0f;
    for (const auto& polygon : east) {
        for (const auto& corner : polygon.corners) {
            CHECK(corner.x >= middleX - 0.5f);
        }
    }
    // Turned to face east, that half is the top of the radar.
    const Radar::View facingEast{ { 0.0f, 0.0f }, Pose::kPi / 2.0f, range };
    const float middleY = (area.y0 + area.y1) / 2.0f;
    for (const auto& polygon : Radar::AreaOnRadar(screen, facingEast, 0.0f, -Turf::kZoneUnits, Turf::kZoneUnits, Turf::kZoneUnits, Radar::kGroveTurf)) {
        for (const auto& corner : polygon.corners) {
            CHECK(corner.y <= middleY + 0.5f);
        }
    }

    // A small square inside the circle stays a square: one quad.
    const float side = range / 4.0f;
    CHECK(Radar::AreaOnRadar(screen, view, 0.0f, 0.0f, side, side, Radar::kGroveTurf).size() == 1);

    // A zone out of reach draws nothing.
    CHECK(Radar::AreaOnRadar(screen, view, 2.0f * range, 2.0f * range, 3.0f * range, 3.0f * range, Radar::kGroveTurf).empty());
}
