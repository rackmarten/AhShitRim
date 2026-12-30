#include <doctest/doctest.h>

#include <memory>
#include <string>

#include "../../cpp/debug_menu.h"

using namespace AhShitRim;
using namespace AhShitRim::DebugMenu;

namespace
{
    constexpr const char* kVehiclesIde = R"(cars
560,	sultan,		sultan,		car, 		SULTAN, 	SULTAN, 	null,	richfamily, 	7, 	0,	0,		-1, 0.7, 0.7,		1
457,	caddy, 		caddy, 		car, 		GOLFCART, 	CADDY, 		null,	richfamily,	1,	0,	30123345,	-1, 0.5, 0.5,		-1
end
)";
    constexpr const char* kVehMods = "1008, nto_b_l, vehicle, 70, 0\n1009, nto_b_s, vehicle, 70, 0\n1026, wg_l_a_s, sultan, 100, 0\n1028, exh_a_s, sultan, 100, 0\n1073, wheel_sr6, vehicle, 100, 0\n";
    constexpr const char* kCarmods = "link\nend\nmods\nsultan, exh_a_s, nto_b_l, nto_b_s, wg_l_a_s\ncaddy, nto_b_l\nend\nwheel\n1, wheel_sr6\nend\n";

    std::unordered_map<std::uint16_t, std::string> Names()
    {
        return { { 560, "Sultan" }, { 457, "Caddy" }, { 468, "Sanchez" }, { 481, "BMX" }, { 511, "Beagle" }, { 487, "Maverick" }, { 460, "Skimmer" },
            { 430, "Predator" }, { 449, "Tram" }, { 441, "RC Bandit" }, { 444, "Monster" }, { 471, "Quadbike" }, { 435, "Article Trailer" } };
    }

    // The catalogue and palette the tuning section reads, kept alive for the test.
    struct Fixture
    {
        Tuning::Catalogue          catalogue;
        std::vector<Tuning::Colour> palette;
        Menu                       menu;

        Fixture()
        {
            catalogue.Load(kVehiclesIde, kCarmods, kVehMods, "", [](std::string_view) { return std::string(); });
            palette = Tuning::ParsePalette("col\n0,0,0 # 0 black\n245,245,245 # 1 white\n132,4,16 # 2 cherry red\nend\n");
            menu.Add(std::make_unique<VehiclesSection>(BuildVehicleList(Names())));
            menu.Add(std::make_unique<TuningSection>(&catalogue, &palette));
            menu.Add(std::make_unique<Placeholder>("Wardrobe", "The wardrobe isn't in yet."));
            menu.Open();
        }
    };

    Context OnFoot() { return {}; }

    Context InSultan()
    {
        Context context;
        context.inVehicle = true;
        context.kind = VehicleKinds::Kind::Car;
        context.model = 560;
        context.colours[0] = 1;
        context.colours[1] = 2;
        return context;
    }

    Controls Hold(std::uint32_t a_buttons) { return { 0.0f, 0.0f, a_buttons, false }; }

    // A frame with the button down, then one with it up.
    Result Tap(Menu& a_menu, const Context& a_context, std::uint32_t a_buttons)
    {
        const auto result = a_menu.Step(a_context, Hold(a_buttons), 0.016f);
        a_menu.Step(a_context, Hold(0), 0.016f);
        return result;
    }

    Result Down(Menu& a_menu, const Context& a_context)
    {
        Controls controls;
        controls.moveY = -1.0f;
        const auto result = a_menu.Step(a_context, controls, 0.016f);
        a_menu.Step(a_context, Controls{}, 0.016f);
        return result;
    }

    Result Side(Menu& a_menu, const Context& a_context, float a_x)
    {
        Controls controls;
        controls.moveX = a_x;
        const auto result = a_menu.Step(a_context, controls, 0.016f);
        a_menu.Step(a_context, Controls{}, 0.016f);
        return result;
    }

    // Past the first frame, which only notes what is held.
    void Seed(Fixture& a_f, const Context& a_context) { a_f.menu.Step(a_context, Controls{}, 0.016f); }

    constexpr std::uint32_t kChoose = Protocol::kButtonSprint;
    constexpr std::uint32_t kBack = Protocol::kButtonEnterExit;
}

