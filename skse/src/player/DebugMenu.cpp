#include "player/DebugMenu.h"

#include "Ini.h"
#include "gxt.h"
#include "img.h"
#include "hud/SaHud.h"
#include "player/Arms.h"
#include "player/GarageSync.h"
#include "player/Homies.h"
#include "player/PlayerSync.h"
#include "player/WardrobeSync.h"
#include "tuning.h"

#include <filesystem>
#include <fstream>

namespace AhShitRim::DebugMenu
{
    namespace
    {
        struct State
        {
            bool                         open = false;
            bool                         ready = false;
            Menu                         menu;
            Tuning::Catalogue            catalogue;
            std::vector<Tuning::Colour>  palette;
            std::string                  help;
            std::string                  lastWhy;
            Protocol::PlayerState        pose{};
            bool                         haveContext = false;
            float                        poseAge = 0.0f;  // seconds since a pose was read
        } state;

        std::vector<std::uint8_t> ReadFile(const std::filesystem::path& a_path)
        {
            std::ifstream file(a_path, std::ios::binary);
            if (!file) {
                return {};
            }
            return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        }

        std::string_view View(const std::vector<std::uint8_t>& a_bytes) { return { reinterpret_cast<const char*>(a_bytes.data()), a_bytes.size() }; }

        // What a row asks for.
        void Perform(const Action& a_action, const Context& a_context)
        {
            switch (a_action.what) {
            case Do::Spawn: {
                const auto refusal = PlayerSync::MenuSpawn(a_action.model, a_action.airborne);
                if (refusal.empty()) {
                    SKSE::log::info("menu: spawns model {}{}", a_action.model, a_action.airborne ? " flying" : "");
                    Close();  // the vehicle is in front of CJ: the menu is done
                } else {
                    SaHud::ShowHelp(refusal, 3.0f);
                    SKSE::log::info("menu: model {} refused: {}", a_action.model, refusal);
                }
                break;
            }
            case Do::Tune:
                PlayerSync::RequestTune(a_action.tuneKind, a_action.arg0, a_action.arg1);
                break;
            case Do::Wear:
                Wardrobe::Wear(a_action.item);
                break;
            case Do::Strip:
                Wardrobe::TakeOff(a_action.arg0);
                break;
            case Do::Call:
                Homies::CallHere(RE::PlayerCharacter::GetSingleton(), a_action.arg0);
                break;
            case Do::SendHome:
                Homies::SendHome();
                break;
            case Do::Give:
                if (const auto* weapon = WeaponOf(a_action.arg0)) {
                    Arms::Give(weapon->type, weapon->rounds, true);
                    if (weapon->type == Weapons::SatchelCharge) {
                        Arms::Give(Weapons::Detonator, 1);
                    }
                    SKSE::log::info("menu: gives CJ the {}", weapon->name);
                }
                break;
            case Do::Store:
                SaHud::ShowHelp(Garage::Store(a_action.arg0, a_context.driven), 3.0f);
                break;
            case Do::Fetch:
                if (const auto refusal = Garage::Fetch(a_action.arg0); refusal.empty()) {
                    Close();  // the vehicle is in front of CJ, as from Vehicles
                } else {
                    SaHud::ShowHelp(refusal, 3.0f);
                }
                break;
            case Do::Discard:
                Garage::Discard(a_action.arg0);
                break;
            case Do::Become:
                Wardrobe::Become(a_action.item == Protocol::kSkinCj ? Characters::kNobody : a_action.item);
                break;
            default: break;
            }
        }

        // CJ now: his last pose, his clothes and his crew.
        Context ContextNow()
        {
            auto context = ContextOf(state.haveContext ? &state.pose : nullptr);
            context.worn = Wardrobe::Worn();
            context.crewOn = Homies::On();
            context.crew = Homies::CrewCount();
            context.garage = &Garage::All();
            context.character = Wardrobe::Character();
            for (const auto& entry : Arms::Loadout()) {
                if (entry.type && entry.type <= Weapons::kLastCarried) {
                    context.carried |= std::uint64_t{ 1 } << entry.type;
                    context.rounds[entry.type] = entry.ammo;
                }
            }
            return context;
        }

