// San Andreas's help box holds one message and a new one takes its place. Skyrim and the mod often have several at once
// (Skyrim autosaves on a wait or a fast travel, and says so in the frame the turf says it was attacked meanwhile), so
// they take turns here and none is lost. Header-only and free of game types, so the protocol tests cover it;
// skse/src/hud/SaHud.cpp draws what shows and beeps as each one starts.

#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <string>

namespace AhShitRim::HudHelp
{
    enum class Kind
    {
        Notice,  // Skyrim's own notifications (but its answers, HudMessages::Answers): last in line, and shorter when something waits behind them
        News,    // what happened to CJ or Grove Street: goes before the waiting notices
        Reply,   // the answer to a key: shows at once, and the news or notice it cut short comes back after it
    };

    struct Message
    {
        std::string text;
        float       hold = 0.0f;  // seconds at full before fading out
        Kind        kind = Kind::Reply;
    };

    inline constexpr float       kFadeIn = 0.25f, kFadeOut = 0.5f;
    inline constexpr float       kNoticeAtLeast = 2.5f, kNewsAtLeast = 4.0f;  // seconds, when another one waits
    inline constexpr std::size_t kMostWaiting = 8;                            // a mod that floods Skyrim's notifications: the oldest go

    class Queue
    {
    public:
        // Whether a_message shows now (its beep); else it waits its turn.
        bool Add(Message a_message)
        {
            if (a_message.text.empty() || !(a_message.hold > 0.0f)) {
                return false;
            }
            if (!Showing()) {
                return Start(std::move(a_message));
            }
            if (a_message.kind == Kind::Reply) {
                if (_now.kind != Kind::Reply && _age < AtLeast(_now)) {
                    // News before all, a notice after the news that waits.
                    _waiting.insert(_now.kind == Kind::News ? _waiting.begin() : FirstNotice(), std::move(_now));
                }
                return Start(std::move(a_message));
            }
            if (a_message.text == _now.text && _waiting.empty()) {
                return Start(std::move(a_message));  // said again: it starts over, as San Andreas's does
            }
            if (std::any_of(_waiting.begin(), _waiting.end(), [&](const Message& a_other) { return a_other.text == a_message.text; })) {
                return false;
            }
            _waiting.insert(a_message.kind == Kind::News ? FirstNotice() : _waiting.end(), std::move(a_message));
            if (_waiting.size() > kMostWaiting) {
                const auto notice = FirstNotice();
                _waiting.erase(notice != _waiting.end() ? notice : _waiting.begin());
            }
            return false;
        }

        // A frame of a_delta seconds. Whether the next one starts now (its beep).
        bool Tick(float a_delta)
        {
            if (!Showing()) {
                return false;
            }
            _age += a_delta;
            const bool over = _age > kFadeIn + _now.hold + kFadeOut;
            if (!_waiting.empty() && (over || _age >= AtLeast(_now))) {
                auto next = std::move(_waiting.front());
                _waiting.pop_front();
                return Start(std::move(next));
            }
            if (over) {
                _now.hold = 0.0f;
            }
            return false;
        }

        void Clear()
        {
            _now.hold = 0.0f;
            _waiting.clear();
        }

        bool               Showing() const { return _now.hold > 0.0f; }
        const std::string& Text() const { return _now.text; }
        std::size_t        Waiting() const { return _waiting.size(); }

        float Alpha() const
        {
            if (!Showing()) {
                return 0.0f;
            }
            return _age < kFadeIn ? _age / kFadeIn : std::clamp(1.0f - (_age - kFadeIn - _now.hold) / kFadeOut, 0.0f, 1.0f);
        }

    private:
        static float AtLeast(const Message& a_message)
        {
            const float whole = kFadeIn + a_message.hold;
            return a_message.kind == Kind::Reply ? whole : (std::min)(whole, a_message.kind == Kind::News ? kNewsAtLeast : kNoticeAtLeast);
        }

        std::deque<Message>::iterator FirstNotice()
        {
            return std::find_if(_waiting.begin(), _waiting.end(), [](const Message& a_other) { return a_other.kind == Kind::Notice; });
        }

        bool Start(Message a_message)
        {
            _now = std::move(a_message);
            _age = 0.0f;
            return true;
        }

        Message             _now;
        float               _age = 0.0f;
        std::deque<Message> _waiting;
    };
}
