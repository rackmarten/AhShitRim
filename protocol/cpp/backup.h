// The homies who come when CJ gets in a fight on Grove Street's turf (docs/DESIGN.md, Grove Street crew, "Backup"), the
// game-free half: whether what CJ fights is worth it, when they have heard it, how many come and when it is over.
// Header-only and free of game types, so the protocol tests cover it. Skyrim's half is skse/src/player/Homies.cpp.

#pragma once

#include <algorithm>

namespace AhShitRim::Backup
{
    inline constexpr int   kMost = 3;             // so many homies round CJ in a fight, those already there counted ([Crew] BackupHomies)
    inline constexpr float kNear = 40.0f;         // metres from CJ a homie counts as already there
    inline constexpr float kHeardAfter = 2.5f;    // seconds into the fight they are on their way
    inline constexpr float kForgetAfter = 3.0f;   // seconds without a foe before a fight they weren't called to is forgotten
    inline constexpr float kOverAfter = 8.0f;     // seconds without a foe before they take it as over
    inline constexpr float kRest = 180.0f;        // seconds of play from one call to the next that brings anyone new
    inline constexpr float kTryFor = 12.0f;       // seconds a spot out of view is looked for before they give up
    inline constexpr float kStayFor = 90.0f;      // seconds they hang about after it, then go once out of view...
    inline constexpr float kGoneFrom = 60.0f;     // ...or at once when CJ is this many metres off

    // Who fights CJ or his crew now. A hold's guards aren't counted: the wanted level is CJ's own business.
    struct Foes
    {
        int people = 0;   // and draugr, dragons, trolls, bears: anything but a small animal (Small)
        int animals = 0;  // the small ones
    };

    // Whether a foe is a wolf, a skeever or the like. Skyrim's animals (ActorTypeAnimal) take in trolls, bears and sabre cats too,
    // of 200 health and more.
    constexpr bool Small(bool a_animal, float a_health) { return a_animal && a_health < 100.0f; }

    // One wolf is nothing to shout about.
    constexpr bool Worth(const Foes& a_foes) { return a_foes.people > 0 || a_foes.animals >= 2; }

    // How many come, with a_there homies round CJ already and a_room more that San Andreas can play.
    constexpr int Count(int a_there, int a_room, int a_most = kMost) { return std::clamp(a_most - a_there, 0, (std::max)(0, a_room)); }

    class Call
    {
    public:
        enum class Do
        {
            Nothing,
            Come,  // they have heard it
            Over,  // the fight they came to is over
        };

        // a_ours: CJ is on foot on green ground with no counter-attack's fight on (its homies are at it). a_about: some who came
        // to an earlier fight still hang about: they're at it again at any time, the rest is only for new ones (Fresh). a_seconds
        // of play.
        Do Update(float a_seconds, bool a_ours, const Foes& a_foes, bool a_about = false)
        {
            _rest = (std::max)(0.0f, _rest - a_seconds);
            const bool fight = Worth(a_foes);
            if (_out) {
                // Followed off the turf or down to the last wolf, they see it through.
                _quiet = a_foes.people > 0 || a_foes.animals > 0 ? 0.0f : _quiet + a_seconds;
                if (_quiet < kOverAfter) {
                    return Do::Nothing;
                }
                _out = false;
                _fought = _quiet = 0.0f;
                return Do::Over;
            }
            if (!a_ours) {
                _fought = _quiet = 0.0f;
                return Do::Nothing;
            }
            if (!fight) {
                // A foe out of sight for a moment is still the same fight.
                _quiet += a_seconds;
                if (_quiet >= kForgetAfter) {
                    _fought = 0.0f;
                }
                return Do::Nothing;
            }
            _quiet = 0.0f;
            _fought += a_seconds;
            if (_fought < kHeardAfter || (_rest > 0.0f && !a_about)) {
                return Do::Nothing;
            }
            _out = true;
            _fresh = _rest <= 0.0f;
            if (_fresh) {
                _rest = kRest;
            }
            return Do::Come;
        }

        // Nobody could come (no spot out of view, enough of them there): asked again a little later, not after the whole rest.
        void Nobody()
        {
            _out = false;
            _fought = 0.0f;
            _rest = 15.0f;
        }

        // CJ is elsewhere, or Skyrim has the player: that fight is over, the rest till the next call goes on.
        void Off()
        {
            _out = false;
            _fought = _quiet = 0.0f;
        }

        bool Out() const { return _out; }
        // Whether the last call brings new ones too, not only those still about.
        bool Fresh() const { return _fresh; }

    private:
        float _fought = 0.0f, _quiet = 0.0f, _rest = 0.0f;
        bool  _out = false;
        bool  _fresh = false;
    };
}
