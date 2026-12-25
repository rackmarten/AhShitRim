// Builds the InputState Skyrim sends to San Andreas from Skyrim's raw input events. Header-only and
// free of game types, so the protocol tests cover it; the SKSE plugin feeds it from its input sink.
//
// Keyboard events carry DirectInput scan codes (DIK_*). San Andreas gets actions, not keys, in one of
// two layouts (AhShitRim.ini, [Input] KeyLayout):
// - Modern (the default): WASD (or the arrows) move, Left Shift sprints (mashed, San Andreas's faster
//   sprint), Space jumps, Left Ctrl crouches, Left Alt walks, F or Enter gets in and out of a vehicle.
//   In a vehicle Space is the handbrake and H the horn.
// - Classic, San Andreas's own PC defaults (gta-reversed's InitDefaultControlConfiguration): Space
//   sprints, Left Shift or Right Ctrl jumps, C crouches, the rest as above. In a vehicle Space or
//   Right Ctrl is the handbrake and Caps Lock or H the horn.
// In both, X has CJ insult whoever's about and the middle mouse button has him swear to himself
// (v16); Skyrim counts those itself.
// In a vehicle the up and down arrows lean a bike forward and back (and pitch an aircraft) instead, Q and E
// look left and right (an aircraft's rudder), and the numpad's 4, 6, 8 and 2 (8 and 2 also on Page Up and
// Page Down) are San Andreas's turret keys: the Hydra's nozzles (v19). ] and [ spawn a Sandking and a ZR-350 (v41: \ opens
// the menu, Skyrim's side); ' spawns the dev pick, which ; steps through (Skyrim's side, VehicleKinds::DevPicker).
// The mouse: the left button fires and the right one aims on foot, and in a vehicle they fire its first and
// second weapons (v19); the wheel switches weapons on foot and tunes the radio in a vehicle. Everything else
// stays with Skyrim (see docs/PROTOCOL.md#input).
// v23 adds the rest of San Andreas's PC vehicle keys (InitDefaultControlConfiguration) where Skyrim doesn't
// need them: Left Alt and Right Ctrl fire like the left mouse button, Left Ctrl and numpad 0 like the right one
// (a bicycle's bunny hop), the middle mouse button looks behind, V and Home change the camera distance (on foot
// too, San Andreas's three chase distances), 2 and
// numpad + are the sub-mission key with numpad 5 (a plane's landing gear), Caps Lock is the horn in both
// layouts, Insert and 4 tune the next station and Delete and R the one before. F5 (San Andreas's track skip)
// stays Skyrim's quick save.

#pragma once

#include <cstdint>
#include <string_view>

#include "../ahshitrim_protocol.h"

namespace AhShitRim::Input
{
    // Scan codes Skyrim keeps for itself while San Andreas has the player: Escape and Tab open its
    // menus (the map is in Tab's, as San Andreas's is in its pause menu), ~ the console, F10 hands the
    // player back, / opens its wait menu. M is Skyrim's map key, and (v20) only a letter of the cheat
    // codes here; so is T, Skyrim's own wait key.
    inline constexpr std::uint32_t kDikEscape = 0x01;
    inline constexpr std::uint32_t kDikTab = 0x0F;
    inline constexpr std::uint32_t kDikGrave = 0x29;
    inline constexpr std::uint32_t kDikM = 0x32;
    inline constexpr std::uint32_t kDikSlash = 0x35;  // Skyrim's wait menu while CJ has the player (T is a cheat letter)
    inline constexpr std::uint32_t kDikWait = kDikSlash;
    inline constexpr std::uint32_t kDikF10 = 0x44;
    inline constexpr std::uint32_t kDikF11 = 0x57;  // a screenshot with everything on screen
    inline constexpr std::uint32_t kDikEquals = 0x0D;  // the debug key: gives CJ San Andreas's next weapon set

