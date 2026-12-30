// The characters CJ can look like (v45, the \ menu's Characters), the game-free half: San Andreas's own people by the name
// they go by, sorted into categories. Both games go by this list: Skyrim shows the ones the player's install has and asks for
// one by its index, San Andreas puts that model on CJ (sa/src/characters.cpp). He stays CJ underneath: his moves, his voice,
// his weapons and his clothes for when he is himself again. Not listed: the crack den's workers, the
// girlfriends' other models (<name>1 and 2) and two whose skeleton isn't CJ's (bones, poolguy). Header-only and free of
// game types.

#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "../ahshitrim_protocol.h"

namespace AhShitRim::Characters
{
    enum class Category : std::uint8_t
    {
        Story,
        Girlfriends,
        Gangs,
        Services,
        Workers,
        CityMen,
        CityWomen,
        Nightlife,
        Country,
        Sport,
        Count,
    };

    constexpr const char* NameOf(Category a_category)
    {
        switch (a_category) {
        case Category::Story: return "Story characters";
        case Category::Girlfriends: return "Girlfriends";
        case Category::Gangs: return "Gangs and crooks";
        case Category::Services: return "Police and services";
        case Category::Workers: return "Workers";
        case Category::CityMen: return "City men";
        case Category::CityWomen: return "City women";
        case Category::Nightlife: return "Nightlife";
        case Category::Country: return "Country folk";
        default: return "Sport and beach";
        }
    }

    struct Character
    {
        std::uint16_t    id;     // the model id in peds.ide; 0 for one peds.ide doesn't name (gta3.img's <key>.dff)
        std::string_view key;    // the model's name, lower case: what the save keeps
        std::string_view label;  // what the menu calls them; the same label again in a category gets a number
        Category         category;
    };

