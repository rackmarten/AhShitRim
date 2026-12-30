// The \ menu (docs/DESIGN.md, "The \ menu"), the game-free half: San Andreas's standard menu (Ammu-Nation's look) with one
// row for each section: Vehicles, Tuning, Wardrobe and Homies. A section is a plug-in:
// it says whether it can work now (a row that can't stays in the list in dark grey and says why), and builds its pages from
// what CJ and his vehicle are now. The menu keeps where the player is (a stack of rows) and turns CJ's actions into what to
// do: spawn a vehicle, tune the one he drives, call the crew. Pages are built again every frame, so the pose San Andreas sends is always
// what's drawn. Header-only and free of game types, so the protocol tests cover it; skse/src/player/DebugMenu.cpp feeds
// it and draws it with SaHud.
//
// Adding a section: derive from Section, give it a name, an Available rule and Build, and Menu::Add it.
// Build(context, path) answers for the page under the section: an empty path is its first page, a row's `child` opens
// the page whose path is the children chosen so far.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../ahshitrim_protocol.h"
#include "crew.h"
#include "tuning.h"
#include "vehicle_kinds.h"
#include "wardrobe.h"

namespace AhShitRim::DebugMenu
{
    inline constexpr std::size_t kVisibleRows = 10;  // a longer page scrolls
    inline constexpr int         kNoChild = -1;

    // ---- What the menu knows of CJ ----

    // What the last pose from San Andreas says about CJ and the vehicle he drives.
    struct Context
    {
        bool               inVehicle = false;
        VehicleKinds::Kind kind = VehicleKinds::Kind::Unknown;  // of the vehicle he drives
        std::uint16_t      model = 0;
        std::uint8_t       colours[2] = {};
        std::uint16_t      upgrades[Protocol::kUpgradeMax] = {};
        std::uint8_t       paintJob = Protocol::kTunePaintJobNone;
        std::uint8_t       paintJobs = 0;
        bool               hydraulics = true;  // its handling takes them
        std::array<std::uint32_t, Wardrobe::kPartCount> worn{};  // v42: the texture key CJ wears in each clothes part (Wardrobe::Outfit::Worn), 0 for none; the caller fills it
        bool               crewOn = false;  // the Grove Street crew is on; the caller fills these two
        int                crew = 0;        // how many follow CJ or are on their way to

        bool Wears(std::uint16_t a_part) const
        {
            return a_part != 0 && std::find(std::begin(upgrades), std::end(upgrades), a_part) != std::end(upgrades);
        }
    };

    // The context from a pose (a_pose null: on foot, the pose isn't in yet).
    inline Context ContextOf(const Protocol::PlayerState* a_pose)
    {
        Context context;
        if (a_pose && (a_pose->flags & Protocol::kPlayerInVehicle) && a_pose->vehicleModel) {
            context.inVehicle = true;
            context.model = a_pose->vehicleModel;
            context.kind = VehicleKinds::KindOf(a_pose->vehicleModel);
            context.colours[0] = a_pose->vehicleColours[0];
            context.colours[1] = a_pose->vehicleColours[1];
            std::copy(std::begin(a_pose->vehicleUpgrades), std::end(a_pose->vehicleUpgrades), context.upgrades);
            context.paintJob = a_pose->paintJob;
            context.paintJobs = a_pose->paintJobs & Protocol::kPaintJobsCount;
            context.hydraulics = (a_pose->paintJobs & Protocol::kPaintJobsHydraulics) != 0;
        }
        return context;
    }

    // ---- Rows, pages and sections ----

    enum class Do : std::uint8_t
    {
        Nothing,
        Spawn,  // model, airborne
        Tune,   // tuneKind, arg0, arg1
        Wear,   // item: an index into Wardrobe::Catalogue
        Strip,  // arg0: the clothes part to take everything off
        Call,   // arg0: how many more homies come to CJ, 0 for the whole crew
        SendHome,  // the crew goes
    };

    struct Action
    {
        Do            what = Do::Nothing;
        std::uint16_t model = 0;
        bool          airborne = false;
        std::uint8_t  tuneKind = 0;
        std::uint8_t  arg0 = 0;
        std::uint8_t  arg1 = 0;
        std::uint16_t item = 0;