        void Draw(const Context& a_context)
        {
            const auto page = state.menu.Current(a_context);
            const auto [first, end] = state.menu.Visible(page.rows.size());
            std::vector<SaHud::MenuRow> rows;
            for (std::size_t i = first; i < end; i++) {
                const auto& row = page.rows[i];
                SaHud::MenuRow out{ row.name, row.value, i == state.menu.Selected(), row.available, row.on };
                if (row.swatch >= 0 && static_cast<std::size_t>(row.swatch) < state.palette.size()) {
                    const auto& colour = state.palette[row.swatch];
                    out.hasSwatch = true;
                    out.swatch[0] = colour.r;
                    out.swatch[1] = colour.g;
                    out.swatch[2] = colour.b;
                }
                rows.push_back(std::move(out));
            }
            auto title = page.title;
            if (page.rows.size() > kVisibleRows) {
                title += std::format(" ({}/{})", state.menu.Selected() + 1, page.rows.size());
            }
            SaHud::ShowMenu(std::move(title), std::move(rows));
        }
    }

    void OnDataLoaded()
    {
        const std::filesystem::path sa = Ini::Value("SanAndreas", "Path");
        if (sa.empty()) {
            SKSE::log::warn("menu: no [SanAndreas] Path in {}, the \\ menu stays off", Ini::kPath);
            return;
        }
        const auto ide = ReadFile(sa / "data" / "vehicles.ide");
        const auto gxt = ReadFile(sa / "text" / "american.gxt");
        const auto carmods = ReadFile(sa / "data" / "carmods.dat");
        const auto vehMods = ReadFile(sa / "data" / "maps" / "veh_mods" / "veh_mods.ide");
        const auto shopping = ReadFile(sa / "data" / "shopping.dat");
        const auto carcols = ReadFile(sa / "data" / "carcols.dat");
        if (ide.empty() || gxt.empty()) {
            SKSE::log::warn("menu: no vehicles.ide or american.gxt under {}, the \\ menu stays off", sa.string());
            return;
        }
        const auto names = Gxt::VehicleNames(View(ide), gxt.data(), gxt.size());
        const auto texts = Gxt::ReadMain(gxt.data(), gxt.size());
        state.catalogue.Load(View(ide), View(carmods), View(vehMods), View(shopping), [&](std::string_view a_key) -> std::string {
            const auto found = texts.find(Gxt::KeyHash(a_key));
            return found == texts.end() ? std::string() : found->second;
        });
        state.palette = Tuning::ParsePalette(View(carcols));
        Wardrobe::OnDataLoaded(sa, [&](std::string_view a_key) -> std::string {
            const auto found = texts.find(Gxt::KeyHash(a_key));
            return found == texts.end() ? std::string() : found->second;
        });
        auto vehicles = BuildVehicleList(names);
        // The characters the install has: peds.ide's, and the story's in gta3.img.
        const auto        peds = ReadFile(sa / "data" / "peds.ide");
        std::ifstream     archive(sa / "models" / "gta3.img", std::ios::binary);
        const Img::Reader read = [&archive](std::uint64_t a_offset, void* a_out, std::size_t a_size) {
            archive.clear();
            archive.seekg(static_cast<std::streamoff>(a_offset));
            return static_cast<bool>(archive.read(static_cast<char*>(a_out), static_cast<std::streamsize>(a_size)));
        };
        const auto directory = Img::ReadDirectory(read);
        auto       present = Characters::Present(View(peds), [&](const std::string& a_name) { return directory && Img::Find(*directory, a_name); });
        SKSE::log::info("menu: {} of {} characters in the install", std::count(present.begin(), present.end(), true), present.size());
        SKSE::log::info("menu: {} vehicles by name, {} car models with parts, {} colours", vehicles.size(), state.catalogue.ModelCount(), state.palette.size());

        state.menu = Menu{};
        auto garage = std::make_unique<GarageSection>(vehicles);
        state.menu.Add(std::make_unique<VehiclesSection>(std::move(vehicles)));
        state.menu.Add(std::make_unique<TuningSection>(&state.catalogue, &state.palette));
        state.menu.Add(std::move(garage));
        state.menu.Add(std::make_unique<WeaponsSection>());
        state.menu.Add(std::make_unique<WardrobeSection>(&Wardrobe::Clothes()));
        state.menu.Add(std::make_unique<CharactersSection>(std::move(present)));
        state.menu.Add(std::make_unique<HomiesSection>());
        state.ready = true;
    }

