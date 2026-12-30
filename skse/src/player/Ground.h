#pragma once

#include <optional>
#include <vector>

#include "../../../protocol/cpp/walk.h"

// The ground round a place as Skyrim's own people walk it: the navmesh of the exterior cells loaded about it, read into
// Walk::Triangle, and every spot that can be walked to from there (Walk::Reach). The turf's counter-attacks bring people in
// and the homies move on it (Turf.cpp, Homies.cpp). Main thread.
namespace AhShitRim::Ground
{
    struct Map
    {
        std::vector<Walk::Triangle> mesh;
        std::vector<Walk::Spot>     spots;
        int                     cells = 0;  // of the nine round the place, how many were loaded: more later means it's worth reading again
    };

    // How many of the nine cells round a_centre are loaded now; 0 when the one it's in isn't.
    int Loaded(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_centre);

    Map Read(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_centre);

    // The height of what someone at a_at would stand on, from a_above over it to a_below under it: people, clutter and leaves
    // are looked through. Nothing when there's none.
    std::optional<float> Under(const RE::NiPoint3& a_at, float a_above, float a_below);

    // Whether nothing but people and clutter is between the two (a tree's trunk is in the way).
    bool Clear(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to);
}
