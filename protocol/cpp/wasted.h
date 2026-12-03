// Wasted (v11, as San Andreas plays it since v14), the game-free half: the sequence that plays when the player's health runs out while
// CJ has the player, and which temple the player wakes in afterwards. Header-only and free of game
// types, so the protocol tests cover it; the SKSE plugin (skse/src/player/Vitals.cpp) feeds it.
//
// Skyrim's player is made essential while CJ has it, so at 0 health it bleeds out instead of dying.
// Dying plays San Andreas's own (CGameLogic's timing): CJ falls dead on his front, and once he lies
// still its death camera rises over him and "wasted" comes up, then the screen fades to black, the text with it, the player is taken to the
// temple of the hold it fell in, and comes to there at full health, 100 gold lighter, as the screen
// fades back in.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace AhShitRim::Wasted
{
    // ---- Where the player wakes ----

    enum class Temple
    {
        Kynareth,  // Whiterun
        Mara,      // Riften
        Divines,   // Solitude
        Talos,     // Windhelm
        Dibella,   // Markarth
    };

    struct TempleInfo
    {
        Temple                     id;
        const char*                name;
        const char*                cell;    // the interior cell's editor id, for `coc`
        std::array<std::uint32_t, 6> locations;  // the holds' and their cities' locations (Skyrim.esm LCTN) that belong to it; 0 ends the list
    };

    // By form id, not name: a translated Skyrim names them in its own language. The small holds (Hjaalmarch, the Pale,
    // Winterhold, Falkreath) go to the nearest of the five. Every city's location is in its hold's (PNAM), and so is
    // anything in the city, so the walk up from the player's location reaches one of these.
    inline constexpr std::array<TempleInfo, 5> kTemples = { {
        // WhiterunHoldLocation, WhiterunLocation, FalkreathHoldLocation, FalkreathLocation
        { Temple::Kynareth, "Temple of Kynareth", "WhiterunTempleofKynareth", { 0x00016772, 0x00018A56, 0x0001676F, 0x00018A49, 0, 0 } },
        // RiftHoldLocation, RiftenLocation
        { Temple::Mara, "Temple of Mara", "RiftenTempleofMara", { 0x0001676C, 0x00018A58, 0, 0, 0, 0 } },
        // HaafingarHoldLocation, SolitudeLocation, HjaalmarchHoldLocation, MorthalLocation
        { Temple::Divines, "Temple of the Divines", "SolitudeTempleoftheDivines", { 0x00016770, 0x00018A5A, 0x0001676E, 0x00018A53, 0, 0 } },
        // EastmarchHoldLocation, WindhelmLocation, PaleHoldLocation, DawnstarLocation, WinterholdHoldLocation, WinterholdLocation
        { Temple::Talos, "Temple of Talos", "WindhelmTempleofTalos", { 0x0001676A, 0x00018A57, 0x0001676D, 0x00018A50, 0x0001676B, 0x00018A51 } },
        // ReachHoldLocation, MarkarthLocation
        { Temple::Dibella, "Temple of Dibella", "MarkarthTempleofDibella", { 0x00016769, 0x00018A59, 0, 0, 0, 0 } },
    } };

    inline const TempleInfo& Info(Temple a_temple) { return kTemples[static_cast<std::size_t>(a_temple)]; }

    // The temple of a location (its form id: a hold's or a city's), or nullptr.
    constexpr const TempleInfo* ForLocation(std::uint32_t a_location)
    {
        for (const auto& temple : kTemples) {
            for (const auto location : temple.locations) {
                if (location && location == a_location) {
                    return &temple;
                }
            }
        }
        return nullptr;
    }

    // ---- The sequence ----

    enum class Phase
    {
        Idle,
        Falling, // CJ falls, under the camera he had
        Dying,   // he lies dead, the death camera rises, "wasted"
        Fading,  // to black, "wasted" too
        Moving,  // black, waiting for the player to be at the temple
        Waking,  // full health again, fading back in
    };

    enum class Action
    {
        None,
        Begin,   // CJ falls
        Wasted,  // "wasted" comes up, a moment after the death camera
        Move,    // take the player to the temple
        Revive,  // full health, the fee, bleedout over
        Done,
    };

    // San Andreas's own: its die animation before the player counts as dead, then (CGameLogic::Update)
    // 3 s before the fade, a 3 s fade out, a 2 s fade in. The fall and the text's delay as a
    // recording of San Andreas shows them.
    struct Timing
    {
        float fall = 1.25f;      // he lands, then the camera cuts to above him
        float textDelay = 0.6f;  // the cut, then "wasted"
        float dying = 3.0f;
        float fadeOut = 3.0f;
        float moveTimeout = 12.0f;  // the temple never came: wake where the player fell
        float wake = 2.0f;          // the fade back in
    };

    // What to show this frame; the sequence runs on real seconds.
    struct Frame
    {
        Action action = Action::None;
        bool   active = false;  // the player can't act
        bool   down = false;    // CJ falls and lies dead: San Andreas gets kInputWasted
        bool   camera = false;  // San Andreas's death camera over him: kInputWastedCamera
        float  fade = 0.0f;     // 0..1 black over everything, "wasted" included
    };

    // How long "wasted" stays up, from Action::Wasted: until the screen is black.
    inline float TextSeconds(const Timing& a_timing = {}) { return a_timing.dying - a_timing.textDelay + a_timing.fadeOut; }

    class Sequence
    {
    public:
        explicit Sequence(Timing a_timing = {}) : _t(a_timing) {}

        Phase GetPhase() const { return _phase; }
        bool  Running() const { return _phase != Phase::Idle; }

        Frame Start()
        {
            _phase = Phase::Falling;
            _time = 0.0f;
            Frame f = Shape(0.0f);
            f.action = Action::Begin;
            return f;
        }

        // a_delta real seconds; a_arrived: the player stands at the temple (or there is nowhere to go),
        // only looked at once Move has been asked for.
        Frame Tick(float a_delta, bool a_arrived)
        {
            if (_phase == Phase::Idle) {
                return {};
            }
            _time += a_delta;
            Action action = Action::None;
            switch (_phase) {
            case Phase::Falling:
                if (_time >= _t.fall) {
                    _phase = Phase::Dying;
                    _time = 0.0f;
                }
                break;
            case Phase::Dying:
                if (_time >= _t.textDelay && _time - a_delta < _t.textDelay) {
                    action = Action::Wasted;
                }
                if (_time >= _t.dying) {
                    _phase = Phase::Fading;
                    _time = 0.0f;
                }
                break;
            case Phase::Fading:
                if (_time >= _t.fadeOut) {
                    _phase = Phase::Moving;
                    _time = 0.0f;
                    action = Action::Move;
                }
                break;
            case Phase::Moving:
                if (a_arrived || _time >= _t.moveTimeout) {
                    _phase = Phase::Waking;
                    _time = 0.0f;
                    action = Action::Revive;
                }
                break;
            case Phase::Waking:
                if (_time >= _t.wake) {
                    _phase = Phase::Idle;
                    Frame done;
                    done.action = Action::Done;
                    return done;
                }
                break;
            default: break;
            }
            Frame f = Shape(_time);
            f.action = action;
            return f;
        }

        void Cancel() { _phase = Phase::Idle; }

    private:
        Frame Shape(float a_time) const
        {
            Frame f;
            f.active = _phase != Phase::Idle && _phase != Phase::Waking;
            f.camera = _phase == Phase::Dying || _phase == Phase::Fading;
            f.down = f.camera || _phase == Phase::Falling;
            switch (_phase) {
            case Phase::Fading:
                f.fade = (std::min)(a_time / _t.fadeOut, 1.0f);
                break;
            case Phase::Moving:
                f.fade = 1.0f;
                break;
            case Phase::Waking:
                f.fade = 1.0f - (std::min)(a_time / _t.wake, 1.0f);
                break;
            default: break;
            }
            return f;
        }

        Timing _t;
        Phase  _phase = Phase::Idle;
        float  _time = 0.0f;
    };
}
