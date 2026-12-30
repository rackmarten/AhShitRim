// The ground of a turf fight, the game-free half: which of Skyrim's navmesh can be walked to from the place under attack
// (Reach), the way from one spot of it to another (Route, Along), where its old owners come in on it (PickComing), where the
// place's homies stand on it and when they move (Posts, PickStand, Footwork), and when an attacker has lost his way (Stray). Header-only and free of game types, so the protocol
// tests cover it. Skyrim's half is skse/src/player/Ground.cpp (the navmesh read), Turf.cpp (the attackers) and Homies.cpp
// (the homies). Positions are Skyrim units.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <queue>
#include <utility>
#include <vector>

#include "pose.h"

namespace AhShitRim::Walk
{
    using Vec3 = Pose::Vec3;

    inline constexpr float kMeter = Pose::kUnitsPerMeter;

    inline float Flat(const Vec3& a_a, const Vec3& a_b) { return std::hypot(a_a.x - a_b.x, a_a.y - a_b.y); }
    inline float Far(const Vec3& a_a, const Vec3& a_b) { return std::hypot(a_a.x - a_b.x, a_a.y - a_b.y, a_a.z - a_b.z); }
    inline Vec3  Between(const Vec3& a_a, const Vec3& a_b, float a_share)
    {
        return { a_a.x + (a_b.x - a_a.x) * a_share, a_a.y + (a_b.y - a_a.y) * a_share, a_a.z + (a_b.z - a_a.z) * a_share };
    }

    // ---- The ground ----

    // A navmesh triangle: its corners and the triangles its edges lead to (-1 for none).
    struct Triangle
    {
        std::array<Vec3, 3> corners{};
        std::array<int, 3>  next{ -1, -1, -1 };
        bool                dry = true;  // nobody comes in or stands in the water, though they may wade through
    };

    inline Vec3 Middle(const Triangle& a_t)
    {
        return { (a_t.corners[0].x + a_t.corners[1].x + a_t.corners[2].x) / 3.0f, (a_t.corners[0].y + a_t.corners[1].y + a_t.corners[2].y) / 3.0f,
            (a_t.corners[0].z + a_t.corners[1].z + a_t.corners[2].z) / 3.0f };
    }

    // The biggest circle that fits in it: a sliver along a ledge has next to none.
    inline float Room(const Triangle& a_t)
    {
        const float a = Far(a_t.corners[0], a_t.corners[1]), b = Far(a_t.corners[1], a_t.corners[2]), c = Far(a_t.corners[2], a_t.corners[0]);
        const float half = (a + b + c) * 0.5f;
        return half > 0.0f ? std::sqrt((std::max)(0.0f, (half - a) * (half - b) * (half - c) / half)) : 0.0f;
    }

    // A spot to stand on, and how far the walk there is from the middle of the ground.
    struct Spot
    {
        Vec3  at;
        float path = 0.0f;
        bool  roomy = true;  // not on a sliver, which one slides off
    };

    inline constexpr float kRoom = 0.6f * kMeter;  // a triangle with a circle this wide each way in it is roomy

    inline constexpr float kStartWithin = 12.0f * kMeter;  // the walk starts on the navmesh this near the place's marker
    inline constexpr float kSpotEvery = 3.0f * kMeter;     // a wider triangle has more spots than its middle, this far apart or so

