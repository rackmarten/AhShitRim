// The ground of a turf fight (protocol/cpp/walk.h): what can be walked to, where attackers come in, when one is lost, where
// the homies stand and when they move.

#include <algorithm>
#include <cmath>
#include <limits>

#include "../../cpp/walk.h"
#include <doctest/doctest.h>

using namespace AhShitRim::Walk;

namespace
{
    constexpr float kNone = std::numeric_limits<float>::infinity();

    // A flat square of ground, a_side cells each way of a_size metres, from a_corner on, two triangles a cell.
    int AddField(std::vector<Triangle>& a_mesh, Vec3 a_corner, int a_side, float a_size)
    {
        const int   first = static_cast<int>(a_mesh.size());
        const float s = a_size * kMeter;
        const auto  id = [&](int a_x, int a_y, int a_half) { return a_x < 0 || a_y < 0 || a_x >= a_side || a_y >= a_side ? -1 : first + (a_y * a_side + a_x) * 2 + a_half; };
        for (int y = 0; y < a_side; y++) {
            for (int x = 0; x < a_side; x++) {
                const float left = a_corner.x + x * s, down = a_corner.y + y * s, z = a_corner.z;
                Triangle    a, b;  // a: left down, right down, left up; b: right down, right up, left up
                a.corners = { Vec3{ left, down, z }, Vec3{ left + s, down, z }, Vec3{ left, down + s, z } };
                a.next = { id(x, y - 1, 1), id(x, y, 1), id(x - 1, y, 1) };
                b.corners = { Vec3{ left + s, down, z }, Vec3{ left + s, down + s, z }, Vec3{ left, down + s, z } };
                b.next = { id(x + 1, y, 0), id(x, y + 1, 0), id(x, y, 0) };
                a_mesh.push_back(a);
                a_mesh.push_back(b);
            }
        }
        return first;
    }

    std::vector<Spot> Field()
    {
        std::vector<Triangle> mesh;
        AddField(mesh, { -60 * kMeter, -60 * kMeter, 0 }, 40, 3.0f);
        return Reach(mesh, {}, kReach);
    }

    bool Nobody(const Vec3&) { return false; }
}

TEST_CASE("Only ground that can be walked to is reached, however near a cliff's is")
{
    std::vector<Triangle> mesh;
    AddField(mesh, { -30 * kMeter, -30 * kMeter, 0 }, 20, 3.0f);
    const int cliff = AddField(mesh, { 0, 10 * kMeter, 4 * kMeter }, 5, 3.0f);  // 4 m up, over the field, joined to nothing
    auto      spots = Reach(mesh, {}, kReach);
    REQUIRE(!spots.empty());
    CHECK(std::none_of(spots.begin(), spots.end(), [](const Spot& a_s) { return a_s.at.z > kMeter; }));

    // A way up at its far end: reached now, the long way round.
    mesh[static_cast<std::size_t>(cliff)].next[0] = 0;
    mesh[0].next[0] = cliff;
    spots = Reach(mesh, {}, 200 * kMeter);
    CHECK(std::any_of(spots.begin(), spots.end(), [](const Spot& a_s) { return a_s.at.z > kMeter; }));
    for (const auto& s : spots) {
        if (s.at.z > kMeter) {
            CHECK(!Comes(s, {}, 0.0f, 200 * kMeter));  // and too much of a detour to come in on
        }
    }
}

TEST_CASE("A marker beside a loose bit of navmesh starts on the ground that leads somewhere")
{
    std::vector<Triangle> mesh;
    AddField(mesh, { -1 * kMeter, -1 * kMeter, 2 * kMeter }, 1, 2.0f);  // a rock's top, nearest the marker
    AddField(mesh, { -30 * kMeter, -30 * kMeter, 0 }, 20, 3.0f);
    const auto spots = Reach(mesh, { 0, 0, 2 * kMeter }, kReach);
    CHECK(spots.size() > 100);
    CHECK(Reach(mesh, { 0, 0, 100 * kMeter }, kReach).empty());  // nothing near the marker at all
    CHECK(Reach({}, {}, kReach).empty());
}

