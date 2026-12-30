#include <doctest/doctest.h>

#include <memory>
#include <string>

#include "../../cpp/debug_menu.h"
#include "../../cpp/wardrobe.h"

using namespace AhShitRim;
using namespace AhShitRim::Wardrobe;

namespace
{
    // The shape of the install's shopping.dat: sections inside "section prices", the type in the fourth column.
    constexpr const char* kShopping = R"(section prices
	section CarMods
		spl_b_mar_m		SPLRB1		respect 0 	sexy 0		100
	end
	section Clothes
		#texturename,		nametag,	modelname,	type,	stats to change,		price
		player_torso		TORSO		torso		0		respect 5 	sexy 20		0
		foot				FEET		feet		3		respect 0 	sexy 0		0
		vestblack			VESTA		vest		0		respect 2 	sexy 3		10
		vest				VESTWH		vest		0		respect 2 	sexy 3		10	# a comment
		vest				VESTDUP		vest		0		respect 2 	sexy 3		10
		jeansdenim			JEANSBL		jeans		2		respect 0 	sexy 0 		50
		sneakerbincblk		SNKBBLK		sneaker		3		respect 1 	sexy 1 		50
		capblk				CAP51		cap			16		respect 1 	sexy 0		40
		glasses01			GLASS1		glasses01	15		respect 2 	sexy 2		100
		neckcross			NECKCR		neck		13		respect 2 	sexy 2		5000
		watchcro			WATCH1		watch		14		respect 3 	sexy 3		8000
		gimpleg				GIMP		gimpleg		17		respect 10 	sexy 10		0
	end
	section Haircuts
		player_face     HEAD        head        1 		respect 5   sexy 15     50
		afro			AFRO		afro	 	1	   	respect 15	sexy 10		150
	end
	section Tattoos
		4weed			4WEED		4		-		respect 1		sexy 2		50
	end
end
section shops
	section CSchp
		type clothes
		item vest
	end
end
)";

    std::string Text(std::string_view a_key)
    {
        if (a_key == "VESTWH") return "White Vest";
        if (a_key == "SNKBBLK") return "Black Low-Tops";
        if (a_key == "AFRO") return "Afro";
        return {};
    }

    Catalogue Loaded()
    {
        Catalogue catalogue;
        REQUIRE(catalogue.Load(kShopping, Text));
        return catalogue;
    }
}

TEST_CASE("the catalogue is shopping.dat's Clothes and Haircuts, in file order, with its slots")
{
    const auto catalogue = Loaded();
    // torso, feet, vestblack, vest, jeans, sneaker, cap, glasses, neck, watch, player_face, afro: the duplicate vest, the
    // uniform (type 17), the tattoo and the shops' lists stay out
    REQUIRE(catalogue.Size() == 12);
    CHECK(catalogue.At(0)->texture == "player_torso");
    CHECK(catalogue.At(0)->name == "player_torso");  // no text for TORSO: the texture's name
    CHECK(catalogue.At(3)->texture == "vest");
    CHECK(catalogue.At(3)->name == "White Vest");
    CHECK(catalogue.At(3)->model == "vest");
    CHECK(catalogue.At(3)->part == kTorso);
    CHECK(catalogue.At(5)->name == "Black Low-Tops");
    CHECK(catalogue.At(5)->part == kShoes);
    CHECK(catalogue.At(10)->part == kHair);
    CHECK(catalogue.At(11)->name == "Afro");
    CHECK(catalogue.At(12) == nullptr);
    CHECK(catalogue.At(3)->key == Gxt::KeyHash("VEST"));  // San Andreas's hash is of the upper-case name

    CHECK(catalogue.Of(Slot::Torso) == std::vector<std::uint16_t>{ 0, 2, 3 });
    CHECK(catalogue.Of(Slot::Hair) == std::vector<std::uint16_t>{ 10, 11 });
    CHECK(catalogue.Of(Slot::Hats).size() == 1);
    CHECK(catalogue.Of(Slot::Glasses).size() == 1);
    CHECK(catalogue.Of(Slot::Chains).size() == 1);
    CHECK(catalogue.Of(Slot::Watches).size() == 1);
    CHECK(catalogue.IndexOf(Gxt::KeyHash("vestblack"), kTorso) == 2);
    CHECK(catalogue.IndexOf(Gxt::KeyHash("vestblack"), kShoes) == -1);
    CHECK(catalogue.Find(Gxt::KeyHash("capblk"), kHats)->model == "cap");
}