    inline constexpr std::uint32_t kDikW = 0x11;
    inline constexpr std::uint32_t kDikA = 0x1E;
    inline constexpr std::uint32_t kDikS = 0x1F;
    inline constexpr std::uint32_t kDikD = 0x20;
    inline constexpr std::uint32_t kDikC = 0x2E;
    inline constexpr std::uint32_t kDikLeftShift = 0x2A;
    inline constexpr std::uint32_t kDikLeftAlt = 0x38;
    inline constexpr std::uint32_t kDikSpace = 0x39;
    inline constexpr std::uint32_t kDikUp = 0xC8;
    inline constexpr std::uint32_t kDikLeft = 0xCB;
    inline constexpr std::uint32_t kDikRight = 0xCD;
    inline constexpr std::uint32_t kDikDown = 0xD0;
    inline constexpr std::uint32_t kDikF = 0x21;
    inline constexpr std::uint32_t kDikReturn = 0x1C;
    inline constexpr std::uint32_t kDikH = 0x23;  // the horn in a vehicle; v39, on foot: dismiss a follower, or the whole crew
    inline constexpr std::uint32_t kDikLeftBracket = 0x1A;
    inline constexpr std::uint32_t kDikRightBracket = 0x1B;
    inline constexpr std::uint32_t kDikBackslash = 0x2B;
    inline constexpr std::uint32_t kDikE = 0x12;  // activates what CJ faces, on Skyrim's side
    inline constexpr std::uint32_t kDikRightCtrl = 0x9D;
    inline constexpr std::uint32_t kDikLeftCtrl = 0x1D;
    inline constexpr std::uint32_t kDikX = 0x2D;  // the insult key (v16): CJ insults whoever's about, on Skyrim's side
    inline constexpr std::uint32_t kDikG = 0x22;  // v39, on foot: San Andreas's group key: recruit the homie CJ targets, or regroup
    inline constexpr std::uint32_t kDikCapsLock = 0x3A;
    inline constexpr std::uint32_t kDikQ = 0x10;            // v19: look left in a vehicle (Skyrim's favorites key, which is blocked while CJ has the player)
    inline constexpr std::uint32_t kDikSemicolon = 0x27;    // v19: the dev key that picks the next vehicle to spawn
    inline constexpr std::uint32_t kDikApostrophe = 0x28;   // v19: the dev key that spawns the pick
    inline constexpr std::uint32_t kDikNumpad8 = 0x48;
    inline constexpr std::uint32_t kDikNumpad4 = 0x4B;
    inline constexpr std::uint32_t kDikNumpad5 = 0x4C;  // v20: the hydraulics (LOWRIDER) bounce with the numpad's arrows
    inline constexpr std::uint32_t kDikNumpad6 = 0x4D;
    inline constexpr std::uint32_t kDikNumpad2 = 0x50;
    inline constexpr std::uint32_t kDikPageUp = 0xC9;
    inline constexpr std::uint32_t kDikPageDown = 0xD1;
    // v23, in a vehicle only: the rest of San Andreas's vehicle keys.
    inline constexpr std::uint32_t kDikNumpad0 = 0x52;     // the second weapon (L1), with Left Ctrl
    inline constexpr std::uint32_t kDikNumpadPlus = 0x4E;  // the sub-mission key (R3), with 2
    inline constexpr std::uint32_t kDik2 = 0x03;
    inline constexpr std::uint32_t kDik4 = 0x05;           // the next radio station, with Insert
    inline constexpr std::uint32_t kDikR = 0x13;           // the station before, with Delete (Skyrim's ready weapon, blocked while CJ has the player)
    inline constexpr std::uint32_t kDikV = 0x2F;           // the camera distance, with Home
    inline constexpr std::uint32_t kDikHome = 0xC7;
    inline constexpr std::uint32_t kDikInsert = 0xD2;
    inline constexpr std::uint32_t kDikDelete = 0xD3;

    // Whether a key still opens one of Skyrim's menus while San Andreas has the player: Escape, Tab and the
    // console. Not M (v20): codes such as UZUMYMW have it in the middle.
    constexpr bool OpensSkyrimMenu(std::uint32_t a_dik) { return a_dik == kDikEscape || a_dik == kDikTab || a_dik == kDikGrave; }

    enum class KeyLayout : std::uint8_t
    {
        Modern,   // Shift sprints, Space jumps
        Classic,  // San Andreas's PC defaults: Space sprints, Shift jumps
    };

    // AhShitRim.ini's [Input] KeyLayout: "Classic" (any case) picks San Andreas's layout, anything
    // else the modern one.
    constexpr KeyLayout ParseKeyLayout(std::string_view a_text)
    {
        constexpr std::string_view classic = "classic";
        if (a_text.size() != classic.size()) {
            return KeyLayout::Modern;
        }
        for (std::size_t i = 0; i < classic.size(); ++i) {
            const char c = a_text[i] >= 'A' && a_text[i] <= 'Z' ? static_cast<char>(a_text[i] - 'A' + 'a') : a_text[i];
            if (c != classic[i]) {
                return KeyLayout::Modern;
            }
        }
        return KeyLayout::Classic;
    }

