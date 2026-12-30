// What San Andreas lets CJ do to a car at its TransFender, Loco Low Co and Pay 'n' Spray (v41), the game-free half: the
// colours of its palette, and for each car model the upgrade parts it allows, grouped and named as the game's shops name
// them. All of it is read from the player's own install (data/carcols.dat, vehicles.ide, carmods.dat, shopping.dat,
// maps/veh_mods/veh_mods.ide and the GXT's part names), so nothing of Rockstar's is shipped. The \ menu
// (protocol/cpp/debug_menu.h) lists it; San Andreas does the tuning (sa/src/tuning.cpp). Header-only and free of game
// types, so the protocol tests cover it.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace AhShitRim::Tuning
{
    // ---- Text helpers ----

    inline std::string_view Trim(std::string_view a_text)
    {
        while (!a_text.empty() && (a_text.front() == ' ' || a_text.front() == '\t' || a_text.front() == '\r')) {
            a_text.remove_prefix(1);
        }
        while (!a_text.empty() && (a_text.back() == ' ' || a_text.back() == '\t' || a_text.back() == '\r')) {
            a_text.remove_suffix(1);
        }
        return a_text;
    }

    // The lines of a data file, a '#' comment cut off and blanks left out.
    inline std::vector<std::string_view> Lines(std::string_view a_text, bool a_keepComment = false)
    {
        std::vector<std::string_view> out;
        while (!a_text.empty()) {
            const auto       end = a_text.find('\n');
            std::string_view line = a_text.substr(0, end);
            a_text = end == std::string_view::npos ? std::string_view{} : a_text.substr(end + 1);
            if (!a_keepComment) {
                if (const auto hash = line.find('#'); hash != std::string_view::npos) {
                    line = line.substr(0, hash);
                }
            }
            line = Trim(line);
            if (!line.empty()) {
                out.push_back(line);
            }
        }
        return out;
    }

    inline std::vector<std::string_view> Fields(std::string_view a_line, char a_separator = ',')
    {
        std::vector<std::string_view> out;
        while (true) {
            const auto at = a_line.find(a_separator);
            out.push_back(Trim(a_line.substr(0, at)));
            if (at == std::string_view::npos) {
                return out;
            }
            a_line.remove_prefix(at + 1);
        }
    }

    // Fields split on blanks and tabs (shopping.dat).
    inline std::vector<std::string_view> Words(std::string_view a_line)
    {
        std::vector<std::string_view> out;
        std::size_t                   at = 0;
        while (at < a_line.size()) {
            while (at < a_line.size() && (a_line[at] == ' ' || a_line[at] == '\t' || a_line[at] == '\r')) {
                at++;
            }
            const auto start = at;
            while (at < a_line.size() && a_line[at] != ' ' && a_line[at] != '\t' && a_line[at] != '\r') {
                at++;
            }
            if (at > start) {
                out.push_back(a_line.substr(start, at - start));
            }
        }
        return out;
    }

    inline bool ToInt(std::string_view a_text, int& a_out)
    {
        a_text = Trim(a_text);
        bool negative = false;
        if (!a_text.empty() && a_text.front() == '-') {
            negative = true;
            a_text.remove_prefix(1);
        }
        if (a_text.empty() || a_text.size() > 6) {
            return false;
        }
        int value = 0;
        for (const char c : a_text) {
            if (c < '0' || c > '9') {
                return false;
            }
            value = value * 10 + (c - '0');
        }
        a_out = negative ? -value : value;
        return true;
    }

    inline std::string Lower(std::string_view a_text)
    {
        std::string out(a_text);
        for (auto& c : out) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        return out;
    }

    // ---- The colours ----

    inline constexpr int kColourCount = 126;  // carcols.dat's col section 0 to 125; 126 is its hot pink, "do not use"

    struct Colour
    {
        std::uint8_t r = 0, g = 0, b = 0;
        std::string  name;  // carcols.dat's own comment: "cherry red"
    };

    // carcols.dat's col section: "r,g,b  # <index> <name>  <radio name>", in index order.
    inline std::vector<Colour> ParsePalette(std::string_view a_carcols)
    {
        std::vector<Colour> out;
        bool                inColours = false;
        for (const auto line : Lines(a_carcols, true)) {
            if (line == "col") {
                inColours = true;
                continue;
            }
            if (line == "end") {
                inColours = false;
                continue;
            }
            if (!inColours || line.front() == '#') {
                continue;
            }
            std::string_view note;
            std::string_view numbers = line;
            if (const auto hash = line.find('#'); hash != std::string_view::npos) {
                numbers = line.substr(0, hash);
                note = Trim(line.substr(hash + 1));
            }
            const auto parts = Fields(numbers);
            int        r = 0, g = 0, b = 0;
            if (parts.size() < 3 || !ToInt(parts[0], r) || !ToInt(parts[1], g) || !ToInt(parts[2], b)) {
                continue;
            }
            Colour colour{ static_cast<std::uint8_t>(std::clamp(r, 0, 255)), static_cast<std::uint8_t>(std::clamp(g, 0, 255)),
                static_cast<std::uint8_t>(std::clamp(b, 0, 255)), {} };
            // "3 cherry red\t\tred": the index, then the name up to the next tab.
            const auto space = note.find(' ');
            if (space != std::string_view::npos) {
                auto name = Trim(note.substr(space + 1));
                if (const auto tab = name.find('\t'); tab != std::string_view::npos) {
                    name = Trim(name.substr(0, tab));
                }
                colour.name = std::string(name);
            }
            out.push_back(std::move(colour));
        }
        return out;
    }

    // ---- The parts ----

    enum class Group : std::uint8_t
    {
        Spoilers,
        Hoods,
        Vents,
        Roofs,
        SideSkirts,
        Exhausts,
        Lamps,
        FrontBumpers,
        RearBumpers,
        Bullbars,
        Extras,
        Count,
    };

    constexpr const char* NameOf(Group a_group)
    {
        switch (a_group) {
        case Group::Spoilers: return "Spoilers";
        case Group::Hoods: return "Hoods";
        case Group::Vents: return "Vents";
        case Group::Roofs: return "Roofs";
        case Group::SideSkirts: return "Side skirts";
        case Group::Exhausts: return "Exhausts";
        case Group::Lamps: return "Lamps";
        case Group::FrontBumpers: return "Front bumpers";
        case Group::RearBumpers: return "Rear bumpers";
        case Group::Bullbars: return "Bullbars";
        default: return "Extras";
        }
    }

    // The group of a part by its model name's prefix, or Count for the ones that are not a menu group of their own
    // (the nitro, the wheels, the hydraulics and the stereo).
    inline Group GroupOf(std::string_view a_model)
    {
        const auto starts = [&](std::string_view a_prefix) { return a_model.substr(0, a_prefix.size()) == a_prefix; };
        if (starts("spl_")) return Group::Spoilers;
        if (starts("bntl_") || starts("bntr_")) return Group::Vents;
        if (starts("bnt_")) return Group::Hoods;
        if (starts("rf_")) return Group::Roofs;
        if (starts("wg_")) return Group::SideSkirts;
        if (starts("exh_")) return Group::Exhausts;
        if (starts("lgt_")) return Group::Lamps;
        if (starts("fbmp_")) return Group::FrontBumpers;
        if (starts("rbmp_")) return Group::RearBumpers;
        if (starts("fbb_") || starts("bbb_")) return Group::Bullbars;
        if (starts("nto_") || starts("wheel_") || starts("hydral") || starts("stereo")) return Group::Count;
        return Group::Extras;
    }

    // San Andreas's upgrade model ids that are more than a part.
    inline constexpr std::uint16_t kFirstPart = 1000;
    inline constexpr std::uint16_t kLastPart = 1193;
    inline constexpr std::uint16_t kNitro5x = 1008;  // nto_b_l
    inline constexpr std::uint16_t kNitro2x = 1009;  // nto_b_s
    inline constexpr std::uint16_t kNitro10x = 1010;  // nto_b_tw
    inline constexpr std::uint16_t kHydraulics = 1087;

    struct Option
    {
        std::uint16_t id = 0;
        std::string   name;
    };

    // The wheels' names in San Andreas's wheel shops, for a GXT that doesn't have them by key.
    constexpr const char* WheelName(std::uint16_t a_id)
    {
        switch (a_id) {
        case 1025: return "Offroad";
        case 1073: return "Shadow";
        case 1074: return "Mega";
        case 1075: return "Rimshine";
        case 1076: return "Wires";
        case 1077: return "Classic";
        case 1078: return "Twist";
        case 1079: return "Cutter";
        case 1080: return "Switch";
        case 1081: return "Grove";
        case 1082: return "Import";
        case 1083: return "Dollar";
        case 1084: return "Trance";
        case 1085: return "Atomic";
        case 1096: return "Ahab";
        case 1097: return "Virtual";
        case 1098: return "Access";
        default: return "";
        }
    }

    // What one car model can be fitted with.
    struct ModelParts
    {
        std::array<std::vector<Option>, static_cast<std::size_t>(Group::Count)> groups;
        std::vector<Option>                                                     wheels;
        bool                                                                    nitro2x = false;
        bool                                                                    nitro5x = false;
        bool                                                                    nitro10x = false;

        const std::vector<Option>& Of(Group a_group) const { return groups[static_cast<std::size_t>(a_group)]; }
        bool                       Any() const
        {
            return !wheels.empty() || nitro2x || nitro5x || nitro10x ||
                   std::any_of(groups.begin(), groups.end(), [](const auto& a_list) { return !a_list.empty(); });
        }
    };

    // The shops' data, read once from the install's files.
    class Catalogue
    {
    public:
        // a_text: a GXT entry by its key, "" for none (Gxt::ReadMain's table, by the caller).
        using TextOf = std::function<std::string(std::string_view)>;

        // vehicles.ide (the models' names and wheel classes), carmods.dat (what each takes), veh_mods.ide (the parts' model
        // names) and shopping.dat (their GXT keys). Returns whether any model has a part.
        bool Load(std::string_view a_vehiclesIde, std::string_view a_carmods, std::string_view a_vehMods, std::string_view a_shopping, const TextOf& a_text)
        {
            _models.clear();
            std::unordered_map<std::string, std::uint16_t> idOfModelName;  // "spl_b_mar_m" -> 1000
            std::unordered_map<std::uint16_t, std::string> modelNameOfId;
            for (const auto line : Lines(a_vehMods)) {
                const auto parts = Fields(line);
                int        id = 0;
                if (parts.size() >= 2 && ToInt(parts[0], id) && id >= kFirstPart && id <= kLastPart) {
                    idOfModelName[Lower(parts[1])] = static_cast<std::uint16_t>(id);
                    modelNameOfId[static_cast<std::uint16_t>(id)] = Lower(parts[1]);
                }
            }
            // shopping.dat's CarMods section: "modelname  GXTKEY  stats  price".
            std::unordered_map<std::string, std::string> keyOfModelName;
            bool                                         inMods = false;
            for (const auto line : Lines(a_shopping)) {
                const auto words = Words(line);
                if (words.size() >= 2 && words[0] == "section") {
                    inMods = words[1] == "CarMods";
                    continue;
                }
                if (words.size() == 1 && words[0] == "end") {
                    inMods = false;
                    continue;
                }
                if (inMods && words.size() >= 2) {
                    keyOfModelName[Lower(words[0])] = std::string(words[1]);
                }
            }
            // Names: the GXT's text, else the wheel's known name, else its model name.
            const auto nameOf = [&](std::uint16_t a_id) {
                const auto model = modelNameOfId.find(a_id);
                if (model == modelNameOfId.end()) {
                    return std::string("Part ") + std::to_string(a_id);
                }
                if (const auto key = keyOfModelName.find(model->second); key != keyOfModelName.end() && a_text) {
                    if (auto text = a_text(key->second); !text.empty()) {
                        return text;
                    }
                }
                if (const auto* wheel = WheelName(a_id); *wheel) {
                    return std::string(wheel);
                }
                return model->second;
            };

            // vehicles.ide: id, model name and (cars) the wheel class in the last column.
            std::unordered_map<std::string, std::uint16_t> idOfVehicle;
            std::unordered_map<std::uint16_t, int>         wheelClass;
            bool                                           cars = false;
            for (const auto line : Lines(a_vehiclesIde)) {
                if (line == "cars") {
                    cars = true;
                    continue;
                }
                if (line == "end") {
                    cars = false;
                    continue;
                }
                const auto parts = Fields(line);
                int        id = 0;
                if (!cars || parts.size() < 15 || !ToInt(parts[0], id) || parts[3] != "car") {
                    continue;
                }
                idOfVehicle[Lower(parts[1])] = static_cast<std::uint16_t>(id);
                int cls = -1;
                if (ToInt(parts.back(), cls)) {
                    wheelClass[static_cast<std::uint16_t>(id)] = cls;
                }
            }

            // carmods.dat.
            std::map<std::uint16_t, std::uint16_t> linkedTo;  // a part's partner (the right side of a left one's)
            std::map<int, std::vector<std::uint16_t>> wheelsOfClass;
            enum class Section { None, Link, Mods, Wheel } section = Section::None;
            std::unordered_map<std::uint16_t, std::vector<std::uint16_t>> listed;
            for (const auto line : Lines(a_carmods)) {
                if (line == "link") {
                    section = Section::Link;
                    continue;
                }
                if (line == "mods") {
                    section = Section::Mods;
                    continue;
                }
                if (line == "wheel") {
                    section = Section::Wheel;
                    continue;
                }
                if (line == "end") {
                    section = Section::None;
                    continue;
                }
                const auto parts = Fields(line);
                if (parts.empty()) {
                    continue;
                }
                if (section == Section::Link && parts.size() >= 2) {
                    const auto a = idOfModelName.find(Lower(parts[0]));
                    const auto b = idOfModelName.find(Lower(parts[1]));
                    if (a != idOfModelName.end() && b != idOfModelName.end()) {
                        linkedTo[a->second] = b->second;
                    }
                } else if (section == Section::Mods) {
                    const auto vehicle = idOfVehicle.find(Lower(parts[0]));
                    if (vehicle == idOfVehicle.end()) {
                        continue;
                    }
                    auto& list = listed[vehicle->second];
                    for (std::size_t i = 1; i < parts.size(); i++) {
                        if (const auto part = idOfModelName.find(Lower(parts[i])); part != idOfModelName.end() &&
                                                                                   std::find(list.begin(), list.end(), part->second) == list.end()) {
                            list.push_back(part->second);
                        }
                    }
                } else if (section == Section::Wheel) {
                    int cls = 0;
                    if (!ToInt(parts[0], cls)) {
                        continue;
                    }
                    for (std::size_t i = 1; i < parts.size(); i++) {
                        if (const auto part = idOfModelName.find(Lower(parts[i])); part != idOfModelName.end()) {
                            wheelsOfClass[cls].push_back(part->second);
                        }
                    }
                }
            }
            std::vector<std::uint16_t> rights;  // the second of each pair: fitted with the first, so not listed
            for (const auto& [left, right] : linkedTo) {
                rights.push_back(right);
            }

            for (const auto& [model, wheelsCls] : wheelClass) {
                ModelParts parts;
                if (const auto it = wheelsOfClass.find(wheelsCls); it != wheelsOfClass.end() && wheelsCls >= 0) {
                    for (const auto id : it->second) {
                        parts.wheels.push_back({ id, nameOf(id) });
                    }
                }
                if (const auto found = listed.find(model); found != listed.end()) {
                    for (const auto id : found->second) {
                        const auto& name = modelNameOfId[id];
                        if (id == kNitro2x) {
                            parts.nitro2x = true;
                        } else if (id == kNitro5x) {
                            parts.nitro5x = true;
                        } else if (id == kNitro10x) {
                            parts.nitro10x = true;
                        } else if (const auto group = GroupOf(name); group != Group::Count && std::find(rights.begin(), rights.end(), id) == rights.end()) {
                            parts.groups[static_cast<std::size_t>(group)].push_back({ id, nameOf(id) });
                        }
                    }
                }
                if (parts.Any()) {
                    _models[model] = std::move(parts);
                }
            }
            return !_models.empty();
        }

        // What a_model takes, nullptr for a model with nothing (and everything not a car).
        const ModelParts* Of(std::uint16_t a_model) const
        {
            const auto it = _models.find(a_model);
            return it == _models.end() ? nullptr : &it->second;
        }

        std::size_t ModelCount() const { return _models.size(); }

    private:
        std::unordered_map<std::uint16_t, ModelParts> _models;
    };
}