TEST_CASE("Nobody stands in the water, and a wide triangle has more spots than its middle")
{
    std::vector<Triangle> mesh;
    AddField(mesh, { -20 * kMeter, -20 * kMeter, 0 }, 2, 20.0f);
    CHECK(Reach(mesh, {}, kReach).size() > mesh.size());
    for (auto& t : mesh) {
        t.dry = false;
    }
    CHECK(Reach(mesh, {}, kReach).empty());
}

TEST_CASE("A wave comes in out of view, 20 to 50 m to walk from the place, together and not on one another")
{
    const auto        ground = Field();
    std::vector<Vec3> in;
    const auto        seen = [](const Vec3& a_at) { return a_at.y > 0.0f; };  // CJ looks north
    for (int i = 0; i < 5; i++) {
        const auto spot = PickComing(ground, {}, seen, in.empty() ? std::nullopt : std::optional(in.front()), in, 0.37f);
        REQUIRE(spot);
        CHECK(spot->path >= kComeNear);
        CHECK(spot->path <= kComeFar);
        CHECK(spot->at.y <= 0.0f);
        for (const auto& other : in) {
            CHECK(Far(other, spot->at) >= kComeApart);
        }
        if (!in.empty()) {
            CHECK(Far(in.front(), spot->at) <= kComeTogether);
        }
        in.push_back(spot->at);
    }
    CHECK(!PickComing(ground, {}, [](const Vec3&) { return true; }, std::nullopt, {}, 0.5f));
    CHECK(PickComing(ground, {}, Nobody, Vec3{ 5000 * kMeter, 0, 0 }, {}, 1.0f));  // no room beside the first: anywhere round the place
}

TEST_CASE("Ground too high over the place is no way in")
{
    CHECK(Comes({ { 30 * kMeter, 0, 0 }, 32 * kMeter }, {}));
    CHECK(Comes({ { 30 * kMeter, 0, -15 * kMeter }, 36 * kMeter }, {}));  // up the hill a camp is on
    CHECK(!Comes({ { 22 * kMeter, 0, 22 * kMeter }, 33 * kMeter }, {}));
    CHECK(!Comes({ { 22 * kMeter, 0, -22 * kMeter }, 33 * kMeter }, {}));
    CHECK(!Comes({ { 10 * kMeter, 0, 0 }, 10 * kMeter }, {}));
    CHECK(!Comes({ { 15 * kMeter, 0, 0 }, 45 * kMeter }, {}));  // round the back of a cliff
}

TEST_CASE("An attacker who gets nowhere is told to fight again, then brought back")
{
    Stray stray;
    CHECK(stray.Update(0.1f, 40.0f, false, false) == Stray::Do::Nothing);
    int again = 0, back = 0;
    for (int i = 0; i < 101; i++) {
        const auto step = stray.Update(0.1f, 40.0f, false, false);
        again += step == Stray::Do::Again;
        back += step == Stray::Do::Back;
    }
    CHECK(again == 1);
    CHECK(back == 1);

    // One coming nearer, one with a bow on someone he sees, and one at someone's throat are all fine.
    Stray coming, archer, close;
    for (int i = 0; i < 300; i++) {
        CHECK(coming.Update(0.1f, 100.0f - 0.3f * i, false, false) == Stray::Do::Nothing);
        CHECK(archer.Update(0.1f, 30.0f, true, true) == Stray::Do::Nothing);
        CHECK(close.Update(0.1f, 2.0f, true, false) == Stray::Do::Nothing);
    }
    // One who fought and then walks off is lost as well.
    int told = 0;
    for (int i = 0; i < 60; i++) {
        told += close.Update(0.1f, 2.0f + 0.4f * i, true, false) == Stray::Do::Again;
    }
    CHECK(told == 1);
    // Under the ledge a homie stands on: two metres off and no fight.
    Stray under, blind;
    int   moved = 0;
    for (int i = 0; i < 110; i++) {
        moved += under.Update(0.1f, 2.0f, false, false) == Stray::Do::Back;
        moved += blind.Update(0.1f, 9.0f, false, true) == Stray::Do::Back;  // nor an archer who sees nobody
    }
    CHECK(moved == 2);
}