    constexpr const char* NameOf(KeyLayout a_layout) { return a_layout == KeyLayout::Classic ? "Classic" : "Modern"; }

    // San Andreas vehicle model ids the spawn keys ask for.
    inline constexpr std::uint16_t kModelSandking = 495;  // the test car
    inline constexpr std::uint16_t kModelZr350 = 477;     // the fun car

    // DirectInput scan code -> the vehicle model its key spawns, 0 for any other key. (v41: \ used to spawn a Sanchez; it opens the
    // menu now, which lists the Sanchez among the bikes.)
    constexpr std::uint16_t SpawnModelFromScanCode(std::uint32_t a_dik)
    {
        switch (a_dik) {
        case kDikRightBracket: return kModelSandking;
        case kDikLeftBracket: return kModelZr350;
        default: return 0;
        }
    }

    enum class Action : std::uint8_t
    {
        None,
        Forward,
        Back,
        Left,
        Right,
        Sprint,
        Jump,
        Crouch,
        Walk,
        EnterExit,
        Horn,
        LeanForward,  // the up arrow: forwards on foot
        LeanBack,     // the down arrow: back on foot
        LookLeft,     // v19, Q: in a vehicle only
        LookRight,    // v19, E: in a vehicle only (on foot Skyrim's side activates with it)
        TurretLeft,   // v19, the numpad: in a vehicle only
        TurretRight,
        TurretUp,
        TurretDown,
        Hydraulics,   // v20, numpad 5 (v23: 2, numpad +): in a vehicle only, San Andreas's R3 (its sub-mission key)
        // v23, from VehicleActionFromScanCode: keys that do something else on foot, or nothing there.
        VehicleFire,     // Left Alt, Right Ctrl: the vehicle's weapon (circle)
        VehicleFireAlt,  // Left Ctrl, numpad 0: its second weapon, a bicycle's bunny hop (L1)
        CameraView,      // V, Home: the next camera distance (select)
    };

    // DirectInput scan code -> the action it drives in San Andreas, None for keys San Andreas doesn't get.
    constexpr Action ActionFromScanCode(std::uint32_t a_dik, KeyLayout a_layout = KeyLayout::Modern)
    {
        if (a_layout == KeyLayout::Classic) {
            switch (a_dik) {
            case kDikSpace: return Action::Sprint;
            case kDikLeftShift:
            case kDikRightCtrl: return Action::Jump;
            case kDikCapsLock: return Action::Horn;
            case kDikC: return Action::Crouch;
            case kDikLeftCtrl: return Action::None;
            default: break;
            }
        }
        switch (a_dik) {
        case kDikW: return Action::Forward;
        case kDikUp: return Action::LeanForward;
        case kDikS: return Action::Back;
        case kDikDown: return Action::LeanBack;
        case kDikA:
        case kDikLeft: return Action::Left;
        case kDikD:
        case kDikRight: return Action::Right;
        case kDikLeftShift: return Action::Sprint;
        case kDikSpace: return Action::Jump;
        case kDikLeftCtrl: return Action::Crouch;
        case kDikLeftAlt: return Action::Walk;
        case kDikF:
        case kDikReturn: return Action::EnterExit;
        case kDikH:
        case kDikCapsLock: return Action::Horn;  // v23: Caps Lock in the modern layout too, as San Andreas has it
        case kDikQ: return Action::LookLeft;
        case kDikE: return Action::LookRight;
        case kDikNumpad4: return Action::TurretLeft;
        case kDikNumpad5:
        case kDik2:
        case kDikNumpadPlus: return Action::Hydraulics;
        case kDikNumpad6: return Action::TurretRight;
        case kDikNumpad8:
        case kDikPageUp: return Action::TurretUp;
        case kDikNumpad2:
        case kDikPageDown: return Action::TurretDown;
        default: return Action::None;  // Escape, Tab, M, ~, F10 and anything unmapped
        }
    }