        static Action Wear(std::uint16_t a_item)
        {
            Action action;
            action.what = Do::Wear;
            action.item = a_item;
            return action;
        }
        static Action Strip(std::uint8_t a_part)
        {
            Action action;
            action.what = Do::Strip;
            action.arg0 = a_part;
            return action;
        }
        static Action Call(std::uint8_t a_count)
        {
            Action action;
            action.what = Do::Call;
            action.arg0 = a_count;
            return action;
        }
        static Action SendHome()
        {
            Action action;
            action.what = Do::SendHome;
            return action;
        }
        static Action Spawn(std::uint16_t a_model, bool a_airborne)
        {
            Action action;
            action.what = Do::Spawn;
            action.model = a_model;
            action.airborne = a_airborne;
            return action;
        }
        static Action Tune(std::uint8_t a_kind, std::uint8_t a_arg0, std::uint8_t a_arg1 = 0)
        {
            Action action;
            action.what = Do::Tune;
            action.tuneKind = a_kind;
            action.arg0 = a_arg0;
            action.arg1 = a_arg1;
            return action;
        }
        static Action Part(bool a_on, std::uint16_t a_part)
        {
            return Tune(a_on ? Protocol::kTunePartOn : Protocol::kTunePartOff, static_cast<std::uint8_t>(a_part & 0xFF), static_cast<std::uint8_t>(a_part >> 8));
        }
    };

    struct Row
    {
        std::string name;
        std::string value;        // the right column
        bool        available = true;
        std::string why;          // the help box's line while it isn't
        bool        on = false;   // green: fitted, or the one chosen
        int         child = kNoChild;  // choosing opens this page of the section
        Action      action;       // choosing does this (a row with no child)
        bool        stepper = false;   // left and right do less and more, choosing does more
        Action      less;
        Action      more;
        int         swatch = -1;  // a colour table index to draw a box of beside the value, -1 for none
    };

    struct Page
    {
        std::string      title;
        std::vector<Row> rows;
    };

    class Section
    {
    public:
        virtual ~Section() = default;
        virtual std::string Name() const = 0;
        // Whether the section can work now; a_why says why not, for the help box.
        virtual bool Available(const Context& a_context, std::string& a_why) const = 0;
        // The page at a_path (the children chosen under the section's row).
        virtual Page Build(const Context& a_context, const std::vector<int>& a_path) const = 0;
    };

    // A row that is there to be seen and not used yet (a section that has no data to show).
    class Placeholder final : public Section
    {
    public:
        Placeholder(std::string a_name, std::string a_why) : _name(std::move(a_name)), _why(std::move(a_why)) {}
        std::string Name() const override { return _name; }
        bool        Available(const Context&, std::string& a_why) const override
        {
            a_why = _why;
            return false;
        }
        Page Build(const Context&, const std::vector<int>&) const override { return {}; }

    private:
        std::string _name;
        std::string _why;
    };

    // ---- Vehicles ----

    enum class Category : std::uint8_t
    {
        Cars,
        Bikes,
        Bicycles,
        Planes,
        Helicopters,
        Count,
    };

    constexpr const char* NameOf(Category a_category)
    {
        switch (a_category) {
        case Category::Cars: return "Cars";
        case Category::Bikes: return "Bikes";
        case Category::Bicycles: return "Bicycles";
        case Category::Planes: return "Planes";
        default: return "Helicopters";
        }
    }

    // The menu's category for a kind of vehicle; Count for the ones the menu doesn't list (boats, trains, trailers, the
    // radio-controlled ones, and what San Andreas can't spawn).
    constexpr Category CategoryOf(VehicleKinds::Kind a_kind)
    {
        using VehicleKinds::Kind;
        switch (a_kind) {
        case Kind::Car:
        case Kind::MonsterTruck: return Category::Cars;
        case Kind::Bike:
        case Kind::Quad: return Category::Bikes;
        case Kind::Bicycle: return Category::Bicycles;
        case Kind::Plane: return Category::Planes;
        case Kind::Heli: return Category::Helicopters;
        default: return Category::Count;
        }
    }

    struct VehicleEntry
    {
        std::uint16_t model = 0;
        std::string   name;
        Category      category = Category::Cars;
    };

    inline bool NameBefore(const std::string& a_left, const std::string& a_right)
    {
        return Tuning::Lower(a_left) < Tuning::Lower(a_right);
    }

