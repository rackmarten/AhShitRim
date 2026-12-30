#include <doctest/doctest.h>

#include <string>

#include "../../cpp/tuning.h"

using namespace AhShitRim;
using namespace AhShitRim::Tuning;

namespace
{
    // A few lines in the shape of the install's files (not Rockstar's data: invented parts and one car).
    constexpr const char* kVehiclesIde = R"(# vehicles
cars
560,	sultan,		sultan,		car, 		SULTAN, 	SULTAN, 	null,	richfamily, 	7, 	0,	0,		-1, 0.7, 0.7,		1
536,	blade, 		blade, 		car, 		BLADE,	 	BLADE, 		null,	executive,	7, 	0,	0,		-1, 0.7, 0.7,		2
457,	caddy, 		caddy, 		car, 		GOLFCART, 	CADDY, 		null,	richfamily,	1,	0,	30123345,	-1, 0.5, 0.5,		-1
468,	sanchez,	sanchez,	bike,		DIRTBIKE,	SANCHEZ,	biked,	motorbike,	5,	0,	0,		23, 0.68, 0.62,		-1
end
)";
    constexpr const char* kVehMods = R"(1008, nto_b_l, vehicle, 70, 0
1009, nto_b_s, vehicle, 70, 0
1010, nto_b_tw, vehicle, 70, 0
1026, wg_l_a_s, sultan, 100, 2097152
1027, wg_r_a_s, sultan, 100, 2097152
1028, exh_a_s, sultan, 100, 2097152
1029, exh_c_s, sultan, 100, 2097152
1030, spl_a_s_b, sultan, 100, 2097152
1073, wheel_sr6, vehicle, 100, 2097152
1074, wheel_gn5, vehicle, 100, 2097152
1087, hydralics, vehicle, 100, 0
)";
    constexpr const char* kCarmods = R"(link
wg_l_a_s, wg_r_a_s
end

mods
sultan, exh_a_s, exh_c_s, nto_b_l, nto_b_s, nto_b_tw, spl_a_s_b, wg_l_a_s, wg_r_a_s, exh_a_s
caddy, nto_b_l
end

wheel
0, wheel_gn5
1, wheel_sr6, wheel_gn5
end
)";
    constexpr const char* kShopping = R"(	section CarMods
		exh_a_s			FLSAE		respect 0 	sexy 0		710
		spl_a_s_b		SPLASB		respect 0 	sexy 0		810
		wg_l_a_s		WNGLAS		respect 0 	sexy 0		500
		wheel_gn5		GENWH5		respect 0 	sexy 0		1140
	end
	section Clothes
		exh_c_s			NOTAPART	respect 0 	sexy 0		10
	end
)";

    std::string Text(std::string_view a_key)
    {
        if (a_key == "FLSAE") return "Alien";
        if (a_key == "SPLASB") return "Champ";
        if (a_key == "WNGLAS") return "Sideskirt";
        if (a_key == "GENWH5") return "Grove";
        return {};
    }

    Catalogue Loaded()
    {
        Catalogue catalogue;
        CHECK(catalogue.Load(kVehiclesIde, kCarmods, kVehMods, kShopping, Text));
        return catalogue;
    }
}

TEST_CASE("the palette reads colours and their names from the comments")
{
    const auto palette = ParsePalette("# header\ncol\n0,0,0\t\t\t# 0 black\t\t\tblack\n132,4,16\t\t# 3 cherry red\t\tred\n\n245, 245, 245 # 1 white\nend\ncar\nadmiral, 1,1\n");
    REQUIRE(palette.size() == 3);
    CHECK(palette[0].name == "black");
    CHECK(palette[1].r == 132);
    CHECK(palette[1].name == "cherry red");
    CHECK(palette[2].g == 245);
    CHECK(palette[2].name == "white");
}

TEST_CASE("a model's parts come grouped, named from the game's text, with a pair listed once")
{
    const auto  catalogue = Loaded();
    const auto* sultan = catalogue.Of(560);
    REQUIRE(sultan != nullptr);
    CHECK(sultan->Of(Group::Exhausts).size() == 2);  // listed twice in one line, once in the menu
    CHECK(sultan->Of(Group::Exhausts)[0].id == 1028);
    CHECK(sultan->Of(Group::Exhausts)[0].name == "Alien");
    CHECK(sultan->Of(Group::Exhausts)[1].name == "exh_c_s");  // no text for its key: the model's name
    REQUIRE(sultan->Of(Group::Spoilers).size() == 1);
    CHECK(sultan->Of(Group::Spoilers)[0].name == "Champ");
    REQUIRE(sultan->Of(Group::SideSkirts).size() == 1);  // the right skirt comes with the left
    CHECK(sultan->Of(Group::SideSkirts)[0].id == 1026);
    CHECK(sultan->nitro2x);
    CHECK(sultan->nitro5x);
    CHECK(sultan->nitro10x);
}

TEST_CASE("a model's wheels come from its wheel class")
{
    const auto catalogue = Loaded();
    const auto* sultan = catalogue.Of(560);  // class 1
    REQUIRE(sultan->wheels.size() == 2);
    CHECK(sultan->wheels[0].id == 1073);
    CHECK(sultan->wheels[0].name == "Shadow");  // the known name, the GXT has none
    CHECK(sultan->wheels[1].name == "Grove");
    const auto* blade = catalogue.Of(536);  // class 2: no wheel list, no parts
    CHECK(blade == nullptr);
}

TEST_CASE("a model with no wheel class takes no wheels, and a bike is not in the catalogue")
{
    const auto  catalogue = Loaded();
    const auto* caddy = catalogue.Of(457);
    REQUIRE(caddy != nullptr);
    CHECK(caddy->wheels.empty());
    CHECK(caddy->nitro5x);
    CHECK_FALSE(caddy->nitro2x);
    CHECK(catalogue.Of(468) == nullptr);
}

TEST_CASE("a part's group follows its model name")
{
    CHECK(GroupOf("spl_b_mar_m") == Group::Spoilers);
    CHECK(GroupOf("bnt_b_sc_l") == Group::Hoods);
    CHECK(GroupOf("bntl_b_ov") == Group::Vents);
    CHECK(GroupOf("wg_l_c_u") == Group::SideSkirts);
    CHECK(GroupOf("fbmp_a_s") == Group::FrontBumpers);
    CHECK(GroupOf("rbmp_lr_t1") == Group::RearBumpers);
    CHECK(GroupOf("fbb_lr_slv1") == Group::Bullbars);
    CHECK(GroupOf("misc_c_lr_rem1") == Group::Extras);
    CHECK(GroupOf("nto_b_l") == Group::Count);
    CHECK(GroupOf("wheel_sr1") == Group::Count);
    CHECK(GroupOf("hydralics") == Group::Count);
}

TEST_CASE("the text helpers cope with comments, blanks and carriage returns")
{
    const auto lines = Lines("a, b # c\r\n\r\n  # all comment\n d \n");
    REQUIRE(lines.size() == 2);
    CHECK(std::string(lines[0]) == "a, b");
    CHECK(std::string(lines[1]) == "d");
    const auto fields = Fields("x,  y ,z");
    REQUIRE(fields.size() == 3);
    CHECK(std::string(fields[1]) == "y");
    int value = 0;
    CHECK(ToInt("-12", value));
    CHECK(value == -12);
    CHECK_FALSE(ToInt("1x", value));
}