    // Whether a key is the handbrake in a vehicle: Space, which jumps on foot in the modern layout and
    // sprints in the classic one, and Right Ctrl in the classic one.
    constexpr bool IsHandbrakeKey(std::uint32_t a_dik, KeyLayout a_layout = KeyLayout::Modern)
    {
        return a_dik == kDikSpace || (a_layout == KeyLayout::Classic && a_dik == kDikRightCtrl);
    }

    // v23: the vehicle action of a key that has another one on foot (Left Alt walks, Left Ctrl crouches in the
    // modern layout, Right Ctrl jumps in the classic one) or none there, None for the rest. Both layouts have
    // San Andreas's: in the classic one Right Ctrl is the handbrake as well and fires too, as San Andreas binds it.
    constexpr Action VehicleActionFromScanCode(std::uint32_t a_dik)
    {
        switch (a_dik) {
        case kDikLeftAlt:
        case kDikRightCtrl: return Action::VehicleFire;
        case kDikLeftCtrl:
        case kDikNumpad0: return Action::VehicleFireAlt;
        case kDikV:
        case kDikHome: return Action::CameraView;
        default: return Action::None;
        }
    }

    // v23: a radio key's step in a vehicle, as a wheel step: 1 for the next station (Insert, 4), -1 for the one
    // before (Delete, R), 0 for any other key. Skyrim's side only steps on a press while CJ is in a vehicle.
    constexpr int RadioStepFromScanCode(std::uint32_t a_dik)
    {
        switch (a_dik) {
        case kDikInsert:
        case kDik4: return 1;
        case kDikDelete:
        case kDikR: return -1;
        default: return 0;
        }
    }

    // What the gamepad holds this frame (protocol/cpp/pad.h): its axes and Protocol::kButton* bits, merged with the
    // keyboard's in Builder::Build. An axis the keyboard holds wins over the pad's.
    struct PadActions
    {
        float         moveX = 0.0f;
        float         moveY = 0.0f;
        std::uint32_t buttons = 0;
        float         throttle = 0.0f;  // v40, in a vehicle: RT's pull, 0..1
        float         brake = 0.0f;     // LT's
        float         lean = 0.0f;      // the left stick's up and down, -1..1, up positive
    };

    // A pull or a stick as the slot's analog byte: 0..1 -> 0..255, -1..1 -> -127..127.
    constexpr std::uint8_t Pull(float a_value)
    {
        const float v = a_value < 0.0f ? 0.0f : a_value > 1.0f ? 1.0f : a_value;
        return static_cast<std::uint8_t>(v * 255.0f + 0.5f);
    }
    constexpr std::int8_t Tilt(float a_value)
    {
        const float v = a_value < -1.0f ? -1.0f : a_value > 1.0f ? 1.0f : a_value;
        return static_cast<std::int8_t>(v * 127.0f + (v < 0.0f ? -0.5f : 0.5f));
    }

    // Accumulates held keys and mouse movement and produces the InputState to publish.
    class Builder
    {
    public:
        void      SetLayout(KeyLayout a_layout) { _layout = a_layout; }
        KeyLayout Layout() const { return _layout; }

        // Keyboard event: a_dik is the scan code, a_down whether it is held now. Pressing a spawn key
        // asks for its vehicle (once per press), unless a_canSpawn is false (a menu or the console
        // has the keyboard).
        void SetKey(std::uint32_t a_dik, bool a_down, bool a_canSpawn = true)
        {
            if (a_dik >= 256) {
                return;
            }
            const auto model = a_dik == kDikApostrophe ? _devModel : SpawnModelFromScanCode(a_dik);
            if (model && a_down && a_canSpawn && !IsKeyDown(a_dik)) {
                _spawnModel = model;
                _spawnFlags = 0;
                _spawnCount++;
            }
            const std::uint64_t bit = 1ull << (a_dik & 63);
            if (a_down) {
                _keys[a_dik >> 6] |= bit;
            } else {
                _keys[a_dik >> 6] &= ~bit;
            }
        }

        // A spawn request that comes from no key (v20: a cheat typed in Skyrim), as a spawn key's press; a_flags
        // Protocol::kSpawn* (AIR + a plane's name: kSpawnAirborne).
        void RequestSpawn(std::uint16_t a_model, std::uint8_t a_flags = 0)
        {
            if (a_model) {
                _spawnModel = a_model;
                _spawnFlags = a_flags;
                _spawnCount++;
            }
        }