    // The order is what the index in a request means: both games are built from the same list.
    inline constexpr Character kList[] = {
        { 0, "smoke", "Big Smoke", Category::Story },
        { 0, "smokev", "Big Smoke, in a vest", Category::Story },
        { 0, "sweet", "Sweet", Category::Story },
        { 0, "ryder", "Ryder", Category::Story },
        { 0, "ryder2", "Ryder", Category::Story },
        { 0, "ryder3", "Ryder", Category::Story },
        { 0, "kendl", "Kendl", Category::Story },
        { 0, "cesar", "Cesar Vialpando", Category::Story },
        { 0, "ogloc", "OG Loc", Category::Story },
        { 0, "maddogg", "Madd Dogg", Category::Story },
        { 0, "bb", "Big Bear", Category::Story },
        { 0, "bbthin", "Big Bear, sober", Category::Story },
        { 0, "cat", "Catalina", Category::Story },
        { 0, "truth", "The Truth", Category::Story },
        { 0, "wuzimu", "Woozie", Category::Story },
        { 0, "zero", "Zero", Category::Story },
        { 0, "torino", "Mike Toreno", Category::Story },
        { 0, "tenpen", "Officer Tenpenny", Category::Story },
        { 0, "pulaski", "Officer Pulaski", Category::Story },
        { 0, "hern", "Officer Hernandez", Category::Story },
        { 0, "tbone", "T-Bone Mendez", Category::Story },
        { 0, "jizzy", "Jizzy B", Category::Story },
        { 0, "rose", "Ken Rosenberg", Category::Story },
        { 0, "paul", "Kent Paul", Category::Story },
        { 0, "maccer", "Maccer", Category::Story },
        { 0, "claude", "Claude", Category::Story },
        { 0, "sindaco", "Johnny Sindacco", Category::Story },
        { 0, "forelli", "Forelli", Category::Story },
        { 0, "emmet", "Emmet", Category::Story },
        { 0, "jethro", "Jethro", Category::Story },
        { 0, "dwayne", "Dwayne", Category::Story },
        { 0, "andre", "Andre", Category::Story },
        { 0, "suzie", "Suzie", Category::Story },
        { 0, "psycho", "Psycho", Category::Story },
        { 0, "janitor", "Janitor", Category::Story },
        { 195, "gangrl3", "Denise", Category::Girlfriends },
        { 192, "mecgrl3", "Michelle", Category::Girlfriends },
        { 191, "gungrl3", "Helena", Category::Girlfriends },
        { 193, "nurgrl3", "Katie", Category::Girlfriends },
        { 190, "copgrl3", "Barbara", Category::Girlfriends },
        { 194, "crogrl3", "Millie", Category::Girlfriends },
        { 105, "fam1", "Grove Street", Category::Gangs },
        { 106, "fam2", "Grove Street", Category::Gangs },
        { 107, "fam3", "Grove Street", Category::Gangs },
        { 102, "ballas1", "Ballas", Category::Gangs },
        { 103, "ballas2", "Ballas", Category::Gangs },
        { 104, "ballas3", "Ballas", Category::Gangs },
        { 108, "lsv1", "Vagos", Category::Gangs },
        { 109, "lsv2", "Vagos", Category::Gangs },
        { 110, "lsv3", "Vagos", Category::Gangs },
        { 114, "vla1", "Aztecas", Category::Gangs },
        { 115, "vla2", "Aztecas", Category::Gangs },
        { 116, "vla3", "Aztecas", Category::Gangs },
        { 173, "sfr1", "Rifa", Category::Gangs },
        { 174, "sfr2", "Rifa", Category::Gangs },
        { 175, "sfr3", "Rifa", Category::Gangs },
        { 117, "triada", "Triads", Category::Gangs },
        { 118, "triadb", "Triads", Category::Gangs },
        { 120, "triboss", "Triad boss", Category::Gangs },
        { 0, "mediatr", "Mediator", Category::Gangs },
        { 121, "dnb1", "Da Nang Boys", Category::Gangs },
        { 122, "dnb2", "Da Nang Boys", Category::Gangs },
        { 123, "dnb3", "Da Nang Boys", Category::Gangs },
        { 124, "vmaff1", "Mafia", Category::Gangs },
        { 125, "vmaff2", "Mafia", Category::Gangs },
        { 126, "vmaff3", "Mafia", Category::Gangs },
        { 127, "vmaff4", "Mafia", Category::Gangs },
        { 111, "maffa", "Russian mafia", Category::Gangs },
        { 112, "maffb", "Russian mafia", Category::Gangs },
        { 113, "mafboss", "Russian mafia boss", Category::Gangs },
        { 247, "bikera", "Biker", Category::Gangs },
        { 248, "bikerb", "Biker", Category::Gangs },
        { 254, "bikdrug", "Biker", Category::Gangs },
        { 28, "bmydrug", "Dealer", Category::Gangs },
        { 29, "wmydrug", "Dealer", Category::Gangs },
        { 30, "hmydrug", "Dealer", Category::Gangs },
        { 21, "bmycr", "Hoodlum", Category::Gangs },
        { 47, "hmycr", "Hoodlum", Category::Gangs },
        { 100, "wmycr", "Hoodlum", Category::Gangs },
        { 143, "sbmycr", "Hoodlum", Category::Gangs },
        { 181, "vwmycr", "Hoodlum", Category::Gangs },
        { 183, "vbmycr", "Hoodlum", Category::Gangs },
        { 184, "vhmycr", "Hoodlum", Category::Gangs },
        { 223, "shmycr", "Hoodlum", Category::Gangs },
        { 250, "swmycr", "Hoodlum", Category::Gangs },
        { 280, "lapd1", "Los Santos police", Category::Services },
        { 281, "sfpd1", "San Fierro police", Category::Services },
        { 282, "lvpd1", "Las Venturas police", Category::Services },
        { 284, "lapdm1", "Motorcycle police", Category::Services },
        { 0, "sfpdm1", "Motorcycle police", Category::Services },
        { 0, "lvpdm1", "Motorcycle police", Category::Services },
        { 283, "csher", "Country sheriff", Category::Services },
        { 0, "cdeput", "Country deputy", Category::Services },
        { 288, "dsher", "Desert sheriff", Category::Services },
        { 285, "swat", "SWAT", Category::Services },
        { 286, "fbi", "FBI", Category::Services },
        { 287, "army", "Army", Category::Services },
        { 274, "laemt1", "Paramedic", Category::Services },
        { 275, "lvemt1", "Paramedic", Category::Services },
        { 276, "sfemt1", "Paramedic", Category::Services },
        { 277, "lafd1", "Firefighter", Category::Services },
        { 278, "lvfd1", "Firefighter", Category::Services },
        { 279, "sffd1", "Firefighter", Category::Services },
        { 71, "wmysgrd", "Security guard", Category::Services },
        { 253, "bmosec", "Security guard", Category::Services },
        { 163, "bmyboun", "Bouncer", Category::Services },
        { 164, "wmyboun", "Bouncer", Category::Services },
        { 24, "wbdyg1", "Bodyguard", Category::Services },
        { 25, "wbdyg2", "Bodyguard", Category::Services },
        { 165, "wmomib", "Agent in black", Category::Services },
        { 166, "bmymib", "Agent in black", Category::Services },
        { 179, "wmyammo", "Ammu-Nation clerk", Category::Workers },
        { 167, "wmybell", "Cluckin' Bell", Category::Workers },
        { 205, "wfyburg", "Burger Shot", Category::Workers },
        { 155, "wmypizz", "Well Stacked Pizza", Category::Workers },
        { 209, "omonood", "Noodle seller", Category::Workers },
        { 168, "bmochil", "Hot dog seller", Category::Workers },
        { 264, "wmoice", "Ice cream clown", Category::Workers },
        { 176, "bmybar", "Barber", Category::Workers },
        { 177, "wmybar", "Barber", Category::Workers },
        { 156, "bmobar", "Barber", Category::Workers },
        { 180, "bmytatt", "Tattoo artist", Category::Workers },
        { 211, "wfyclot", "Clothes shop", Category::Workers },
        { 217, "wmyclot", "Clothes shop", Category::Workers },
        { 214, "vwfywai", "Waitress", Category::Workers },
        { 263, "vwfywa2", "Waitress", Category::Workers },
        { 171, "vwmybjd", "Blackjack dealer", Category::Workers },
        { 172, "vwfycrp", "Croupier", Category::Workers },
        { 11, "vbfycrp", "Croupier", Category::Workers },
        { 0, "wfycrp", "Croupier", Category::Workers },
        { 189, "wmyva", "Valet", Category::Workers },
        { 252, "wmyva2", "Valet", Category::Workers },
        { 255, "wmych", "Chauffeur", Category::Workers },
        { 182, "vbmocd", "Cab driver", Category::Workers },
        { 206, "vwmycd", "Cab driver", Category::Workers },
        { 220, "sbmocd", "Cab driver", Category::Workers },
        { 234, "swmocd", "Cab driver", Category::Workers },
        { 261, "wmycd1", "Cab driver", Category::Workers },
        { 262, "bmocd", "Cab driver", Category::Workers },
        { 0, "wmycd2", "Cab driver", Category::Workers },
        { 61, "wmyplt", "Pilot", Category::Workers },
        { 76, "wfystew", "Flight attendant", Category::Workers },
        { 16, "bmyap", "Airport worker", Category::Workers },
        { 0, "somyap", "Airport worker", Category::Workers },
        { 0, "vwmyap", "Airport worker", Category::Workers },
        { 50, "wmymech", "Mechanic", Category::Workers },
        { 27, "wmycon", "Builder", Category::Workers },
        { 153, "wmyconb", "Builder", Category::Workers },
        { 260, "bmycon", "Builder", Category::Workers },
        { 35, "hmogar", "Gardener", Category::Workers },
        { 70, "wmosci", "Scientist", Category::Workers },
        { 68, "wmoprea", "Preacher", Category::Workers },
        { 19, "bmydj", "DJ", Category::Workers },
        { 82, "vhmyelv", "Elvis", Category::Workers },
        { 83, "vbmyelv", "Elvis", Category::Workers },
        { 84, "vimyelv", "Elvis", Category::Workers },
        { 7, "male01", "Young man", Category::CityMen },
        { 22, "bmyst", "Young man", Category::CityMen },
        { 48, "hmyst", "Young man", Category::CityMen },
        { 60, "omyst", "Young man", Category::CityMen },
        { 101, "wmyst", "Young man", Category::CityMen },
        { 142, "sbmyst", "Young man", Category::CityMen },
        { 170, "somyst", "Young man", Category::CityMen },
        { 188, "swmyst", "Young man", Category::CityMen },
        { 241, "smyst", "Young man", Category::CityMen },
        { 242, "smyst2", "Young man", Category::CityMen },
        { 15, "bmost", "Older man", Category::CityMen },
        { 44, "hmost", "Older man", Category::CityMen },
        { 58, "omost", "Older man", Category::CityMen },
        { 95, "wmost", "Older man", Category::CityMen },
        { 222, "sbmost", "Older man", Category::CityMen },
        { 229, "somost", "Older man", Category::CityMen },
        { 236, "swmost", "Older man", Category::CityMen },
        { 20, "bmyri", "Wealthy man", Category::CityMen },
        { 46, "hmyri", "Wealthy man", Category::CityMen },
        { 59, "omyri", "Wealthy man", Category::CityMen },
        { 98, "wmyri", "Wealthy man", Category::CityMen },
        { 185, "sbmyri", "Wealthy man", Category::CityMen },
        { 186, "somyri", "Wealthy man", Category::CityMen },
        { 240, "swmyri", "Wealthy man", Category::CityMen },
        { 14, "bmori", "Wealthy older man", Category::CityMen },
        { 43, "hmori", "Wealthy older man", Category::CityMen },
        { 57, "omori", "Wealthy older man", Category::CityMen },
        { 94, "wmori", "Wealthy older man", Category::CityMen },
        { 221, "sbmori", "Wealthy older man", Category::CityMen },
        { 228, "somori", "Wealthy older man", Category::CityMen },
        { 235, "swmori", "Wealthy older man", Category::CityMen },
        { 17, "bmybu", "Businessman", Category::CityMen },
        { 147, "wmybu", "Businessman", Category::CityMen },
        { 187, "somybu", "Businessman", Category::CityMen },
        { 227, "somobu", "Businessman", Category::CityMen },
        { 72, "swmyhp1", "Hippie", Category::CityMen },
        { 73, "swmyhp2", "Hippie", Category::CityMen },
        { 77, "swmotr1", "Drifter", Category::CityMen },
        { 78, "wmotr1", "Drifter", Category::CityMen },
        { 79, "bmotr1", "Drifter", Category::CityMen },
        { 134, "sbmotr2", "Drifter", Category::CityMen },
        { 135, "swmotr2", "Drifter", Category::CityMen },
        { 136, "sbmytr3", "Drifter", Category::CityMen },
        { 137, "swmotr3", "Drifter", Category::CityMen },
        { 212, "vwmotr1", "Drifter", Category::CityMen },
        { 213, "vwmotr2", "Drifter", Category::CityMen },
        { 230, "swmotr5", "Drifter", Category::CityMen },
        { 239, "swmotr4", "Drifter", Category::CityMen },
        { 0, "sbmotr1", "Drifter", Category::CityMen },
        { 0, "sbmotr3", "Drifter", Category::CityMen },
        { 0, "sbmytr4", "Drifter", Category::CityMen },
        { 0, "wmotrm1", "Drifter", Category::CityMen },
        { 0, "wmotrm2", "Drifter", Category::CityMen },
        { 210, "omoboat", "Boatman", Category::CityMen },
        { 62, "wmopj", "Man in pyjamas", Category::CityMen },
        { 258, "heck1", "Heckler", Category::CityMen },
        { 259, "heck2", "Heckler", Category::CityMen },
        { 13, "bfyst", "Young woman", Category::CityWomen },
        { 41, "hfyst", "Young woman", Category::CityWomen },
        { 56, "ofyst", "Young woman", Category::CityWomen },
        { 69, "sbfyst", "Young woman", Category::CityWomen },
        { 93, "wfyst", "Young woman", Category::CityWomen },
        { 226, "sofyst", "Young woman", Category::CityWomen },
        { 233, "swfyst", "Young woman", Category::CityWomen },
        { 0, "vhfyst", "Young woman", Category::CityWomen },
        { 10, "bfost", "Older woman", Category::CityWomen },
        { 39, "hfost", "Older woman", Category::CityWomen },
        { 54, "ofost", "Older woman", Category::CityWomen },
        { 89, "wfost", "Older woman", Category::CityWomen },
        { 218, "sbfost", "Older woman", Category::CityWomen },
        { 225, "sofost", "Older woman", Category::CityWomen },
        { 232, "swfost", "Older woman", Category::CityWomen },
        { 12, "bfyri", "Wealthy woman", Category::CityWomen },
        { 40, "hfyri", "Wealthy woman", Category::CityWomen },
        { 55, "ofyri", "Wealthy woman", Category::CityWomen },
        { 91, "wfyri", "Wealthy woman", Category::CityWomen },
        { 169, "sofyri", "Wealthy woman", Category::CityWomen },
        { 216, "swfyri", "Wealthy woman", Category::CityWomen },
        { 219, "sbfyri", "Wealthy woman", Category::CityWomen },
        { 9, "bfori", "Wealthy older woman", Category::CityWomen },
        { 38, "hfori", "Wealthy older woman", Category::CityWomen },
        { 53, "ofori", "Wealthy older woman", Category::CityWomen },
        { 88, "wfori", "Wealthy older woman", Category::CityWomen },
        { 215, "sbfori", "Wealthy older woman", Category::CityWomen },
        { 224, "sofori", "Wealthy older woman", Category::CityWomen },
        { 231, "swfori", "Wealthy older woman", Category::CityWomen },
        { 141, "sofybu", "Businesswoman", Category::CityWomen },
        { 148, "bfybu", "Businesswoman", Category::CityWomen },
        { 150, "wfybu", "Businesswoman", Category::CityWomen },
        { 0, "swfotr1", "Drifter", Category::CityWomen },
        { 87, "vwfyst1", "Stripper", Category::Nightlife },
        { 244, "vbfyst2", "Stripper", Category::Nightlife },
        { 246, "vhfyst3", "Stripper", Category::Nightlife },
        { 256, "sbfystr", "Stripper", Category::Nightlife },
        { 257, "swfystr", "Stripper", Category::Nightlife },
        { 63, "bfypro", "Streetwalker", Category::Nightlife },
        { 64, "hfypro", "Streetwalker", Category::Nightlife },
        { 75, "swfopro", "Streetwalker", Category::Nightlife },
        { 85, "vwfypro", "Streetwalker", Category::Nightlife },
        { 152, "wfypro", "Streetwalker", Category::Nightlife },
        { 207, "vhfypro", "Streetwalker", Category::Nightlife },
        { 237, "shfypro", "Streetwalker", Category::Nightlife },
        { 238, "sbfypro", "Streetwalker", Category::Nightlife },
        { 243, "sfypro", "Streetwalker", Category::Nightlife },
        { 245, "vbfypro", "Streetwalker", Category::Nightlife },
        { 0, "vwfypr1", "Streetwalker", Category::Nightlife },
        { 178, "wfysex", "Adult shop clerk", Category::Nightlife },
        { 249, "bmypimp", "Pimp", Category::Nightlife },
        { 34, "dwmylc1", "Country man", Category::Country },
        { 202, "dwmylc2", "Country man", Category::Country },
        { 128, "dnmylc", "Country man", Category::Country },
        { 32, "dwmolc1", "Older country man", Category::Country },
        { 33, "dwmolc2", "Older country man", Category::Country },
        { 132, "dnmolc1", "Older country man", Category::Country },
        { 133, "dnmolc2", "Older country man", Category::Country },
        { 151, "dwfylc1", "Country woman", Category::Country },
        { 201, "dwfylc2", "Country woman", Category::Country },
        { 131, "dnfylc", "Country woman", Category::Country },
        { 31, "dwfolc", "Older country woman", Category::Country },
        { 129, "dnfolc1", "Older country woman", Category::Country },
        { 130, "dnfolc2", "Older country woman", Category::Country },
        { 161, "cwmyfr", "Farmer", Category::Country },
        { 158, "cwmofr", "Farmer", Category::Country },
        { 196, "cwfofr", "Farmer", Category::Country },
        { 198, "cwfyfr1", "Farmer", Category::Country },
        { 199, "cwfyfr2", "Farmer", Category::Country },
        { 162, "cwmyhb1", "Farmhand", Category::Country },
        { 200, "cwmyhb2", "Farmhand", Category::Country },
        { 159, "cwmohb1", "Farmhand", Category::Country },
        { 160, "cwmohb2", "Farmhand", Category::Country },
        { 157, "cwfyhb", "Farmhand", Category::Country },
        { 197, "cwfohb", "Farmhand", Category::Country },
        { 97, "wmylg", "Lifeguard", Category::Sport },
        { 251, "wfylg", "Lifeguard", Category::Sport },
        { 18, "bmybe", "Beachgoer", Category::Sport },
        { 45, "hmybe", "Beachgoer", Category::Sport },
        { 154, "wmybe", "Beachgoer", Category::Sport },
        { 138, "wfybe", "Beachgoer", Category::Sport },
        { 139, "bfybe", "Beachgoer", Category::Sport },
        { 140, "hfybe", "Beachgoer", Category::Sport },
        { 80, "vbmybox", "Boxer", Category::Sport },
        { 81, "vwmybox", "Boxer", Category::Sport },
        { 49, "omokung", "Kung fu master", Category::Sport },
        { 203, "omykara", "Karate fighter", Category::Sport },
        { 204, "wmykara", "Karate fighter", Category::Sport },
        { 36, "wmygol1", "Golfer", Category::Sport },
        { 37, "wmygol2", "Golfer", Category::Sport },
        { 66, "bmypol1", "Pool player", Category::Sport },
        { 67, "bmypol2", "Pool player", Category::Sport },
        { 90, "wfyjg", "Jogger", Category::Sport },
        { 96, "wmyjg", "Jogger", Category::Sport },
        { 92, "wfyro", "Skater", Category::Sport },
        { 99, "wmyro", "Skater", Category::Sport },
        { 23, "wmybmx", "BMX rider", Category::Sport },
        { 51, "bmymoun", "Mountain biker", Category::Sport },
        { 52, "wmymoun", "Mountain biker", Category::Sport },
        { 26, "wmybp", "Backpacker", Category::Sport },
    };
    inline constexpr std::size_t kCount = std::size(kList);
    inline constexpr int         kNobody = -1;  // CJ as himself

