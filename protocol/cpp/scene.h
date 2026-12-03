// Scenes while CJ has the player (v9), the game-free half: who drives the player this frame (CJ, or
// Skyrim in a scripted scene or a seat), what CJ's body does while he follows Skyrim's player, how
// he turns to the one he talks to, when the player let out a shout, and when a shout dashes it
// (Whirlwind Sprint). Header-only and free of game
// types, so the protocol tests cover it; the SKSE plugin (skse/src/player/PlayerSync.cpp) and the
// San Andreas ASI (sa/src/scene.cpp) feed it.
//
// Skyrim headings are radians, 0 = north, clockwise; San Andreas's turn the other way (see
// Pose::SanAndreasHeading).

#pragma once

#include <cmath>
#include <cstdint>

#include "../ahshitrim_protocol.h"
#include "pose.h"

namespace AhShitRim::Scene
{
    // ---- Skyrim side ----

    // Skyrim's SIT_SLEEP_STATE (ActorState): sitting down, seated, standing up; then the same for a bed.
    inline constexpr std::uint8_t kSitNormal = 0;
    inline constexpr std::uint8_t kSitWantToStand = 4;
    inline constexpr std::uint8_t kSitWantToWake = 8;

    enum class Control : std::uint8_t
    {
        Cj,        // CJ moves and Skyrim's player follows him
        Scripted,  // Skyrim moves the player (a scene, controls taken away, a bed): CJ follows it
        Seated,    // the player sits (a chair, a bench, a carriage): CJ follows it, sitting
        Dashing,   // a shout carries the player (Whirlwind Sprint): CJ follows it, as in a scene, until it slows down
    };

    struct PlayerFrame
    {
        std::uint8_t sitSleepState = kSitNormal;
        bool         movementEnabled = true;  // ControlMap: the player's movement controls are on
        bool         aiDriven = false;        // a package walks the player (SetPlayerAIDriven)
    };

    constexpr Control Classify(const PlayerFrame& a_frame)
    {
        if (a_frame.sitSleepState > kSitNormal && a_frame.sitSleepState <= kSitWantToStand) {
            return Control::Seated;
        }
        if (a_frame.sitSleepState > kSitWantToStand || !a_frame.movementEnabled || a_frame.aiDriven) {
            return Control::Scripted;
        }
        return Control::Cj;
    }

    constexpr const char* NameOf(Control a_control)
    {
        switch (a_control) {
        case Control::Scripted: return "scripted";
        case Control::Seated: return "seated";
        case Control::Dashing: return "dashing";
        default: return "CJ";
        }
    }

    // A crafting station (a forge, a smelter, a tanning rack, a grindstone, a workbench, the arcane enchanter, an alchemy
    // lab, a cooking pot) is left through its menu's own exit (Tab), which stands the player up. Seated at one with no
    // crafting menu open (the menu gone without its exit, or never come), the player sits on with nothing on screen to
    // leave by, Skyrim's crafting camera on the table and CJ held at the station: a player reported being stuck there. So
    // the player is made to get up (Skyrim's own get-up, then, if that doesn't take, its instant one) once it has sat there
    // without the menu for kSeated seconds (the menu comes within a second of sitting down, and its exit stands the player
    // up within one), or after kGettingOn seconds getting on without sitting down (a short walk to the station first).
    // The crafting menu (it doesn't pause the game) starts both counts over every frame it's open.
    inline constexpr std::uint8_t kSitIsSitting = 3;

    class CraftingWatch
    {
    public:
        static constexpr float kSeated = 3.0f;
        static constexpr float kGettingOn = 8.0f;
        static constexpr float kRetry = 3.0f;  // still there: the instant get-up, this often
        static constexpr int   kTries = 3;     // then left alone (logged) until the player is off the station

        enum class Step
        {
            None,
            GetUp,  // Skyrim's own get-up, as its exit does
            Force,  // still there: out at once
        };