        // A tuning request (v41, the \ menu's) for CJ's vehicle: Protocol::kTune* and its two argument bytes. A request made
        // in the same frame as another replaces it, as the spawn's do, so the menu makes one a frame.
        void RequestTune(std::uint8_t a_kind, std::uint8_t a_arg0, std::uint8_t a_arg1 = 0)
        {
            _tuneKind = a_kind;
            _tuneArg[0] = a_arg0;
            _tuneArg[1] = a_arg1;
            _tuneCount++;
        }

        // The model ' spawns (v19): the dev pick, a vehicle or the gear (VehicleKinds); 0 spawns nothing.
        void          SetDevModel(std::uint16_t a_model) { _devModel = a_model; }
        std::uint16_t DevModel() const { return _devModel; }

        bool IsKeyDown(std::uint32_t a_dik) const
        {
            return a_dik < 256 && (_keys[a_dik >> 6] & (1ull << (a_dik & 63))) != 0;
        }

        // Raw counts from a mouse move event, DirectInput's directions (y grows downwards).
        void AddMouse(std::int32_t a_dx, std::int32_t a_dy)
        {
            _mouseX += a_dx;
            _mouseY += a_dy;
        }

        // Mouse counts that come from no mouse: the pad's right stick turning the camera (fractions add up).
        void AddMouseCounts(double a_dx, double a_dy)
        {
            _mouseX += a_dx;
            _mouseY += a_dy;
        }

        // The gamepad's held actions this frame (Pad::Mapper), replacing the last frame's.
        void              SetPad(const PadActions& a_pad) { _pad = a_pad; }
        const PadActions& Pad() const { return _pad; }

        // The mouse buttons (v12): the left one fires, the right one aims, on foot.
        void SetFire(bool a_down) { _fire = a_down; }
        void SetAim(bool a_down) { _aim = a_down; }
        // The middle mouse button held (v23): looks behind in a vehicle (on foot each press swears instead).
        void SetLookBehind(bool a_down) { _lookBehind = a_down; }

        // Whether a handbrake key is held (v23: the Hydra's lock-on, San Andreas's R1 in it).
        bool HandbrakeHeld() const
        {
            if (_pad.buttons & Protocol::kButtonHandbrake) {
                return true;
            }
            for (std::uint32_t dik = 0; dik < 256; ++dik) {
                if (IsKeyDown(dik) && IsHandbrakeKey(dik, _layout)) {
                    return true;
                }
            }
            return false;
        }

        // Whether a horn key is held (0.1.1: the horn clears the way in Skyrim, RunOver::InHornPath).
        bool HornHeld() const { return Held(Action::Horn) || (_pad.buttons & Protocol::kButtonHorn) != 0; }

        bool Aiming() const { return _aim || (_pad.buttons & Protocol::kButtonAim) != 0; }
        bool MouseAiming() const { return _aim; }  // the right mouse button, not the pad's LT
        bool Firing() const { return _fire || (_pad.buttons & Protocol::kButtonFire) != 0; }

        // A mouse wheel step (v7): up tunes the next radio station in a vehicle, down the one before; on
        // foot (v12) up switches to the next weapon and down to the previous one. San Andreas acts on
        // the change by where CJ is.
        void AddWheel(bool a_up)
        {
            (a_up ? _radioNext : _radioPrev)++;
        }

        // The insult key (v16), X: each press has CJ insult whoever's about, and give the finger on foot.
        // The swear key, the middle mouse button: each press has him swear to himself.
        void AddInsult() { _insultCount++; }
        void AddSwear() { _swearCount++; }

        // A line for CJ to say (v21), of a Dialogue::Category: his answer in a conversation.
        void AddLine(std::uint8_t a_kind)
        {
            _lineCount++;
            _lineKind = a_kind;
        }

        // A sound for San Andreas to play (v24, Protocol::kCue*): the mission passed tune, CJ's intro line.
        void AddCue(std::uint8_t a_cue)
        {
            _cueCount++;
            _cue = a_cue;
        }

        // CJ talking on his own (v29, protocol/cpp/situations.h): what Skyrim saw that may have him say a
        // line. San Andreas decides whether he does.
        void AddStealthKill() { _stealthKillCount++; }
        void AddCash() { _cashCount++; }
        void AddShopBuy() { _shopBuyCount++; }
        void AddShopLeave() { _shopLeaveCount++; }
        void SetHostileNear(bool a_near) { _hostileNear = a_near; }

