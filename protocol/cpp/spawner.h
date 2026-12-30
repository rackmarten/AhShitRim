// What the wanted level's force and the turf's counter-attacks share when they bring people into the world, the
// game-free half: where to put them (on the ground 15 to 40 m round a spot, never in view of CJ's camera), what they
// may be made from (the game's own records, never a runtime or a unique one), and which of a levelled list's NPCs it
// is. Header-only and free of game types, so the protocol tests cover it. Skyrim's half is skse/src/player/Spawner.cpp
// (the navmesh probe, the reference made, a levelled list picked from), which Police.cpp and Turf.cpp both call.

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace AhShitRim::Spawner
{
    // A spot on the ground, Skyrim units.
    struct Point
    {
        float x = 0.0f, y = 0.0f;
    };

    // Where they come in: on the ground 1200 to 2800 units (15 to 40 m) from the centre, never in view. The camera stands about
    // kCameraBack behind CJ along its heading (San Andreas's, which the player's follows) and sees a cone of kViewHalfAngle
    // either side of it (a wide screen's, and some), and anything within kViewNear of it.
    inline constexpr float kSpawnNear = 1200.0f;
    inline constexpr float kSpawnFar = 2800.0f;
    inline constexpr float kCameraBack = 300.0f;
    inline constexpr float kViewHalfAngle = 1.25f;  // radians, about 72 degrees
    inline constexpr float kViewNear = 600.0f;

    // Where the camera stands for CJ at a_cj looking along a_heading (Skyrim radians: 0 north, clockwise).
    inline Point CameraOf(Point a_cj, float a_heading) { return { a_cj.x - std::sin(a_heading) * kCameraBack, a_cj.y - std::cos(a_heading) * kCameraBack }; }

    // Whether a_at is in view of a camera at a_camera looking along a_heading.
    inline bool InView(Point a_camera, float a_heading, Point a_at)
    {
        const float dx = a_at.x - a_camera.x;
        const float dy = a_at.y - a_camera.y;
        const float distance = std::hypot(dx, dy);
        if (distance <= kViewNear) {
            return true;
        }
        const float cosine = (dx * std::sin(a_heading) + dy * std::cos(a_heading)) / distance;
        return cosine >= std::cos(kViewHalfAngle);
    }

    // Whether a_at is seen from a camera at a_camera looking along a_heading, when nothing past a_range is: the counter-attacks
    // bring people in round a place that may be a hundred metres off, where the cone alone would have all of it in view.
    inline bool Seen(Point a_camera, float a_heading, Point a_at, float a_range)
    {
        return std::hypot(a_at.x - a_camera.x, a_at.y - a_camera.y) <= a_range && InView(a_camera, a_heading, a_at);
    }

    // The a_try-th spot to try round a_centre, away from a_heading: straight behind it first, then further round to
    // either side, near, middling and far in turn (eight turns and three distances: 24 spots before one comes again,
    // so a city's walls and terraces don't turn every try down). Out of view of a camera looking along a_heading from
    // a_centre whichever (the turns stop short of the cone). a_distance, when given, replaces the three distances.
    inline Point SpawnSpot(Point a_centre, float a_heading, int a_try, float a_distance = 0.0f)
    {
        constexpr float kTurns[] = { 0.0f, 0.6f, -0.6f, 1.2f, -1.2f, 1.6f, -1.6f, 0.3f };
        constexpr float kDistances[] = { kSpawnNear + 100.0f, (kSpawnNear + kSpawnFar) * 0.5f, kSpawnFar - 300.0f };
        const auto      index = static_cast<std::size_t>(a_try < 0 ? 0 : a_try);
        const float     turn = kTurns[index % std::size(kTurns)];
        const float     distance = a_distance > 0.0f ? a_distance : kDistances[index % std::size(kDistances)];
        const float     away = a_heading + 3.14159265f + turn;  // behind
        return { a_centre.x + std::sin(away) * distance, a_centre.y + std::cos(away) * distance };
    }

    // What they're made from: a base record of the game's own (Skyrim.esm and the like), never a form Skyrim made at
    // runtime (form ID FFxxxxxx). A guard about who is levelled or built from a template has such a base of his own,
    // made for him and freed with him or with a load: copies of a guard about ran on it, and a quickload crashed in
    // their combat code on it (a runtime "Imperial Soldier" TESNPC on the stack). So they're made from the hold's
    // guard record (Hold::guard) and the tables' records, never by copying someone about, which also keeps out a unique
    // or named one (four of Commander Caius came at 4 stars that way). a_unique the base's flag.
    constexpr bool Spawnable(std::uint32_t a_formID, bool a_unique) { return a_formID != 0 && (a_formID >> 24) != 0xFF && !a_unique; }

    // The soldiers' bases are levelled lists (LCharSoldier*, LVLN), and a reference made straight from one is no actor:
    // one of its entries is picked instead, as Skyrim levels a list (anyone up to the player's level; with nobody that
    // low, the lowest). a_levels are the entries' levels, a_roll any number (which of those it is). -1 for an empty list.
    inline int PickLeveled(const std::uint16_t* a_levels, int a_count, int a_playerLevel, unsigned a_roll)
    {
        if (!a_levels || a_count <= 0) {
            return -1;
        }
        int fits = 0;
        int lowest = 0;
        for (int i = 0; i < a_count; i++) {
            fits += a_levels[i] <= a_playerLevel ? 1 : 0;
            lowest = a_levels[i] < a_levels[lowest] ? i : lowest;
        }
        if (fits == 0) {
            return lowest;
        }
        int pick = static_cast<int>(a_roll % static_cast<unsigned>(fits));
        for (int i = 0; i < a_count; i++) {
            if (a_levels[i] <= a_playerLevel && pick-- == 0) {
                return i;
            }
        }
        return lowest;
    }
}
