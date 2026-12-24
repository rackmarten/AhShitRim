#include <doctest/doctest.h>

#include "../../cpp/cleo_scripts.h"

#include <cstring>

TEST_CASE("cleo switch: off unless the ini says 1, true, on or yes")
{
    CHECK_FALSE(CleoScripts::Enabled(""));  // the default: no key
    CHECK_FALSE(CleoScripts::Enabled("0"));
    CHECK_FALSE(CleoScripts::Enabled("off"));
    CHECK_FALSE(CleoScripts::Enabled("2"));
    CHECK_FALSE(CleoScripts::Enabled("maybe"));
    CHECK(CleoScripts::Enabled("1"));
    CHECK(CleoScripts::Enabled("True"));
    CHECK(CleoScripts::Enabled(" ON "));
    CHECK(CleoScripts::Enabled("yes"));
}

TEST_CASE("cleo switch: the scripts run only with the switch on, CJ handed the player, no pause and no Wasted")
{
    CHECK(CleoScripts::ShouldRun(true, true, false, false));
    CHECK_FALSE(CleoScripts::ShouldRun(false, true, false, false));  // off: today's behaviour
    CHECK_FALSE(CleoScripts::ShouldRun(true, false, false, false));
    CHECK_FALSE(CleoScripts::ShouldRun(true, true, true, false));
    CHECK_FALSE(CleoScripts::ShouldRun(true, true, false, true));
}

TEST_CASE("cleo scripts: the game's main and mission scripts are never the player's own")
{
    const CleoScripts::Block main{ 0x1000000, 200000 };
    const CleoScripts::Block mission{ 0x1100000, 69000 };
    CHECK_FALSE(CleoScripts::IsCustom(0x1000000, main, mission));  // the main script starts at its block's start
    CHECK_FALSE(CleoScripts::IsCustom(0x1000000 + 199999, main, mission));
    CHECK_FALSE(CleoScripts::IsCustom(0x1100000 + 10, main, mission));
    CHECK_FALSE(CleoScripts::IsCustom(0, main, mission));         // no code
    CHECK(CleoScripts::IsCustom(0x1000000 + 200000, main, mission));  // one byte past the block
    CHECK(CleoScripts::IsCustom(0x5000000, main, mission));
}

TEST_CASE("cleo scripts: a name of 8 characters needs no NUL")
{
    char name[8];
    std::memcpy(name, "dance\0\0\0", 8);
    CHECK(CleoScripts::NameOf(name) == "dance");
    std::memcpy(name, "abcdefgh", 8);
    CHECK(CleoScripts::NameOf(name) == "abcdefgh");
    std::memset(name, 0, 8);
    CHECK(CleoScripts::NameOf(name).empty());
}

TEST_CASE("cleo scripts: a script is logged at its first frame only, and one that failed isn't run again")
{
    CleoScripts::Roster roster;
    roster.BeginFrame();
    CHECK(roster.Seen(0x100, 0x900).first);
    CHECK(roster.Seen(0x200, 0xA00).first);
    roster.EndFrame();
    CHECK(roster.Count() == 2);

    roster.BeginFrame();
    auto again = roster.Seen(0x100, 0x900);
    CHECK_FALSE(again.first);
    CHECK_FALSE(again.failed);
    roster.Fail(0x100, 0x900);
    roster.Seen(0x200, 0xA00);
    roster.EndFrame();

    roster.BeginFrame();
    CHECK(roster.Seen(0x100, 0x900).failed);
    CHECK_FALSE(roster.Seen(0x200, 0xA00).failed);
    roster.EndFrame();
}

TEST_CASE("cleo scripts: a script that ended and one started in its place are told apart")
{
    CleoScripts::Roster roster;
    roster.BeginFrame();
    roster.Seen(0x100, 0x900);
    roster.EndFrame();
    roster.Fail(0x100, 0x900);

    roster.BeginFrame();  // it ended: not in this frame's list
    roster.EndFrame();
    CHECK(roster.Count() == 0);

    roster.BeginFrame();  // a new script at the same address
    const auto verdict = roster.Seen(0x100, 0x900);
    CHECK(verdict.first);
    CHECK_FALSE(verdict.failed);
    roster.EndFrame();
    roster.Clear();
    CHECK(roster.Count() == 0);
}
