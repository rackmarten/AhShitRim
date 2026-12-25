// What a homie does while he stands about (docs/DESIGN.md, Grove Street crew, "Standing about"), the game-free half: San
// Andreas's own gestures played over his idle now and then, the gang's talk with someone beside him, else the ones its
// player does when left standing. Header-only and free of game types, so the protocol tests cover it. San Andreas's half
// is sa/src/crew_puppets.cpp.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace AhShitRim::Idles
{
    struct Gesture
    {
        const char* block;  // the animation file
        const char* name;
        bool        talk;   // with company, else on his own
    };

    inline constexpr std::array<Gesture, 14> kGestures = { {
        { "gangs", "prtial_gngtlkA", true },
        { "gangs", "prtial_gngtlkB", true },
        { "gangs", "prtial_gngtlkC", true },
        { "gangs", "prtial_gngtlkD", true },
        { "gangs", "prtial_gngtlkE", true },
        { "gangs", "prtial_gngtlkF", true },
        { "gangs", "prtial_gngtlkG", true },
        { "gangs", "prtial_gngtlkH", true },
        { "playidles", "shift", false },
        { "playidles", "shldr", false },
        { "playidles", "stretch", false },
        { "playidles", "strleg", false },
        { "playidles", "time", false },
        { "ped", "XPRESSscratch", false },
    } };

    inline constexpr float kCompany = 4.0f;                       // metres: someone this near is talked to
    inline constexpr float kTalkLeast = 1.5f, kTalkMost = 9.0f;   // seconds between two gestures in company
    inline constexpr float kAloneLeast = 5.0f, kAloneMost = 16.0f;  // and alone
    inline constexpr float kAsideShare = 0.2f;                    // in company, how often it's one of his own anyway

    // One homie's gestures. a_seed: his id, so no two stand in step.
    class Idler
    {
    public:
        Idler() : Idler(1) {}
        explicit Idler(std::uint32_t a_seed) : _seed(a_seed * 2654435761u | 1u) {}

        // A frame: the gesture to start now (an index into kGestures), or -1. a_standing: he stands with nothing to do;
        // a_busy: the last gesture is still playing.
        int Update(float a_seconds, bool a_standing, bool a_busy, bool a_company)
        {
            if (!a_standing) {
                _wait = -1.0f;
                return -1;
            }
            if (_wait < 0.0f) {
                _wait = Wait(a_company);
            }
            if (a_busy) {
                return -1;
            }
            _wait -= a_seconds;
            if (_wait > 0.0f) {
                return -1;
            }
            _wait = Wait(a_company);
            const bool talk = a_company && Next() >= kAsideShare;
            int        fits = 0;
            for (std::size_t i = 0; i < kGestures.size(); i++) {
                fits += kGestures[i].talk == talk && static_cast<int>(i) != _last ? 1 : 0;
            }
            int pick = static_cast<int>(Next() * static_cast<float>(fits));
            for (std::size_t i = 0; i < kGestures.size(); i++) {
                if (kGestures[i].talk == talk && static_cast<int>(i) != _last && pick-- == 0) {
                    return _last = static_cast<int>(i);
                }
            }
            return -1;
        }

    private:
        float Next()
        {
            _seed = _seed * 1664525u + 1013904223u;
            return static_cast<float>((_seed >> 8) & 0xFFFF) / 65536.0f;
        }
        float Wait(bool a_company) { return a_company ? kTalkLeast + (kTalkMost - kTalkLeast) * Next() : kAloneLeast + (kAloneMost - kAloneLeast) * Next(); }

        std::uint32_t _seed;
        float         _wait = -1.0f;
        int           _last = -1;
    };
}