TEST_CASE("the list shows every section, and the ones that can't work now are greyed with a reason")
{
    Fixture f;
    auto    page = f.menu.Current(OnFoot());
    REQUIRE(page.rows.size() == 3);
    CHECK(page.rows[0].name == "Vehicles");
    CHECK(page.rows[0].available);
    CHECK(page.rows[1].name == "Tuning");
    CHECK_FALSE(page.rows[1].available);
    CHECK(page.rows[1].why == "Get in a vehicle first.");
    CHECK(page.rows[2].name == "Wardrobe");
    CHECK_FALSE(page.rows[2].available);

    page = f.menu.Current(InSultan());
    CHECK_FALSE(page.rows[0].available);
    CHECK(page.rows[0].why == "Get out of the vehicle first.");
    CHECK(page.rows[1].available);
}

TEST_CASE("only cars can be tuned")
{
    Fixture f;
    auto    bike = InSultan();
    bike.kind = VehicleKinds::Kind::Bike;
    const auto page = f.menu.Current(bike);
    CHECK_FALSE(page.rows[1].available);
    CHECK(page.rows[1].why == "Only cars can be tuned.");
}

TEST_CASE("choosing a greyed row says why and goes nowhere")
{
    Fixture f;
    Seed(f, OnFoot());
    Down(f.menu, OnFoot());  // Tuning
    const auto result = Tap(f.menu, OnFoot(), kChoose);
    CHECK(result.event == Event::Refused);
    CHECK(result.why == "Get in a vehicle first.");
    CHECK(f.menu.Depth() == 0);
    CHECK(f.menu.Why(OnFoot()) == "Get in a vehicle first.");
}

TEST_CASE("the vehicles come by kind, by their game names, without boats, trains or trailers")
{
    const auto list = BuildVehicleList(Names());
    const auto in = [&](Category a_category) {
        std::vector<std::string> names;
        for (const auto& entry : list) {
            if (entry.category == a_category) {
                names.push_back(entry.name);
            }
        }
        return names;
    };
    CHECK(in(Category::Cars) == std::vector<std::string>{ "Caddy", "Monster", "Sultan" });
    CHECK(in(Category::Bikes) == std::vector<std::string>{ "Quadbike", "Sanchez" });
    CHECK(in(Category::Bicycles) == std::vector<std::string>{ "BMX" });
    CHECK(in(Category::Planes) == std::vector<std::string>{ "Beagle", "Skimmer" });
    CHECK(in(Category::Helicopters) == std::vector<std::string>{ "Maverick" });
    for (const auto& entry : list) {
        CHECK(entry.name != "Predator");
        CHECK(entry.name != "Tram");
        CHECK(entry.name != "RC Bandit");
        CHECK(entry.name != "Article Trailer");
    }
}

TEST_CASE("choosing a vehicle spawns it, a plane in the air, and W/S wrap round")
{
    Fixture f;
    Seed(f, OnFoot());
    CHECK(Tap(f.menu, OnFoot(), kChoose).event == Event::Opened);  // Vehicles
    auto page = f.menu.Current(OnFoot());
    REQUIRE(page.rows.size() == 5);
    CHECK(page.rows[0].name == "Cars");
    CHECK(page.rows[3].name == "Planes");
    CHECK(Down(f.menu, OnFoot()).event == Event::Moved);
    CHECK(f.menu.Selected() == 1);

    Controls up;
    up.moveY = 1.0f;
    f.menu.Step(OnFoot(), up, 0.016f);  // up from Bikes
    f.menu.Step(OnFoot(), Controls{}, 0.016f);
    f.menu.Step(OnFoot(), up, 0.016f);  // and from Cars: round to the last
    f.menu.Step(OnFoot(), Controls{}, 0.016f);
    CHECK(f.menu.Selected() == 4);

    for (int i = 0; i < 1; i++) {
        Down(f.menu, OnFoot());  // wraps to Cars
    }
    CHECK(f.menu.Selected() == 0);
    CHECK(Tap(f.menu, OnFoot(), kChoose).event == Event::Opened);  // Cars
    page = f.menu.Current(OnFoot());
    CHECK(page.title == "Cars");
    const auto spawn = Tap(f.menu, OnFoot(), kChoose);  // Caddy
    CHECK(spawn.event == Event::Act);
    CHECK(spawn.action.what == Do::Spawn);
    CHECK(spawn.action.model == 457);
    CHECK_FALSE(spawn.action.airborne);

    // Back to the kinds, then a plane.
    CHECK(Tap(f.menu, OnFoot(), kBack).event == Event::Back);
    for (int i = 0; i < 3; i++) {
        Down(f.menu, OnFoot());
    }
    CHECK(Tap(f.menu, OnFoot(), kChoose).event == Event::Opened);
    const auto plane = Tap(f.menu, OnFoot(), kChoose);
    CHECK(plane.action.model == 511);
    CHECK(plane.action.airborne);
}