    // Every vehicle the menu lists, from the names San Andreas's HUD gives them (Gxt::VehicleNames: model -> game name):
    // sorted by name inside its category.
    inline std::vector<VehicleEntry> BuildVehicleList(const std::unordered_map<std::uint16_t, std::string>& a_names)
    {
        std::vector<VehicleEntry> out;
        for (std::uint32_t model = VehicleKinds::kFirstModel; model <= VehicleKinds::kLastModel; model++) {
            const auto id = static_cast<std::uint16_t>(model);
            const auto name = a_names.find(id);
            const auto category = CategoryOf(VehicleKinds::KindOf(id));
            if (name == a_names.end() || category == Category::Count || !VehicleKinds::Spawnable(id)) {
                continue;
            }
            out.push_back({ id, name->second, category });
        }
        std::stable_sort(out.begin(), out.end(), [](const VehicleEntry& a, const VehicleEntry& b) {
            return a.category != b.category ? a.category < b.category : NameBefore(a.name, b.name);
        });
        return out;
    }

    // Vehicles, then a kind, then the vehicle: choosing one spawns it (a plane in the air, as AIR does) and closes the menu.
    class VehiclesSection final : public Section
    {
    public:
        explicit VehiclesSection(std::vector<VehicleEntry> a_vehicles) : _vehicles(std::move(a_vehicles)) {}

        std::string Name() const override { return "Vehicles"; }

        bool Available(const Context& a_context, std::string& a_why) const override
        {
            if (a_context.inVehicle) {
                a_why = "Get out of the vehicle first.";
                return false;
            }
            if (_vehicles.empty()) {
                a_why = "San Andreas's vehicle list isn't loaded.";
                return false;
            }
            return true;
        }

        Page Build(const Context&, const std::vector<int>& a_path) const override
        {
            Page page;
            if (a_path.empty()) {
                page.title = "Vehicles";
                for (int c = 0; c < static_cast<int>(Category::Count); c++) {
                    const auto count = std::count_if(_vehicles.begin(), _vehicles.end(), [&](const VehicleEntry& v) { return static_cast<int>(v.category) == c; });
                    if (count > 0) {
                        Row row;
                        row.name = NameOf(static_cast<Category>(c));
                        row.value = std::to_string(count);
                        row.child = c;
                        page.rows.push_back(std::move(row));
                    }
                }
                return page;
            }
            const auto category = static_cast<Category>(a_path.front());
            page.title = NameOf(category);
            for (const auto& vehicle : _vehicles) {
                if (vehicle.category == category) {
                    Row row;
                    row.name = vehicle.name;
                    row.action = Action::Spawn(vehicle.model, category == Category::Planes);
                    page.rows.push_back(std::move(row));
                }
            }
            return page;
        }

    private:
        std::vector<VehicleEntry> _vehicles;
    };

    // ---- Tuning ----

    class TuningSection final : public Section
    {
    public:
        // The catalogue and palette outlive the section.
        TuningSection(const Tuning::Catalogue* a_catalogue, const std::vector<Tuning::Colour>* a_palette) : _catalogue(a_catalogue), _palette(a_palette) {}

        static constexpr int kWheels = 1;
        static constexpr int kNitro = 2;
        static constexpr int kGroupBase = 10;  // + Tuning::Group

        std::string Name() const override { return "Tuning"; }

        bool Available(const Context& a_context, std::string& a_why) const override
        {
            if (!a_context.inVehicle) {
                a_why = "Get in a vehicle first.";
                return false;
            }
            if (a_context.kind != VehicleKinds::Kind::Car) {
                a_why = "Only cars can be tuned.";
                return false;
            }
            return true;
        }

