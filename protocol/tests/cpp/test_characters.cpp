// Who CJ can look like (protocol/cpp/characters.h) and the \ menu's page of them.

#include "../../cpp/debug_menu.h"
#include <doctest/doctest.h>

#include <ostream>
#include <set>

using namespace AhShitRim;

TEST_CASE("the list: every model once, every label its own in its category, none too long for the menu")
{
    std::set<std::string_view> keys;
    std::set<std::uint16_t>    ids;
    std::set<std::string>      labels;
    for (int i = 0; i < static_cast<int>(Characters::kCount); i++) {
        const auto& one = Characters::kList[i];
        CHECK(keys.insert(one.key).second);
        CHECK((one.id == 0 || ids.insert(one.id).second));
        CHECK(one.id < 290);  // the places after are the story characters' own
        CHECK_MESSAGE(labels.insert(std::to_string(static_cast<int>(one.category)) + Characters::LabelOf(i)).second, one.key);
        CHECK(Characters::LabelOf(i).size() <= 24);
        for (const char c : one.key) {
            CHECK(Characters::Lower(c) == c);
        }
    }
    CHECK(Characters::kCount < Protocol::kSkinCj);
    CHECK(Characters::LabelOf(Characters::kNobody) == "CJ");
    CHECK(Characters::LabelOf(Characters::IndexOf("ryder")) == "Ryder");
    CHECK(Characters::LabelOf(Characters::IndexOf("ryder3")) == "Ryder 3");
}

TEST_CASE("only the ones the install has: peds.ide's under their own number, the story's with a model and textures")
{
    const auto present = Characters::Present("# peds\r\npeds\r\n105, FAM1, FAM1, GANG2\r\n106, SOMEONE, SOMEONE, GANG2\r\n  280 , lapd1, lapd1\r\nend\r\n",
        [](const std::string& a_name) { return a_name == "smoke.dff" || a_name == "smoke.txd" || a_name == "sweet.dff"; });
    std::set<std::string_view> have;
    for (std::size_t i = 0; i < present.size(); i++) {
        if (present[i]) {
            have.insert(Characters::kList[i].key);
        }
    }
    CHECK(have == std::set<std::string_view>{ "fam1", "lapd1", "smoke" });
}

TEST_CASE("the save keeps the model's name")
{
    int        back = 5;
    const auto bytes = Characters::Write(Characters::IndexOf("smoke"));
    REQUIRE(Characters::Read(Characters::kVersion, bytes.data(), bytes.size(), back));
    CHECK(back == Characters::IndexOf("smoke"));
    CHECK(Characters::Write(Characters::kNobody).empty());
    CHECK(Characters::Read(Characters::kVersion, nullptr, 0, back));
    CHECK(back == Characters::kNobody);
    const std::uint8_t nobody[] = { 'x', 'y' };
    CHECK_FALSE(Characters::Read(Characters::kVersion, nobody, 2, back));
    CHECK(back == Characters::kNobody);
    CHECK_FALSE(Characters::Read(Characters::kVersion + 1, bytes.data(), bytes.size(), back));
}

TEST_CASE("the page: CJ first, then the categories the install has, the worn one lit; clothes wait until he is himself")
{
    std::vector<bool> present(Characters::kCount, false);
    const int         smoke = Characters::IndexOf("smoke");
    present[static_cast<std::size_t>(smoke)] = true;
    present[static_cast<std::size_t>(Characters::IndexOf("ballas1"))] = true;
    const DebugMenu::CharactersSection section(present);
    DebugMenu::Context                 context;
    std::string                        why;
    CHECK(section.Available(context, why));
    auto page = section.Build(context, {});
    REQUIRE(page.rows.size() == 3);
    CHECK(page.rows[0].name == "CJ");
    CHECK(page.rows[0].on);
    CHECK(page.rows[0].action.item == Protocol::kSkinCj);
    CHECK(page.rows[1].name == "Story characters");
    CHECK(page.rows[2].name == "Gangs and crooks");

    context.character = smoke;
    page = section.Build(context, { page.rows[1].child });
    REQUIRE(page.rows.size() == 1);
    CHECK(page.rows[0].name == "Big Smoke");
    CHECK(page.rows[0].on);
    CHECK(page.rows[0].action.what == DebugMenu::Do::Become);
    CHECK(page.rows[0].action.item == smoke);

    const Wardrobe::Catalogue        none;
    const DebugMenu::WardrobeSection wardrobe(&none);
    CHECK_FALSE(wardrobe.Available(context, why));
    CHECK(why == "Change back to CJ first, in Characters.");
    context.inVehicle = true;
    CHECK_FALSE(section.Available(context, why));
    CHECK_FALSE(DebugMenu::CharactersSection(std::vector<bool>(Characters::kCount, false)).Available(DebugMenu::Context{}, why));
}