    constexpr const Character* At(int a_index) { return a_index >= 0 && a_index < static_cast<int>(kCount) ? &kList[a_index] : nullptr; }

    constexpr int IndexOf(std::string_view a_key)
    {
        for (std::size_t i = 0; i < kCount; i++) {
            if (kList[i].key == a_key) {
                return static_cast<int>(i);
            }
        }
        return kNobody;
    }

    constexpr char Lower(char a_c) { return a_c >= 'A' && a_c <= 'Z' ? static_cast<char>(a_c - 'A' + 'a') : a_c; }

    constexpr bool Same(std::string_view a_left, std::string_view a_right)
    {
        if (a_left.size() != a_right.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a_left.size(); i++) {
            if (Lower(a_left[i]) != Lower(a_right[i])) {
                return false;
            }
        }
        return true;
    }

    // "Ryder", "Ryder 2", "Ryder 3": the label with its number among the category's same ones.
    inline std::string LabelOf(int a_index)
    {
        const auto* one = At(a_index);
        if (!one) {
            return "CJ";
        }
        int before = 0;
        for (int i = 0; i < a_index; i++) {
            before += kList[i].category == one->category && kList[i].label == one->label;
        }
        return std::string(one->label) + (before ? " " + std::to_string(before + 1) : std::string());
    }

