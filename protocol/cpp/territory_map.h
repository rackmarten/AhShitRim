// The territory map, the game-free half: while CJ has the player, Skyrim's world map shows the radar's flat picture of
// Skyrim with Grove Street's zones painted over it, as San Andreas's pause map shows its gang zones. Where the picture
// and the zones lie in Skyrim's world, cut into cells small enough to go through the map's camera corner by corner, the
// zones' edges, and an attacked zone's blink. Header-only and free of game types, so the protocol tests cover it;
// skse/src/hud/WorldMap.cpp puts the corners through the map's camera and draws them under the map's markers.
//
// World points are Skyrim's units in Tamriel (X east, Y north).

#pragma once

#include "radar.h"
#include "turf.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace AhShitRim::TerritoryMap
{
    using HudLayout::Colour;
    using Radar::MapBounds;
    using Radar::Vec2;

    inline constexpr Colour kZone = Radar::kGroveTurf;  // the radar's green, so the two maps agree
    inline constexpr Colour kZoneEdge{ 24, 84, 0, 230 };
    inline constexpr float  kEdgePixels = 3.0f;  // on a 720 line screen

    // ---- The camera ----

    // Straight down Skyrim's camera still sees in perspective: a marker on a mountain stands far off the same place on a
    // flat picture, the more the nearer the screen's edge. San Andreas's map has no height, so the map's camera sees
    // without perspective instead, as much of the land at sea level as it did: half its view's width (or height), in
    // units, for a camera a_height units up whose view's edge is a_slope units off per unit ahead.
    inline float FlatHalf(float a_slope, float a_height)
    {
        return std::isfinite(a_slope) && std::isfinite(a_height) ? std::abs(a_slope) * (std::max)(a_height, 1.0f) : 1.0f;
    }

    // The heights Skyrim's zoom goes between: its own nearest, and from much higher than its own farthest (80000), so half
    // of Skyrim and its zones fit the screen.
    inline constexpr float kFarthest = 240000.0f;

    // ---- What's drawn ----

    // A held zone. San Andreas blinks a zone under attack.
    struct Zone
    {
        Turf::Square square;
        bool         attacked = false;
    };

    // Four corners in the world, in order round it, with their texture coordinates.
    struct Corner
    {
        Vec2  at;
        float u = 0.0f, v = 0.0f;
    };
    struct Patch
    {
        std::array<Corner, 4> corners{};
        Colour                colour{ 255, 255, 255, 255 };
    };

    // The picture over its own bounds, a_cells by a_cells patches (north west first, a row at a time). One patch would do
    // looking straight down; the cells keep it right while the map's camera tilts as it opens.
    inline std::vector<Patch> Picture(const MapBounds& a_map, int a_cells)
    {
        std::vector<Patch> out;
        if (!a_map.Valid()) {
            return out;
        }
        const int cells = std::clamp(a_cells, 1, 64);
        out.reserve(static_cast<std::size_t>(cells) * static_cast<std::size_t>(cells));
        const auto corner = [&](int a_i, int a_j) {
            const float u = static_cast<float>(a_i) / static_cast<float>(cells), v = static_cast<float>(a_j) / static_cast<float>(cells);
            return Corner{ { a_map.left + u * (a_map.right - a_map.left), a_map.top + v * (a_map.bottom - a_map.top) }, u, v };
        };
        for (int j = 0; j < cells; j++) {
            for (int i = 0; i < cells; i++) {
                out.push_back({ { corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1) } });
            }
        }
        return out;
    }

    // How much of its colour an attacked zone has now: San Andreas's blink (CRadar::DrawRadarGangOverlay), up and down
    // about once a second.
    inline float Blink(std::uint64_t a_milliseconds)
    {
        const float phase = static_cast<float>(a_milliseconds % 1024) / 1024.0f;
        return (std::sin(phase * 2.0f * Pose::kPi) + 1.0f) / 2.0f;
    }

    // The zones as patches: each one's green, then its darker edge a_edge units wide inside it (no more than a quarter of
    // the zone). An attacked zone's green blinks and its edge stays, so it never disappears.
    inline std::vector<Patch> Zones(std::span<const Zone> a_zones, float a_edge, std::uint64_t a_milliseconds)
    {
        std::vector<Patch> out;
        out.reserve(a_zones.size() * 5);
        const auto box = [&](float a_left, float a_bottom, float a_right, float a_top, Colour a_colour) {
            out.push_back({ { { { { a_left, a_top } }, { { a_right, a_top } }, { { a_right, a_bottom } }, { { a_left, a_bottom } } } }, a_colour });
        };
        for (const auto& zone : a_zones) {
            const float left = zone.square.left, bottom = zone.square.bottom, right = zone.square.right, top = zone.square.top;
            if (!(right > left) || !(top > bottom)) {
                continue;
            }
            auto fill = kZone;
            if (zone.attacked) {
                fill.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(fill.a) * Blink(a_milliseconds)));
            }
            const float edge = std::clamp(std::isfinite(a_edge) ? a_edge : 0.0f, 0.0f, (std::min)(right - left, top - bottom) / 4.0f);
            // The green inside the edge only: over it, it would lighten it.
            box(left + edge, bottom + edge, right - edge, top - edge, fill);
            if (edge > 0.0f) {
                box(left, top - edge, right, top, kZoneEdge);
                box(left, bottom, right, bottom + edge, kZoneEdge);
                box(left, bottom + edge, left + edge, top - edge, kZoneEdge);
                box(right - edge, bottom + edge, right, top - edge, kZoneEdge);
            }
        }
        return out;
    }
}
