#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <vector>

#include "../../cpp/territory_map.h"

using namespace AhShitRim;

namespace
{
    // The bounds scripts/radar-map.ps1 gives Skyrim's map (3808 x 3008 pixels of 128 units).
    constexpr Radar::MapBounds kSkyrim{ -233472.0f, 208896.0f, 253952.0f, -176128.0f };

    float Width(const TerritoryMap::Patch& a_patch) { return a_patch.corners[1].at.x - a_patch.corners[0].at.x; }
    float Height(const TerritoryMap::Patch& a_patch) { return a_patch.corners[0].at.y - a_patch.corners[3].at.y; }
    float Area(const TerritoryMap::Patch& a_patch) { return Width(a_patch) * Height(a_patch); }
}

TEST_CASE("territory map: the picture lies on its own bounds, north west corner first")
{
    const auto one = TerritoryMap::Picture(kSkyrim, 1);
    REQUIRE(one.size() == 1);
    const auto& c = one[0].corners;
    CHECK(c[0].at.x == kSkyrim.left);
    CHECK(c[0].at.y == kSkyrim.top);
    CHECK(c[0].u == 0.0f);
    CHECK(c[0].v == 0.0f);
    CHECK(c[2].at.x == kSkyrim.right);
    CHECK(c[2].at.y == kSkyrim.bottom);
    CHECK(c[2].u == 1.0f);
    CHECK(c[2].v == 1.0f);
}

TEST_CASE("territory map: cut into cells, each corner has the picture's own point there, as the radar has it")
{
    const auto patches = TerritoryMap::Picture(kSkyrim, 16);
    REQUIRE(patches.size() == 256);
    float area = 0.0f;
    for (const auto& patch : patches) {
        area += Area(patch);
        for (const auto& corner : patch.corners) {
            const auto uv = Radar::UvOf(kSkyrim, corner.at);
            CHECK(corner.u == doctest::Approx(uv.x).epsilon(0.0001));
            CHECK(corner.v == doctest::Approx(uv.y).epsilon(0.0001));
        }
    }
    CHECK(area == doctest::Approx((kSkyrim.right - kSkyrim.left) * (kSkyrim.top - kSkyrim.bottom)).epsilon(0.001));
    // Neighbours share their corners, so no gap shows between them.
    CHECK(patches[0].corners[1].at.x == patches[1].corners[0].at.x);
    CHECK(patches[0].corners[3].at.y == patches[16].corners[0].at.y);
}

TEST_CASE("territory map: no picture without bounds, and a silly cell count is held to what's drawable")
{
    CHECK(TerritoryMap::Picture({}, 16).empty());
    CHECK(TerritoryMap::Picture({ NAN, 1.0f, 2.0f, 0.0f }, 16).empty());
    CHECK(TerritoryMap::Picture(kSkyrim, 0).size() == 1);
    CHECK(TerritoryMap::Picture(kSkyrim, 100000).size() == 64 * 64);
}

TEST_CASE("territory map: a zone is its green with a darker edge inside it, covering the zone once")
{
    const std::array<TerritoryMap::Zone, 1> held{ { { Turf::SquareOf({ 0, -2 }) } } };
    const auto                              patches = TerritoryMap::Zones(held, 500.0f, 0);
    REQUIRE(patches.size() == 5);
    CHECK(patches[0].colour.a == Radar::kGroveTurf.a);
    CHECK(patches[0].colour.g == Radar::kGroveTurf.g);
    CHECK(Width(patches[0]) == Turf::kZoneUnits - 1000.0f);
    float area = 0.0f;
    for (std::size_t i = 0; i < patches.size(); i++) {
        area += Area(patches[i]);
        for (const auto& corner : patches[i].corners) {
            CHECK(corner.at.x >= 0.0f);
            CHECK(corner.at.x <= Turf::kZoneUnits);
            CHECK(corner.at.y >= -2.0f * Turf::kZoneUnits);
            CHECK(corner.at.y <= -Turf::kZoneUnits);
        }
        if (i > 0) {
            CHECK(patches[i].colour.g == TerritoryMap::kZoneEdge.g);
            CHECK(patches[i].colour.g < patches[0].colour.g);
            CHECK(patches[i].colour.a > patches[0].colour.a);
        }
    }
    CHECK(area == doctest::Approx(Turf::kZoneUnits * Turf::kZoneUnits).epsilon(0.001));
}

TEST_CASE("territory map: the edge never eats the zone, and an empty square isn't drawn")
{
    const std::array<TerritoryMap::Zone, 2> zones{ { { Turf::SquareOf({ 1, 1 }) }, { {} } } };
    const auto                              wide = TerritoryMap::Zones(zones, 1.0e9f, 0);
    REQUIRE(wide.size() == 5);
    CHECK(Width(wide[0]) == Turf::kZoneUnits / 2.0f);
    CHECK(TerritoryMap::Zones(zones, 0.0f, 0).size() == 1);
    CHECK(TerritoryMap::Zones(zones, NAN, 0).size() == 1);
    CHECK(TerritoryMap::Zones({}, 500.0f, 0).empty());
}

TEST_CASE("territory map: an attacked zone's green blinks about once a second, its edge and the other zones stay")
{
    CHECK(TerritoryMap::Blink(0) == doctest::Approx(0.5f));
    CHECK(TerritoryMap::Blink(256) == doctest::Approx(1.0f));
    CHECK(TerritoryMap::Blink(768) == doctest::Approx(0.0f));
    CHECK(TerritoryMap::Blink(1024 + 256) == doctest::Approx(1.0f));

    const std::array<TerritoryMap::Zone, 2> zones{ { { Turf::SquareOf({ 0, 0 }), true }, { Turf::SquareOf({ 1, 0 }), false } } };
    const auto                              dark = TerritoryMap::Zones(zones, 500.0f, 768);
    const auto                              bright = TerritoryMap::Zones(zones, 500.0f, 256);
    REQUIRE(dark.size() == 10);
    CHECK(dark[0].colour.a == 0);
    CHECK(bright[0].colour.a == TerritoryMap::kZone.a);
    CHECK(dark[1].colour.a == TerritoryMap::kZoneEdge.a);
    CHECK(dark[5].colour.a == TerritoryMap::kZone.a);
}

TEST_CASE("territory map: the flat view shows as much of sea level as Skyrim's camera did from its height")
{
    CHECK(TerritoryMap::FlatHalf(0.7f, 80000.0f) == doctest::Approx(56000.0f));
    CHECK(TerritoryMap::FlatHalf(-0.7f, 80000.0f) == doctest::Approx(56000.0f));
    CHECK(TerritoryMap::FlatHalf(0.7f, 160000.0f) == doctest::Approx(2.0f * TerritoryMap::FlatHalf(0.7f, 80000.0f)));
    // Never nothing, which a projection can't take.
    CHECK(TerritoryMap::FlatHalf(0.7f, -5.0f) > 0.0f);
    CHECK(TerritoryMap::FlatHalf(NAN, 80000.0f) > 0.0f);
}
