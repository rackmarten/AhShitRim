#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

#include "../../cpp/spawner.h"
#include "../../cpp/wanted.h"

using namespace AhShitRim::Spawner;

TEST_CASE("never in view: behind the camera is hidden, in front isn't")
{
    const Point cj{ 0.0f, 0.0f };
    const float north = 0.0f;
    const Point camera = CameraOf(cj, north);
    CHECK(camera.y == doctest::Approx(-kCameraBack));
    CHECK(InView(camera, north, { 0.0f, 2000.0f }));        // ahead
    CHECK(InView(camera, north, { 300.0f, 0.0f }));         // close by
    CHECK_FALSE(InView(camera, north, { 0.0f, -2000.0f })); // behind
    CHECK_FALSE(InView(camera, north, { 2000.0f, -500.0f }));  // off to the side, a little behind
    float nearest = kSpawnFar, furthest = 0.0f;
    for (int i = 0; i < 24; i++) {
        const Point at = SpawnSpot(cj, north, i);
        const float distance = std::hypot(at.x - cj.x, at.y - cj.y);
        CHECK(distance >= kSpawnNear);
        CHECK(distance <= kSpawnFar);
        CHECK_FALSE(InView(camera, north, at));
        nearest = (std::min)(nearest, distance);
        furthest = (std::max)(furthest, distance);
        for (int j = 0; j < i; j++) {  // 24 different spots before one comes again
            const Point other = SpawnSpot(cj, north, j);
            CHECK(std::hypot(at.x - other.x, at.y - other.y) > 1.0f);
        }
    }
    CHECK(furthest - nearest > 1000.0f);  // near, middling and far
    CHECK(SpawnSpot(cj, north, 24).x == doctest::Approx(SpawnSpot(cj, north, 0).x));
    // 15 to 40 m, in Skyrim units (70 a metre).
    CHECK(kSpawnNear >= 15.0f * 70.0f);
    CHECK(kSpawnFar <= 40.0f * 70.0f);
    // Facing east, behind is west.
    const Point west = SpawnSpot(cj, 1.5707963f, 0);
    CHECK(west.x < -kSpawnNear);
}

TEST_CASE("ours are made from the game's own records, never a runtime form or a unique NPC")
{
    for (const auto& hold : AhShitRim::Wanted::kHolds) {
        CHECK(Spawnable(hold.guard, false));  // every hold's guard record is the game's own
    }
    CHECK(Spawnable(AhShitRim::Wanted::kCaptainImperial, false));
    CHECK(Spawnable(AhShitRim::Wanted::kSoldiersSons, false));
    CHECK(Spawnable(0x00017145, false));         // a soldier picked from the levelled list
    CHECK_FALSE(Spawnable(0xFF000D73, false));   // a base Skyrim made at runtime for a levelled or templated actor
    CHECK_FALSE(Spawnable(0xFF000868, false));   // the base of a Whiterun guard about, which copies used to share
    CHECK_FALSE(Spawnable(0x0001A69F, true));    // a unique NPC (Commander Caius)
    CHECK_FALSE(Spawnable(0, false));
}

TEST_CASE("a levelled list's soldier: anyone up to the player's level, else the lowest")
{
    const std::uint16_t levels[] = { 1, 10, 25, 40 };
    for (unsigned roll = 0; roll < 20; roll++) {
        const int i = PickLeveled(levels, 4, 12, roll);
        CHECK((i == 0 || i == 1));
    }
    CHECK(PickLeveled(levels, 4, 12, 0) != PickLeveled(levels, 4, 12, 1));  // the roll picks among them
    CHECK(PickLeveled(levels, 4, 50, 3) == 3);
    const std::uint16_t high[] = { 30, 20, 40 };
    CHECK(PickLeveled(high, 3, 5, 7) == 1);  // nobody that low: the lowest
    CHECK(PickLeveled(levels, 0, 10, 0) == -1);
    CHECK(PickLeveled(nullptr, 3, 10, 0) == -1);
}

TEST_CASE("a spot far enough off is never seen, whichever way CJ looks; the cone still holds close by")
{
    const Point cj{ 0.0f, 0.0f };
    const float north = 0.0f;
    const Point camera = CameraOf(cj, north);
    // A place 100 m north of CJ, who looks at it: the ring round it is all in his cone...
    const Point place{ 0.0f, 7000.0f };
    int         inCone = 0, seenWithin = 0;
    for (int i = 0; i < 24; i++) {
        const Point at = SpawnSpot(place, north + 3.14159265f, i);  // turned away from CJ: the far side of the place
        inCone += InView(camera, north, at) ? 1 : 0;
        seenWithin += Seen(camera, north, at, 5000.0f) ? 1 : 0;
    }
    CHECK(inCone == 24);
    CHECK(seenWithin == 0);  // ...and none of it seen from 70 m out, where the spots are further than the range
    // Close to the camera the range changes nothing.
    CHECK(Seen(camera, north, { 0.0f, 2000.0f }, 5000.0f));
    CHECK_FALSE(Seen(camera, north, { 0.0f, -2000.0f }, 5000.0f));
    // A ring round a place CJ stands at, spots turned behind him: out of view as the police's are.
    for (int i = 0; i < 24; i++) {
        CHECK_FALSE(InView(camera, north, SpawnSpot(cj, north, i)));
    }
}
