#include <doctest/doctest.h>

#include "../../cpp/light_hold.h"

using AhShitRim::LightHold::Hold;

namespace
{
    const int kMine = 0;
    const int kInn = 1;
}

TEST_CASE("lights may be added until a load screen opens")
{
    Hold hold;
    CHECK(hold.MayAdd());
    CHECK_FALSE(hold.Frame(&kMine, false, true));
    CHECK(hold.MayAdd());
}

TEST_CASE("a load screen keeps them out until it has closed with the player in a cell")
{
    Hold hold;
    hold.Added(&kMine);
    hold.LoadScreen();
    CHECK_FALSE(hold.MayAdd());                     // from the moment it opens
    CHECK_FALSE(hold.Frame(&kMine, true, true));    // loading, the old cell still there
    CHECK_FALSE(hold.MayAdd());
    CHECK_FALSE(hold.Frame(nullptr, true, false));  // between cells
    CHECK_FALSE(hold.Frame(nullptr, false, false)); // closed, no cell yet
    CHECK_FALSE(hold.MayAdd());
    CHECK_FALSE(hold.Frame(&kInn, false, true));    // there: nothing left to take out
    CHECK(hold.MayAdd());
    CHECK_FALSE(hold.Held());
}

TEST_CASE("rooms that change with no load screen take them out for a frame")
{
    Hold hold;
    hold.Added(&kMine);
    CHECK_FALSE(hold.Frame(&kMine, false, true));
    CHECK(hold.Frame(&kInn, false, true));
    CHECK_FALSE(hold.MayAdd());                   // not in the same frame
    CHECK_FALSE(hold.Frame(&kInn, false, true));  // once
    CHECK(hold.MayAdd());
    hold.Added(&kInn);
    CHECK_FALSE(hold.Frame(&kInn, false, true));
}

TEST_CASE("with no light there the rooms don't matter")
{
    Hold hold;
    CHECK_FALSE(hold.Frame(&kMine, false, true));
    CHECK_FALSE(hold.Frame(&kInn, false, true));
    CHECK(hold.MayAdd());
}

TEST_CASE("a light added in the open, with no rooms, goes out too once there are some")
{
    Hold hold;
    hold.Added(nullptr);
    CHECK_FALSE(hold.Frame(nullptr, false, true));
    CHECK(hold.Frame(&kInn, false, true));
}