TEST_CASE("the catalogue reads the same without the GXT, so San Andreas's side lists the same items")
{
    Catalogue withText;
    Catalogue without;
    REQUIRE(withText.Load(kShopping, Text));
    REQUIRE(without.Load(kShopping, nullptr));
    REQUIRE(withText.Size() == without.Size());
    for (std::size_t i = 0; i < withText.Size(); i++) {
        CHECK(withText.At(i)->key == without.At(i)->key);
        CHECK(withText.At(i)->part == without.At(i)->part);
        CHECK(withText.At(i)->model == without.At(i)->model);
    }
}

TEST_CASE("a file with no clothes gives an empty catalogue")
{
    Catalogue catalogue;
    CHECK_FALSE(catalogue.Load("section prices\nsection CarMods\n a b c 1\nend\nend\n", nullptr));
    CHECK_FALSE(catalogue.Load("", nullptr));
    CHECK(catalogue.Size() == 0);
}

TEST_CASE("the outfit starts as San Andreas dresses CJ and keeps what the player changed")
{
    const auto catalogue = Loaded();
    Outfit     outfit;
    CHECK(outfit.Empty());
    CHECK(outfit.KeyOf(kTorso) == Gxt::KeyHash("vest"));
    CHECK(outfit.KeyOf(kLegs) == Gxt::KeyHash("jeansdenim"));
    CHECK(outfit.KeyOf(kShoes) == Gxt::KeyHash("sneakerbincblk"));
    CHECK(outfit.KeyOf(kHats) == 0);
    CHECK(outfit.KeyOf(kHair) == Gxt::KeyHash("player_face"));  // his own cut, the barber's first
    // the whole state goes at a handover even when nothing changed: the start's items and a bare slot for each optional one
    const auto start = outfit.Requests(catalogue);
    REQUIRE(start.size() == 8);
    CHECK(start[0] == WearRequest(10));  // hair: player_face
    CHECK(start[1] == WearRequest(3));   // torso: vest
    CHECK(start[2] == WearRequest(4));   // legs: jeansdenim
    CHECK(start[3] == WearRequest(5));   // shoes: sneakerbincblk
    CHECK(start[4] == TakeOffRequest(kHats));
    CHECK(start[5] == TakeOffRequest(kGlasses));
    CHECK(start[6] == TakeOffRequest(kChains));
    CHECK(start[7] == TakeOffRequest(kWatches));

    outfit.Wear(*catalogue.At(2));  // the black vest
    outfit.Wear(*catalogue.At(6));  // a cap
    CHECK(outfit.KeyOf(kTorso) == Gxt::KeyHash("vestblack"));
    CHECK(outfit.KeyOf(kHats) == Gxt::KeyHash("capblk"));
    outfit.Wear(*catalogue.At(3));  // the white vest takes the black one's place
    CHECK(outfit.Entries().size() == 2);
    CHECK(outfit.KeyOf(kTorso) == Gxt::KeyHash("vest"));
    outfit.TakeOff(kHats);
    CHECK(outfit.KeyOf(kHats) == 0);
    CHECK(outfit.Entries().size() == 1);
    outfit.TakeOff(kTorso);  // back to the vest he was given
    CHECK(outfit.Empty());

    const auto worn = outfit.Worn();
    CHECK(worn[kTorso] == Gxt::KeyHash("vest"));
    CHECK(worn[kHats] == 0);
    CHECK(worn[7] == 0);  // a tattoo's part: nothing
}

