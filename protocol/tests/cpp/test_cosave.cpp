#include <doctest/doctest.h>

#include "../../cpp/cosave.h"

using namespace AhShitRim::Cosave;

namespace
{
    Record Sample()
    {
        Record r;
        r.handover = true;
        r.armor = 62.5f;
        r.car.model = 495;
        r.car.colours[0] = 1;
        r.car.colours[1] = 2;
        r.car.colours[2] = 3;
        r.car.colours[3] = 4;
        r.car.offset[0] = 10.0f;
        r.car.offset[1] = -20.0f;
        r.car.offset[2] = 3.5f;
        r.car.heading = 1.25f;
        r.weapons.slot = 4;
        r.weapons.entries[0] = { AhShitRim::Weapons::BrassKnuckle, 0, 1, 1 };
        r.weapons.entries[2] = { AhShitRim::Weapons::Pistol, 0, 17, 117 };
        r.weapons.entries[4] = { AhShitRim::Weapons::MicroUzi, 0, 50, 650 };
        r.weapons.entries[7] = { AhShitRim::Weapons::Minigun, 0, 500, 99999 };
        r.weapons.skills[0] = 999;   // pistol: hitman
        r.weapons.skills[6] = 120;   // micro SMG: gangster
        r.weapons.skills[10] = 1000;
        return r;
    }
}

TEST_CASE("a record round trips")
{
    const auto bytes = Write(Sample());
    CHECK(bytes.size() == kSizeV7);

    Record back;
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK(back.handover);
    CHECK(back.armor == doctest::Approx(62.5f));
    CHECK(back.car.model == 495);
    CHECK(back.car.colours[0] == 1);
    CHECK(back.car.colours[3] == 4);
    CHECK(back.car.offset[0] == doctest::Approx(10.0f));
    CHECK(back.car.offset[1] == doctest::Approx(-20.0f));
    CHECK(back.car.offset[2] == doctest::Approx(3.5f));
    CHECK(back.car.heading == doctest::Approx(1.25f));
    CHECK(back.weapons.slot == 4);
    CHECK(back.weapons.entries[0].type == AhShitRim::Weapons::BrassKnuckle);
    CHECK(back.weapons.entries[2].type == AhShitRim::Weapons::Pistol);
    CHECK(back.weapons.entries[2].clip == 17);
    CHECK(back.weapons.entries[2].ammo == 117);
    CHECK(back.weapons.entries[4].type == AhShitRim::Weapons::MicroUzi);
    CHECK(back.weapons.entries[4].ammo == 650);
    CHECK(back.weapons.entries[7].ammo == 99999);
    CHECK(back.weapons.entries[1].type == 0);
    CHECK(back.weapons.entries[12].type == 0);
    CHECK(back.weapons.skills[0] == 999);
    CHECK(back.weapons.skills[6] == 120);
    CHECK(back.weapons.skills[10] == 1000);
    CHECK(back.weapons.skills[1] == 0);
    CHECK(back.pickupsTaken.empty());
    CHECK(back.essentialOurs);
}

TEST_CASE("the one-off pickups taken round trip, and a version 4 record has none")
{
    auto r = Sample();
    r.pickupsTaken = { 80, 82, 84 };
    const auto bytes = Write(r);
    CHECK(bytes.size() == kSizeV7 + 3 * 2);
    Record back;
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK(back.pickupsTaken == std::vector<std::uint16_t>{ 80, 82, 84 });
    CHECK(back.weapons.skills[0] == 999);

    // Its list cut short.
    CHECK(Read(kVersion, bytes.data(), bytes.size() - 3, back) == Result::Short);

    // What a version 4 AhShitRim wrote: everything up to the skills.
    REQUIRE(Read(4, bytes.data(), kSizeV4, back) == Result::Ok);
    CHECK(back.pickupsTaken.empty());
    CHECK(back.weapons.skills[10] == 1000);
}

TEST_CASE("whether the essential flag was AhShitRim's round trips after the pickups, and an older record says it was")
{
    auto r = Sample();
    r.pickupsTaken = { 80, 82 };
    r.essentialOurs = false;
    const auto bytes = Write(r);
    REQUIRE(bytes.size() == kSizeV7 + 2 * 2);
    CHECK(bytes.back() == 0);

    Record back;
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK_FALSE(back.essentialOurs);
    CHECK(back.pickupsTaken == std::vector<std::uint16_t>{ 80, 82 });

    // The flag missing from a version 6 record: cut short.
    CHECK(Read(6, bytes.data(), kSizeV6 + 2 * 2 - 1, back) == Result::Short);

    // What a version 5 AhShitRim wrote (0.2.2, the release that lost Wasted after a level-up): the pickups, no flag.
    // Its saves made while the flag was set had it from AhShitRim, so the flag counts as ours and the load clears it.
    REQUIRE(Read(5, bytes.data(), bytes.size() - 1, back) == Result::Ok);
    CHECK(back.essentialOurs);
    CHECK(back.pickupsTaken == std::vector<std::uint16_t>{ 80, 82 });

    r.essentialOurs = true;
    const auto ours = Write(r);
    REQUIRE(Read(kVersion, ours.data(), ours.size(), back) == Result::Ok);
    CHECK(back.essentialOurs);
}

TEST_CASE("a CJ on foot with the handover off round trips")
{
    const auto bytes = Write(Record{});
    Record     back = Sample();
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK_FALSE(back.handover);
    CHECK(back.armor == 0.0f);
    CHECK(back.car.model == 0);
}