        // A frame of a_delta seconds: the player's sit state, whether the furniture it uses is a crafting station, and
        // whether Skyrim's crafting menu is open.
        Step Tick(float a_delta, std::uint8_t a_sitState, bool a_station, bool a_menu)
        {
            if (!a_station || a_menu || a_sitState == kSitNormal || a_sitState > kSitWantToStand) {
                *this = {};
                return Step::None;
            }
            _time += a_delta;
            if (a_sitState >= kSitIsSitting) {
                _seated += a_delta;
            } else {
                _gettingOn += a_delta;
            }
            if (_tries == 0) {
                if (_seated < kSeated && _gettingOn < kGettingOn) {
                    return Step::None;
                }
                _tries = 1;
                _retry = 0.0f;
                return Step::GetUp;
            }
            _retry += a_delta;
            if (_retry < kRetry || _tries >= kTries) {
                return Step::None;
            }
            _retry = 0.0f;
            _tries++;
            return Step::Force;
        }

        // Seconds on the station without its menu, and how many times the player was made to get up.
        float Seconds() const { return _time; }
        int   Tries() const { return _tries; }

    private:
        float _time = 0.0f;       // on the station, no menu
        float _seated = 0.0f;     // of which sitting (or standing up)
        float _gettingOn = 0.0f;  // of which getting on, not yet sat
        float _retry = 0.0f;
        int   _tries = 0;
    };

    // Puts what Skyrim does with its player into the input: in a scene, where CJ follows it (a_offset
    // is the player's feet relative to the anchor, a_heading its heading); otherwise nothing.
    inline void Follow(Protocol::InputState& a_input, Control a_control, const float (&a_offset)[3], float a_heading)
    {
        if (a_control == Control::Cj) {
            return;
        }
        a_input.flags |= Protocol::kInputScripted | (a_control == Control::Seated ? Protocol::kInputSeated : 0);
        for (int i = 0; i < 3; ++i) {
            a_input.sceneOffset[i] = a_offset[i];
        }
        a_input.sceneHeading = a_heading;
    }

    // A menu has the input and someone talks to the player: CJ stands still facing them. Not in a
    // scene, where CJ goes where Skyrim has the player.
    inline void Face(Protocol::InputState& a_input, float a_px, float a_py, float a_tx, float a_ty)
    {
        if ((a_input.flags & Protocol::kInputScripted) != 0 || (std::abs(a_tx - a_px) < 1.0f && std::abs(a_ty - a_py) < 1.0f)) {
            return;
        }
        a_input.flags |= Protocol::kInputFace;
        a_input.sceneHeading = Pose::HeadingOf(a_tx - a_px, a_ty - a_py);
    }

    // The player let out a shout: Skyrim starts its voice cooldown when the shout fires.
    constexpr bool ShoutReleased(float a_recoveryBefore, float a_recoveryNow)
    {
        return a_recoveryBefore <= 0.0f && a_recoveryNow > 0.0f;
    }

    // A shout that carries the player (Whirlwind Sprint): the shout's animation moves Skyrim's player
    // itself, and CJ's placement would put it back every frame, so CJ never went anywhere. The player
    // moving fast on its own while it shouts, or just after, is a dash; while it lasts CJ follows the
    // player as in a scene, and it ends once the player slows down. Nothing else moves the player that
    // fast while CJ has it (its own movement keys are CJ's; a knock-down is handled apart).
    inline constexpr float kDashWindowSeconds = 0.75f;  // after the shout, how long a dash may still start
    inline constexpr float kDashStartSpeed = 560.0f;     // units per second (8 m/s)
    inline constexpr float kDashEndSpeed = 140.0f;       // 2 m/s: this slow ...
    inline constexpr float kDashEndSeconds = 0.2f;       // ... for this long ends it
    inline constexpr float kDashMaxSeconds = 3.0f;       // whatever happens
    // CJ's feet in San Andreas can sit a little below Skyrim's floor (in Ustengrav's first chamber 13 units, outdoors about
    // 3), and Skyrim's player put there is sunk in the floor, where a shout's motion can't move it: the dash never
    // started indoors. While a dash may start, the player is put on Skyrim's own floor under CJ instead, when that is
    // above his feet by no more than this (anything further up is a step, a ledge or an overhang, not the floor he stands on).
    inline constexpr float kDashLift = 40.0f;  // units