TEST_CASE("the outfit is sent whole: a request for each slot, what he wears or bare")
{
    const auto catalogue = Loaded();
    Outfit     outfit;
    outfit.Wear(*catalogue.At(11));  // the afro
    outfit.Wear(*catalogue.At(5));   // low-tops
    outfit.Wear(*catalogue.At(6));   // a cap
    const auto requests = outfit.Requests(catalogue);
    REQUIRE(requests.size() == 8);
    CHECK(requests[0] == WearRequest(11));  // the afro
    CHECK(requests[3] == WearRequest(5));   // low-tops
    CHECK(requests[4] == WearRequest(6));   // the cap
    CHECK(requests[5] == TakeOffRequest(kGlasses));
    CHECK(requests[0].kind == Protocol::kWearItem);
    CHECK(requests[0].arg0 == 11);
    CHECK(requests[0].arg1 == 0);
    // a smaller outfit sent after it undresses him: what the first had that this one lacks is taken off
    Outfit smaller;
    const auto bare = smaller.Requests(catalogue);
    CHECK(bare[4] == TakeOffRequest(kHats));
    CHECK(WearRequest(0x1234).arg0 == 0x34);
    CHECK(WearRequest(0x1234).arg1 == 0x12);
    CHECK(TakeOffRequest(kHats).kind == Protocol::kWearOff);
    CHECK(TakeOffRequest(kHats).arg0 == kHats);

    // another install's list that lacks an item drops its request
    Catalogue other;
    REQUIRE(other.Load("section Clothes\n sneakerbincblk SNKBBLK sneaker 3 respect 1 sexy 1 50\nend\n", nullptr));
    const auto fewer = outfit.Requests(other);
    // no hair, torso or legs there, and not the cap either (left out, not taken off); the low-tops are item 0; the bare slots are bare
    REQUIRE(fewer.size() == 4);
    CHECK(fewer[0] == WearRequest(0));
    CHECK(fewer[1] == TakeOffRequest(kGlasses));
}

TEST_CASE("the outfit's co-save record round trips")
{
    const auto catalogue = Loaded();
    Outfit     outfit;
    outfit.Wear(*catalogue.At(11));
    outfit.Wear(*catalogue.At(2));
    outfit.Wear(*catalogue.At(5));
    outfit.Wear(*catalogue.At(9));

    const auto bytes = outfit.Write();
    CHECK(bytes.size() == 1 + 4 * Outfit::kEntryBytes);
    CHECK(kRecordType == 0x464F5341);  // "ASOF" in memory

    Outfit back;
    REQUIRE(back.Read(kVersion, bytes.data(), bytes.size()));
    CHECK(back.Entries() == outfit.Entries());
    CHECK(back.KeyOf(kHair) == Gxt::KeyHash("afro"));
    CHECK(back.KeyOf(kWatches) == Gxt::KeyHash("watchcro"));
    CHECK(back.KeyOf(kChains) == 0);

    Outfit empty;
    const auto none = empty.Write();
    CHECK(none.size() == 1);
    Outfit cleared = outfit;
    REQUIRE(cleared.Read(kVersion, none.data(), none.size()));
    CHECK(cleared.Empty());
}

TEST_CASE("a record that doesn't read leaves the outfit empty")
{
    const auto catalogue = Loaded();
    Outfit     outfit;
    outfit.Wear(*catalogue.At(11));
    const auto bytes = outfit.Write();

    Outfit back;
    back.Wear(*catalogue.At(2));
    CHECK_FALSE(back.Read(kVersion + 1, bytes.data(), bytes.size()));  // a later version
    CHECK(back.Empty());
    CHECK_FALSE(back.Read(0, bytes.data(), bytes.size()));
    CHECK_FALSE(back.Read(kVersion, bytes.data(), 0));
    CHECK_FALSE(back.Read(kVersion, bytes.data(), bytes.size() - 1));  // short
    CHECK_FALSE(back.Read(kVersion, nullptr, 6));

    auto tattoo = bytes;
    tattoo[1] = 7;  // a part the menu doesn't list
    CHECK_FALSE(back.Read(kVersion, tattoo.data(), tattoo.size()));
    auto blank = bytes;
    std::fill(blank.begin() + 2, blank.end(), std::uint8_t{ 0 });  // no texture key
    CHECK_FALSE(back.Read(kVersion, blank.data(), blank.size()));
    std::vector<std::uint8_t> many(1 + 19 * Outfit::kEntryBytes, 1);
    many[0] = 19;  // more than he has parts
    CHECK_FALSE(back.Read(kVersion, many.data(), many.size()));
    CHECK(back.Empty());

    // two entries for one part: the later one stands
    std::vector<std::uint8_t> twice = { 2, kHats, 1, 0, 0, 0, kHats, 2, 0, 0, 0 };
    REQUIRE(back.Read(kVersion, twice.data(), twice.size()));
    REQUIRE(back.Entries().size() == 1);
    CHECK(back.Entries()[0].key == 2);
}

