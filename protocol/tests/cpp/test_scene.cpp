#include <doctest/doctest.h>

#include "../../cpp/camera.h"
#include "../../cpp/scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using namespace AhShitRim;

TEST_CASE("CJ moves the player unless Skyrim takes it: a scene, a seat or a bed")
{
    using Scene::Classify;
    using Scene::Control;
    CHECK(Classify({}) == Control::Cj);
    CHECK(Classify({ 1, true, false }) == Control::Seated);  // sitting down
    CHECK(Classify({ 3, true, false }) == Control::Seated);  // seated, a carriage too
    CHECK(Classify({ 4, true, false }) == Control::Seated);  // standing up
    CHECK(Classify({ 3, false, true }) == Control::Seated);  // a seat beats a scene: CJ sits
    CHECK(Classify({ 7, true, false }) == Control::Scripted);  // in bed
    CHECK(Classify({ 0, false, false }) == Control::Scripted);  // DisablePlayerControls
    CHECK(Classify({ 0, true, true }) == Control::Scripted);    // SetPlayerAIDriven: a package walks the player
}

namespace
{
    // Runs the watch for a_seconds at 60 fps; the steps it gave, in order.
    std::vector<Scene::CraftingWatch::Step> Run(Scene::CraftingWatch& a_watch, float a_seconds, std::uint8_t a_sit, bool a_station, bool a_menu)
    {
        std::vector<Scene::CraftingWatch::Step> steps;
        for (int i = 0; i < static_cast<int>(a_seconds * 60.0f + 0.5f); i++) {
            if (const auto step = a_watch.Tick(1.0f / 60.0f, a_sit, a_station, a_menu); step != Scene::CraftingWatch::Step::None) {
                steps.push_back(step);
            }
        }
        return steps;
    }
}

TEST_CASE("a crafting station with its menu, or a chair, is left alone however long the player sits")
{
    using Watch = Scene::CraftingWatch;
    Watch watch;
    CHECK(Run(watch, 0.4f, 1, true, false).empty());   // getting on
    CHECK(Run(watch, 0.6f, 3, true, false).empty());   // sat down, the menu on its way
    CHECK(Run(watch, 120.0f, 3, true, true).empty());  // crafting
    CHECK(Run(watch, 0.8f, 4, true, false).empty());   // its exit: standing up
    CHECK(Run(watch, 1.0f, 0, false, false).empty());  // off it
    CHECK(Run(watch, 600.0f, 3, false, false).empty());  // a chair or a bench: the movement keys stand it up
    CHECK(Run(watch, 600.0f, 7, true, false).empty());   // a bed's states aren't a station's
}

TEST_CASE("seated at a crafting station with no menu, the player is made to get up, then forced out, a few times at most")
{
    using Watch = Scene::CraftingWatch;
    using Step = Watch::Step;
    Watch watch;
    // The menu opened, then went without its exit: the player still sits there.
    CHECK(Run(watch, 5.0f, 3, true, true).empty());
    CHECK(Run(watch, Watch::kSeated - 0.1f, 3, true, false).empty());
    CHECK(Run(watch, 0.2f, 3, true, false) == std::vector{ Step::GetUp });
    CHECK(watch.Tries() == 1);
    CHECK(Run(watch, Watch::kRetry - 0.1f, 3, true, false).empty());
    CHECK(Run(watch, 0.2f, 3, true, false) == std::vector{ Step::Force });
    CHECK(Run(watch, 60.0f, 3, true, false) == std::vector{ Step::Force });  // kTries in all, then left alone
    CHECK(watch.Tries() == Watch::kTries);
    // Off it, then stuck again: it starts over.
    CHECK(Run(watch, 0.1f, 0, false, false).empty());
    CHECK(watch.Tries() == 0);
    CHECK(Run(watch, Watch::kSeated + 0.1f, 3, true, false) == std::vector{ Step::GetUp });
}

