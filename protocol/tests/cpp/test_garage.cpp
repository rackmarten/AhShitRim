// CJ's garage (protocol/cpp/garage.h) and its page and the weapons' in the \ menu (protocol/cpp/debug_menu.h).

#include "../../cpp/debug_menu.h"
#include <doctest/doctest.h>

using namespace AhShitRim;
using DebugMenu::Do;

namespace
{
    Protocol::PlayerState Driving(std::uint16_t a_model)
    {
        Protocol::PlayerState pose{};
        pose.flags = Protocol::kPlayerInVehicle;
        pose.vehicleModel = a_model;
        pose.vehicleColours[0] = 3;
        pose.vehicleColours[1] = 6;
        pose.paintJob = 1;
        pose.vehicleUpgrades[0] = 1010;
        pose.vehicleUpgrades[5] = 1087;
        return pose;
    }

    const DebugMenu::GarageSection& Section()
    {
        static const DebugMenu::GarageSection section({ { 560, "Sultan", DebugMenu::Category::Cars }, { 522, "NRG-500", DebugMenu::Category::Bikes } });
        return section;
    }

    DebugMenu::Context With(const Garage::Places& a_places, const Protocol::PlayerState* a_pose)
    {
        auto context = DebugMenu::ContextOf(a_pose);
        context.garage = &a_places;
        return context;
    }
}

TEST_CASE("a stored car keeps its colours, paint job and parts, and asks San Andreas for the same")
{
    const auto pose = Driving(560);
    const auto car = Garage::CarOf(pose);
    CHECK(car.model == 560);
    CHECK(Garage::PartCount(car) == 2);
    CHECK(Garage::Tuned(car));
    const auto command = Garage::CommandFor(car, Protocol::kVehicleDress);
    CHECK(command.model == 560);
    CHECK(command.flags == Protocol::kVehicleDress);
    CHECK(command.paintJob == 1);
    CHECK(command.colours[1] == 6);
    CHECK(command.upgrades[5] == 1087);

    CHECK(Garage::CarOf(Protocol::PlayerState{}).model == 0);  // on foot
    CHECK_FALSE(Garage::Tuned(Garage::Car{}));
}

TEST_CASE("the ten places: store, store over, empty; nothing that can't be made again")
{
    Garage::Places places;
    const auto     sultan = Garage::CarOf(Driving(560));
    CHECK(places.Store(9, sultan));
    CHECK_FALSE(places.Store(10, sultan));
    CHECK_FALSE(places.Store(0, Garage::Car{}));
    CHECK_FALSE(places.Store(0, Garage::CarOf(Driving(VehicleKinds::kJetpack))));
    CHECK(places.Count() == 1);
    CHECK(places.Store(9, Garage::CarOf(Driving(522))));
    CHECK(places.At(9).model == 522);
    CHECK(places.Count() == 1);
    places.Clear(9);
    CHECK(places.Count() == 0);
    CHECK(places.At(50).model == 0);
}

TEST_CASE("the garage's record goes round, and a broken one leaves it empty")
{
    Garage::Places places, back;
    places.Store(0, Garage::CarOf(Driving(560)));
    places.Store(7, Garage::CarOf(Driving(522)));
    auto bytes = places.Write();
    REQUIRE(back.Read(Garage::kVersion, bytes.data(), bytes.size()));
    CHECK(back.At(0) == places.At(0));
    CHECK(back.At(7) == places.At(7));
    CHECK(back.Count() == 2);

    CHECK_FALSE(back.Read(Garage::kVersion, bytes.data(), bytes.size() - 1));
    CHECK(back.Count() == 0);
    CHECK_FALSE(back.Read(Garage::kVersion + 1, bytes.data(), bytes.size()));
    CHECK_FALSE(back.Read(Garage::kVersion, nullptr, 0));
    bytes[1] = 10;  // no such place
    CHECK_FALSE(back.Read(Garage::kVersion, bytes.data(), bytes.size()));
    bytes[1] = 0;
    bytes[2] = 1;  // model 0x0201: nothing San Andreas can make; the other car stays
    bytes[3] = 0;
    REQUIRE(back.Read(Garage::kVersion, bytes.data(), bytes.size()));
    CHECK(back.Count() == 1);
}

