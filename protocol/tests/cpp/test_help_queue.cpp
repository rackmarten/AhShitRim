#include <doctest/doctest.h>

#include <string>

#include "../../cpp/help_queue.h"

using namespace AhShitRim::HudHelp;

namespace
{
    // Seconds in 60 fps frames; how many messages started.
    int Run(Queue& a_queue, float a_seconds)
    {
        int started = 0;
        for (int i = 0; i < static_cast<int>(a_seconds * 60.0f); i++) {
            started += a_queue.Tick(1.0f / 60.0f) ? 1 : 0;
        }
        return started;
    }
}

TEST_CASE("help box: one message fades in, holds and goes")
{
    Queue queue;
    CHECK(queue.Alpha() == 0.0f);
    CHECK(queue.Add({ "Cheat activated", 4.0f }));
    CHECK(Run(queue, 1.0f) == 0);
    CHECK(queue.Text() == "Cheat activated");
    CHECK(queue.Alpha() == doctest::Approx(1.0f));
    Run(queue, 4.0f);
    CHECK_FALSE(queue.Showing());
    CHECK(queue.Alpha() == 0.0f);
    CHECK_FALSE(queue.Add({ "", 4.0f }));
}

TEST_CASE("help box: the autosave of a wait doesn't take the place of the attack it comes with")
{
    Queue queue;
    CHECK(queue.Add({ "Grove Street's turf at Embershard is under attack!", 8.0f, Kind::News }));
    CHECK_FALSE(queue.Add({ "Autosaving...", 6.0f, Kind::Notice }));  // the same frame
    CHECK(queue.Text() == "Grove Street's turf at Embershard is under attack!");
    Run(queue, 3.5f);
    CHECK(queue.Text() == "Grove Street's turf at Embershard is under attack!");
    CHECK(Run(queue, 1.0f) == 1);
    CHECK(queue.Text() == "Autosaving...");
    Run(queue, 7.0f);
    CHECK_FALSE(queue.Showing());
}

TEST_CASE("help box: news goes before the notices that wait, in the order it came")
{
    Queue queue;
    queue.Add({ "Autosaving...", 6.0f, Kind::Notice });
    queue.Add({ "The Jarl wants to see you.", 6.0f, Kind::Notice });
    queue.Add({ "Grove Street lost Embershard.", 8.0f, Kind::News });
    queue.Add({ "Grove Street runs Whiterun.", 8.0f, Kind::News });
    CHECK(queue.Text() == "Autosaving...");
    Run(queue, 2.6f);
    CHECK(queue.Text() == "Grove Street lost Embershard.");
    Run(queue, 4.1f);
    CHECK(queue.Text() == "Grove Street runs Whiterun.");
    Run(queue, 4.1f);
    CHECK(queue.Text() == "The Jarl wants to see you.");
    CHECK(queue.Waiting() == 0);
}

TEST_CASE("help box: a key's answer shows at once, and the news it cut short comes back")
{
    Queue queue;
    queue.Add({ "Turf defended.", 8.0f, Kind::News });
    Run(queue, 1.0f);
    CHECK(queue.Add({ "Cheat activated", 4.0f }));
    CHECK(queue.Text() == "Cheat activated");
    CHECK(queue.Add({ "Cheat deactivated", 4.0f }));  // the last answer is the one that counts
    CHECK(queue.Waiting() == 1);
    CHECK(Run(queue, 4.5f) == 1);
    CHECK(queue.Text() == "Turf defended.");
    Run(queue, 5.0f);
    queue.Add({ "Cheat activated", 4.0f });  // it was up long enough to read
    CHECK(queue.Waiting() == 0);
}

TEST_CASE("help box: a notice a key's answer cut short comes back after the news that waits")
{
    Queue queue;
    queue.Add({ "Autosaving...", 6.0f, Kind::Notice });
    queue.Add({ "Grove Street lost Embershard.", 8.0f, Kind::News });
    Run(queue, 1.0f);
    CHECK(queue.Add({ "You cannot wait in the air.", 6.0f }));
    Run(queue, 6.5f);
    CHECK(queue.Text() == "Grove Street lost Embershard.");
    Run(queue, 4.1f);
    CHECK(queue.Text() == "Autosaving...");
}

TEST_CASE("help box: the same message twice waits once, and a flood drops the oldest notices, never the news")
{
    Queue queue;
    queue.Add({ "Autosaving...", 6.0f, Kind::Notice });
    Run(queue, 1.0f);
    CHECK(queue.Add({ "Autosaving...", 6.0f, Kind::Notice }));  // starts over
    queue.Add({ "Grove Street took Embershard.", 6.0f, Kind::News });
    CHECK_FALSE(queue.Add({ "Grove Street took Embershard.", 6.0f, Kind::News }));
    CHECK(queue.Waiting() == 1);
    for (int i = 0; i < 50; i++) {
        queue.Add({ "Iron Ore added " + std::to_string(i), 6.0f, Kind::Notice });
    }
    CHECK(queue.Waiting() == kMostWaiting);
    Run(queue, 2.6f);
    CHECK(queue.Text() == "Grove Street took Embershard.");
    Run(queue, 4.1f);
    CHECK(queue.Text() == "Iron Ore added 43");
    queue.Clear();
    CHECK_FALSE(queue.Showing());
    CHECK(queue.Waiting() == 0);
}
