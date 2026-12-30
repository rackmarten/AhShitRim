#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The territory map (docs/DESIGN.md, Grove Street crew, "The territory map"; the shapes in protocol/cpp/territory_map.h):
// while CJ has the player, Skyrim's world map shows the radar's flat picture of Skyrim (radar-map.png) with every gang's
// zones on it, looking straight down, under MapMenu's own markers and cursor, and says how to take the one under it. Skyrim's map menu does the rest as
// ever: markers, quest targets, the waypoint, fast travel, zoom, pan, the local map.
//
// MapMenu::PostDisplay draws the menu's movie (the markers, the cursor, the bar) over the finished 3D map; the hook draws
// the picture just before it, through the map's own camera, so it pans and zooms with the markers. The camera looks
// straight down because Tamriel's map camera data (MNAM) says so while the map is open: Skyrim reads it as the map opens,
// and it's put back when the map closes and before a load or a new game, which would keep it (form data isn't reloaded).
// It also sees without perspective, so a marker on a mountain stands on its own place on the flat picture, and the cursor
// picks the land under it; the camera's own frustum comes back with the rest.
//
// Skyrim's own look stays when the Dragonborn has the player, in another worldspace (Solstheim), on the local map and
// without a radar map picture. Main thread, as MapMenu draws and Present runs there in SE and AE.
namespace AhShitRim::WorldMap
{
    // San Andreas has the player from now on, or Skyrim again. MapMenu is hooked the first time CJ has the player. The look
    // is settled as the map opens: a map Skyrim opened stays Skyrim's until the next one, and the territory map closes when
    // the Dragonborn comes back (F10 works in menus too).
    void OnTakeOver();
    void OnRelease();

    // Before a save loads or a new game starts: the map's camera data put back.
    void OnGameLoad();

    // Where a world point is on the screen through the open map's camera (back buffer pixels); nullopt with the map
    // closed or the point behind the camera. The test kit's (asr.map), as the rest here.
    struct ScreenPoint
    {
        float x = 0, y = 0, depth = 0;
    };
    std::optional<ScreenPoint> Project(float a_x, float a_y, float a_z);

    // The map markers the open map lists whose names have a_match in them (case ignored), the ones named exactly
    // a_match first; their references' positions.
    struct Marker
    {
        std::string name;
        float       x = 0, y = 0, z = 0;
        int         type = 0;
    };
    std::vector<Marker> Markers(std::string_view a_match = {});

    struct Debug
    {
        bool        hooked = false, open = false;
        bool        picture = false;    // the territory map is what the open map's last frame showed
        int         zones = 0;          // Grove Street's squares drawn on it
        int         rivals = 0;         // and the other gangs'
        std::string title, line;        // what it says about the square under the cursor
        int         spots = 0;          // and the places marked in it
        int         pictures = 0;       // frames drawn since the map opened
        bool        localMap = false;   // the local map is up
        bool        flat = false;       // the camera (the game's own with the map closed) sees without perspective
        std::string worldSpace;         // the map's, or the player's with the map closed
        std::string state;              // the map camera's state: World once it's open, Transition on the way
        float       cameraX = 0, cameraY = 0, cameraZ = 0;
        float       forwardX = 0, forwardY = 0, forwardZ = 0;
        float       north = 0;                                // how far the screen's up points north: 1 all the way
        float       pitch = 0, minHeight = 0, maxHeight = 0;  // Tamriel's map camera data now
        bool        cameraHeld = false;                       // and it's ours
        std::uint32_t targetWidth = 0, targetHeight = 0, targetFormat = 0;
    };
    Debug DebugState();
}
