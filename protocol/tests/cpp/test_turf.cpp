#include <doctest/doctest.h>

#include <array>
#include <cmath>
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

TEST_CASE("turf: a zone is 12 by 12 exterior cells counted from cell 0,0")
{
    CHECK(Turf::kZoneUnits == 49152.0f);
    CHECK(Turf::ZoneOf(0.0f, 0.0f) == Turf::Zone{ 0, 0 });
    CHECK(Turf::ZoneOf(49151.0f, 49151.0f) == Turf::Zone{ 0, 0 });  // cell 11,11 is still zone 0,0
    CHECK(Turf::ZoneOf(49152.0f, 0.0f) == Turf::Zone{ 1, 0 });
    CHECK(Turf::ZoneOf(-1.0f, -1.0f) == Turf::Zone{ -1, -1 });  // west and south of 0,0 count down, not toward 0
    CHECK(Turf::ZoneOf(-49152.0f, 0.0f) == Turf::Zone{ -1, 0 });
    CHECK(Turf::ZoneOf(-49153.0f, 0.0f) == Turf::Zone{ -2, 0 });
    CHECK(Turf::ZoneOf(20000.0f, -80000.0f) == Turf::Zone{ 0, -2 });  // Embershard Mine's marker, by Riverwood
    CHECK(Turf::ZoneOf(NAN, 0.0f) == Turf::Zone{ 0, 0 });

    const auto square = Turf::SquareOf({ -1, 2 });
    CHECK(square.left == -49152.0f);
    CHECK(square.right == 0.0f);
    CHECK(square.bottom == 98304.0f);
    CHECK(square.top == 147456.0f);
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
    CHECK(record.zones[0].attackAt == 0.0f);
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

TEST_CASE("turf: the co-save record round trips and refuses a damaged one")
{
    Turf::Record record;
    Turf::Take(record, { 0, -2 }, { kEmbershard, { 0x00039CFC, 0x0003DF16 } }, 10.5f);
    Turf::Take(record, { 0, -2 }, { 0x00019188, {} }, 12.0f);
    Turf::Take(record, { -3, 1 }, { 0x0001A2B3, { 0x00055936 } }, 20.25f);
    record.zones[1].attackAt = 27.0f;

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
    CHECK(back.zones[1].attackAt == 27.0f);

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