TEST_CASE("Homies spread out, keep near their place and off the foe")
{
    const auto        ground = Field();
    const Vec3        foe{ 0, 15 * kMeter, 0 };
    std::vector<Vec3> at = { { 60, 0, 0 }, { -60, 0, 0 }, { 0, 60, 0 }, { 0, -60, 0 } };
    for (int round = 0; round < 3; round++) {
        for (std::size_t i = 0; i < at.size(); i++) {
            std::vector<Vec3> others = at;
            others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
            const auto to = PickStand(ground, at[i], others, foe, static_cast<std::uint32_t>(round * 4 + i));
            REQUIRE(to);
            CHECK(Far(*to, at[i]) >= kStepLeast);
            CHECK(Far(*to, {}) <= kHold);
            at[i] = *to;
        }
    }
    for (std::size_t i = 0; i < at.size(); i++) {
        CHECK(Far(at[i], foe) >= 6 * kMeter);
        CHECK(Far(at[i], foe) <= 25 * kMeter);
        for (std::size_t j = i + 1; j < at.size(); j++) {
            CHECK(Far(at[i], at[j]) >= 3.5f * kMeter);
        }
    }
    CHECK(PickStand(ground, {}, {}, std::nullopt, 7));
    CHECK(!PickStand({}, {}, {}, foe, 7));
    // Where he sees the foe from, when one of the best spots does: here only those east of the place.
    int looks = 0;
    for (std::uint32_t seed = 0; seed < 20; seed++) {
        const auto to = PickStand(ground, {}, {}, foe, seed, [&](const Vec3& a_from) { return looks++, a_from.x > 0.0f; });
        REQUIRE(to);
        CHECK(to->x > 0.0f);
    }
    looks = 0;
    CHECK(PickStand(ground, {}, {}, foe, 7, [&](const Vec3&) { return looks++, false; }));  // nowhere: he moves all the same
    CHECK(looks == static_cast<int>(kLooks));
    // One who hangs back, further off than they fight: once the wave drags on they go after him.
    const Vec3 back{ 0, 45 * kMeter, 0 };
    const auto after = [&](float a_seconds) {
        Vec3 homie{};
        for (std::uint32_t i = 0; i < 8; i++) {
            homie = PickStand(ground, homie, {}, back, i, {}, Press(a_seconds)).value_or(homie);
        }
        return homie;
    };
    CHECK(Far(after(kPressAfter), {}) <= kHold);
    CHECK(Far(after(kPressFull), back) <= 16 * kMeter);
    CHECK(Far(after(kPressFull), back) >= 3 * kMeter);
}

TEST_CASE("Standing about, the homies have room round their place")
{
    const auto posts = Posts(Field(), 4);
    REQUIRE(posts.size() == 4);
    for (std::size_t i = 0; i < posts.size(); i++) {
        CHECK(Far(posts[i], {}) <= kPostWithin);
        for (std::size_t j = i + 1; j < posts.size(); j++) {
            CHECK(Far(posts[i], posts[j]) >= kPostApart[0]);
        }
    }
    CHECK(Posts({}, 4).empty());
    // A sliver along a ledge is left for when there's nothing else.
    const Triangle sliver{ { Vec3{ 0, 0, 0 }, Vec3{ 5 * kMeter, 0, 0 }, Vec3{ 2 * kMeter, 0.5f * kMeter, 0 } } };
    CHECK(Room(sliver) < kRoom);
    const std::vector<Spot> ledge = { { { 0, 0, 0 }, 1 * kMeter, false }, { { 10 * kMeter, 0, 0 }, 10 * kMeter, true } };
    REQUIRE(Posts(ledge, 1).size() == 1);
    CHECK(Posts(ledge, 1)[0].x == 10 * kMeter);
    CHECK(Posts(ledge, 2).size() == 2);
    const std::vector<Spot> cramped = { { { 0, 0, 0 }, 0 }, { { 2 * kMeter, 0, 0 }, 2 * kMeter }, { { 1 * kMeter, 0, 0 }, 1 * kMeter } };
    CHECK(Posts(cramped, 3).size() == 2);  // closer together, but not on one another
}