    // The height the hidden player is put at while a dash may start: Skyrim's floor under CJ when it's a little above his
    // feet, else his feet.
    constexpr float DashFloor(float a_feet, float a_floor)
    {
        return a_floor > a_feet && a_floor - a_feet <= kDashLift ? a_floor : a_feet;
    }

    class Dash
    {
    public:
        // Every frame: how far Skyrim moved the player on its own since CJ put it there (horizontal
        // units), the frame's seconds, whether CJ is on foot, and whether the player shouts (charging
        // or letting it out). Returns whether a dash carries the player now.
        bool Update(float a_moved, float a_delta, bool a_onFoot, bool a_shouting)
        {
            if (a_delta <= 0.0f) {
                return _active;
            }
            _sinceShout = a_shouting ? 0.0f : _sinceShout + a_delta;
            const float speed = a_moved / a_delta;
            if (!_active) {
                if (a_onFoot && _sinceShout <= kDashWindowSeconds && speed >= kDashStartSpeed) {
                    _active = true;
                    _seconds = 0.0f;
                    _slow = 0.0f;
                }
                return _active;
            }
            _seconds += a_delta;
            _slow = speed < kDashEndSpeed ? _slow + a_delta : 0.0f;
            if (!a_onFoot || _slow >= kDashEndSeconds || _seconds >= kDashMaxSeconds) {
                _active = false;
                _sinceShout = kDashWindowSeconds + 1.0f;  // one dash per shout
            }
            return _active;
        }

        bool Active() const { return _active; }
        // While the player shouts, or a dash may still start after it: Skyrim's player has to stand free on its own
        // floor then (kDashLift), or the shout's motion can't move it.
        bool MayStart() const { return !_active && _sinceShout <= kDashWindowSeconds; }

    private:
        float _sinceShout = kDashWindowSeconds + 1.0f;
        float _seconds = 0.0f;
        float _slow = 0.0f;
        bool  _active = false;
    };

    // Where a furniture marker is in the world: its offset in the furniture's model space on the
    // furniture's 3D (world = rotate * (scale * offset) + translate, rotate as NiMatrix3's
    // entry[row][column]). Seated, Skyrim's player has its root there; its own position can stay
    // where it got on (a carriage).
    inline Pose::Vec3 MarkerInWorld(const float (&a_rotate)[3][3], const Pose::Vec3& a_translate, float a_scale, const Pose::Vec3& a_offset)
    {
        const float o[3] = { a_offset.x * a_scale, a_offset.y * a_scale, a_offset.z * a_scale };
        return { a_translate.x + a_rotate[0][0] * o[0] + a_rotate[0][1] * o[1] + a_rotate[0][2] * o[2],
            a_translate.y + a_rotate[1][0] * o[0] + a_rotate[1][1] * o[1] + a_rotate[1][2] * o[2],
            a_translate.z + a_rotate[2][0] * o[0] + a_rotate[2][1] * o[1] + a_rotate[2][2] * o[2] };
    }

    // ---- San Andreas side ----

    // San Andreas's sitting animation lowers CJ backwards from where he stands, onto a chair behind
    // him. Seated, his position is moved so his pelvis is on the seat (a furniture marker is on the
    // seat's surface) instead: by his pelvis's offset from his position, smoothed (the idle sways),
    // metres.
    class SeatMatch
    {
    public:
        static constexpr float kMaxOffset = 1.5f;      // m: further is a bad read, kept out
        static constexpr float kPelvisOverSeat = 0.12f;  // m: CJ's pelvis joint over what he sits on

        void Reset() { *this = {}; }

        void Update(bool a_valid, float a_dx, float a_dy, float a_dz, float a_seconds)
        {
            if (!a_valid || !std::isfinite(a_dx) || !std::isfinite(a_dy) || !std::isfinite(a_dz) ||
                std::hypot(a_dx, a_dy, a_dz) > kMaxOffset) {
                return;
            }
            const float k = _have ? a_seconds / (a_seconds + kSmoothing) : 1.0f;
            _x += (a_dx - _x) * k;
            _y += (a_dy - _y) * k;
            _z += (a_dz - _z) * k;
            _have = true;
        }