        Page Build(const Context& a_context, const std::vector<int>& a_path) const override
        {
            const auto* parts = _catalogue ? _catalogue->Of(a_context.model) : nullptr;
            Page        page;
            if (a_path.empty()) {
                page.title = "Tuning";
                page.rows.push_back(ColourRow(a_context, 0));
                page.rows.push_back(ColourRow(a_context, 1));
                page.rows.push_back(PaintJobRow(a_context));
                if (parts && !parts->wheels.empty()) {
                    page.rows.push_back(Opens("Wheels", kWheels));
                } else {
                    page.rows.push_back(Unavailable("Wheels", "This car takes no other wheels."));
                }
                page.rows.push_back(a_context.hydraulics ? Toggle("Hydraulics", Tuning::kHydraulics, a_context) :
                                                           Unavailable("Hydraulics", "This car can't take hydraulics."));
                if (parts && (parts->nitro2x || parts->nitro5x || parts->nitro10x)) {
                    page.rows.push_back(Opens("Nitro", kNitro));
                } else {
                    page.rows.push_back(Unavailable("Nitro", "This car takes no nitro."));
                }
                if (parts) {
                    for (std::size_t g = 0; g < static_cast<std::size_t>(Tuning::Group::Count); g++) {
                        if (!parts->groups[g].empty()) {
                            page.rows.push_back(Opens(Tuning::NameOf(static_cast<Tuning::Group>(g)), kGroupBase + static_cast<int>(g)));
                        }
                    }
                }
                return page;
            }
            const int child = a_path.front();
            if (child == kWheels && parts) {
                page.title = "Wheels";
                for (const auto& wheel : parts->wheels) {
                    page.rows.push_back(Toggle(wheel.name, wheel.id, a_context));
                }
            } else if (child == kNitro && parts) {
                page.title = "Nitro";
                if (parts->nitro2x) page.rows.push_back(Toggle("Nitro 2x", Tuning::kNitro2x, a_context));
                if (parts->nitro5x) page.rows.push_back(Toggle("Nitro 5x", Tuning::kNitro5x, a_context));
                if (parts->nitro10x) page.rows.push_back(Toggle("Nitro 10x", Tuning::kNitro10x, a_context));
            } else if (child >= kGroupBase && child < kGroupBase + static_cast<int>(Tuning::Group::Count) && parts) {
                const auto group = static_cast<Tuning::Group>(child - kGroupBase);
                page.title = Tuning::NameOf(group);
                for (const auto& part : parts->Of(group)) {
                    page.rows.push_back(Toggle(part.name, part.id, a_context));
                }
            }
            return page;
        }

    private:
        static Row Opens(std::string a_name, int a_child)
        {
            Row row;
            row.name = std::move(a_name);
            row.child = a_child;
            return row;
        }

        static Row Unavailable(std::string a_name, std::string a_why)
        {
            Row row;
            row.name = std::move(a_name);
            row.available = false;
            row.why = std::move(a_why);
            return row;
        }

        // A part, fitted or not: choosing takes it off or puts it on.
        static Row Toggle(std::string a_name, std::uint16_t a_part, const Context& a_context)
        {
            Row row;
            row.name = std::move(a_name);
            row.on = a_context.Wears(a_part);
            row.value = row.on ? "On" : "";
            row.action = Action::Part(!row.on, a_part);
            return row;
        }

        Row ColourRow(const Context& a_context, int a_which) const
        {
            const int colour = (std::min<int>)(a_context.colours[a_which], Tuning::kColourCount - 1);
            Row       row;
            row.name = std::string("Colour ") + std::to_string(a_which + 1);
            if (_palette && static_cast<std::size_t>(colour) < _palette->size() && !(*_palette)[colour].name.empty()) {
                // Cut to what fits left of the swatch: "diamond blue poly" would run into it.
                row.name += ": " + (*_palette)[colour].name.substr(0, 14);
                while (row.name.back() == ' ') {
                    row.name.pop_back();
                }
            }
            row.value = std::to_string(colour);
            row.stepper = true;
            const auto which = static_cast<std::uint8_t>(a_which);
            row.less = Action::Tune(Protocol::kTuneColour, static_cast<std::uint8_t>((colour + Tuning::kColourCount - 1) % Tuning::kColourCount), which);
            row.more = Action::Tune(Protocol::kTuneColour, static_cast<std::uint8_t>((colour + 1) % Tuning::kColourCount), which);
            row.swatch = colour;
            return row;
        }

        // None, then the model's paint jobs 1 to n.
        static Row PaintJobRow(const Context& a_context)
        {
            if (a_context.paintJobs == 0) {
                return Unavailable("Paint job", "This car has no paint jobs.");
            }
            const int steps = a_context.paintJobs + 1;
            const int at = a_context.paintJob == Protocol::kTunePaintJobNone ? 0 : a_context.paintJob + 1;
            const auto job = [&](int a_step) {
                return Action::Tune(Protocol::kTunePaintJob, a_step == 0 ? Protocol::kTunePaintJobNone : static_cast<std::uint8_t>(a_step - 1));
            };
            Row row;
            row.name = "Paint job";
            row.value = at == 0 ? "None" : std::to_string(at);
            row.on = at != 0;
            row.stepper = true;
            row.less = job((at + steps - 1) % steps);
            row.more = job((at + 1) % steps);
            return row;
        }