TEST_CASE("a batch of requests goes out one at a time, kRequestFrames of San Andreas's frames apart")
{
    Queue   queue;
    Request out;
    CHECK_FALSE(queue.Step(100, out));  // nothing queued
    queue.Push(WearRequest(1));
    queue.Push(WearRequest(2));
    queue.Push(TakeOffRequest(kHats));
    CHECK(queue.Size() == 3);
    REQUIRE(queue.Step(100, out));  // the first at once
    CHECK(out == WearRequest(1));
    CHECK_FALSE(queue.Step(100, out));  // the same frame
    CHECK_FALSE(queue.Step(101, out));
    CHECK_FALSE(queue.Step(102, out));
    REQUIRE(queue.Step(103, out));
    CHECK(out == WearRequest(2));
    CHECK_FALSE(queue.Step(105, out));
    REQUIRE(queue.Step(140, out));  // a stall in San Andreas delays the next, it doesn't lose one
    CHECK(out == TakeOffRequest(kHats));
    CHECK(queue.Empty());
    CHECK_FALSE(queue.Step(500, out));

    queue.Push(WearRequest(3));
    REQUIRE(queue.Step(501, out));
    queue.Push(WearRequest(4));
    queue.Clear();
    CHECK(queue.Empty());

    // a San Andreas that restarted counts frames from the start again: the first request of its run still goes out
    queue.Push(WearRequest(5));
    REQUIRE(queue.Step(2, out));
    CHECK(out == WearRequest(5));
}

namespace
{
    DebugMenu::Context Dressed(const Outfit& a_outfit, bool a_inVehicle = false)
    {
        DebugMenu::Context context;
        context.inVehicle = a_inVehicle;
        context.worn = a_outfit.Worn();
        return context;
    }
}

TEST_CASE("the wardrobe section lists the slots, then a slot's items, the worn one lit")
{
    const auto           catalogue = Loaded();
    DebugMenu::WardrobeSection section(&catalogue);
    Outfit               outfit;
    std::string          why;
    CHECK(section.Available(Dressed(outfit), why));

    auto page = section.Build(Dressed(outfit), {});
    CHECK(page.title == "Wardrobe");
    REQUIRE(page.rows.size() == 8);
    CHECK(page.rows[0].name == "Hair");
    CHECK(page.rows[0].value == "2");
    CHECK(page.rows[0].child == 0);
    CHECK(page.rows[1].name == "Torso");
    CHECK(page.rows[7].name == "Watches");

    page = section.Build(Dressed(outfit), { static_cast<int>(Slot::Torso) });
    CHECK(page.title == "Torso");
    REQUIRE(page.rows.size() == 3);  // no None row: he always wears something
    CHECK(page.rows[0].name == "player_torso");
    CHECK(page.rows[2].name == "White Vest");
    CHECK(page.rows[2].on);  // the vest San Andreas gave him
    CHECK(page.rows[2].value == "On");
    CHECK_FALSE(page.rows[0].on);
    CHECK(page.rows[2].action.what == DebugMenu::Do::Wear);
    CHECK(page.rows[2].action.item == 3);

    outfit.Wear(*catalogue.At(2));
    page = section.Build(Dressed(outfit), { static_cast<int>(Slot::Torso) });
    CHECK(page.rows[1].on);
    CHECK_FALSE(page.rows[2].on);
}