    // Every spot that can be walked to from a_centre in a_most units. A marker may stand by a few loose bits of navmesh (a
    // rock's top, a ledge): the walk starts on the piece near it that leads to the most ground.
    inline std::vector<Spot> Reach(const std::vector<Triangle>& a_mesh, const Vec3& a_centre, float a_most)
    {
        std::vector<std::pair<float, int>> starts;
        for (std::size_t i = 0; i < a_mesh.size(); i++) {
            float off = Far(Middle(a_mesh[i]), a_centre);
            for (const auto& corner : a_mesh[i].corners) {
                off = (std::min)(off, Far(corner, a_centre));
            }
            if (off <= kStartWithin) {
                starts.emplace_back(off, static_cast<int>(i));
            }
        }
        std::sort(starts.begin(), starts.end());

        constexpr float    kNever = std::numeric_limits<float>::infinity();
        std::vector<bool>  tried(a_mesh.size(), false);
        std::vector<float> best;
        std::size_t        most = 0;
        for (const auto& [off, start] : starts) {
            if (tried[static_cast<std::size_t>(start)]) {
                continue;
            }
            std::vector<float> path(a_mesh.size(), kNever);
            using Step = std::pair<float, int>;
            std::priority_queue<Step, std::vector<Step>, std::greater<>> open;
            path[static_cast<std::size_t>(start)] = 0.0f;  // from where the ground begins: the marker itself may hang metres off it
            open.emplace(0.0f, start);
            std::size_t reached = 0;
            while (!open.empty()) {
                const auto [so, at] = open.top();
                open.pop();
                if (so > path[static_cast<std::size_t>(at)]) {
                    continue;
                }
                tried[static_cast<std::size_t>(at)] = true;
                reached++;
                for (const int next : a_mesh[static_cast<std::size_t>(at)].next) {
                    if (next < 0 || static_cast<std::size_t>(next) >= a_mesh.size()) {
                        continue;
                    }
                    const float there = so + Far(Middle(a_mesh[static_cast<std::size_t>(at)]), Middle(a_mesh[static_cast<std::size_t>(next)]));
                    if (there <= a_most && there < path[static_cast<std::size_t>(next)]) {
                        path[static_cast<std::size_t>(next)] = there;
                        open.emplace(there, next);
                    }
                }
            }
            if (reached > most) {
                most = reached;
                best = std::move(path);
            }
        }

        std::vector<Spot> spots;
        for (std::size_t i = 0; i < best.size(); i++) {
            if (best[i] == kNever || !a_mesh[i].dry) {
                continue;
            }
            // A wide triangle (open ground has them 20 m across) has a spot every few metres: the middles of it cut up evenly.
            const auto& c = a_mesh[i].corners;
            const Vec3  middle = Middle(a_mesh[i]);
            const bool  roomy = Room(a_mesh[i]) >= kRoom;
            const float widest = (std::max)({ Far(c[0], c[1]), Far(c[1], c[2]), Far(c[2], c[0]) });
            const int   cuts = std::clamp(static_cast<int>(widest / kSpotEvery), 1, 8);
            const auto  add = [&](float a_u, float a_v) {
                const float w = 1.0f - a_u - a_v;
                const Vec3  at{ a_u * c[0].x + a_v * c[1].x + w * c[2].x, a_u * c[0].y + a_v * c[1].y + w * c[2].y, a_u * c[0].z + a_v * c[1].z + w * c[2].z };
                spots.push_back({ at, best[i] + Far(middle, at), roomy });
            };
            for (int u = 0; u < cuts; u++) {
                for (int v = 0; u + v < cuts; v++) {
                    const float n = static_cast<float>(cuts);
                    add((static_cast<float>(u) + 1.0f / 3.0f) / n, (static_cast<float>(v) + 1.0f / 3.0f) / n);
                    if (u + v < cuts - 1) {
                        add((static_cast<float>(u) + 2.0f / 3.0f) / n, (static_cast<float>(v) + 2.0f / 3.0f) / n);
                    }
                }
            }
        }
        return spots;
    }

    // ---- A way over it ----

    inline constexpr float kOnWithin = 4.0f * kMeter;  // someone this near the ground's edge (pushed off a ledge) still walks from it
    inline constexpr float kStorey = 1.5f * kMeter;    // ground this much higher or lower at the same place is another bit of it

    // The height of a_t's plane at a_x, a_y.
    inline float HeightOn(const Triangle& a_t, float a_x, float a_y)
    {
        const Vec3 &a = a_t.corners[0], &b = a_t.corners[1], &c = a_t.corners[2];
        const float under = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
        if (std::fabs(under) < 1e-3f) {
            return (std::max)({ a.z, b.z, c.z });
        }
        const float u = ((b.y - c.y) * (a_x - c.x) + (c.x - b.x) * (a_y - c.y)) / under;
        const float v = ((c.y - a.y) * (a_x - c.x) + (a.x - c.x) * (a_y - c.y)) / under;
        return u * a.z + v * b.z + (1.0f - u - v) * c.z;
    }

