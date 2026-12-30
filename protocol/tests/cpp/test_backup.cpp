// The homies who come when CJ fights on Grove Street's turf (protocol/cpp/backup.h).

#include "../../cpp/backup.h"
#include <doctest/doctest.h>

using namespace AhShitRim::Backup;
using Do = Call::Do;

namespace
{
    // a_seconds of play in steps of a tenth; the first thing asked for, or Nothing.
    Do Play(Call& a_call, float a_seconds, bool a_ours, Foes a_foes, bool a_about = false)
    {
        for (float t = 0.0f; t < a_seconds; t += 0.1f) {
            if (const auto what = a_call.Update(0.1f, a_ours, a_foes, a_about); what != Do::Nothing) {
                return what;
            }
        }
        return Do::Nothing;
    }
    constexpr Foes kBandit{ 1, 0 };
    constexpr Foes kNobody{};
}

TEST_CASE("one wolf is nothing to shout about, a pack or a bandit is")
{
    CHECK_FALSE(Worth({ 0, 0 }));
    CHECK_FALSE(Worth({ 0, 1 }));
    CHECK(Worth({ 0, 2 }));
    CHECK(Worth({ 1, 0 }));
    CHECK(Small(true, 22.0f));         // a wolf
    CHECK_FALSE(Small(true, 460.0f));  // a frost troll, an animal by Skyrim's keywords
    CHECK_FALSE(Small(false, 50.0f));  // a bandit
}

TEST_CASE("the homies already round CJ count, and there's only so much room")
{
    CHECK(Count(0, 24) == kMost);
    CHECK(Count(2, 24) == kMost - 2);
    CHECK(Count(7, 24) == 0);
    CHECK(Count(0, 1) == 1);
    CHECK(Count(0, -3) == 0);
    CHECK(Count(0, 24, 0) == 0);
}

TEST_CASE("they come a moment into a fight on the turf, once, and it is over some seconds after the last foe")
{
    Call call;
    CHECK(Play(call, kHeardAfter - 0.5f, true, kBandit) == Do::Nothing);
    CHECK(Play(call, 1.0f, true, kBandit) == Do::Come);
    CHECK(call.Out());
    CHECK(Play(call, 60.0f, true, kBandit) == Do::Nothing);
    CHECK(Play(call, kOverAfter - 1.0f, true, kNobody) == Do::Nothing);
    CHECK(Play(call, 1.0f, true, kBandit) == Do::Nothing);  // another turned up: it goes on
    CHECK(Play(call, kOverAfter + 0.5f, true, kNobody) == Do::Over);
    CHECK_FALSE(call.Out());
}

TEST_CASE("nobody comes off the turf, but those who came see it through there")
{
    Call call;
    CHECK(Play(call, 30.0f, false, kBandit) == Do::Nothing);
    CHECK(Play(call, 5.0f, true, kBandit) == Do::Come);
    CHECK(Play(call, 30.0f, false, kBandit) == Do::Nothing);
    CHECK(Play(call, 30.0f, false, { 0, 1 }) == Do::Nothing);  // down to one wolf
    CHECK(Play(call, 10.0f, false, kNobody) == Do::Over);
}

TEST_CASE("a foe out of sight for a moment is the same fight, a longer while a new one")
{
    Call call;
    CHECK(Play(call, 2.0f, true, kBandit) == Do::Nothing);
    CHECK(Play(call, 1.0f, true, kNobody) == Do::Nothing);
    CHECK(Play(call, 1.0f, true, kBandit) == Do::Come);
    Call other;
    CHECK(Play(other, 2.0f, true, kBandit) == Do::Nothing);
    CHECK(Play(other, kForgetAfter + 0.5f, true, kNobody) == Do::Nothing);
    CHECK(Play(other, 1.0f, true, kBandit) == Do::Nothing);
}

TEST_CASE("the next call waits its rest, a shorter one when nobody could come")
{
    Call call;
    CHECK(Play(call, 5.0f, true, kBandit) == Do::Come);
    CHECK(Play(call, 20.0f, true, kNobody) == Do::Over);
    CHECK(Play(call, 100.0f, true, kBandit) == Do::Nothing);
    CHECK(Play(call, 100.0f, true, kBandit) == Do::Come);
    call.Nobody();
    CHECK_FALSE(call.Out());
    CHECK(Play(call, 10.0f, true, kBandit) == Do::Nothing);
    CHECK(Play(call, 10.0f, true, kBandit) == Do::Come);
}

TEST_CASE("those still about are at it again at once, and the rest for new ones goes on")
{
    Call call;
    CHECK(Play(call, 5.0f, true, kBandit) == Do::Come);
    CHECK(call.Fresh());
    CHECK(Play(call, 20.0f, true, kNobody, true) == Do::Over);
    CHECK(Play(call, kHeardAfter - 0.5f, true, kBandit, true) == Do::Nothing);
    CHECK(Play(call, 1.0f, true, kBandit, true) == Do::Come);
    CHECK_FALSE(call.Fresh());
    CHECK(Play(call, 20.0f, true, kNobody, true) == Do::Over);
    CHECK(Play(call, 60.0f, true, kBandit) == Do::Nothing);  // they have gone: nobody new before the rest is over
    CHECK(Play(call, kRest, true, kBandit) == Do::Come);
    CHECK(call.Fresh());
}

TEST_CASE("CJ gone elsewhere, the fight is over without a word and the rest goes on")
{
    Call call;
    CHECK(Play(call, 5.0f, true, kBandit) == Do::Come);
    call.Off();
    CHECK_FALSE(call.Out());
    CHECK(Play(call, 60.0f, true, kBandit) == Do::Nothing);
}