TEST_CASE("a station the player never sits down at lets it go after kGettingOn, a walk to it first doesn't count as sitting")
{
    using Watch = Scene::CraftingWatch;
    using Step = Watch::Step;
    Watch watch;
    // A walk round the table and the get-on animation, then the menu: nothing.
    CHECK(Run(watch, 2.5f, 1, true, false).empty());
    CHECK(Run(watch, 0.9f, 3, true, false).empty());
    CHECK(Run(watch, 1.0f, 3, true, true).empty());
    // Stuck getting on.
    Watch stuck;
    CHECK(Run(stuck, Watch::kGettingOn - 0.1f, 2, true, false).empty());
    CHECK(Run(stuck, 0.2f, 2, true, false) == std::vector{ Step::GetUp });
    // A long walk and a slow get-on, then sat: only the sitting counts against kSeated.
    Watch slow;
    CHECK(Run(slow, Watch::kGettingOn - 0.5f, 1, true, false).empty());
    CHECK(Run(slow, Watch::kSeated - 0.5f, 3, true, false).empty());
}

TEST_CASE("the scene goes into the input, and facing whoever talks only outside one")
{
    Protocol::InputState input{};
    const float          offset[3] = { 10.0f, -20.0f, 30.0f };
    Scene::Follow(input, Scene::Control::Cj, offset, 1.0f);
    CHECK(input.flags == 0);

    Scene::Follow(input, Scene::Control::Seated, offset, 1.5f);
    CHECK((input.flags & Protocol::kInputScripted) != 0);
    CHECK((input.flags & Protocol::kInputSeated) != 0);
    CHECK(input.sceneOffset[1] == doctest::Approx(-20.0f));
    CHECK(input.sceneHeading == doctest::Approx(1.5f));
    Scene::Face(input, 0.0f, 0.0f, 100.0f, 0.0f);
    CHECK((input.flags & Protocol::kInputFace) == 0);
    CHECK(input.sceneHeading == doctest::Approx(1.5f));

    Protocol::InputState talk{};
    Scene::Face(talk, 0.0f, 0.0f, 100.0f, 0.0f);  // the speaker due east
    CHECK((talk.flags & Protocol::kInputFace) != 0);
    CHECK(talk.sceneHeading == doctest::Approx(Pose::kPi / 2.0f));
    Protocol::InputState same{};
    Scene::Face(same, 5.0f, 5.0f, 5.2f, 5.0f);  // standing on the spot: no heading to take
    CHECK(same.flags == 0);
}

TEST_CASE("a shout is let out when Skyrim's voice cooldown starts")
{
    CHECK(Scene::ShoutReleased(0.0f, 5.0f));
    CHECK_FALSE(Scene::ShoutReleased(4.9f, 5.0f));  // cooling down
    CHECK_FALSE(Scene::ShoutReleased(0.1f, 0.0f));  // cooled down
    CHECK_FALSE(Scene::ShoutReleased(0.0f, 0.0f));
}

TEST_CASE("a shout that carries the player is a dash until it slows down, and only right after a shout")
{
    constexpr float dt = 1.0f / 60.0f;
    const float     fast = 20.0f / Pose::kMetersPerUnit * dt;  // 20 m/s, Whirlwind Sprint's pace
    const float     slow = 0.5f / Pose::kMetersPerUnit * dt;

    Scene::Dash idle;
    CHECK_FALSE(idle.Update(fast, dt, true, false));  // fast with no shout about: not a dash

    Scene::Dash dash;
    CHECK_FALSE(dash.Update(0.0f, dt, true, true));  // charging, not moving
    CHECK(dash.Update(fast, dt, true, false));       // the shout's animation carries the player
    for (int i = 0; i < 30; ++i) {
        CHECK(dash.Update(fast, dt, true, false));
    }
    CHECK(dash.Update(slow, dt, true, false));  // a slow frame or two doesn't end it
    int frames = 1;
    while (dash.Update(slow, dt, true, false)) {
        ++frames;
    }
    CHECK(frames * dt >= Scene::kDashEndSeconds - dt);
    CHECK(frames * dt <= Scene::kDashEndSeconds + dt);
    CHECK_FALSE(dash.Update(fast, dt, true, false));  // one dash per shout

    Scene::Dash late;
    late.Update(0.0f, dt, true, true);
    for (float t = 0.0f; t < Scene::kDashWindowSeconds + 0.1f; t += dt) {
        late.Update(0.0f, dt, true, false);
    }
    CHECK_FALSE(late.Update(fast, dt, true, false));  // too long after the shout

    Scene::Dash driving;
    driving.Update(0.0f, dt, false, true);
    CHECK_FALSE(driving.Update(fast, dt, false, false));  // in a vehicle San Andreas moves CJ

    Scene::Dash capped;
    capped.Update(fast, dt, true, true);
    float t = 0.0f;
    while (capped.Update(fast, dt, true, false) && t < 10.0f) {
        t += dt;
    }
    CHECK(t <= Scene::kDashMaxSeconds + dt);
    CHECK(std::strcmp(Scene::NameOf(Scene::Control::Dashing), "dashing") == 0);
}