TEST_CASE("enter/exit goes back a page at a time and closes from the list")
{
    Fixture f;
    Seed(f, OnFoot());
    Tap(f.menu, OnFoot(), kChoose);
    Tap(f.menu, OnFoot(), kChoose);
    CHECK(f.menu.Depth() == 2);
    CHECK(Tap(f.menu, OnFoot(), kBack).event == Event::Back);
    CHECK(Tap(f.menu, OnFoot(), kBack).event == Event::Back);
    CHECK(f.menu.Depth() == 0);
    CHECK(Tap(f.menu, OnFoot(), kBack).event == Event::Close);
}

TEST_CASE("keys held when the menu opens count once they are let go")
{
    Fixture f;
    auto    result = f.menu.Step(OnFoot(), Hold(kChoose | kBack), 0.016f);
    CHECK(result.event == Event::None);
    result = f.menu.Step(OnFoot(), Hold(0), 0.016f);
    CHECK(result.event == Event::None);
    CHECK(f.menu.Depth() == 0);

    Controls held;
    held.moveY = -1.0f;
    f.menu.Open();
    f.menu.Step(OnFoot(), held, 0.016f);
    f.menu.Step(OnFoot(), held, 0.016f);
    f.menu.Step(OnFoot(), held, 0.5f);
    CHECK(f.menu.Selected() == 0);  // held since before it opened: nothing until let go
}

TEST_CASE("a held key repeats after a moment")
{
    Fixture f;
    Seed(f, OnFoot());
    Controls held;
    held.moveY = -1.0f;
    CHECK(f.menu.Step(OnFoot(), held, 0.016f).event == Event::Moved);
    CHECK(f.menu.Selected() == 1);
    CHECK(f.menu.Step(OnFoot(), held, 0.1f).event == Event::None);
    CHECK(f.menu.Step(OnFoot(), held, 0.4f).event == Event::Moved);
    CHECK(f.menu.Selected() == 2);
}

TEST_CASE("tuning: a long colour name is cut so it stays clear of the swatch")
{
    Fixture f;
    f.palette = Tuning::ParsePalette("col\n0,0,0 # 0 diamond blue poly metallic\n245,245,245 # 1 white\nend\n");
    auto car = InSultan();
    car.colours[0] = 0;
    Seed(f, car);
    Down(f.menu, car);
    CHECK(Tap(f.menu, car, kChoose).event == Event::Opened);
    const auto page = f.menu.Current(car);
    REQUIRE(!page.rows.empty());
    CHECK(std::string(page.rows[0].name) == "Colour 1: diamond blue p");
}

TEST_CASE("tuning: colours step with left and right and choosing, wrapping round the palette")
{
    Fixture f;
    const auto car = InSultan();
    Seed(f, car);
    Down(f.menu, car);  // Tuning
    CHECK(Tap(f.menu, car, kChoose).event == Event::Opened);
    auto page = f.menu.Current(car);
    REQUIRE(page.rows.size() >= 6);
    CHECK(page.rows[0].name == "Colour 1: white");
    CHECK(page.rows[0].value == "1");
    CHECK(page.rows[0].swatch == 1);
    CHECK(page.rows[1].name == "Colour 2: cherry red");

    auto more = Side(f.menu, car, 1.0f);
    CHECK(more.event == Event::Act);
    CHECK(more.action.tuneKind == Protocol::kTuneColour);
    CHECK(more.action.arg0 == 2);
    CHECK(more.action.arg1 == 0);
    const auto less = Side(f.menu, car, -1.0f);
    CHECK(less.action.arg0 == 0);
    const auto chosen = Tap(f.menu, car, kChoose);  // choosing steps on
    CHECK(chosen.event == Event::Act);
    CHECK(chosen.action.arg0 == 2);

    auto black = car;
    black.colours[0] = 0;
    CHECK(Side(f.menu, black, -1.0f).action.arg0 == Tuning::kColourCount - 1);
}

TEST_CASE("tuning: a car with no paint jobs greys the row, one with them steps through none and its jobs")
{
    Fixture f;
    auto    car = InSultan();
    auto    page = (Seed(f, car), Down(f.menu, car), Tap(f.menu, car, kChoose), f.menu.Current(car));
    CHECK(page.rows[2].name == "Paint job");
    CHECK_FALSE(page.rows[2].available);
    CHECK(page.rows[2].why == "This car has no paint jobs.");

    car.paintJobs = 3;
    page = f.menu.Current(car);
    CHECK(page.rows[2].available);
    CHECK(page.rows[2].value == "None");
    CHECK(page.rows[2].more.arg0 == 0);  // none -> the first
    CHECK(page.rows[2].less.arg0 == 2);  // none <- the last
    car.paintJob = 2;
    page = f.menu.Current(car);
    CHECK(page.rows[2].value == "3");
    CHECK(page.rows[2].more.arg0 == Protocol::kTunePaintJobNone);
    CHECK(page.rows[2].less.arg0 == 1);
}