        const Tuning::Catalogue*            _catalogue;
        const std::vector<Tuning::Colour>* _palette;
    };

    // ---- Wardrobe ----

    // CJ's clothes by slot, each item by its shop name; on foot only. Choosing one puts it on (and it is lit while worn); an
    // optional slot (hats, glasses, chains, watches) has a None row that takes it off.
    class WardrobeSection final : public Section
    {
    public:
        // The catalogue outlives the section.
        explicit WardrobeSection(const Wardrobe::Catalogue* a_catalogue) : _catalogue(a_catalogue) {}

        std::string Name() const override { return "Wardrobe"; }

        bool Available(const Context& a_context, std::string& a_why) const override
        {
            if (a_context.inVehicle) {
                a_why = "Get out of the vehicle first.";
                return false;
            }
            if (!_catalogue || _catalogue->Size() == 0) {
                a_why = "San Andreas's clothes aren't loaded.";
                return false;
            }
            return true;
        }

        Page Build(const Context& a_context, const std::vector<int>& a_path) const override
        {
            using Wardrobe::Slot;
            Page page;
            if (!_catalogue) {
                return page;
            }
            if (a_path.empty()) {
                page.title = "Wardrobe";
                for (int s = 0; s < static_cast<int>(Slot::Count); s++) {
                    const auto count = _catalogue->Of(static_cast<Slot>(s)).size();
                    if (count > 0) {
                        Row row;
                        row.name = Wardrobe::NameOf(static_cast<Slot>(s));
                        row.value = std::to_string(count);
                        row.child = s;
                        page.rows.push_back(std::move(row));
                    }
                }
                return page;
            }
            if (a_path.front() < 0 || a_path.front() >= static_cast<int>(Slot::Count)) {
                return page;
            }
            const auto slot = static_cast<Slot>(a_path.front());
            const auto part = Wardrobe::PartOf(slot);
            const auto worn = a_context.worn[part];
            page.title = Wardrobe::NameOf(slot);
            if (Wardrobe::Optional(slot)) {
                Row row;
                row.name = "None";
                row.on = worn == 0;
                row.value = row.on ? "On" : "";
                row.action = Action::Strip(part);
                page.rows.push_back(std::move(row));
            }
            for (const auto index : _catalogue->Of(slot)) {
                const auto* item = _catalogue->At(index);
                Row         row;
                row.name = item->name;
                row.on = worn == item->key;
                row.value = row.on ? "On" : "";
                row.action = Action::Wear(index);
                page.rows.push_back(std::move(row));
            }
            return page;
        }

    private:
        const Wardrobe::Catalogue* _catalogue;
    };

    // ---- The menu ----

    // CJ's actions this frame, as the input builds them (W/S and the arrows, A/D, sprint, enter/exit), plus E.
    struct Controls
    {
        float         moveX = 0.0f;
        float         moveY = 0.0f;
        std::uint32_t buttons = 0;
        bool          activate = false;  // E, pressed this frame
    };

    enum class Event : std::uint8_t
    {
        None,
        Moved,
        Opened,   // into a page
        Back,     // out of one
        Close,    // out of the menu
        Act,      // do Result::action
        Refused,  // a row that can't work now: Result::why
    };

    struct Result
    {
        Event       event = Event::None;
        Action      action;
        std::string why;
    };

    // Held keys repeat after kRepeatDelay every kRepeatEvery, as San Andreas's menus do (the same as the shop's).
    class Repeater
    {
    public:
        static constexpr float kRepeatDelay = 0.4f;
        static constexpr float kRepeatEvery = 0.12f;

        void Reset()
        {
            _stale = false;
            _held = 0;
            _heldFor = 0.0f;
        }