        bool  Have() const { return _have; }
        float X() const { return _x; }
        float Y() const { return _y; }
        float Z() const { return _z; }

        // CJ's position that puts his pelvis on a seat at a_seat (metres), once his pelvis is known;
        // a_seat itself (his feet's height there plus a_feetToPosition) before.
        Pose::Vec3 Place(const Pose::Vec3& a_seat, float a_feetToPosition) const
        {
            if (!_have) {
                return { a_seat.x, a_seat.y, a_seat.z + a_feetToPosition };
            }
            return { a_seat.x - _x, a_seat.y - _y, a_seat.z + kPelvisOverSeat - _z };
        }

    private:
        static constexpr float kSmoothing = 0.15f;  // s

        bool  _have = false;
        float _x = 0.0f;
        float _y = 0.0f;
        float _z = 0.0f;
    };

    // San Andreas heading a_current turned toward a_target by at most a_maxStep (radians), the short
    // way round; in (-pi, pi].
    inline float TurnToward(float a_current, float a_target, float a_maxStep)
    {
        float d = a_target - a_current;
        while (d <= -Pose::kPi) d += 2.0f * Pose::kPi;
        while (d > Pose::kPi) d -= 2.0f * Pose::kPi;
        float h = a_current + (d > a_maxStep ? a_maxStep : d < -a_maxStep ? -a_maxStep : d);
        while (h <= -Pose::kPi) h += 2.0f * Pose::kPi;
        while (h > Pose::kPi) h -= 2.0f * Pose::kPi;
        return h;
    }

    // What CJ's body does while he follows Skyrim's player.
    enum class Motion : std::uint8_t
    {
        Idle,
        Walk,
        Run,
        Seated,
    };

    constexpr const char* NameOf(Motion a_motion)
    {
        switch (a_motion) {
        case Motion::Walk: return "walk";
        case Motion::Run: return "run";
        case Motion::Seated: return "seated";
        default: return "idle";
        }
    }

    // Walks or runs CJ by how fast the player he follows moves. Skyrim's frames and San Andreas's
    // don't line up, so the speed is smoothed and each gait has a margin before it changes back.
    class MotionTracker
    {
    public:
        static constexpr float kWalkFrom = 0.5f;  // m/s
        static constexpr float kIdleBelow = 0.25f;
        static constexpr float kRunFrom = 3.5f;
        static constexpr float kWalkBelow = 2.8f;

        void Reset() { *this = {}; }

        // a_position: where the player he follows is, metres; a_seconds since the last call.
        Motion Update(bool a_seated, const Pose::Vec3& a_position, float a_seconds)
        {
            const float moved = std::hypot(a_position.x - _last.x, a_position.y - _last.y);
            if (_have && a_seconds > 0.0f && moved < kJump) {  // a jump is a load or a move, not a gait
                _speed += (moved / a_seconds - _speed) * (a_seconds / (a_seconds + kSmoothing));
            }
            _last = a_position;
            _have = true;
            if (a_seated) {
                _gait = Motion::Idle;
                return Motion::Seated;
            }
            switch (_gait) {
            case Motion::Run:
                _gait = _speed < kIdleBelow ? Motion::Idle : _speed < kWalkBelow ? Motion::Walk : Motion::Run;
                break;
            case Motion::Walk:
                _gait = _speed < kIdleBelow ? Motion::Idle : _speed >= kRunFrom ? Motion::Run : Motion::Walk;
                break;
            default:
                _gait = _speed >= kRunFrom ? Motion::Run : _speed >= kWalkFrom ? Motion::Walk : Motion::Idle;
                break;
            }
            return _gait;
        }

        float Speed() const { return _speed; }

    private:
        static constexpr float kSmoothing = 0.2f;  // s
        static constexpr float kJump = 5.0f;       // m

        bool      _have = false;
        Pose::Vec3 _last;
        float     _speed = 0.0f;
        Motion    _gait = Motion::Idle;
    };
}