TEST_CASE("A route goes over the ground, round what isn't there, and straight where it can")
{
    std::vector<Triangle> mesh;
    AddField(mesh, { -30 * kMeter, -30 * kMeter, 0 }, 20, 3.0f);
    const Vec3 from{ -20 * kMeter, 1 * kMeter, 0 }, to{ 20 * kMeter, 1 * kMeter, 0 };
    CHECK(Route(mesh, from, to, 100 * kMeter).size() == 1);  // nothing in the way
    CHECK(Route(mesh, from, to, 30 * kMeter).empty());       // too far
    CHECK(Route(mesh, from, { 500 * kMeter, 0, 0 }, 1000 * kMeter).empty());

    // A wall across the middle with a way round its north end.
    for (auto& t : mesh) {
        for (auto& next : t.next) {
            if (next >= 0) {
                const auto a = Middle(t), b = Middle(mesh[static_cast<std::size_t>(next)]);
                const bool wall = [&](const Vec3& a_m) { return a_m.x > 0 && a_m.x < 3 * kMeter && a_m.y < 15 * kMeter; }(b);
                next = wall ? -1 : next;
                (void)a;
            }
        }
    }
    auto route = Route(mesh, from, to, 200 * kMeter);
    REQUIRE(route.size() >= 2);
    CHECK(route.size() <= 8);  // straightened, not a point for each of the thirty triangles on the way
    CHECK(route.back().x == to.x);
    float north = 0.0f, length = 0.0f;
    Vec3  at = from;
    for (const auto& p : route) {
        north = (std::max)(north, p.y);
        length += Far(at, p);
        at = p;
    }
    CHECK(north >= 15 * kMeter);
    CHECK(length < 65 * kMeter);

    // Walked in steps he ends where he was going, never over the wall.
    at = from;
    for (int i = 0; i < 2000 && !route.empty(); i++) {
        at = Along(route, at, 0.1f * kMeter);
        CHECK(!(at.x > 0.1f * kMeter && at.x < 2.9f * kMeter && at.y < 14.9f * kMeter));
    }
    CHECK(route.empty());
    CHECK(Far(at, to) < 1.0f);
}

TEST_CASE("The ground under someone: its height, and the right storey")
{
    const Triangle slope{ { Vec3{ 0, 0, 0 }, Vec3{ 10 * kMeter, 0, 5 * kMeter }, Vec3{ 0, 10 * kMeter, 0 } } };
    CHECK(HeightOn(slope, 5 * kMeter, 0) == doctest::Approx(2.5f * kMeter));
    std::vector<Triangle> mesh;
    AddField(mesh, { -5 * kMeter, -5 * kMeter, 0 }, 1, 10.0f);
    const int up = AddField(mesh, { -5 * kMeter, -5 * kMeter, 5 * kMeter }, 1, 10.0f);
    CHECK(TriangleAt(mesh, { 0, 0, 10 }) < up);
    CHECK(TriangleAt(mesh, { 0, 0, 5 * kMeter - 10 }) >= up);
    CHECK(TriangleAt(mesh, { 7 * kMeter, 0, 0 }) >= 0);   // pushed 2 m off its edge
    CHECK(TriangleAt(mesh, { 20 * kMeter, 0, 0 }) == -1);
    const Triangle point{ { Vec3{ 0, 0, 0 }, Vec3{ 0, 0, 0 }, Vec3{ 0, 0, 0 } } };
    CHECK(Beside(point, { 9 * kMeter, 0, 0 }) == doctest::Approx(9 * kMeter));  // no triangle at all: nobody is over it
    CHECK(TriangleAt({ point }, { 9 * kMeter, 0, 0 }) == -1);
    CHECK(Route(mesh, { 0, 0, 0 }, { 1 * kMeter, 0, 5 * kMeter }, 100 * kMeter).empty());  // no stairs
}