TEST_CASE("tuning: wheels, nitro and each group list the parts the model takes, each on or off")
{
    Fixture f;
    auto    car = InSultan();
    Seed(f, car);
    Down(f.menu, car);
    Tap(f.menu, car, kChoose);
    const auto page = f.menu.Current(car);
    std::vector<std::string> names;
    for (const auto& row : page.rows) {
        names.push_back(row.name);
    }
    CHECK(names == std::vector<std::string>{ "Colour 1: white", "Colour 2: cherry red", "Paint job", "Wheels", "Hydraulics", "Nitro", "Side skirts", "Exhausts" });

    // Down to Wheels and open it.
    for (int i = 0; i < 3; i++) {
        Down(f.menu, car);
    }
    CHECK(Tap(f.menu, car, kChoose).event == Event::Opened);
    auto wheels = f.menu.Current(car);
    REQUIRE(wheels.rows.size() == 1);
    CHECK(wheels.rows[0].name == "Shadow");
    auto fit = Tap(f.menu, car, kChoose);
    CHECK(fit.event == Event::Act);
    CHECK(fit.action.tuneKind == Protocol::kTunePartOn);
    CHECK(fit.action.arg0 == (1073 & 0xFF));
    CHECK(fit.action.arg1 == (1073 >> 8));

    // Fitted now (the pose says so): choosing takes them off, and the row is lit.
    car.upgrades[0] = 1073;
    wheels = f.menu.Current(car);
    CHECK(wheels.rows[0].on);
    CHECK(wheels.rows[0].value == "On");
    const auto off = Tap(f.menu, car, kChoose);
    CHECK(off.action.tuneKind == Protocol::kTunePartOff);
    CHECK(off.action.arg0 == (1073 & 0xFF));
}

TEST_CASE("tuning: a car that takes nothing greys wheels and nitro; hydraulics are offered to every car")
{
    Fixture f;
    auto    car = InSultan();
    car.model = 457;  // the caddy: nitro only
    Seed(f, car);
    Down(f.menu, car);
    Tap(f.menu, car, kChoose);
    const auto page = f.menu.Current(car);
    CHECK_FALSE(page.rows[3].available);
    CHECK(page.rows[3].why == "This car takes no other wheels.");
    CHECK(page.rows[4].name == "Hydraulics");
    CHECK(page.rows[4].available);
    CHECK(page.rows[4].action.arg0 == (1087 & 0xFF));
    CHECK(page.rows[5].name == "Nitro");
    CHECK(page.rows[5].available);
}

TEST_CASE("tuning: hydraulics are greyed for a car whose handling takes none")
{
    Fixture f;
    auto    car = InSultan();
    car.hydraulics = false;
    Seed(f, car);
    Down(f.menu, car);
    Tap(f.menu, car, kChoose);
    const auto page = f.menu.Current(car);
    CHECK(page.rows[4].name == "Hydraulics");
    CHECK_FALSE(page.rows[4].available);
    CHECK(page.rows[4].why == "This car can't take hydraulics.");
    Down(f.menu, car);
    Down(f.menu, car);
    Down(f.menu, car);
    Down(f.menu, car);
    CHECK(Tap(f.menu, car, kChoose).event == Event::Refused);
}

TEST_CASE("getting out of the car under Tuning leaves the menu at its list")
{
    Fixture f;
    const auto car = InSultan();
    Seed(f, car);
    Down(f.menu, car);
    Tap(f.menu, car, kChoose);
    CHECK(f.menu.Depth() == 1);
    f.menu.Step(OnFoot(), Controls{}, 0.016f);
    CHECK(f.menu.Depth() == 0);
    CHECK(f.menu.Current(OnFoot()).rows[1].name == "Tuning");
}

