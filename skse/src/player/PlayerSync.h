#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "../ahshitrim_protocol.h"

// Hands the Skyrim player to San Andreas and back (F10), as in PerkeleRim. While San Andreas owns
// the player:
//  - keyboard and mouse go to San Andreas as an InputState (WASD, mouse look, sprint, jump, crouch,
//    Alt walk, in the modern or classic layout of AhShitRim.ini's [Input] KeyLayout), and Skyrim's
//    own movement, look, sneak, jump, attack, activate and camera controls refuse; Escape, Tab and the
//    console stay Skyrim's (not M, the map: a letter of the cheat codes), and E activates what CJ faces (Activation);
//  - Skyrim's camera is first person, and every frame the PlayerCharacter::Update hook moves the
//    player by CJ's offset from the anchor, facing where San Andreas's camera looks;
//  - CollisionSampler streams Skyrim's collision around the player, which San Andreas builds CJ's
//    ground from.
// Each handover counts up InputState.handover and sends the player's feet as InputState.anchor:
// San Andreas puts CJ there facing the player's heading, under a fresh floating origin, and drops
// the older anchor's collision. When the game moves the player (a load door, fast travel, a script)
// the handover goes on, re-anchored where the game put the player (protocol/cpp/anchor.h).
// Ownership ends on F10 again, when the link goes down, the player dies, or a game loads.
namespace AhShitRim::Cosave
{
    struct Record;
}

namespace AhShitRim::Protocol
{
    struct BodyState;
}

namespace AhShitRim::PlayerSync
{
    void Install();       // hooks; call at SKSE load
    void OnDataLoaded();  // input and menu sinks, the key layout; call on kDataLoaded
    void OnGameLoad();    // Skyrim takes the player back; call on kPreLoadGame and kNewGame

    // The co-save (SaveState): what to write, what a loaded save held (the handover resumes by itself
    // once the game is up), and a new game or a load starting over.
    void Snapshot(Cosave::Record& a_out);

    // Whether the gamepad was the last thing used (DESIGN.md, Controller): the help box names its buttons ("LB: Open").
    bool PadInUse();

    // Seconds since CJ was last seen crouching (Skyrim's player sneaking for him), -1 when never: Shots' sneak attack
    // counts a knife blow swung from a crouch that stood him up (Damage::CrouchedBlow).
    float SinceCrouched();

    // The load test (debug): whether San Andreas has the player, F10's toggle, and a cheat typed as its letters.
    bool          DebugOwned();
    bool          DebugCleoScripts(int a_set);  // the test kit (asr.cleo): 1 or 0 sets [Experimental] CleoScripts until the game closes, -1 only reads it
    const char*   DebugControl();   // the test kit: who moves the player (Scene::NameOf: CJ, scripted, seated, dashing)
    std::uint32_t DebugHandover();  // the test kit: the current handover (InputState.handover), to match San Andreas's answers to it
    // The test kit: where vehicle slot a_slot was drawn last (its position, Skyrim world units), its heading (radians, Skyrim's:
    // 0 north, clockwise), the model drawn (ModelView's id) and its frame (BodyState.vehicleFrame's quaternion x, y, z, w). False when
    // San Andreas hasn't the player or the slot draws nothing.
    bool DebugVehicle(std::uint32_t a_slot, RE::NiPoint3& a_position, float& a_heading, std::uint32_t* a_model = nullptr, float (*a_rotation)[4] = nullptr);
    void DebugToggle();
    void DebugType(const char* a_code);
    // The hit test's stealth scenario (debug, v38): the mouse's aim and fire buttons held as if pressed.
    void DebugButtons(bool a_aim, bool a_fire);
    // The hit test's pad scenario (debug): a gamepad button (a Skyrim gamepad id code, Pad::k*) or stick as Skyrim's
    // gamepad events would set them.
    void DebugPad(std::uint32_t a_id, float a_value);
    void DebugStick(bool a_right, float a_x, float a_y);
    int  DebugPadCheats();  // console cheat sequences finished on the pad so far