    // Which of the list the install has: those in peds.ide (a_ide its text) under their own id, and the story's whose model
    // and textures are in gta3.img (a_inArchive: whether it holds a file by that name).
    template <class InArchive>
    std::vector<bool> Present(std::string_view a_ide, InArchive&& a_inArchive)
    {
        std::vector<bool> present(kCount, false);
        const auto        trim = [](std::string_view a_text) {
            while (!a_text.empty() && (a_text.front() == ' ' || a_text.front() == '\t')) {
                a_text.remove_prefix(1);
            }
            while (!a_text.empty() && (a_text.back() == ' ' || a_text.back() == '\t' || a_text.back() == '\r')) {
                a_text.remove_suffix(1);
            }
            return a_text;
        };
        while (!a_ide.empty()) {
            const auto end = a_ide.find('\n');
            const auto line = a_ide.substr(0, end);
            a_ide = end == std::string_view::npos ? std::string_view{} : a_ide.substr(end + 1);
            const auto comma = line.find(',');
            if (comma == std::string_view::npos) {
                continue;
            }
            const auto    second = line.find(',', comma + 1);
            const auto    number = trim(line.substr(0, comma));
            const auto    name = trim(line.substr(comma + 1, second == std::string_view::npos ? second : second - comma - 1));
            std::uint32_t id = 0;
            bool          digits = !number.empty() && number.size() <= 5;
            for (const char c : number) {
                digits = digits && c >= '0' && c <= '9';
                id = id * 10 + static_cast<std::uint32_t>(c - '0');
            }
            for (std::size_t i = 0; digits && i < kCount; i++) {
                if (kList[i].id && kList[i].id == id && Same(kList[i].key, name)) {
                    present[i] = true;
                }
            }
        }
        for (std::size_t i = 0; i < kCount; i++) {
            if (!kList[i].id) {
                present[i] = a_inArchive(std::string(kList[i].key) + ".dff") && a_inArchive(std::string(kList[i].key) + ".txd");
            }
        }
        return present;
    }

    // ---- The co-save record: the model's name, so a list in another order still finds them ----

    inline constexpr std::uint32_t kRecordType = 0x4B4C5341;  // "ASLK", CJ's look
    inline constexpr std::uint32_t kVersion = 1;

    inline std::vector<std::uint8_t> Write(int a_index)
    {
        const auto* one = At(a_index);
        return one ? std::vector<std::uint8_t>(one->key.begin(), one->key.end()) : std::vector<std::uint8_t>{};
    }

    // False for a record of a later version or a name the list doesn't have: CJ is himself then.
    inline bool Read(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size, int& a_index)
    {
        a_index = kNobody;
        if (a_version == 0 || a_version > kVersion || (!a_data && a_size)) {
            return false;
        }
        if (a_size == 0) {
            return true;
        }
        a_index = IndexOf(std::string_view(reinterpret_cast<const char*>(a_data), a_size));
        return a_index != kNobody;
    }
}