    // How far a_at is from a_t seen from above: 0 over it.
    inline float Beside(const Triangle& a_t, const Vec3& a_at)
    {
        float off = std::numeric_limits<float>::infinity();
        int   left = 0, right = 0;
        for (std::size_t i = 0; i < 3; i++) {
            const Vec3 &a = a_t.corners[i], &b = a_t.corners[(i + 1) % 3];
            const float dx = b.x - a.x, dy = b.y - a.y;
            const float side = dx * (a_at.y - a.y) - dy * (a_at.x - a.x);
            left += side >= 0.0f;
            right += side <= 0.0f;
            const float along = std::clamp(((a_at.x - a.x) * dx + (a_at.y - a.y) * dy) / (std::max)(1e-3f, dx * dx + dy * dy), 0.0f, 1.0f);
            off = (std::min)(off, std::hypot(a_at.x - a.x - dx * along, a_at.y - a.y - dy * along));
        }
        return left == 3 && right == 3 ? off : left == 3 || right == 3 ? 0.0f : off;  // on both sides of every edge: no triangle, a line
    }

    // The triangle a_at stands on, or the nearest within a_within; -1 for none.
    inline int TriangleAt(const std::vector<Triangle>& a_mesh, const Vec3& a_at, float a_within = kOnWithin)
    {
        int   best = -1;
        float bestOff = a_within;
        for (std::size_t i = 0; i < a_mesh.size(); i++) {
            const auto& c = a_mesh[i].corners;
            const auto  outside = [&](float Vec3::*a_axis) {  // a homie on his way asks every frame: most are ruled out at once
                return a_at.*a_axis < (std::min)({ c[0].*a_axis, c[1].*a_axis, c[2].*a_axis }) - a_within || a_at.*a_axis > (std::max)({ c[0].*a_axis, c[1].*a_axis, c[2].*a_axis }) + a_within;
            };
            if (outside(&Vec3::x) || outside(&Vec3::y) || outside(&Vec3::z)) {
                continue;
            }
            const float beside = Beside(a_mesh[i], a_at);
            if (beside >= bestOff) {
                continue;
            }
            const float z = beside == 0.0f ? HeightOn(a_mesh[i], a_at.x, a_at.y) :
                                             std::clamp(a_at.z, (std::min)({ c[0].z, c[1].z, c[2].z }), (std::max)({ c[0].z, c[1].z, c[2].z }));
            if (const float off = beside + std::fabs(z - a_at.z); off < bestOff) {
                bestOff = off;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    // Whether a_to can be walked to from a_from, on a_start, in a straight line without leaving the ground.
    inline bool Straight(const std::vector<Triangle>& a_mesh, int a_start, const Vec3& a_from, const Vec3& a_to)
    {
        const float dx = a_to.x - a_from.x, dy = a_to.y - a_from.y;
        int         at = a_start, came = -1;
        for (int step = 0; step < 256 && at >= 0; step++) {
            const auto& t = a_mesh[static_cast<std::size_t>(at)];
            const Vec3 &a = t.corners[0], &b = t.corners[1], &c = t.corners[2];
            const float turn = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) >= 0.0f ? 1.0f : -1.0f;
            float       leaves = 1.0f;
            int         by = -1;
            for (std::size_t i = 0; i < 3; i++) {
                const Vec3 &p = t.corners[i], &q = t.corners[(i + 1) % 3];
                const float nx = (q.y - p.y) * turn, ny = -(q.x - p.x) * turn;  // out of the triangle
                const float out = nx * dx + ny * dy;
                if (out <= 1e-3f || (came >= 0 && t.next[i] == came)) {
                    continue;
                }
                if (const float share = (nx * (p.x - a_from.x) + ny * (p.y - a_from.y)) / out; share < leaves) {
                    leaves = share;
                    by = static_cast<int>(i);
                }
            }
            if (by < 0) {
                return std::fabs(HeightOn(t, a_to.x, a_to.y) - a_to.z) <= kStorey;
            }
            came = at;
            at = t.next[static_cast<std::size_t>(by)];
        }
        return false;
    }

    // The way from a_from to a_to over the ground, a_from left out and a_to last; empty when there's none of a_most units.
    inline std::vector<Vec3> Route(const std::vector<Triangle>& a_mesh, const Vec3& a_from, const Vec3& a_to, float a_most)
    {
        const int start = TriangleAt(a_mesh, a_from), end = TriangleAt(a_mesh, a_to);
        if (start < 0 || end < 0) {
            return {};
        }
        // Over the middles of the edges between: where each triangle was come into, from which, and how far that is.
        struct Way
        {
            float so = std::numeric_limits<float>::infinity();
            Vec3  in;
            int   from = -1;
        };
        std::vector<Way> ways(a_mesh.size());
        using Step = std::pair<float, int>;
        std::priority_queue<Step, std::vector<Step>, std::greater<>> open;
        ways[static_cast<std::size_t>(start)] = { 0.0f, a_from, -1 };
        open.emplace(Far(a_from, a_to), start);
        std::vector<bool> done(a_mesh.size(), false);
        while (!open.empty()) {
            const int at = open.top().second;
            open.pop();
            if (at == end) {
                break;
            }
            if (done[static_cast<std::size_t>(at)]) {
                continue;
            }
            done[static_cast<std::size_t>(at)] = true;
            const auto& t = a_mesh[static_cast<std::size_t>(at)];
            const Way   way = ways[static_cast<std::size_t>(at)];
            for (std::size_t i = 0; i < 3; i++) {
                if (t.next[i] < 0 || static_cast<std::size_t>(t.next[i]) >= a_mesh.size()) {
                    continue;
                }
                const Vec3  in = Between(t.corners[i], t.corners[(i + 1) % 3], 0.5f);
                const float so = way.so + Far(way.in, in);
                auto&       next = ways[static_cast<std::size_t>(t.next[i])];
                if (so < next.so && so + Far(in, a_to) <= a_most) {
                    next = { so, in, at };
                    open.emplace(so + Far(in, a_to), t.next[i]);
                }
            }
        }
        if (std::isinf(ways[static_cast<std::size_t>(end)].so)) {
            return {};
        }
        std::vector<std::pair<Vec3, int>> points;  // each with the triangle it leads into
        points.emplace_back(a_to, end);
        for (int at = end; at != start; at = ways[static_cast<std::size_t>(at)].from) {
            points.emplace_back(ways[static_cast<std::size_t>(at)].in, at);
        }
        std::reverse(points.begin(), points.end());
        // Straightened: from each point on to the furthest it leads straight to.
        std::vector<Vec3> out;
        Vec3              from = a_from;
        int               on = start;
        for (std::size_t i = 0; i < points.size();) {
            std::size_t to = i;
            for (std::size_t j = points.size() - 1; j > i; j--) {
                if (Straight(a_mesh, on, from, points[j].first)) {
                    to = j;
                    break;
                }
            }
            out.push_back(points[to].first);
            from = points[to].first;
            on = points[to].second;
            i = to + 1;
        }
        return out;
    }

    // a_step units on along a_route from a_at, seen from above (the height is the ground's); the points passed are dropped.
    inline Vec3 Along(std::vector<Vec3>& a_route, Vec3 a_at, float a_step)
    {
        while (!a_route.empty()) {
            const Vec3  to = a_route.front();
            const float left = Flat(a_at, to);
            if (left > a_step) {
                return Between(a_at, to, a_step / left);
            }
            a_step -= left;
            a_at = to;
            a_route.erase(a_route.begin());
        }
        return a_at;
    }

    // ---- Where the attackers come in ----

    inline constexpr float kReach = 60.0f * kMeter;      // how far from the place the ground is looked at
    inline constexpr float kComeNear = 20.0f * kMeter;   // they come in this far to walk from the place...
    inline constexpr float kComeFar = 50.0f * kMeter;    // ...to this far
    inline constexpr float kComeSlope = 0.6f;            // and no higher above it or lower than this share of the walk (a hill, not a cliff)
    inline constexpr float kComeDetour = 1.7f;           // nor where the way there is this many times the straight line
    inline constexpr float kComeApart = 2.0f * kMeter;   // nor on top of one another
    inline constexpr float kComeTogether = 15.0f * kMeter;  // a wave comes from one side: the rest this near its first

    inline bool Comes(const Spot& a_spot, const Vec3& a_centre, float a_near = kComeNear, float a_far = kComeFar)
    {
        return a_spot.path >= a_near && a_spot.path <= a_far && std::fabs(a_spot.at.z - a_centre.z) <= a_spot.path * kComeSlope &&
               a_spot.path <= Far(a_spot.at, a_centre) * kComeDetour;
    }

    // Where the next one comes in, out of view (a_seen): near a_from, where the wave's first came in, or anywhere round the
    // place when there's none yet or no room left there. Nothing when every spot is in view.
    inline std::optional<Spot> PickComing(const std::vector<Spot>& a_ground, const Vec3& a_centre, const std::function<bool(const Vec3&)>& a_seen,
        const std::optional<Vec3>& a_from, const std::vector<Vec3>& a_taken, float a_roll, float a_near = kComeNear, float a_far = kComeFar)
    {
        std::vector<const Spot*> fit;
        const Spot*              beside = nullptr;
        for (const auto& spot : a_ground) {
            if (!Comes(spot, a_centre, a_near, a_far) || a_seen(spot.at) ||
                std::any_of(a_taken.begin(), a_taken.end(), [&](const Vec3& a_other) { return Far(a_other, spot.at) < kComeApart; })) {
                continue;
            }
            fit.push_back(&spot);
            if (a_from && Far(spot.at, *a_from) <= kComeTogether && (!beside || Far(spot.at, *a_from) < Far(beside->at, *a_from))) {
                beside = &spot;
            }
        }
        if (beside) {
            return *beside;
        }
        if (fit.empty()) {
            return std::nullopt;
        }
        return *fit[(std::min)(fit.size() - 1, static_cast<std::size_t>(std::clamp(a_roll, 0.0f, 1.0f) * static_cast<float>(fit.size())))];
    }

    // ---- An attacker who has lost his way ----

    // One who neither fights nor comes nearer: told to fight again after kAgain (Skyrim's combat gives up on someone it
    // can't see and searches round about), and brought back in nearer the place after kBack, as often as it takes.
    struct Stray
    {
        static constexpr float kAgain = 5.0f, kBack = 10.0f;  // seconds
        static constexpr float kCloser = 1.5f;                // metres nearer that count as coming
        static constexpr float kThere = 4.0f;                 // metres: near enough to be hitting someone

        enum class Do
        {
            Nothing,
            Again,
            Back,
        };

        float best = std::numeric_limits<float>::infinity();
        float lost = 0.0f;
        bool  told = false;

        // a_metres: to the nearest he could fight. a_sees: he sees whom he fights (near but behind a wall or under a ledge is no
        // fight). a_shoots: with a bow, a staff or a spell for him.
        Do Update(float a_delta, float a_metres, bool a_sees, bool a_shoots)
        {
            const bool fights = a_sees && (a_shoots || a_metres <= kThere);
            if (fights || a_metres < best - kCloser) {
                best = fights ? a_metres : (std::min)(best, a_metres);
                lost = 0.0f;
                told = false;
                return Do::Nothing;
            }
            lost += a_delta;
            if (lost >= kBack) {
                *this = {};
                return Do::Back;
            }
            if (lost >= kAgain && !told) {
                told = true;
                return Do::Again;
            }
            return Do::Nothing;
        }
    };

    // ---- The homies ----

    inline constexpr float kHold = 22.0f * kMeter;       // they fight this near their place, to walk
    inline constexpr float kStandApart = 5.0f * kMeter;  // and this far from one another
    inline constexpr float kFoeNear = 8.0f * kMeter;     // with the foe between these two away
    inline constexpr float kFoeFar = 18.0f * kMeter;
    inline constexpr float kStepLeast = 3.0f * kMeter;   // a move is at least this long

    inline constexpr std::size_t kLooks = 12;  // spots looked from

    // A wave that drags on (the last of it hang back, mostly archers under the place's edge) has the homies go after them:
    // from kPressAfter seconds since the last of it came in to kPressFull, they go further from their place and nearer the foe.
    inline constexpr float kPressAfter = 12.0f, kPressFull = 30.0f;
    inline constexpr float kHoldPressed = 45.0f * kMeter;
    inline constexpr float kWayMost = 120.0f * kMeter;  // a homie's way: from that far out on one side to his post on the other, with its bends
    inline constexpr float kFoeNearPressed = 5.0f * kMeter, kFoeFarPressed = 9.0f * kMeter;

    // 0 (not yet) to 1.
    inline float Press(float a_seconds) { return std::clamp((a_seconds - kPressAfter) / (kPressFull - kPressAfter), 0.0f, 1.0f); }

    // Where a homie at a_self goes next: on the place's ground, away from the others (a_others: where they stand or go), at a
    // gun's distance from a_foe (nobody: spread round the place), a short way off and not past the foe. The best of the kLooks
    // best that a_sees the foe, or the best when none does (or nobody asks). a_seed varies it, a_press is Press.
    inline std::optional<Vec3> PickStand(const std::vector<Spot>& a_ground, const Vec3& a_self, const std::vector<Vec3>& a_others, const std::optional<Vec3>& a_foe,
        std::uint32_t a_seed, const std::function<bool(const Vec3&)>& a_sees = {}, float a_press = 0.0f)
    {
        const float hold = std::lerp(kHold, kHoldPressed, a_press);
        const float nearest = std::lerp(kFoeNear, kFoeNearPressed, a_press);
        const float farthest = std::lerp(kFoeFar, kFoeFarPressed, a_press);
        std::vector<std::pair<float, Vec3>> stands;
        for (const auto& spot : a_ground) {
            const float step = Far(spot.at, a_self);
            if (spot.path > hold || step < kStepLeast) {
                continue;
            }
            a_seed = a_seed * 1664525u + 1013904223u;
            float cost = static_cast<float>(a_seed >> 24) / 255.0f * 4.0f + step / kMeter * 0.25f + (spot.roomy ? 0.0f : 4.0f);  // in metres off the best
            for (const auto& other : a_others) {
                cost += (std::max)(0.0f, kStandApart - Far(other, spot.at)) / kMeter * 3.0f;
            }
            if (a_foe) {
                const float off = Far(*a_foe, spot.at);
                cost += (std::max)(0.0f, nearest - off) / kMeter * 2.0f + (std::max)(0.0f, off - farthest) / kMeter * (0.5f + 0.5f * a_press);
                // How near the straight way there passes the foe.
                const float dx = spot.at.x - a_self.x, dy = spot.at.y - a_self.y;
                const float along = std::clamp(((a_foe->x - a_self.x) * dx + (a_foe->y - a_self.y) * dy) / (std::max)(1.0f, dx * dx + dy * dy), 0.0f, 1.0f);
                if (std::hypot(a_self.x + dx * along - a_foe->x, a_self.y + dy * along - a_foe->y) < 3.0f * kMeter) {
                    cost += 12.0f;
                }
            }
            stands.emplace_back(cost, spot.at);
        }
        if (stands.empty()) {
            return std::nullopt;
        }
        const auto looks = stands.begin() + static_cast<std::ptrdiff_t>((std::min)(kLooks, stands.size()));
        std::partial_sort(stands.begin(), looks, stands.end(), [](const auto& a_a, const auto& a_b) { return a_a.first < a_b.first; });
        if (a_foe && a_sees) {
            for (auto it = stands.begin(); it != looks; ++it) {
                if (a_sees(it->second)) {
                    return it->second;
                }
            }
        }
        return stands.front().second;
    }

    inline constexpr float kPostApart[] = { 4.0f * kMeter, 2.5f * kMeter, 1.5f * kMeter };  // standing about, they are this far from one another; nearer where it's cramped
    inline constexpr float kPostWithin = 20.0f * kMeter;  // and this near their place, to walk

    // Where a_count homies stand about at a place with nothing on: the roomy spots nearest its marker first, some way apart. Fewer when
    // there's no room for them all.
    inline std::vector<Vec3> Posts(const std::vector<Spot>& a_ground, int a_count)
    {
        std::vector<Spot> about;
        std::copy_if(a_ground.begin(), a_ground.end(), std::back_inserter(about), [](const Spot& a_s) { return a_s.path <= kPostWithin; });
        std::sort(about.begin(), about.end(), [](const Spot& a_a, const Spot& a_b) { return a_a.roomy != a_b.roomy ? a_a.roomy : a_a.path < a_b.path; });
        std::vector<Vec3> out;
        for (const float apart : kPostApart) {
            for (const auto& spot : about) {
                if (static_cast<int>(out.size()) < a_count &&
                    std::none_of(out.begin(), out.end(), [&](const Vec3& a_other) { return Far(a_other, spot.at) < apart; })) {
                    out.push_back(spot.at);
                }
            }
        }
        return out;
    }

    // ---- Strolls ----
    //
    // One who stands about walks a few steps now and then, over ground he can walk to, and stands there till the next time.

    inline constexpr float kStrollLeast = 2.5f * kMeter;   // a stroll is at least this long
    inline constexpr float kStrollFar = 8.0f * kMeter;     // and never takes him further than this from where he was put
    inline constexpr float kStrollWay = 14.0f * kMeter;    // with its bends
    inline constexpr float kStrollApart = 1.5f * kMeter;   // he keeps this far from CJ and the others
    inline constexpr float kStrollWaitLeast = 15.0f, kStrollWaitMost = 60.0f;  // seconds he stands between two

    inline float StrollWait(float a_roll) { return kStrollWaitLeast + (kStrollWaitMost - kStrollWaitLeast) * std::clamp(a_roll, 0.0f, 1.0f); }

    // How many of a_standing at one place are off on a stroll at once: a group doesn't walk off together.
    constexpr int Strollers(int a_standing) { return a_standing <= 0 ? 0 : (a_standing + 3) / 4; }

    // Where he goes from a_self: any roomy spot of the ground round a_home on its level, clear of a_others (where they stand or
    // go). Nothing when there's none.
    inline std::optional<Vec3> PickStroll(const std::vector<Spot>& a_ground, const Vec3& a_home, const Vec3& a_self, const std::vector<Vec3>& a_others, std::uint32_t a_seed)
    {
        std::vector<Vec3> fits;
        for (const auto& spot : a_ground) {
            if (spot.roomy && Flat(spot.at, a_home) <= kStrollFar && std::abs(spot.at.z - a_home.z) <= kStorey && Flat(spot.at, a_self) >= kStrollLeast &&
                std::none_of(a_others.begin(), a_others.end(), [&](const Vec3& a_other) { return Flat(a_other, spot.at) < kStrollApart; })) {
                fits.push_back(spot.at);
            }
        }
        return fits.empty() ? std::nullopt : std::optional(fits[a_seed % fits.size()]);
    }

    // When a homie on turf moves: he shoots from where he stands for a few seconds, goes to his next spot and shoots from
    // there. With nobody in sight he moves on sooner, with nobody about he takes his time, and he never turns his back on
    // someone who is on him.
    struct Footwork
    {
        static constexpr float kStayLeast = 3.0f, kStayMost = 7.0f;  // seconds in one spot
        static constexpr float kFirst = 1.2f;                       // the first move comes within this of the attack
        static constexpr float kWalkMost = 15.0f;                   // seconds: one held back that long stops where he is
        static constexpr float kOnHim = 4.5f;                       // metres: a foe this near is fought where he stands, once he sees one

        enum class Do
        {
            Nothing,
            Go,    // to a new spot
            Stop,  // there, or someone is on him, or he doesn't get there
        };

        bool  walking = false;
        bool  fighting = false;
        float stay = 0.0f;
        float walked = 0.0f;

        // a_fight: his place is being fought over. a_foe: metres to the nearest foe (infinity: none about). a_sees: he has one
        // to shoot. a_there: he has got where he was going. a_roll: 0 to 1.
        Do Update(float a_delta, bool a_fight, float a_foe, bool a_sees, bool a_there, float a_roll)
        {
            if (a_fight && !fighting) {
                stay = (std::min)(stay, kFirst * a_roll);
            }
            fighting = a_fight;
            const bool onHim = a_foe <= kOnHim && a_sees;  // one under a ledge or behind a wall he goes round for
            if (walking) {
                walked += a_delta;
                if (!a_there && !onHim && walked < kWalkMost) {
                    return Do::Nothing;
                }
                walking = false;
                stay = kStayLeast + (kStayMost - kStayLeast) * a_roll;
                return Do::Stop;
            }
            stay -= a_delta * (!a_fight || a_sees ? 1.0f : std::isinf(a_foe) ? 0.4f : 2.0f);
            return stay <= 0.0f && !onHim ? Do::Go : Do::Nothing;
        }

        void Went()
        {
            walking = true;
            walked = 0.0f;
        }
        // There was nowhere to go: looked at again a little later.
        void Stayed() { stay = 1.0f; }
    };
}