TEST_CASE("the garage's page on foot: empty places say why, a taken one opens")
{
    Garage::Places places;
    places.Store(1, Garage::CarOf(Driving(560)));
    const auto foot = With(places, nullptr);
    auto       page = Section().Build(foot, {});
    REQUIRE(page.rows.size() == Garage::kPlaces);
    CHECK(page.rows[0].name == "1: Empty");
    CHECK_FALSE(page.rows[0].available);
    CHECK(page.rows[0].why == "Drive a vehicle to store it here.");
    CHECK(page.rows[1].name == "2: Sultan");
    CHECK(page.rows[1].child == 1);
    CHECK(page.rows[1].swatch == 3);

    page = Section().Build(foot, { 1 });
    CHECK(page.title == "Sultan");
    REQUIRE(page.rows.size() == 3);  // as at the wheel, so no row moves under the highlight when CJ gets off
    CHECK(page.rows[0].available);
    CHECK(page.rows[0].action.what == Do::Fetch);
    CHECK(page.rows[0].action.arg0 == 1);
    CHECK_FALSE(page.rows[1].available);
    CHECK(page.rows[1].why == "Drive a vehicle to store it here.");
    CHECK(page.rows[2].action.what == Do::Discard);

    places.Clear(1);
    page = Section().Build(foot, { 1 });
    CHECK(page.title == "Empty");
    CHECK_FALSE(page.rows[0].available);
    CHECK_FALSE(page.rows[1].available);
    CHECK_FALSE(page.rows[2].available);
}

TEST_CASE("the garage's page at the wheel: an empty place stores at once, a taken one is stored over from its page")
{
    Garage::Places places;
    const auto     sultan = Driving(560);
    const auto     bike = Driving(522);
    places.Store(0, Garage::CarOf(sultan));
    const auto context = With(places, &bike);
    auto       page = Section().Build(context, {});
    CHECK(page.rows[1].available);
    CHECK(page.rows[1].action.what == Do::Store);
    CHECK(page.rows[1].action.arg0 == 1);

    page = Section().Build(context, { 0 });
    REQUIRE(page.rows.size() == 3);
    CHECK_FALSE(page.rows[0].available);
    CHECK(page.rows[0].why == "Get out of the vehicle first.");
    CHECK(page.rows[1].name == "Store your NRG-500");
    CHECK_FALSE(page.rows[1].on);
    CHECK(page.rows[1].action.what == Do::Store);
    // the same car as it is stored lights the row; a new part on it doesn't
    CHECK(Section().Build(With(places, &sultan), { 0 }).rows[1].on);
    auto more = sultan;
    more.vehicleUpgrades[1] = 1025;
    CHECK_FALSE(Section().Build(With(places, &more), { 0 }).rows[1].on);
}

TEST_CASE("the weapons: every one CJ can carry but the detonator, once, with every melee weapon together")
{
    for (int type = 0; type <= Weapons::kLastCarried; type++) {
        const auto weapon = static_cast<std::uint8_t>(type);
        const bool listed = DebugMenu::WeaponOf(weapon) != nullptr;
        CHECK_MESSAGE(listed == (Weapons::Carried(weapon) && weapon != Weapons::Detonator), type);
        if (listed) {
            CHECK((DebugMenu::WeaponOf(weapon)->group == DebugMenu::WeaponGroup::Melee) == Weapons::IsMelee(weapon));
            CHECK(DebugMenu::WeaponOf(weapon)->rounds > 0);
        }
    }

    const DebugMenu::WeaponsSection section;
    DebugMenu::Context              context;
    context.carried = std::uint64_t{ 1 } << Weapons::Katana | std::uint64_t{ 1 } << Weapons::M4;
    context.rounds[Weapons::M4] = 320;
    const auto melee = section.Build(context, { static_cast<int>(DebugMenu::WeaponGroup::Melee) });
    CHECK(melee.rows.size() == 15);
    for (const auto& row : melee.rows) {
        CHECK(row.on == (row.name == "Katana"));
        CHECK(row.action.what == Do::Give);
    }
    const auto rifles = section.Build(context, { static_cast<int>(DebugMenu::WeaponGroup::Rifles) });
    for (const auto& row : rifles.rows) {
        CHECK(row.value == (row.name == "M4" ? "320" : ""));
    }
}