        // How many steps the direction a_dir (-1, 0, 1) makes this frame. a_seeded false: the first frame, whose held
        // key counts only once let go.
        int Step(int a_dir, bool a_seeded, float a_delta)
        {
            if (!a_seeded && a_dir != 0) {
                _stale = true;
            }
            if (a_dir == 0 || _stale) {
                _stale = _stale && a_dir != 0;
                _held = 0;
                _heldFor = 0.0f;
                return 0;
            }
            if (a_dir != _held) {
                _held = a_dir;
                _heldFor = 0.0f;
                return 1;
            }
            int         moves = 0;
            const float before = _heldFor;
            _heldFor += a_delta;
            for (float at = kRepeatDelay; at <= _heldFor; at += kRepeatEvery) {
                if (at > before) {
                    moves++;
                }
            }
            return moves;
        }

    private:
        bool  _stale = false;
        int   _held = 0;
        float _heldFor = 0.0f;
    };

    // ---- Homies ----

    // Grove Street homies called to where CJ stands, following him at once: for when a door or fast travel lost them. As many as
    // San Andreas's group holds, whatever Thane titles he has (G still goes by those).
    class HomiesSection final : public Section
    {
    public:
        std::string Name() const override { return "Homies"; }

        bool Available(const Context& a_context, std::string& a_why) const override
        {
            if (!a_context.crewOn) {
                a_why = "The crew is off in AhShitRim.ini.";
                return false;
            }
            if (a_context.inVehicle) {
                a_why = "Get out of the vehicle first.";
                return false;
            }
            return true;
        }

        Page Build(const Context& a_context, const std::vector<int>&) const override
        {
            Page page;
            page.title = "Homies";
            Row one;
            one.name = "Call a homie";
            one.value = std::to_string(a_context.crew) + "/" + std::to_string(Crew::kFollowerMax);
            one.available = a_context.crew < Crew::kFollowerMax;
            one.why = "Your crew is full.";
            one.action = Action::Call(1);
            page.rows.push_back(std::move(one));
            Row all;  // with a full crew too: it brings the ones who are far off
            all.name = "Call the whole crew";
            all.action = Action::Call(0);
            page.rows.push_back(std::move(all));
            Row home;
            home.name = "Send them home";
            home.available = a_context.crew > 0;
            home.why = "Nobody follows you.";
            home.action = Action::SendHome();
            page.rows.push_back(std::move(home));
            return page;
        }
    };

    class Menu
    {
    public:
        void Add(std::unique_ptr<Section> a_section) { _sections.push_back(std::move(a_section)); }
        std::size_t SectionCount() const { return _sections.size(); }

        void Open()
        {
            _levels.assign(1, Level{});
            _seeded = false;
            _choose = _back = false;
            _up.Reset();
            _side.Reset();
        }

        bool InSection() const { return _levels.size() > 1; }
        // How deep: 0 the list of sections.
        std::size_t Depth() const { return _levels.empty() ? 0 : _levels.size() - 1; }
        std::size_t Selected() const { return _levels.empty() ? 0 : _levels.back().row; }

        // The page now, built from a_context: the list of sections, or a section's page.
        Page Current(const Context& a_context) const
        {
            Page page;
            if (_levels.size() <= 1) {
                page.title = "Menu";
                for (const auto& section : _sections) {
                    std::string why;
                    Row         row;
                    row.name = section->Name();
                    row.available = section->Available(a_context, why);
                    row.why = why;
                    row.child = kNoChild;
                    page.rows.push_back(std::move(row));
                }
                return page;
            }
            std::vector<int> path;
            for (std::size_t i = 2; i < _levels.size(); i++) {
                path.push_back(_levels[i].child);
            }
            const auto section = static_cast<std::size_t>(_levels[1].child);
            return section < _sections.size() ? _sections[section]->Build(a_context, path) : Page{};
        }

        // Puts the highlight on row a_row of the page (kept inside it): for the test kit, which can't count down a page of a
        // hundred vehicles the way a player scrolls.
        void Select(std::size_t a_row)
        {
            if (!_levels.empty()) {
                _levels.back().row = a_row;
            }
        }

        // The rows to draw: first and one past the last of a page of a_rows rows, the selection kept on the screen.
        std::pair<std::size_t, std::size_t> Visible(std::size_t a_rows) const
        {
            if (a_rows <= kVisibleRows) {
                return { 0, a_rows };
            }
            const std::size_t row = Selected();
            const std::size_t first = row > kVisibleRows / 2 ? (std::min)(row - kVisibleRows / 2, a_rows - kVisibleRows) : 0;
            return { first, first + kVisibleRows };
        }