        // v44: [Experimental] CleoScripts in the ini. Rides every input while Skyrim has handed the player over.
        void SetCleoScripts(bool a_on) { _cleoScripts = a_on; }
        bool CleoScripts() const { return _cleoScripts; }

        // Everything released, e.g. when ownership ends. Mouse totals keep accumulating.
        void ReleaseAll()
        {
            for (auto& k : _keys) {
                k = 0;
            }
            _fire = _aim = _lookBehind = false;
            _pad = {};
        }

        // a_live false (a Skyrim menu has the input): no movement or buttons, so CJ stands still.
        // a_paused (that menu pauses the game, e.g. Escape or the map): San Andreas freezes its time too.
        Protocol::InputState Build(std::uint32_t a_frame, bool a_ownsPlayer, bool a_live, bool a_paused = false) const
        {
            Protocol::InputState s{};
            s.frame = a_frame;
            s.flags = a_ownsPlayer ? Protocol::kInputOwnsPlayer : 0;
            if (a_ownsPlayer && a_paused) {
                s.flags |= Protocol::kInputPaused;
            }
            s.mouseX = _mouseX;
            s.mouseY = _mouseY;
            s.spawnModel = _spawnModel;
            s.spawnCount = _spawnCount;
            s.spawnFlags = _spawnFlags;
            s.tuneCount = _tuneCount;
            s.tuneKind = _tuneKind;
            s.tuneArg[0] = _tuneArg[0];
            s.tuneArg[1] = _tuneArg[1];
            s.radioNext = _radioNext;
            s.radioPrev = _radioPrev;
            s.insultCount = _insultCount;
            s.swearCount = _swearCount;
            s.lineCount = _lineCount;
            s.lineKind = _lineKind;
            s.cueCount = _cueCount;
            s.cue = _cue;
            s.stealthKillCount = _stealthKillCount;
            s.cashCount = _cashCount;
            s.shopBuyCount = _shopBuyCount;
            s.shopLeaveCount = _shopLeaveCount;
            if (a_ownsPlayer && _hostileNear) {
                s.flags |= Protocol::kInputHostileNear;
            }
            if (a_ownsPlayer && _cleoScripts) {
                s.flags |= Protocol::kInputCleoScripts;
            }
            if (!a_live) {
                return s;
            }
            s.moveX = Axis(Action::Right, Action::Left);
            s.moveY = Axis(Action::Forward, Action::Back);
            if (Held(Action::Sprint)) s.buttons |= Protocol::kButtonSprint;
            if (Held(Action::Jump)) s.buttons |= Protocol::kButtonJump;
            if (Held(Action::Crouch)) s.buttons |= Protocol::kButtonCrouch;
            if (Held(Action::Walk)) s.buttons |= Protocol::kButtonWalk;
            if (Held(Action::EnterExit)) s.buttons |= Protocol::kButtonEnterExit;
            if (Held(Action::Horn)) s.buttons |= Protocol::kButtonHorn;
            if (Held(Action::LeanForward)) s.buttons |= Protocol::kButtonLeanForward;
            if (Held(Action::LeanBack)) s.buttons |= Protocol::kButtonLeanBack;
            if (Held(Action::LookLeft)) s.buttons |= Protocol::kButtonLookLeft;
            if (Held(Action::LookRight)) s.buttons |= Protocol::kButtonLookRight;
            if (Held(Action::TurretLeft)) s.buttons |= Protocol::kButtonTurretLeft;
            if (Held(Action::TurretRight)) s.buttons |= Protocol::kButtonTurretRight;
            if (Held(Action::TurretUp)) s.buttons |= Protocol::kButtonTurretUp;
            if (Held(Action::TurretDown)) s.buttons |= Protocol::kButtonTurretDown;
            if (Held(Action::Hydraulics)) s.buttons |= Protocol::kButtonHydraulics;
            if (Held(Action::VehicleFire)) s.buttons |= Protocol::kButtonVehicleFire;
            if (Held(Action::VehicleFireAlt)) s.buttons |= Protocol::kButtonVehicleFireAlt;
            if (Held(Action::CameraView)) s.buttons |= Protocol::kButtonCameraView;
            if (_fire) s.buttons |= Protocol::kButtonFire;
            if (_aim) s.buttons |= Protocol::kButtonAim;
            if (_lookBehind) s.buttons |= Protocol::kButtonLookBehind;
            if (Held(Action::Forward)) s.buttons |= Protocol::kButtonAccelerate;
            if (Held(Action::Back)) s.buttons |= Protocol::kButtonBrake;
            if (HandbrakeHeld()) s.buttons |= Protocol::kButtonHandbrake;
            // The pad (DESIGN.md, Controller): its buttons join the keys', its axes count where the keys hold none.
            s.buttons |= _pad.buttons;
            if (s.moveX == 0.0f) s.moveX = _pad.moveX;
            if (s.moveY == 0.0f) s.moveY = _pad.moveY;
            s.throttle = Pull(_pad.throttle);  // v40: the pad's analog driving
            s.brake = Pull(_pad.brake);
            s.lean = Tilt(_pad.lean);
            return s;
        }