TEST_CASE("an older record upgrades: what it lacks is at its defaults")
{
    // Version 1 held the handover and the armour only.
    const auto full = Write(Sample());
    const auto v1 = std::vector<std::uint8_t>(full.begin(), full.begin() + kSizeV1);

    Record back = Sample();  // not the defaults, to see them restored
    REQUIRE(Read(1, v1.data(), v1.size(), back) == Result::Ok);
    CHECK(back.handover);
    CHECK(back.armor == doctest::Approx(62.5f));
    CHECK(back.car.model == 0);
    CHECK(back.car.heading == 0.0f);
}

TEST_CASE("a version 2 record upgrades: no weapons")
{
    const auto full = Write(Sample());
    const auto v2 = std::vector<std::uint8_t>(full.begin(), full.begin() + kSizeV2);

    Record back = Sample();  // not the defaults, to see them restored
    REQUIRE(Read(2, v2.data(), v2.size(), back) == Result::Ok);
    CHECK(back.car.model == 495);
    CHECK(back.weapons.slot == 0);
    CHECK(AhShitRim::Weapons::Empty(back.weapons.entries));
    CHECK(Read(2, v2.data(), kSizeV2 - 1, back) == Result::Short);
}

TEST_CASE("a version 3 record upgrades: weapons, no skills")
{
    const auto full = Write(Sample());
    const auto v3 = std::vector<std::uint8_t>(full.begin(), full.begin() + kSizeV3);

    Record back = Sample();  // not the defaults, to see them restored
    REQUIRE(Read(3, v3.data(), v3.size(), back) == Result::Ok);
    CHECK(back.weapons.entries[2].type == AhShitRim::Weapons::Pistol);
    for (auto skill : back.weapons.skills) {
        CHECK(skill == 0);
    }
    CHECK(Read(4, v3.data(), v3.size(), back) == Result::Short);
}

TEST_CASE("a skill past San Andreas's top is held to it")
{
    auto r = Sample();
    r.weapons.skills[3] = 60000;
    const auto bytes = Write(r);
    Record     back;
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK(back.weapons.skills[3] == kSkillMax);
}

TEST_CASE("a weapon San Andreas can't hold is left out and the rest of the record stays; a slot past the last makes it bad")
{
    Record back;
    auto   r = Sample();
    r.weapons.entries[3] = { 19, 0, 1, 1 };  // a rocket projectile
    auto bytes = Write(r);
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK(back.weapons.entries[3].type == 0);
    CHECK(back.weapons.entries[2].type == AhShitRim::Weapons::Pistol);
    CHECK(back.car.model == 495);
    CHECK(back.handover);

    r = Sample();
    r.weapons.slot = 13;
    bytes = Write(r);
    CHECK(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Bad);
}

TEST_CASE("too many rounds or a clip bigger than the ammo are put right on the way in")
{
    auto r = Sample();
    r.weapons.entries[2] = { AhShitRim::Weapons::Pistol, 0, 500, 100 };
    r.weapons.entries[4] = { AhShitRim::Weapons::MicroUzi, 0, 10, 4000000000u };
    const auto bytes = Write(r);
    Record     back;
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK(back.weapons.entries[2].clip == 100);
    CHECK(back.weapons.entries[4].ammo == 99999);
}

TEST_CASE("a record from a later version or a damaged one is refused")
{
    const auto bytes = Write(Sample());
    Record     back;
    CHECK(Read(kVersion + 1, bytes.data(), bytes.size(), back) == Result::TooNew);
    CHECK(Read(kVersion, bytes.data(), bytes.size() - 1, back) == Result::Short);
    CHECK(Read(1, bytes.data(), kSizeV1 - 1, back) == Result::Short);
    CHECK(Read(0, bytes.data(), bytes.size(), back) == Result::Short);

    auto bad = Sample();
    bad.armor = std::nanf("");
    const auto nan = Write(bad);
    CHECK(Read(kVersion, nan.data(), nan.size(), back) == Result::Bad);
    bad = Sample();
    bad.car.heading = std::nanf("");
    const auto nanHeading = Write(bad);
    CHECK(Read(kVersion, nanHeading.data(), nanHeading.size(), back) == Result::Bad);
}

TEST_CASE("armour is kept between none and a full bar")
{
    auto r = Sample();
    r.armor = 400.0f;
    const auto high = Write(r);
    Record     back;
    REQUIRE(Read(kVersion, high.data(), high.size(), back) == Result::Ok);
    CHECK(back.armor == doctest::Approx(100.0f));
    r.armor = -3.0f;
    const auto low = Write(r);
    REQUIRE(Read(kVersion, low.data(), low.size(), back) == Result::Ok);
    CHECK(back.armor == 0.0f);
}

TEST_CASE("the car's paint job and parts come with version 7; an older record's car is stock")
{
    Record record;
    record.car.model = 560;
    record.car.paintJob = 2;
    record.car.upgrades[0] = 1010;
    record.car.upgrades[14] = 1087;
    record.pickupsTaken = { 7, 9 };
    auto   bytes = Write(record);
    Record back;
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK(back.car.paintJob == 2);
    CHECK(back.car.upgrades[0] == 1010);
    CHECK(back.car.upgrades[14] == 1087);
    CHECK(back.pickupsTaken.size() == 2);

    REQUIRE(Read(6, bytes.data(), bytes.size() - (kSizeV7 - kSizeV6), back) == Result::Ok);
    CHECK(back.car.model == 560);
    CHECK(back.car.paintJob == AhShitRim::Protocol::kTunePaintJobNone);
    CHECK(back.car.upgrades[0] == 0);

    CHECK(Read(kVersion, bytes.data(), bytes.size() - 1, back) == Result::Short);
    bytes[bytes.size() - 1] = 0xFF;  // no such part
    REQUIRE(Read(kVersion, bytes.data(), bytes.size(), back) == Result::Ok);
    CHECK(back.car.upgrades[14] == 0);
}
