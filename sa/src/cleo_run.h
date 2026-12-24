#pragma once

// The experimental CLEO switch ([Experimental] CleoScripts in AhShitRim.ini, read by Skyrim and sent over the link as
// kInputCleoScripts). San Andreas's script engine stays off: CTheScripts::Process does nothing but make CJ. With the
// switch on, the player's own scripts (CLEO's, never the game's main or mission script) are run one frame at a time
// from there. The rules are in protocol/cpp/cleo_scripts.h.
namespace AhShitRim::CleoRun
{
    // One frame of the player's custom scripts. A script that raises an exception is logged and left alone from then on.
    void RunFrame();

    // The switch went on or off (logged once per change).
    void OnSwitch(bool a_on);

    // A script is running right now: San Andreas's crash logger leaves a fault inside one to RunFrame, which catches it.
    bool InScript();
}