    // The test kit (debug): Skyrim's look sensitivity sliders (their live values and their ends) and the scales CJ's look
    // counts get from them (look_sensitivity.h); setting a slider's live value (below 0 leaves it), as its menu does; and
    // the one-time move to the middle again, as at a first start ([Input] LookReset forgotten first), in memory: its write
    // goes to a_copy (SkyrimPrefs.ini with the sliders set), not to SkyrimPrefs.ini, which in a test session is the
    // player's own file once Skyrim has loaded. False when the copy couldn't be written.
    struct DebugLookState
    {
        float  mouse = 0.0f;
        float  pad = 0.0f;
        float  mouseMin = 0.0f;
        float  mouseMax = 0.0f;
        float  padMin = 0.0f;
        float  padMax = 0.0f;
        double mouseScale = 1.0;
        double padScale = 1.0;
    };
    DebugLookState DebugLook();
    void           DebugSetLook(float a_mouse, float a_pad);
    bool           DebugResetLook(const std::filesystem::path& a_copy);
    // The hit test's riders scenario (debug): a key (a DirectInput scan code) held as if pressed.
    void DebugKey(std::uint32_t a_dik, bool a_down);
    // The hit test's drive scenario (debug): CJ's pose as DrawCj drew it this frame (smoothed), his feet and San
    // Andreas's camera in the world; false on a frame he wasn't drawn.
    bool DebugDrawn(Protocol::BodyState& a_pose, RE::NiPoint3& a_feet, RE::NiPoint3& a_camera);
    // The hit test's respawns scenario (debug): / pressed, Skyrim's wait menu as the key opens it.
    void DebugWait();
    // The test kit: the last / press, as the hidden player's ground was then (Skyrim refuses to wait "in the air").
    struct WaitPress
    {
        bool        pressed = false;
        bool        standing = false;      // CJ stood (state.standing): the controller was made to stand first
        const char* controller = "";       // the hidden player's character controller before that
        bool        midairBefore = false;  // Actor::IsInMidair before and after
        bool        midairAfter = false;
    };
    WaitPress DebugLastWait();
    bool      DebugStanding();  // CJ stands (standing.h): the hidden player is made to stand with him
    // The test kit: CJ's feet in Skyrim's world (where his last pose puts him) and his heading. False when San Andreas hasn't the player.
    bool DebugCj(RE::NiPoint3& a_feet, float& a_heading);

    void Restore(const Cosave::Record& a_record);
    void Revert();

    // The hit test (debug, v31): San Andreas takes the player (again, if it had it), with CJ in a new vehicle of model a_model
    // where it stands.
    void TakeOverInVehicle(std::uint16_t a_model);

    // The \ menu's vehicle: asks San Andreas for model a_model in front of CJ, a plane flying (a_airborne), as typing its name does.
    // Why it can't, or nothing.
    std::string MenuSpawn(std::uint16_t a_model, bool a_airborne);

    // Asks San Andreas to tune the vehicle CJ drives (Protocol::kTune*, v41): the \ menu's and the test kit's way.
    void RequestTune(std::uint8_t a_kind, std::uint8_t a_arg0, std::uint8_t a_arg1 = 0);

    // The test kit (debug): asks San Andreas for a vehicle of model a_model in front of CJ, as typing its name does. Why
    // it can't, or nothing.
    std::string DebugSpawn(std::uint16_t a_model);

    // The test kit (debug): input held for CJ on top of the keyboard's while San Andreas has the player and no menu has
    // the input: the stick (moveX right, moveY forward, -1 to 1; San Andreas moves CJ that way from its camera's view)
    // and Protocol::kButton* bits. nullopt lets go; so does a_for (0.3 s) without another call (a test whose request
    // went away).
    struct DebugInput
    {
        float         moveX = 0.0f;
        float         moveY = 0.0f;
        std::uint32_t buttons = 0;
    };
    void DebugHold(const std::optional<DebugInput>& a_input, std::chrono::milliseconds a_for = std::chrono::milliseconds(300));

    // The test kit (debug): called for each vehicle about to be drawn this frame, with its smoothed pose (which it may
    // change, for what's drawn this frame only) and its position in Skyrim's world. An empty function takes it out.
    using DebugVehicleHook = std::function<void(std::uint32_t a_slot, Protocol::BodyState& a_pose, const RE::NiPoint3& a_feet)>;
    void SetDebugVehicleHook(DebugVehicleHook a_hook);

    // The test kit (debug): called once a frame San Andreas has the player, after CJ, his vehicles and his weapons are
    // drawn (so DebugDrawn, DebugVehicle and Arms::DebugWeapon say what this frame shows). An empty function takes it out.
    void SetDebugFrameHook(std::function<void()> a_hook);
}