TEST_CASE("a long page scrolls to keep the highlight in view")
{
    Menu menu;
    CHECK(menu.Visible(5) == std::make_pair<std::size_t, std::size_t>(0, 5));
    std::unordered_map<std::uint16_t, std::string> names;
    for (std::uint16_t model = 400; model < 440; model++) {
        names[model] = "Car " + std::to_string(model);
    }
    menu.Add(std::make_unique<VehiclesSection>(BuildVehicleList(names)));
    menu.Open();
    Context foot;
    menu.Step(foot, Controls{}, 0.016f);
    Tap(menu, foot, kChoose);  // Vehicles
    Tap(menu, foot, kChoose);  // Cars (all of them are cars here)
    const auto page = menu.Current(foot);
    REQUIRE(page.rows.size() > kVisibleRows);
    CHECK(menu.Visible(page.rows.size()).first == 0);
    for (int i = 0; i < 20; i++) {
        Down(menu, foot);
    }
    const auto [first, end] = menu.Visible(page.rows.size());
    CHECK(end - first == kVisibleRows);
    CHECK(menu.Selected() >= first);
    CHECK(menu.Selected() < end);
}

TEST_CASE("the context follows the pose")
{
    Protocol::PlayerState pose{};
    CHECK_FALSE(ContextOf(&pose).inVehicle);
    CHECK_FALSE(ContextOf(nullptr).inVehicle);
    pose.flags = Protocol::kPlayerInVehicle;
    pose.vehicleModel = 560;
    pose.vehicleColours[0] = 7;
    pose.vehicleColours[1] = 9;
    pose.vehicleUpgrades[2] = 1028;
    pose.paintJob = 1;
    pose.paintJobs = 3 | Protocol::kPaintJobsHydraulics;
    const auto context = ContextOf(&pose);
    CHECK(context.hydraulics);
    CHECK(context.inVehicle);
    CHECK(context.kind == VehicleKinds::Kind::Car);
    CHECK(context.colours[1] == 9);
    CHECK(context.Wears(1028));
    CHECK_FALSE(context.Wears(1029));
    CHECK_FALSE(context.Wears(0));
    CHECK(context.paintJobs == 3);
}

TEST_CASE("a section can be added after the menu was built, as the wardrobe will")
{
    class Fixed final : public Section
    {
    public:
        std::string Name() const override { return "Hats"; }
        bool        Available(const Context& a_context, std::string& a_why) const override
        {
            a_why = "Get out of the vehicle first.";
            return !a_context.inVehicle;
        }
        Page Build(const Context&, const std::vector<int>&) const override
        {
            Page page;
            page.title = "Hats";
            Row row;
            row.name = "Fedora";
            row.action = Action::Tune(Protocol::kTuneColour, 1);
            page.rows.push_back(row);
            return page;
        }
    };
    Menu menu;
    menu.Add(std::make_unique<Fixed>());
    menu.Open();
    Context foot;
    menu.Step(foot, Controls{}, 0.016f);
    CHECK(Tap(menu, foot, kChoose).event == Event::Opened);
    CHECK(menu.Current(foot).title == "Hats");
    CHECK(Tap(menu, foot, kChoose).event == Event::Act);
}

TEST_CASE("the Homies page calls one, the whole crew, or sends them home")
{
    Menu menu;
    menu.Add(std::make_unique<HomiesSection>());
    menu.Open();
    Context foot;
    foot.crewOn = true;
    menu.Step(foot, Controls{}, 0.016f);
    CHECK(Tap(menu, foot, kChoose).event == Event::Opened);
    auto page = menu.Current(foot);
    REQUIRE(page.rows.size() == 3);
    CHECK(page.rows[0].value == "0/7");
    CHECK(page.rows[0].available);
    CHECK_FALSE(page.rows[2].available);  // nobody to send home
    auto result = Tap(menu, foot, kChoose);
    CHECK(result.event == Event::Act);
    CHECK(result.action.what == Do::Call);
    CHECK(result.action.arg0 == 1);

    foot.crew = 7;
    page = menu.Current(foot);
    CHECK_FALSE(page.rows[0].available);
    CHECK(page.rows[1].available);  // a full crew can still be brought here
    CHECK(page.rows[2].available);
    CHECK(Tap(menu, foot, kChoose).event == Event::Refused);
    menu.Select(1);
    result = Tap(menu, foot, kChoose);
    CHECK(result.action.what == Do::Call);
    CHECK(result.action.arg0 == 0);
    menu.Select(2);
    CHECK(Tap(menu, foot, kChoose).action.what == Do::SendHome);
}

TEST_CASE("no Homies page in a vehicle or with the crew off")
{
    HomiesSection section;
    Context       context;
    std::string   why;
    CHECK_FALSE(section.Available(context, why));
    CHECK(why == "The crew is off in AhShitRim.ini.");
    context.crewOn = true;
    CHECK(section.Available(context, why));
    context.inVehicle = true;
    CHECK_FALSE(section.Available(context, why));
    CHECK(why == "Get out of the vehicle first.");
}
