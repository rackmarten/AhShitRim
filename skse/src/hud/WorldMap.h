#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A spike for the territory map: a picture drawn on Skyrim's world map, under MapMenu's markers and cursor, at world
// corners through the map's own camera, so it pans and zooms with the map. A hook on MapMenu::PostDisplay draws it
// before the menu's movie; nothing is hooked until the test kit asks for a picture (asr.map), so a game that never
// asks runs as before. The worldspace's map camera data (SetCameraData) holds the camera top-down, and the settings
// overrides (pan speed) tune it; both are put back when the map closes.
namespace AhShitRim::WorldMap
{
    enum class Picture
    {
        Off,
        Quad,   // a flat see-through green quad over the area
        Radar,  // the radar's map (radar-map.png) over its own bounds
    };

    struct Area
    {
        float left = 0, top = 0, right = 0, bottom = 0;  // Skyrim units: left < right, bottom < top
        float z = 0;                                      // the height it's drawn at
    };

    // What to draw from now on: a_area is the quad's (the radar's map has its own); a_after draws it after the
    // menu's own PostDisplay instead of before (over the markers), to tell the two apart. Hooks MapMenu the first time.
    void SetPicture(Picture a_picture, const Area& a_area = {}, bool a_after = false, int a_grid = 16);

    // A setting (an INI one, "fMapWorldMinPitch:MapMenu", or a game setting) set to a_value until Restore or the map
    // closes, only while the map is open (so no override outlives it, or reaches SkyrimPrefs.ini through the
    // settings menu). "name = value" as it is now, or nothing when the map is closed, there's no such setting or the
    // value doesn't parse for its type (all of it: "1.5x" doesn't).
    std::optional<std::string> Override(std::string_view a_name, std::string_view a_value);
    void Restore();

    // The world map's camera data from the worldspace's map data (MNAM): the pitch it looks down at (degrees, 90 is
    // straight down) and the heights it zooms between. The camera reads them as the map opens, so these are set before
    // opening it (on the open map's worldspace, or the player's when it's closed) and put back by Restore or the next
    // close. Unset values stay. The data as it is now ("pitch=.. min=.. max=.."), or nothing without a worldspace.
    struct CameraData
    {
        std::optional<float> pitch, minHeight, maxHeight;
    };
    std::optional<std::string> SetCameraData(const CameraData& a_data);

    // The settings whose names have a_match in them (case ignored), as "name = value".
    std::vector<std::string> Settings(std::string_view a_match);

    // Where a world point is on the screen through the open map's camera (back buffer pixels); nullopt with the map
    // closed or the point behind the camera.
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

    // For asr.map: what the hook saw.
    struct Debug
    {
        bool        hooked = false, open = false, cameraFound = false, cameraIsWorldRoot = false;
        int         postDisplays = 0, preDisplays = 0, drawn = 0, shapes = 0;
        std::uint32_t targetWidth = 0, targetHeight = 0, targetFormat = 0;
        bool        targetDepth = false;
        std::uint32_t viewportWidth = 0, viewportHeight = 0;
        float       cameraX = 0, cameraY = 0, cameraZ = 0;
        float       forwardX = 0, forwardY = 0, forwardZ = 0;  // the camera's look direction (its world rotation's first column)
        float       stateX = 0, stateY = 0, stateZ = 0;        // MapCameraStates::World's currentPosition
        std::string state;                                     // the camera state's class
        std::vector<std::string> overrides;
    };
    Debug DebugState();
}