    private:
        bool Held(Action a_action) const
        {
            for (std::uint32_t dik = 0; dik < 256; ++dik) {
                if (IsKeyDown(dik) && (ActionFromScanCode(dik, _layout) == a_action || VehicleActionFromScanCode(dik) == a_action)) {
                    return true;
                }
            }
            return false;
        }

        float Axis(Action a_pos, Action a_neg) const
        {
            return (Held(a_pos) ? 1.0f : 0.0f) - (Held(a_neg) ? 1.0f : 0.0f);
        }

        KeyLayout     _layout = KeyLayout::Modern;
        bool          _fire = false;
        bool          _aim = false;
        bool          _lookBehind = false;
        PadActions    _pad;
        std::uint64_t _keys[4]{};
        double        _mouseX = 0.0;
        double        _mouseY = 0.0;
        std::uint16_t _spawnModel = 0;
        std::uint16_t _spawnCount = 0;
        std::uint8_t  _spawnFlags = 0;
        std::uint8_t  _tuneCount = 0;
        std::uint8_t  _tuneKind = 0;
        std::uint8_t  _tuneArg[2]{};
        std::uint16_t _devModel = 0;
        std::uint16_t _radioNext = 0;
        std::uint16_t _radioPrev = 0;
        std::uint16_t _insultCount = 0;
        std::uint16_t _swearCount = 0;
        std::uint16_t _lineCount = 0;
        std::uint8_t  _lineKind = 0;
        std::uint16_t _cueCount = 0;
        std::uint8_t  _cue = 0;
        std::uint16_t _stealthKillCount = 0;
        std::uint16_t _cashCount = 0;
        std::uint16_t _shopBuyCount = 0;
        std::uint16_t _shopLeaveCount = 0;
        bool          _hostileNear = false;
        bool          _cleoScripts = false;
    };

    // The San Andreas side: an InputState as CControllerState values (pad mode 0), for CJ on foot or
    // in a vehicle. Sticks run -128..128 with forward negative; buttons are 255 held, 0 released.
    struct PadState
    {
        std::int16_t leftStickX = 0;      // on foot: move; in a vehicle: steer
        std::int16_t leftStickY = 0;      // on foot: move
        std::int16_t buttonCross = 0;     // on foot: sprint; in a vehicle: accelerate
        std::int16_t buttonSquare = 0;    // on foot: jump; in a vehicle: brake and reverse
        std::int16_t buttonTriangle = 0;  // get in or out of a vehicle
        std::int16_t buttonCircle = 0;    // on foot (v12): fire; a melee weapon attacks; in a vehicle: its weapon, nitro
        std::int16_t rightShoulder1 = 0;  // on foot (v12): aim; in a vehicle: handbrake, the Hydra's lock-on
        std::int16_t shockButtonL = 0;    // on foot: crouch; in a vehicle: horn, hydraulics up and down, a police helicopter's searchlight
        std::int16_t pedWalk = 0;         // on foot: walk
        std::int16_t leftShoulder1 = 0;   // in a vehicle (v19): its second weapon, a bicycle's bunny hop
        std::int16_t leftShoulder2 = 0;   // in a vehicle (v19): look left, an aircraft's rudder (v23: with R2, look behind)
        std::int16_t rightShoulder2 = 0;  // in a vehicle (v19): look right
        std::int16_t rightStickX = 0;     // in a vehicle (v19): the turret keys, left negative
        std::int16_t rightStickY = 0;     // in a vehicle (v19): the turret keys, up (numpad 8) negative
        std::int16_t shockButtonR = 0;    // in a vehicle (v20): the sub-mission key, the hydraulics' jump, a plane's landing gear
        std::int16_t select = 0;          // in a vehicle (v23) and on foot: the next camera distance
    };