TEST_CASE("hats and the like have a None row that takes them off, lit while bare")
{
    const auto                 catalogue = Loaded();
    DebugMenu::WardrobeSection section(&catalogue);
    Outfit                     outfit;

    auto page = section.Build(Dressed(outfit), { static_cast<int>(Slot::Hats) });
    REQUIRE(page.rows.size() == 2);
    CHECK(page.rows[0].name == "None");
    CHECK(page.rows[0].on);
    CHECK(page.rows[0].action.what == DebugMenu::Do::Strip);
    CHECK(page.rows[0].action.arg0 == kHats);
    CHECK(page.rows[1].name == "capblk");
    CHECK_FALSE(page.rows[1].on);

    outfit.Wear(*catalogue.At(6));
    page = section.Build(Dressed(outfit), { static_cast<int>(Slot::Hats) });
    CHECK_FALSE(page.rows[0].on);
    CHECK(page.rows[1].on);

    // the slots with no None row
    for (const auto slot : { Slot::Hair, Slot::Torso, Slot::Legs, Slot::Shoes }) {
        CHECK(section.Build(Dressed(outfit), { static_cast<int>(slot) }).rows[0].name != "None");
    }
}

TEST_CASE("the wardrobe is greyed in a vehicle and without clothes")
{
    const auto                 catalogue = Loaded();
    DebugMenu::WardrobeSection section(&catalogue);
    Outfit                     outfit;
    std::string                why;
    CHECK_FALSE(section.Available(Dressed(outfit, true), why));
    CHECK(why == "Get out of the vehicle first.");

    const Catalogue            none;
    DebugMenu::WardrobeSection empty(&none);
    CHECK_FALSE(empty.Available(Dressed(outfit), why));
    CHECK(why == "San Andreas's clothes aren't loaded.");
    DebugMenu::WardrobeSection nothing(nullptr);
    CHECK_FALSE(nothing.Available(Dressed(outfit), why));
    CHECK(nothing.Build(Dressed(outfit), {}).rows.empty());
}

TEST_CASE("in the menu: Wardrobe, a slot, an item asks to wear it; getting in a car drops the player back to the list")
{
    using namespace AhShitRim::DebugMenu;
    const auto catalogue = Loaded();
    Outfit     outfit;
    Menu       menu;
    menu.Add(std::make_unique<Placeholder>("Vehicles", "no"));
    menu.Add(std::make_unique<WardrobeSection>(&catalogue));
    menu.Open();

    const auto tap = [&](std::uint32_t a_buttons, const DebugMenu::Context& a_context) {
        Controls pressed;
        pressed.buttons = a_buttons;
        const auto result = menu.Step(a_context, pressed, 0.016f);
        menu.Step(a_context, Controls{}, 0.016f);
        return result;
    };
    const auto down = [&](const DebugMenu::Context& a_context) {
        Controls pressed;
        pressed.moveY = -1.0f;
        menu.Step(a_context, pressed, 0.016f);
        menu.Step(a_context, Controls{}, 0.016f);
    };

    const auto foot = Dressed(outfit);
    menu.Step(foot, Controls{}, 0.016f);  // seeds
    down(foot);                           // Wardrobe
    CHECK(tap(Protocol::kButtonSprint, foot).event == Event::Opened);
    CHECK(menu.Current(foot).title == "Wardrobe");
    down(foot);  // Torso (Hair first)
    CHECK(tap(Protocol::kButtonSprint, foot).event == Event::Opened);
    CHECK(menu.Current(foot).title == "Torso");
    down(foot);  // vestblack
    const auto act = tap(Protocol::kButtonSprint, foot);
    REQUIRE(act.event == Event::Act);
    CHECK(act.action.what == Do::Wear);
    CHECK(act.action.item == 2);

    // CJ gets in a car under the wardrobe: it can't work any more
    const auto car = Dressed(outfit, true);
    CHECK(menu.Step(car, Controls{}, 0.016f).event == Event::None);
    CHECK(menu.Depth() == 0);
}
