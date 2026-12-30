// The gestures of a homie standing about (protocol/cpp/idles.h).

#include <set>

#include "../../cpp/idles.h"
#include <doctest/doctest.h>

using namespace AhShitRim::Idles;

TEST_CASE("one with company mostly talks, one alone never does")
{
    for (const bool company : { true, false }) {
        Idler         idler(0xFF001234);
        std::set<int> seen;
        int           talks = 0, all = 0, last = -1;
        for (int i = 0; i < 60 * 600; i++) {
            const int pick = idler.Update(1.0f / 60.0f, true, false, company);
            if (pick < 0) {
                continue;
            }
            REQUIRE(pick < static_cast<int>(kGestures.size()));
            CHECK(pick != last);  // never the same one twice running
            last = pick;
            seen.insert(pick);
            all++;
            talks += kGestures[static_cast<std::size_t>(pick)].talk ? 1 : 0;
        }
        CHECK(all > 600 / (company ? kTalkMost : kAloneMost));
        CHECK(all < 600 / (company ? kTalkLeast : kAloneLeast));
        CHECK(seen.size() >= 5);
        if (company) {
            CHECK(talks * 10 > all * 6);
        } else {
            CHECK(talks == 0);
        }
    }
}

TEST_CASE("none while he moves or fights, and not at once when he stops")
{
    Idler idler(7);
    for (int i = 0; i < 6000; i++) {
        CHECK(idler.Update(0.1f, false, false, true) == -1);
    }
    for (float t = 0.0f; t < kTalkLeast - 0.1f; t += 0.1f) {
        CHECK(idler.Update(0.1f, true, false, true) == -1);
    }
}

TEST_CASE("the next waits until the last has played")
{
    Idler idler(7);
    for (int i = 0; i < 600; i++) {
        CHECK(idler.Update(0.1f, true, true, true) == -1);
    }
}

TEST_CASE("no two homies in step")
{
    Idler a(0xFF000801), b(0xFF000802);
    int   together = 0, all = 0;
    for (int i = 0; i < 60 * 300; i++) {
        const bool x = a.Update(1.0f / 60.0f, true, false, true) >= 0, y = b.Update(1.0f / 60.0f, true, false, true) >= 0;
        together += x && y ? 1 : 0;
        all += x ? 1 : 0;
    }
    CHECK(together * 4 < all);
}