TEST_CASE("the player stands on Skyrim's floor while a dash may start, never on a ledge above it")
{
    constexpr float dt = 1.0f / 60.0f;
    const float     fast = 20.0f / Pose::kMetersPerUnit * dt;

    Scene::Dash dash;
    CHECK_FALSE(dash.MayStart());  // no shout yet
    dash.Update(0.0f, dt, true, true);
    CHECK(dash.MayStart());  // charging
    dash.Update(0.0f, dt, true, false);
    CHECK(dash.MayStart());  // just let out
    dash.Update(fast, dt, true, false);
    CHECK_FALSE(dash.MayStart());  // dashing: the player moves on its own
    while (dash.Update(0.0f, dt, true, false)) {
    }
    CHECK_FALSE(dash.MayStart());  // over: one dash per shout

    Scene::Dash late;
    late.Update(0.0f, dt, true, true);
    for (float t = 0.0f; t < Scene::kDashWindowSeconds + 0.1f; t += dt) {
        late.Update(0.0f, dt, true, false);
    }
    CHECK_FALSE(late.MayStart());  // the window is over

    CHECK(Scene::DashFloor(466.8f, 479.6f) == doctest::Approx(479.6f));  // Ustengrav: 13 units up onto the floor
    CHECK(Scene::DashFloor(100.0f, 98.0f) == doctest::Approx(100.0f));   // a floor below his feet: his feet
    CHECK(Scene::DashFloor(100.0f, 100.0f + Scene::kDashLift + 1.0f) == doctest::Approx(100.0f));  // a ledge above his feet
}

TEST_CASE("CJ turns to whoever talks the short way round, a step at a time")
{
    CHECK(Scene::TurnToward(0.0f, 1.0f, 0.25f) == doctest::Approx(0.25f));
    CHECK(Scene::TurnToward(0.0f, -1.0f, 0.25f) == doctest::Approx(-0.25f));
    CHECK(Scene::TurnToward(0.9f, 1.0f, 0.25f) == doctest::Approx(1.0f));
    // Across the back, from 170 degrees to -170, turning on through 180.
    const float from = Pose::kPi * 170.0f / 180.0f;
    const float h = Scene::TurnToward(from, -from, 0.1f);
    CHECK(std::abs(h) > from);
    CHECK(h <= Pose::kPi);
    const float to = Scene::TurnToward(Scene::TurnToward(Scene::TurnToward(from, -from, 0.2f), -from, 0.2f), -from, 0.2f);
    CHECK(to == doctest::Approx(-from));
}

TEST_CASE("CJ walks, runs and sits by what the player he follows does")
{
    using Scene::Motion;
    Scene::MotionTracker tracker;
    const float dt = 1.0f / 30.0f;
    Pose::Vec3  at;
    CHECK(tracker.Update(false, at, dt) == Motion::Idle);
    CHECK(tracker.Update(true, at, dt) == Motion::Seated);

    // Walking at 1.5 m/s: a walk once the speed settles, kept through uneven frames.
    Motion m = Motion::Idle;
    for (int i = 0; i < 30; ++i) {
        at.y += 1.5f * dt * (i % 2 ? 0.0f : 2.0f);  // Skyrim's frames land unevenly on San Andreas's
        m = tracker.Update(false, at, dt);
    }
    CHECK(m == Motion::Walk);

    // Running at 5 m/s.
    for (int i = 0; i < 30; ++i) {
        at.y += 5.0f * dt;
        m = tracker.Update(false, at, dt);
    }
    CHECK(m == Motion::Run);
    // Slowing to 3 m/s stays a run (inside the margin).
    for (int i = 0; i < 30; ++i) {
        at.y += 3.0f * dt;
        m = tracker.Update(false, at, dt);
    }
    CHECK(m == Motion::Run);

    // Stopping.
    for (int i = 0; i < 30; ++i) {
        m = tracker.Update(false, at, dt);
    }
    CHECK(m == Motion::Idle);

    // A load door or a re-anchor jumps the player far: no run out of it.
    at.x += 500.0f;
    CHECK(tracker.Update(false, at, dt) == Motion::Idle);
    CHECK(tracker.Speed() < Scene::MotionTracker::kIdleBelow);
}