TEST_CASE("A homie moves between bursts, stops when there or when someone is on him")
{
    using Do = Footwork::Do;
    Footwork   feet;
    const auto step = [&](float a_foe, bool a_sees, bool a_there, float a_roll) { return feet.Update(0.1f, true, a_foe, a_sees, a_there, a_roll); };
    const auto until = [&](float a_foe) {
        float waited = 0.0f;
        while (step(a_foe, !std::isinf(a_foe), false, 0.5f) != Do::Go && waited < 30.0f) {
            waited += 0.1f;
        }
        return waited;
    };
    CHECK(until(kNone) < 1.5f);  // the attack starts: his first move within a second or so
    feet.Went();
    CHECK(step(20.0f, true, false, 0.5f) == Do::Nothing);
    CHECK(step(20.0f, true, true, 0.5f) == Do::Stop);
    CHECK(!feet.walking);

    const float shooting = until(20.0f);  // five seconds of shooting, then on
    CHECK(shooting > 4.0f);
    CHECK(shooting < 6.0f);
    feet.Went();
    CHECK(step(3.0f, true, false, 0.0f) == Do::Stop);  // someone is on him
    CHECK(until(3.0f) >= 29.0f);                       // fought where he stands
    CHECK(step(3.0f, false, false, 0.5f) == Do::Go);   // but one under a ledge he can't see over: round to where he can
    feet.Went();
    float walked = 0.0f;
    while (step(20.0f, true, false, 0.5f) != Do::Stop && walked < 60.0f) {
        walked += 0.1f;
    }
    CHECK(walked == doctest::Approx(Footwork::kWalkMost).epsilon(0.05));  // held back by something
}

TEST_CASE("a stroll is short, stays round where he was put and clear of the others")
{
    std::vector<Triangle> mesh;
    AddField(mesh, { 0, 0, 0 }, 14, 3.0f);
    const Vec3        home{ 20 * kMeter, 20 * kMeter, 0 };
    const auto        ground = Reach(mesh, home, kReach);
    const Vec3        other{ 23 * kMeter, 20 * kMeter, 0 };
    Vec3              self = home;
    std::vector<Vec3> been;
    for (std::uint32_t seed = 1; seed < 200; seed++) {
        const auto to = PickStroll(ground, home, self, { other }, seed * 2654435761u);
        REQUIRE(to);
        CHECK(Flat(*to, home) <= kStrollFar + 1.0f);
        CHECK(Flat(*to, self) >= kStrollLeast - 1.0f);
        CHECK(Flat(*to, other) >= kStrollApart - 1.0f);
        self = *to;
        been.push_back(*to);
    }
    CHECK(std::any_of(been.begin(), been.end(), [&](const Vec3& a_at) { return Flat(a_at, been.front()) > 5 * kMeter; }));
}

TEST_CASE("no stroll up a ledge or with no ground, and only one in four at once")
{
    std::vector<Triangle> mesh;
    AddField(mesh, { 0, 0, 3 * kMeter }, 7, 3.0f);
    const auto ground = Reach(mesh, { 10 * kMeter, 10 * kMeter, 3 * kMeter }, kReach);
    REQUIRE_FALSE(ground.empty());
    CHECK_FALSE(PickStroll(ground, { 10 * kMeter, 10 * kMeter, 0 }, { 10 * kMeter, 10 * kMeter, 0 }, {}, 5));
    CHECK_FALSE(PickStroll({}, { 0, 0, 0 }, { 0, 0, 0 }, {}, 5));
    CHECK(Strollers(0) == 0);
    CHECK(Strollers(1) == 1);
    CHECK(Strollers(4) == 1);
    CHECK(Strollers(7) == 2);
    CHECK(StrollWait(0.0f) == kStrollWaitLeast);
    CHECK(StrollWait(1.0f) == kStrollWaitMost);
}
