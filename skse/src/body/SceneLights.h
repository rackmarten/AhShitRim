#pragma once

// The point lights the plugin adds to Skyrim's renderer itself (the muzzle flash's, the vehicles' lamps'): a light
// lights nothing until it's among the shadow scene node's lights. A light there keeps the rooms of the cell it was added
// in, so they all leave as a load screen opens and come back when they're next used in the new cell (light_hold.h has why:
// Skyrim's culling can crash on the old cell's rooms). Keep adds one back whenever it's missing.
namespace AhShitRim::SceneLights
{
    // Makes sure a_light is among the renderer's lights (every kind of surface lit, no shadow), adding it when it isn't.
    // Call it each frame the light is used. True when it's there; false while the renderer isn't up or a load screen is
    // (tried again on the next call).
    bool Keep(RE::NiPointLight* a_light);

    // Once a frame, whoever has the player, before any Keep.
    void Frame();

    // A load screen opens (a load door, coc, fast travel, a save): every light out while the old cell is still there.
    void OnLoadScreen();
}