        // The help box line for the highlighted row: why it can't be used, "" if it can.
        std::string Why(const Context& a_context) const
        {
            const auto page = Current(a_context);
            const auto row = Selected();
            return row < page.rows.size() && !page.rows[row].available ? page.rows[row].why : std::string();
        }

        Result Step(const Context& a_context, const Controls& a_controls, float a_delta)
        {
            if (_levels.empty()) {
                Open();
            }
            // A section that can't work any more (CJ got out of the car under Tuning) leaves the player at the list.
            if (_levels.size() > 1) {
                std::string why;
                const auto  section = static_cast<std::size_t>(_levels[1].child);
                if (section >= _sections.size() || !_sections[section]->Available(a_context, why)) {
                    _levels.resize(1);
                }
            }
            auto page = Current(a_context);
            Clamp(page.rows.size());

            const int  dirY = a_controls.moveY > 0.5f || (a_controls.buttons & Protocol::kButtonLeanForward) ? -1
                              : a_controls.moveY < -0.5f || (a_controls.buttons & Protocol::kButtonLeanBack) ? 1
                                                                                                              : 0;
            const int  dirX = a_controls.moveX > 0.5f ? 1 : a_controls.moveX < -0.5f ? -1 : 0;
            const bool choose = (a_controls.buttons & Protocol::kButtonSprint) != 0;
            const bool back = (a_controls.buttons & Protocol::kButtonEnterExit) != 0;
            // Keys already down when the menu opened (the key's own press, a held W) count once let go.
            const bool seeded = _seeded;
            const bool chooseEdge = seeded && choose && !_choose;
            const bool backEdge = seeded && back && !_back;
            _choose = choose;
            _back = back;
            _seeded = true;
            const int moves = _up.Step(dirY, seeded, a_delta);
            const int sides = _side.Step(dirX, seeded, a_delta);

            if (backEdge) {
                if (_levels.size() > 1) {
                    _levels.pop_back();
                    return { Event::Back, {}, {} };
                }
                return { Event::Close, {}, {} };
            }
            if (page.rows.empty()) {
                return { Event::None, {}, {} };
            }
            const auto& row = page.rows[_levels.back().row];
            if (chooseEdge || a_controls.activate) {
                return Choose(row, page);
            }
            if (sides != 0 && row.stepper && row.available) {
                return { Event::Act, dirX > 0 ? row.more : row.less, {} };
            }
            if (moves > 0) {
                const std::size_t rows = page.rows.size();
                auto&             at = _levels.back().row;
                for (int i = 0; i < moves; i++) {
                    at = dirY > 0 ? (at + 1) % rows : (at + rows - 1) % rows;
                }
                return { Event::Moved, {}, {} };
            }
            return { Event::None, {}, {} };
        }

    private:
        struct Level
        {
            int         child = kNoChild;  // the section (level 1) or the page chosen (the rest)
            std::size_t row = 0;           // the highlighted row of the page this level opened
        };

        Result Choose(const Row& a_row, const Page&)
        {
            const auto selected = _levels.back().row;
            if (!a_row.available) {
                return { Event::Refused, {}, a_row.why };
            }
            if (_levels.size() == 1) {
                _levels.push_back(Level{ static_cast<int>(selected), 0 });  // a section's first page
                return { Event::Opened, {}, {} };
            }
            if (a_row.child != kNoChild) {
                _levels.push_back(Level{ a_row.child, 0 });
                return { Event::Opened, {}, {} };
            }
            if (a_row.stepper) {
                return { Event::Act, a_row.more, {} };
            }
            if (a_row.action.what != Do::Nothing) {
                return { Event::Act, a_row.action, {} };
            }
            return {};
        }

        void Clamp(std::size_t a_rows)
        {
            auto& row = _levels.back().row;
            if (a_rows == 0) {
                row = 0;
            } else if (row >= a_rows) {
                row = a_rows - 1;
            }
        }

        std::vector<std::unique_ptr<Section>> _sections;
        std::vector<Level>                    _levels{ Level{} };  // [0] the list, [1] the section, then its pages
        bool                                  _seeded = false;
        bool                                  _choose = false;
        bool                                  _back = false;
        Repeater                              _up;
        Repeater                              _side;
    };
}
