// The territory map, the game-free half: while CJ has the player, Skyrim's world map shows the radar's flat picture of
// Skyrim with every gang's zones painted over it, as San Andreas's pause map shows them. Where the picture
// and the zones lie in Skyrim's world, cut into cells small enough to go through the map's camera corner by corner, the
// gangs' colours with an attacked zone's blink, and which zone the cursor is on. Header-only and free of game types, so the protocol tests cover it;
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
#include <optional>
#include <span>
#include <vector>

namespace AhShitRim::TerritoryMap
{
    using HudLayout::Colour;
    using Radar::MapBounds;
    using Radar::Vec2;

    // ---- The gangs' colours ----

    // San Andreas's gangs lend Skyrim's their colours: the Ballas' purple for bandits, the Vagos' gold for the undead. The
    // rest are picked to stay apart from those, the map's own greens and blues and the red of an attack. The dark ones
    // are more solid than the bright ones, or they'd be lost on the land.
    inline constexpr std::uint8_t kRivalAlpha = 105;
    inline constexpr Colour ColourOf(Turf::Gang a_gang)
    {
        switch (a_gang) {
        case Turf::Gang::Grove: return Radar::kGroveTurf;
        case Turf::Gang::Bandits: return { 200, 0, 200, kRivalAlpha };
        case Turf::Gang::Undead: return { 255, 200, 0, kRivalAlpha };
        case Turf::Gang::Warlocks: return { 30, 70, 255, kRivalAlpha };
        case Turf::Gang::Vampires: return { 90, 0, 30, 150 };
        case Turf::Gang::Forsworn: return { 255, 90, 0, kRivalAlpha };
        case Turf::Gang::Falmer: return { 0, 230, 230, kRivalAlpha };
        case Turf::Gang::Beasts: return { 125, 65, 20, 140 };
        case Turf::Gang::Law: return { 45, 50, 60, 130 };  // dark: the snow round half the capitals is white
        }
        return Radar::kGroveTurf;
    }

    // A square's colour now: one under attack blinks between Grove Street's green and red (Radar::BlinkOn), a_seconds
    // being any clock that runs on. The radar and the map both ask here, so they agree.
    inline Colour ColourOf(const Turf::Square& a_square, double a_seconds)
    {
        return a_square.attacked && !Radar::BlinkOn(a_seconds) ? Radar::kAttackedTurf : ColourOf(a_square.gang);
    }

    // The square as it's painted: a hair smaller, so the map shows between two squares and each can be told apart.
    inline constexpr float kInset = Turf::kZoneUnits * 0.008f;
    inline Turf::Square Painted(Turf::Square a_square)
    {
        a_square.left += kInset;
        a_square.bottom += kInset;
        a_square.right -= kInset;
        a_square.top -= kInset;
        return a_square;
    }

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

    // The zones as patches of their gangs' colours, one under attack blinking (ColourOf).
    inline std::vector<Patch> Zones(std::span<const Turf::Square> a_zones, double a_seconds)
    {
        std::vector<Patch> out;
        out.reserve(a_zones.size());
        for (const auto& zone : a_zones) {
            const auto [left, bottom, right, top, attacked, gang] = Painted(zone);
            if (!(right > left) || !(top > bottom)) {
                continue;
            }
            out.push_back({ { { { { left, top } }, { { right, top } }, { { right, bottom } }, { { left, bottom } } } }, ColourOf(zone, a_seconds) });
        }
        return out;
    }

    // ---- The zone under the cursor ----

    // The world point under a_cursor (pixels), looking straight down without perspective: a_origin is where the world's
    // 0,0 is on the screen and a_far where a_units,a_units is. Nullopt while the camera has no such view.
    inline std::optional<Vec2> WorldUnder(Vec2 a_cursor, Vec2 a_origin, Vec2 a_far, float a_units)
    {
        const float x = a_far.x - a_origin.x, y = a_far.y - a_origin.y;
        if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) < 1e-3f || std::abs(y) < 1e-3f) {
            return std::nullopt;
        }
        return Vec2{ (a_cursor.x - a_origin.x) / x * a_units, (a_cursor.y - a_origin.y) / y * a_units };
    }

    // A thin line round a box on the screen (pixels, y down), as four boxes just inside it.
    inline std::array<HudLayout::Rect, 4> Outline(const HudLayout::Rect& a_box, float a_thick)
    {
        const float thick = (std::min)({ a_thick, (a_box.x1 - a_box.x0) / 2.0f, (a_box.y1 - a_box.y0) / 2.0f });
        return { { { a_box.x0, a_box.y0, a_box.x1, a_box.y0 + thick }, { a_box.x0, a_box.y1 - thick, a_box.x1, a_box.y1 },
            { a_box.x0, a_box.y0 + thick, a_box.x0 + thick, a_box.y1 - thick }, { a_box.x1 - thick, a_box.y0 + thick, a_box.x1, a_box.y1 - thick } } };
    }
}