TEST_CASE("a furniture marker lands where the furniture's 3D puts it")
{
    // A carriage turned 90 degrees (model +Y to world +X), scale 2, its seat 50 forward and 40 up.
    const float rotate[3][3] = { { 0.0f, 1.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    const auto  at = Scene::MarkerInWorld(rotate, { 1000.0f, 2000.0f, 300.0f }, 2.0f, { 0.0f, 50.0f, 40.0f });
    CHECK(at.x == doctest::Approx(1100.0f));
    CHECK(at.y == doctest::Approx(2000.0f));
    CHECK(at.z == doctest::Approx(380.0f));
}

TEST_CASE("seated, CJ moves so his pelvis is on the seat, and a bad read changes nothing")
{
    Scene::SeatMatch seat;
    const Pose::Vec3 chair{ 10.0f, 20.0f, 0.45f };  // the seat's surface
    seat.Update(false, 0.4f, 0.0f, -0.3f, 1.0f / 30.0f);
    CHECK_FALSE(seat.Have());
    CHECK(seat.Place(chair, 1.0f).z == doctest::Approx(1.45f));  // until then, standing on it
    seat.Update(true, -0.45f, 0.1f, -0.5f, 1.0f / 30.0f);  // the first read is taken as it is
    CHECK(seat.X() == doctest::Approx(-0.45f));
    CHECK(seat.Y() == doctest::Approx(0.1f));
    CHECK(seat.Z() == doctest::Approx(-0.5f));
    // Moved forward by his pelvis's offset, and down so it is on the seat, not his soles.
    const auto at = seat.Place(chair, 1.0f);
    CHECK(at.x == doctest::Approx(10.45f));
    CHECK(at.y == doctest::Approx(19.9f));
    CHECK(at.z + seat.Z() == doctest::Approx(chair.z + Scene::SeatMatch::kPelvisOverSeat));
    seat.Update(true, 5.0f, 0.0f, 0.0f, 1.0f / 30.0f);  // further than a pelvis can be
    CHECK(seat.X() == doctest::Approx(-0.45f));
    for (int i = 0; i < 60; ++i) {  // the idle sways: it settles in between
        seat.Update(true, i % 2 ? -0.40f : -0.50f, 0.1f, -0.5f, 1.0f / 30.0f);
    }
    CHECK(seat.X() == doctest::Approx(-0.45f).epsilon(0.05));
    seat.Reset();
    CHECK(seat.X() == 0.0f);
}

TEST_CASE("in a dialogue Skyrim's turn to the speaker stays out of the camera")
{
    // Skyrim's camera node: its own axes (L) on the player's heading and pitch; in a dialogue it also
    // turns 0.6 rad to the speaker.
    Camera::Matrix axes, plain, built, turned, held, posed, expected;
    Camera::Basis(0.0f, 0.0f, 0.3f, axes);
    Camera::Basis(1.0f, 0.2f, 0.0f, plain);
    Camera::Multiply(plain, axes, built);
    Camera::OffsetOf(built, 1.0f, 0.2f, held);  // before the menu
    Camera::Basis(1.6f, 0.2f, 0.0f, plain);
    Camera::Multiply(plain, axes, turned);      // in it, still built for heading 1.0
    Camera::Retarget(turned, 1.0f, 0.2f, 2.0f, -0.1f, 0.0f, posed);
    Camera::Apply(held, 2.0f, -0.1f, 0.0f, expected);
    float retargeted = 0.0f;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            retargeted = (std::max)(retargeted, std::abs(posed[r][c] - expected[r][c]));
        }
    }
    CHECK(retargeted > 0.1f);  // retargeting each frame would carry the turn over
    Camera::Basis(2.0f, -0.1f, 0.0f, plain);
    Camera::Multiply(plain, axes, posed);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            CHECK(expected[r][c] == doctest::Approx(posed[r][c]));
        }
    }
}
TEST_CASE("Skyrim's camera shake stays out of the camera, its own axes stay in")
{
    // Skyrim's camera node: its own axes (a quarter turn about the view, as a signed permutation)
    // on the player's heading and pitch, shaken by a hit.
    const Camera::Matrix axes = { { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, { -1.0f, 0.0f, 0.0f } };
    Camera::Matrix shake, shaken, plain, built, offset, kept, posed, expected;
    Camera::Basis(0.08f, -0.12f, 0.15f, shake);
    Camera::Multiply(axes, shake, shaken);
    Camera::Basis(1.0f, 0.2f, 0.0f, plain);
    Camera::Multiply(plain, shaken, built);
    Camera::OffsetOf(built, 1.0f, 0.2f, offset);
    REQUIRE(Camera::AxesOf(offset, 0.5f, kept));
    Camera::Apply(kept, 2.0f, -0.1f, 0.3f, posed);
    Camera::Basis(2.0f, -0.1f, 0.3f, plain);
    Camera::Multiply(plain, axes, expected);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            CHECK(kept[r][c] == axes[r][c]);
            CHECK(posed[r][c] == doctest::Approx(expected[r][c]).epsilon(1e-5));
        }
    }

    // A turn bigger than a shake (a camera mod following a ragdoll's head) isn't taken for the axes.
    Camera::Basis(0.7f, 0.0f, 0.0f, shake);
    Camera::Multiply(axes, shake, offset);
    CHECK_FALSE(Camera::AxesOf(offset, 0.5f, kept));
    CHECK(kept[0][2] == 1.0f);  // left as it was
}