    constexpr std::int16_t Stick(float a_value)
    {
        const float v = a_value < -1.0f ? -1.0f : a_value > 1.0f ? 1.0f : a_value;
        return static_cast<std::int16_t>(v * 128.0f);
    }

    // a_inVehicle: CJ drives or rides, so the keys take San Andreas's vehicle layout (W
    // accelerates, S brakes and reverses, A/D steer, kButtonHandbrake is the handbrake, kButtonHorn
    // the horn, the up and down arrows lean a bike forward and back; v19: the mouse buttons fire the
    // vehicle's weapons, Q and E look left and right, the numpad is the right stick; v23: the keyboard's fire
    // keys join the mouse buttons, look behind is both shoulders, the camera key select). On foot the arrows
    // walk like W and S, and the camera key is select too: San Andreas's three chase distances.
    constexpr PadState ToPad(const Protocol::InputState& a_input, bool a_inVehicle = false)
    {
        const auto held = [&](std::uint32_t a_button) -> std::int16_t { return (a_input.buttons & a_button) ? 255 : 0; };
        PadState   p;
        p.leftStickX = Stick(a_input.moveX);
        p.buttonTriangle = held(Protocol::kButtonEnterExit);
        p.select = held(Protocol::kButtonCameraView);
        const float lean = ((a_input.buttons & Protocol::kButtonLeanForward) ? 1.0f : 0.0f) - ((a_input.buttons & Protocol::kButtonLeanBack) ? 1.0f : 0.0f);
        if (a_inVehicle) {
            p.leftStickY = Stick(-lean);  // stick forward (negative) leans forward
            // v23: W and S each held as they are, so both together are San Andreas's burnout (moveY cancels them out).
            p.buttonCross = a_input.moveY > 0.0f || (a_input.buttons & Protocol::kButtonAccelerate) ? 255 : 0;
            p.buttonSquare = a_input.moveY < 0.0f || (a_input.buttons & Protocol::kButtonBrake) ? 255 : 0;
            // v40: the pad's triggers and stick as San Andreas reads them in pad mode 0, analog (CPad::GetAccelerate is
            // ButtonCross as it is); a key held wins.
            if (a_input.throttle && !(a_input.moveY > 0.0f)) p.buttonCross = a_input.throttle;
            if (a_input.brake && !(a_input.moveY < 0.0f)) p.buttonSquare = a_input.brake;
            if (a_input.lean && lean == 0.0f) p.leftStickY = static_cast<std::int16_t>(-a_input.lean * 128 / 127);
            p.rightShoulder1 = held(Protocol::kButtonHandbrake);
            p.shockButtonL = held(Protocol::kButtonHorn);
            p.buttonCircle = held(Protocol::kButtonFire | Protocol::kButtonVehicleFire);
            p.leftShoulder1 = held(Protocol::kButtonAim | Protocol::kButtonVehicleFireAlt);
            p.leftShoulder2 = held(Protocol::kButtonLookLeft | Protocol::kButtonLookBehind);
            p.rightShoulder2 = held(Protocol::kButtonLookRight | Protocol::kButtonLookBehind);
            const auto axis = [&](std::uint32_t a_neg, std::uint32_t a_pos) {
                return Stick(((a_input.buttons & a_pos) ? 1.0f : 0.0f) - ((a_input.buttons & a_neg) ? 1.0f : 0.0f));
            };
            p.rightStickX = axis(Protocol::kButtonTurretLeft, Protocol::kButtonTurretRight);
            p.rightStickY = axis(Protocol::kButtonTurretUp, Protocol::kButtonTurretDown);
            p.shockButtonR = held(Protocol::kButtonHydraulics);
            return p;
        }
        p.leftStickY = Stick(-(a_input.moveY + lean));  // clamped: W and the up arrow together are still full
        p.buttonCross = held(Protocol::kButtonSprint);
        p.buttonSquare = held(Protocol::kButtonJump);
        p.shockButtonL = held(Protocol::kButtonCrouch);
        p.pedWalk = held(Protocol::kButtonWalk);
        p.buttonCircle = held(Protocol::kButtonFire);
        p.rightShoulder1 = held(Protocol::kButtonAim);
        return p;
    }
}
