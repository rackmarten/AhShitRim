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

TEST_CASE("territory map: a zone is one patch of the radar's green over its square but a hair, and an empty square isn't drawn")
{
    const std::array<Turf::Square, 2> zones{ { Turf::SquareOf({ 0, -2 }), {} } };
    const auto                              patches = TerritoryMap::Zones(zones, 0.0);
    REQUIRE(patches.size() == 1);
    CHECK(patches[0].colour.g == Radar::kGroveTurf.g);
    CHECK(patches[0].colour.a == Radar::kGroveTurf.a);
    CHECK(Width(patches[0]) == doctest::Approx(Turf::kZoneUnits - 2.0f * TerritoryMap::kInset));
    CHECK(Width(patches[0]) > 0.98f * Turf::kZoneUnits);
    CHECK(Height(patches[0]) == doctest::Approx(Width(patches[0])));
    CHECK(TerritoryMap::Zones({}, 0.0).empty());
}

TEST_CASE("territory map: an attacked zone blinks green and red as on the radar, the others stay green")
{
    std::array<Turf::Square, 2> zones{ { Turf::SquareOf({ 0, 0 }), Turf::SquareOf({ 1, 0 }) } };
    zones[0].attacked = true;
    for (const double seconds : { 0.1, 0.6, 1.1, 1.6 }) {
        const auto patches = TerritoryMap::Zones(zones, seconds);
        const auto expected = Radar::BlinkOn(seconds) ? Radar::kGroveTurf : Radar::kAttackedTurf;
        REQUIRE(patches.size() == 2);
        CHECK(patches[0].colour.r == expected.r);
        CHECK(patches[0].colour.g == expected.g);
        CHECK(patches[1].colour.g == Radar::kGroveTurf.g);
    }
    CHECK(TerritoryMap::Zones(zones, 0.1)[0].colour.r != TerritoryMap::Zones(zones, 0.6)[0].colour.r);
}

TEST_CASE("territory map: every gang has a colour of its own, apart from the attack's red, the sea and each other")
{
    const auto apart = [](TerritoryMap::Colour a, TerritoryMap::Colour b) { return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b); };
    for (std::size_t i = 0; i < Turf::kGangNames.size(); i++) {
        const auto colour = TerritoryMap::ColourOf(static_cast<Turf::Gang>(i));
        CHECK(colour.a > 60);
        CHECK(colour.a < 200);  // the map shows through
        CHECK(apart(colour, Radar::kAttackedTurf) > 100);
        CHECK(apart(colour, Radar::kSea) > 100);
        for (std::size_t j = 0; j < i; j++) {
            CAPTURE(i);
            CAPTURE(j);
            CHECK(apart(colour, TerritoryMap::ColourOf(static_cast<Turf::Gang>(j))) > 90);
        }
    }
    auto square = Turf::SquareOf({ 0, 0 });
    square.gang = Turf::Gang::Undead;
    CHECK(TerritoryMap::Zones(std::array{ square }, 0.0)[0].colour.r == 255);
}

TEST_CASE("territory map: the cursor's place in the world, and nothing while the camera has no view")
{
    // 0,0 in the middle of a 1920 x 1080 screen, a zone 100 pixels a side, north up.
    const Radar::Vec2 origin{ 960.0f, 540.0f }, corner{ 1060.0f, 440.0f };
    const auto        at = TerritoryMap::WorldUnder({ 1010.0f, 590.0f }, origin, corner, Turf::kZoneUnits);
    REQUIRE(at.has_value());
    CHECK(at->x == doctest::Approx(Turf::kZoneUnits / 2.0f));
    CHECK(at->y == doctest::Approx(-Turf::kZoneUnits / 2.0f));
    CHECK_FALSE(TerritoryMap::WorldUnder({ 0.0f, 0.0f }, origin, origin, Turf::kZoneUnits).has_value());
}

TEST_CASE("territory map: the line round the square stays inside it, thin or tiny")
{
    for (const auto& box : { HudLayout::Rect{ 10.0f, 20.0f, 110.0f, 120.0f }, HudLayout::Rect{ 10.0f, 20.0f, 12.0f, 22.0f } }) {
        for (const auto& line : TerritoryMap::Outline(box, 3.0f)) {
            CHECK(line.x0 >= box.x0);
            CHECK(line.y0 >= box.y0);
            CHECK(line.x1 <= box.x1);
            CHECK(line.y1 <= box.y1);
            CHECK(line.x1 >= line.x0);
            CHECK(line.y1 >= line.y0);
        }
    }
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