TEST_CASE("a view's forward and up give back its heading, pitch and roll, straight down too")
{
    constexpr float kHalfPi = 1.5707963f;
    const float views[][3] = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.2f, 0.0f }, { 2.5f, -0.4f, 0.3f }, { 4.0f, 1.2f, -0.5f },
        { 0.7f, kHalfPi, 0.0f }, { 0.0f, kHalfPi, 0.4f }, { 3.0f, kHalfPi - 1e-4f, -0.4f } };  // the death camera, swinging
    for (const auto& v : views) {
        Camera::Matrix m, back;
        Camera::Basis(v[0], v[1], v[2], m);
        const float forward[3] = { m[0][1], m[1][1], m[2][1] };
        const float up[3] = { m[0][2], m[1][2], m[2][2] };
        const auto angles = Camera::AnglesOf(forward, up);
        Camera::Basis(angles.heading, angles.pitch, angles.roll, back);
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                CHECK(back[r][c] == doctest::Approx(m[r][c]).epsilon(1e-3));
            }
        }
    }
    const float forward[3] = { 0.0f, 1.0f, 0.0f };
    const float none[3] = { 0.0f, 0.0f, 0.0f };
    CHECK(Camera::AnglesOf(forward, none).roll == 0.0f);
}

TEST_CASE("San Andreas's death camera as logged: looking down, its up is the screen's top")
{
    // From a Wasted in game: the camera 2 m over CJ, front nearly straight down, up along world -y.
    const float forward[3] = { 0.058f, -0.003f, -0.998f };
    const float up[3] = { -0.050f, -0.999f, 0.000f };
    const auto  angles = Camera::AnglesOf(forward, up);
    Camera::Matrix m;
    Camera::Basis(angles.heading, angles.pitch, angles.roll, m);
    for (int r = 0; r < 3; ++r) {
        CHECK(m[r][1] == doctest::Approx(forward[r]).epsilon(0.01));
        CHECK(m[r][2] == doctest::Approx(up[r]).epsilon(0.01));
    }
}