    bool IsOpen() { return state.open; }

    void Toggle(Input::KeyLayout a_layout, bool a_pad)
    {
        if (state.open) {
            Close();
            return;
        }
        if (!state.ready) {
            SaHud::ShowHelp("The menu needs San Andreas's data files.", 3.0f);
            return;
        }
        const char* choose = a_layout == Input::KeyLayout::Classic ? "Space" : "Shift";
        state.help = a_pad ? "D-pad up and down to browse, left and right to change, A to choose, Y to go back."
                           : std::format("W/S to browse, A/D to change, E or {} to choose, F to go back.", choose);
        state.menu.Open();
        state.open = true;
        state.lastWhy.clear();
        SKSE::log::info("menu: opens");
    }

    void Close()
    {
        if (!state.open) {
            return;
        }
        state.open = false;
        SKSE::log::info("menu: closes");
    }

    void Update(const Controls& a_controls, float a_delta, const Protocol::PlayerState* a_pose)
    {
        if (!state.open) {
            return;
        }
        // One pose that didn't read (a torn read of the slot) isn't CJ getting out: the last good one stands for half a second.
        if (a_pose) {
            state.pose = *a_pose;
            state.haveContext = true;
            state.poseAge = 0.0f;
        } else if ((state.poseAge += a_delta) > 0.5f) {
            state.haveContext = false;
        }
        const auto context = ContextNow();
        const auto result = state.menu.Step(context, a_controls, a_delta);
        switch (result.event) {
        case Event::Close: Close(); return;
        case Event::Act: Perform(result.action, context); break;
        case Event::Refused:
            // The help box already says why while the row is highlighted (Draw's prompt), unless a message is up in its place.
            if (SaHud::HelpShowing()) {
                SaHud::ShowHelp(result.why, 3.0f);
            }
            SKSE::log::info("menu: a row refused: {}", result.why);
            break;
        default: break;
        }
        if (!state.open) {
            return;
        }
        Draw(context);
        const auto why = state.menu.Why(context);
        SaHud::ShowPrompt(why.empty() ? state.help : why);  // the keys, or why the row can't be used, in the help box
    }

    DebugView DebugShow()
    {
        DebugView view;
        view.open = state.open;
        if (!state.open) {
            return view;
        }
        const auto context = ContextNow();
        const auto page = state.menu.Current(context);
        view.title = page.title;
        for (std::size_t i = 0; i < page.rows.size(); i++) {
            const auto& row = page.rows[i];
            auto        line = row.name + (row.value.empty() ? "" : " | " + row.value);
            if (!row.available) {
                line = "[" + line + "]";
            }
            view.rows.push_back((i == state.menu.Selected() ? "> " : "  ") + line);
        }
        view.help = state.menu.Why(context);
        view.selected = state.menu.Selected();
        view.depth = state.menu.Depth();
        return view;
    }

    bool DebugSelect(const std::string& a_name, std::size_t a_index)
    {
        if (!state.open) {
            return false;
        }
        const auto context = ContextNow();
        const auto page = state.menu.Current(context);
        if (a_name.empty()) {
            if (a_index >= page.rows.size()) {
                return false;
            }
            state.menu.Select(a_index);
            return true;
        }
        for (std::size_t i = 0; i < page.rows.size(); i++) {
            if (page.rows[i].name == a_name || page.rows[i].name.starts_with(a_name + ":")) {
                state.menu.Select(i);
                return true;
            }
        }
        return false;
    }
}
