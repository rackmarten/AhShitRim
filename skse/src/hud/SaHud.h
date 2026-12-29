#pragma once

// San Andreas's HUD and text styles, drawn by Skyrim over its frame (Overlay) in San Andreas's own
// fonts and sprites, read from the player's San Andreas install at startup and never written to
// disk (fonts.dat, fonts.txd, hud.txd; the install is AhShitRim.ini's [SanAndreas] Path).
//
// While San Andreas has the player: the HUD top right as San Andreas lays it out (clock on Skyrim's
// game time, weapon icon, armour bar hidden at 0, health bar on the Skyrim player's health, money
// on their gold, counting up and down to it as San Andreas's does, wanted stars once there is a wanted level), San Andreas's radar
// bottom left (#900: protocol/cpp/radar.h, RadarScene), and Skyrim's compass, attribute bars and crosshair hidden (the compass stays
// with [Hud] Compass=1). The text styles below show whenever something asks for them.
#include "help_queue.h"
#include "hud/Overlay.h"
#include "hud_sounds.h"

namespace AhShitRim::Protocol
{
    struct PlayerState;
}

namespace AhShitRim::SaHud
{
    enum class BigMessage
    {
        Wasted,         // "wasted", grey Gothic in the middle
        Busted,         // "busted"
        MissionPassed,  // "mission passed!", gold Pricedown in the middle, and "respect +" in white under it
        OddJobPassed,   // "mission passed!" alone (an odd job's, M_PASSD)
    };

    void Load();  // reads the San Andreas files and hooks the overlay; call on kDataLoaded

    // The weapon in CJ's hands (protocol v12), once a frame: its icon and ammo in the HUD, and the crosshair or scope
    // San Andreas's camera puts up; and CJ's speed, heading and camera for the radar. nullptr when San Andreas has no
    // pose for the player.
    void SetWeapon(const Protocol::PlayerState* a_pose);

    // Every frame from PlayerCharacter::Update: a_owned while San Andreas has the player, a_menu
    // while a Skyrim menu has the input (the HUD steps aside).
    void Update(float a_delta, bool a_owned, bool a_menu);

    // The text styles; a_seconds is how long each stays before it fades.
    void MarkTarget(const RE::NiPoint3& a_at, bool a_locked);  // the heat seeker's marker on what it locks on to (world point), as long as it's called every frame
    void MarkHead(const RE::NiPoint3& a_headTop, std::uint32_t a_colour);  // the lock-on's triangle over a head (RGBA, red in the low byte), as long as it's called every frame
    bool AimCrosshair(float& a_x, float& a_y, float& a_aspect);           // where the gun's crosshair was last drawn (fractions of the screen, its width over height); false when it wasn't
    void ShowMissionTitle(std::string a_text);  // bottom right, gold Pricedown, fades out after a few seconds
    // The zone name bottom right, light blue Gothic, fading in and out as San Andreas's (protocol/cpp/hud_names.h): Skyrim's
    // location on entering it. The vehicle CJ is in comes up the same way by itself, in green, by San Andreas's name for it.
    void ShowZoneName(std::string a_name);
    void ShowBigMessage(BigMessage a_message, float a_seconds = 4.0f);  // "wasted" and "busted" under the fade, "mission passed!" over it
    void HideBigMessage();
    // The box top left, with San Andreas's beep as it starts showing. A reply shows at once, news and notices wait their turn (HudHelp::Queue).
    void ShowHelp(std::string a_text, float a_seconds = 6.0f, HudHelp::Kind a_kind = HudHelp::Kind::Reply);
    std::string DebugHelp();  // the test kit: the help box's text while it shows, else empty
    bool HelpShowing();  // a help message is up, so ShowPrompt's text isn't
    void ShowPrompt(std::string a_text);  // the help box while no help shows, as long as it's called every frame ("E: Open Breezehome")
    void ShowSubtitle(std::string a_text, float a_seconds = 4.0f);  // bottom centre
    void HoldSubtitle(std::string a_text);  // the subtitles, as long as it's called every frame with the line (Skyrim's subtitles, a scene's lines)
    void HideSubtitle();                    // the subtitles gone at once (a skipped line)
    void FadeTo(float a_black, float a_seconds);  // 0 = clear, 1 = black over everything
    void SetLetterbox(bool a_on);                 // cutscene bars, sliding in and out
    void SetWantedLevel(int a_stars);             // 0..6; 0 shows none
    void SetWantedFlashing(bool a_flashing);      // v22: the stars flash (just changed, or CJ is out of the guards' sight)
    void SetArmor(float a_fraction);              // 0..1 of the armour bar; 0 hides it
    void ShowRadioStation(std::string a_name, bool a_retuning);  // top centre, gold, dark grey while retuning
    void PlayHudSound(HudSounds::Sound a_sound);  // v30: one of San Andreas's HUD sounds, played by the hidden San Andreas

    // San Andreas's standard menu top left (Ammu-Nation, #830), as long as it's called every frame: a title and
    // rows of a name and a price.
    struct MenuRow
    {
        std::string name;
        std::string price;
        bool        highlighted = false;
        bool        available = true;  // dark grey when not (too dear, or full)
        bool        owned = false;     // green: more of what CJ has
        bool          hasSwatch = false;  // a box of this colour left of the price column (the \ menu's colour rows)
        std::uint8_t  swatch[3] = {};
    };
    void ShowMenu(std::string a_title, std::vector<MenuRow> a_rows);
    void ClearText();                             // every text style, the fade and the bars off

    // For the test kit (asr.hud): the zone and vehicle names and the help box as drawn last frame.
    struct DebugText
    {
        std::string zone, zonePhase, vehicle, vehiclePhase, help;
        float       zoneAlpha = 0.0f, vehicleAlpha = 0.0f, helpAlpha = 0.0f;
    };
    DebugText DebugTexts();

    // The radar's map as the overlay has it (its texture, and the world's left, top, right and bottom edges in Skyrim
    // units); false when no radar-map.png was read.
    bool RadarMap(std::uint32_t& a_texture, float& a_left, float& a_top, float& a_right, float& a_bottom);

    // Adds the territory map's text about a square (HudLayout::kMapTitle, kMapLine) on a dark box, as shapes to draw with
    // Overlay::DrawNow. At the top of the screen instead of the bottom with a_top
    // (the cursor is where the text would be). Nothing before San Andreas's fonts are read. Main thread.
    void MapCaption(const std::string& a_title, const std::string& a_line, bool a_top, std::vector<Overlay::Shape>& a_out);
}
