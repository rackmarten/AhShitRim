// San Andreas's wanted level on top of Skyrim's crime system (v22), the game-free half: how much heat a crime
// adds and how many stars it's worth, how they flash and fall a star at a time while CJ is out of the guards'
// sight, the director that keeps a force after him by the stars (never in view), when a guard busts CJ out of a stopped
// vehicle, the Busted sequence, the fine and where CJ wakes, and the stars' record in the co-save. Header-only
// and free of game types, so the protocol tests cover it; the SKSE plugin feeds it (skse/src/player/Police.cpp).
//
// Stars only, one wanted level for all of Skyrim, as San Andreas's follows CJ from Los Santos to San Fierro (0.1.1).
// While CJ has the player Skyrim keeps no bounty: each crime (the bounty any crime faction puts on the player went up,
// the nine holds', the Legion's, the Stormcloaks') adds heat to the one pursuit and its price to the fine, and the
// bounty is wiped at once. Guards fight CJ only while stars show (every hold's), and are called off at none. Out of
// every pursuer's sight the stars start to flash, then go one at a time; all go with Busted (a guard catching CJ on
// foot or at his car's door), Wasted or AEZAKMI. Nobody remembers: people who fought CJ forget it once he has been out
// of their sight for kForgetAfter (Grudges). Running over an animal is no crime at all (Pardon).
//
// The co-save record ("ASWL", its own beside ASRM so it can grow apart from it): version 3 is the heat (f32), the
// hold the force comes from (its crime faction, u32), the seconds CJ has been unseen (f32) and the fine so far (u32,
// the crimes' prices); version 2 had no fine, version 1 had the stars (u8) for the heat.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

#include "vehicle_kinds.h"

namespace AhShitRim::Wanted
{
    inline constexpr int kMaxStars = 6;

    // A spot on the ground, Skyrim units.
    struct Point
    {
        float x = 0.0f, y = 0.0f;
    };

    // ---- The holds ----

    enum class Side : std::uint8_t
    {
        Imperial,
        Sons,
    };

    struct Hold
    {
        std::uint32_t    faction;  // its crime faction in Skyrim.esm (CrimeFaction*)
        std::string_view name;
        std::uint32_t    guard;     // a guard to copy when none of the hold's is about (Skyrim.esm NPC_)
        Side             side;      // who holds it when the war starts: whose captain, wizards and soldiers come
        std::uint32_t    barracks;  // the barracks' (or keep's) inside door out: where its teleport leads is where CJ wakes after Busted
        std::uint32_t    location;  // its hold's location (Skyrim.esm LCTN <Hold>HoldLocation): by form id, as a translated Skyrim names it otherwise
        std::uint32_t    city;      // its city's location (<City>Location), whose parent is the hold's
    };

    // The nine holds. A guard's crime faction says which hold he is from; the guards sent are made from the guard
    // here (Spawnable: the game's own record, never a guard about's runtime base). CJ wakes after Busted outside the hold's
    // barracks, or the keep where it has none: where walking out of its door puts the player (the door's own
    // teleport, read at runtime). Reinforcements also come out of there in its city. Whiterun's crime faction's
    // exterior jail marker put the player under the ground, so the markers are only the fallback.
    inline constexpr std::array<Hold, 9> kHolds = { {
        { 0x000267EA, "Whiterun", 0x000EA0A2, Side::Imperial, 0x00016707, 0x00016772, 0x00018A56 },     // GuardWhiterunImperialTemplate; Dragonsreach
        { 0x000267E3, "Eastmarch", 0x00045C31, Side::Sons, 0x000C0E2B, 0x0001676A, 0x00018A57 },        // GuardWindhelmSons; the Palace of the Kings
        { 0x0002816B, "the Rift", 0x00045854, Side::Sons, 0x00045A3A, 0x0001676C, 0x00018A58 },         // GuardRiftenSonsBase; Mistveil Keep's barracks
        { 0x0002816C, "the Reach", 0x000210CE, Side::Imperial, 0x0007F65E, 0x00016769, 0x00018A59 },    // GuardMarkarthImperialDayShift01; Understone Keep
        { 0x00029DB0, "Haafingar", 0x000853C4, Side::Imperial, 0x000223B2, 0x00016770, 0x00018A5A },    // GuardSolitudeImperialBase; Castle Dour
        { 0x0002816D, "Hjaalmarch", 0x0002C81B, Side::Imperial, 0x000173C4, 0x0001676E, 0x00018A53 },   // GuardHjaalmarchImperial; the Morthal guardhouse
        { 0x0002816E, "the Pale", 0x0008757D, Side::Sons, 0x00013BE0, 0x0001676D, 0x00018A50 },         // GuardDawnstarSonsNoShift; the Dawnstar barracks
        { 0x0002816F, "Winterhold", 0x00024B63, Side::Sons, 0x0001759B, 0x0001676B, 0x00018A51 },       // GuardWinterholdSons; the Jarl's longhouse
        { 0x00028170, "Falkreath", 0x0010107B, Side::Imperial, 0x000EF3A2, 0x0001676F, 0x00018A49 },    // GuardFalkreathImperial; the Falkreath barracks
    } };

    // What the help line calls where CJ wakes, by the hold's barracks door.
    constexpr const char* BarracksName(const Hold& a_hold)
    {
        switch (a_hold.barracks) {
        case 0x00016707: return "Dragonsreach";
        case 0x000C0E2B: return "the Palace of the Kings";
        case 0x00045A3A: return "Mistveil Keep's barracks";
        case 0x0007F65E: return "Understone Keep";
        case 0x000223B2: return "Castle Dour";
        case 0x000173C4: return "the Morthal guardhouse";
        case 0x00013BE0: return "the Dawnstar barracks";
        case 0x0001759B: return "the Jarl's longhouse";
        case 0x000EF3A2: return "the Falkreath barracks";
        default: return "the barracks";
        }
    }

    // The hold whose crime faction is a_faction, or nullptr.
    constexpr const Hold* HoldOf(std::uint32_t a_faction)
    {
        for (const auto& hold : kHolds) {
            if (hold.faction == a_faction) {
                return &hold;
            }
        }
        return nullptr;
    }

    // The hold a location (its form id) is, or whose city it is; nullptr for any other. The player's location and the
    // ones holding it, walked up, reach one of these anywhere in a hold.
    constexpr const Hold* HoldAtLocation(std::uint32_t a_location)
    {
        for (const auto& hold : kHolds) {
            if (a_location && (hold.location == a_location || hold.city == a_location)) {
                return &hold;
            }
        }
        return nullptr;
    }

    // Skyrim.esm's other forms the response spawns.
    inline constexpr std::uint32_t kWolf = 0x00023ABE;              // EncWolf
    inline constexpr std::uint32_t kIceWolf = 0x00023ABF;           // EncWolfIce, a tougher one
    inline constexpr std::uint32_t kSoldiersImperial = 0x0001FC5B;  // LCharSoldierImperial, a levelled legionnaire
    inline constexpr std::uint32_t kSoldiersSons = 0x0001FC5C;      // LCharSoldierSons, a levelled Stormcloak
    inline constexpr std::uint32_t kCaptainImperial = 0x000AA8D4;   // EncGuardImperialM01MaleNordCommander
    inline constexpr std::uint32_t kCaptainSons = 0x000AA932;       // EncGuardSonsM01MaleNordCommander
    inline constexpr std::uint32_t kWizardImperial = 0x000872A2;    // LvlGuardImperialWizard, a guard battlemage
    inline constexpr std::uint32_t kWizardSons = 0x000872A3;        // LvlGuardSonsWizard
    inline constexpr std::uint32_t kDragon = 0x0005EACE;            // lvlDragon, a levelled dragon
    inline constexpr std::uint32_t kGiant = 0x0003053F;             // LvlGiant
    inline constexpr std::uint32_t kMammoth = 0x00023AB4;           // EncMammothWild
    inline constexpr std::uint32_t kTamriel = 0x0000003C;           // Skyrim's open world (the cities are worldspaces of their own)

    // ---- Stars ----

    // The stars come from heat, as San Andreas's from its chaos points (CWanted::UpdateWantedLevel's thresholds, but the
    // sixth star as far past the fifth as the fifth is past the fourth, 3600 rather than 4600): crimes add to it, and it
    // falls a star at a time while CJ is out of sight.
    inline constexpr std::array<float, kMaxStars> kHeatStars = { 50.0f, 180.0f, 550.0f, 1200.0f, 2400.0f, 3600.0f };

    constexpr int StarsForHeat(float a_heat)
    {
        int stars = 0;
        for (const float least : kHeatStars) {
            stars += a_heat >= least ? 1 : 0;
        }
        return stars;
    }

    // The least heat a_stars stars need (0 for none).
    constexpr float HeatFor(int a_stars) { return a_stars <= 0 ? 0.0f : kHeatStars[static_cast<std::size_t>((std::min)(a_stars, kMaxStars) - 1)]; }

    // What a crime adds, by the bounty Skyrim put on it (its defaults: trespass 5, pickpocketing 25, theft half the value,
    // an assault 40, a murder 1000). An assault is a star on its own; killing a guard (his assault, then his murder) is
    // 160: two kills are two stars, four three, eight four, fifteen five and twenty-three six. Petty crimes raise a star
    // at most (Pursuit::Crime).
    constexpr float HeatForCrime(int a_added)
    {
        return a_added >= 1000 ? 100.0f : a_added >= 40 ? 60.0f : a_added > 0 ? 15.0f : 0.0f;
    }

    inline constexpr float kFlashAfter = 5.0f;   // unseen this long, the stars start to flash
    inline constexpr float kChangeFlash = 2.0f;  // and they flash this long after they change, as San Andreas's do

    // Then each star goes after this long more unseen, the top one first: longer the more there are.
    constexpr float LoseSeconds(int a_stars) { return 6.0f + 2.0f * static_cast<float>(std::clamp(a_stars, 1, kMaxStars)); }

    struct Look
    {
        int  stars = 0;
        bool flashing = false;
    };

    // The pursuit: the heat, how long CJ has been out of sight, and the fine Busted takes (the crimes' prices, as Skyrim
    // would have put them on his bounty).
    class Pursuit
    {
    public:
        static constexpr float kHeatMax = 9999.0f;
        static constexpr int   kFineMax = 1000000;

        int   Stars() const { return StarsForHeat(_heat); }
        float Heat() const { return _heat; }
        float Unseen() const { return _unseen; }
        int   Fine() const { return _fine; }

        // A crime that added a_added to any faction's bounty, wherever it was: one pursuit for all of Skyrim, so a crime
        // in another hold only ever adds. Returns the stars.
        int Crime(int a_added, bool a_neverWanted)
        {
            if (a_neverWanted) {
                Clear();
                return 0;
            }
            _fine = (std::min)(_fine + (std::max)(a_added, 0), kFineMax);
            const float added = HeatForCrime(a_added);
            // Petty crimes alone (trespassing, theft, a horse taken) raise no more than a star: Skyrim reports some of
            // them over and over (each step trespassing), and they shouldn't call in the army.
            Set(a_added >= 40 ? _heat + added : (std::max)(_heat, (std::min)(_heat + added, HeatFor(1))));
            _unseen = 0.0f;
            _losing = 0.0f;
            return Stars();
        }

        // Heat of its own (the guards' dragon brought down), as a crime would add it.
        void AddHeat(float a_heat)
        {
            Set(_heat + a_heat);
            _unseen = 0.0f;
            _losing = 0.0f;
        }

        // A frame of a_delta seconds: a_seen while a pursuer sees CJ. The bounty doesn't matter: Skyrim drops it when the
        // witnesses die, and San Andreas's stars don't go because CJ shot the cops who saw him. Paying the fine, Busted
        // and Wasted clear them (Clear), and so does losing the last star: heat under a star (a petty crime alone) is
        // nothing, so it goes at once too.
        Look Tick(float a_delta, bool a_seen, bool a_neverWanted)
        {
            _changed += a_delta;
            if (a_neverWanted) {
                Clear();
            }
            const int stars = Stars();
            if (stars > 0) {
                if (a_seen) {
                    _unseen = 0.0f;
                    _losing = 0.0f;
                } else {
                    _unseen += a_delta;
                    if (_unseen >= kFlashAfter) {
                        _losing += a_delta;
                        if (_losing >= LoseSeconds(stars)) {
                            _losing = 0.0f;
                            Set(HeatFor(stars - 1));  // the top star goes; the rest flash on
                        }
                    }
                }
            }
            const int now = Stars();
            if (now == 0) {
                Clear();
            }
            return { now, now > 0 && (_unseen >= kFlashAfter || _changed < kChangeFlash) };
        }

        void Clear()
        {
            _heat = 0.0f;
            _unseen = 0.0f;
            _losing = 0.0f;
            _fine = 0;
        }

        // A loaded save's, or a cheat's stars (a_fine left as it was unless given).
        void Restore(float a_heat, float a_unseen, int a_fine = -1)
        {
            _heat = std::isfinite(a_heat) ? std::clamp(a_heat, 0.0f, kHeatMax) : 0.0f;
            _unseen = std::isfinite(a_unseen) ? std::clamp(a_unseen, 0.0f, kFlashAfter) : 0.0f;
            _losing = 0.0f;
            _changed = kChangeFlash;
            if (a_fine >= 0) {
                _fine = (std::min)(a_fine, kFineMax);
            }
        }

    private:
        void Set(float a_heat)
        {
            const float heat = std::clamp(a_heat, 0.0f, kHeatMax);
            if (StarsForHeat(heat) != Stars()) {
                _changed = 0.0f;
            }
            _heat = heat;
        }

        float _heat = 0.0f;
        float _unseen = 0.0f;
        float _losing = 0.0f;  // seconds towards losing the top star, once flashing
        float _changed = kChangeFlash;
        int   _fine = 0;  // the crimes' prices since the pursuit began
    };

    // ---- Nobody remembers ----

    // San Andreas's citizens don't remember CJ, so Skyrim's don't either: unseen this long, anyone who fought him forgets
    // it (Grudges).
    inline constexpr float kForgetAfter = 60.0f;

    // Who forgives CJ: the people who weren't against him from the start. Guards, townsfolk (in a crime faction) and
    // anyone unaggressive by their base (farmers, merchants, chickens, horses); never bandits, necromancers, draugr or
    // wild predators, whose base attacks on sight, and never ours (they leave with the stars).
    constexpr bool Forgives(bool a_guard, bool a_ours, bool a_townsfolk, bool a_unaggressive) { return !a_ours && (a_guard || a_townsfolk || a_unaggressive); }

    // Everyone but the pursuit (guards and ours, whom the stars call off) fighting CJ who forgives him (Forgives), by how
    // long he has been out of their sight. Each one unseen for kForgetAfter is called off, once.
    class Grudges
    {
    public:
        struct Holder
        {
            std::uint32_t id = 0;
            bool          sees = false;  // has CJ in sight now
        };

        // a_delta seconds since the last call, a_holders everyone holding a grudge now. Returns those to call off.
        std::vector<std::uint32_t> Tick(float a_delta, const std::vector<Holder>& a_holders)
        {
            std::vector<std::uint32_t> forgive;
            std::vector<Entry>         next;
            next.reserve(a_holders.size());
            for (const auto& holder : a_holders) {
                float unseen = 0.0f;
                for (const auto& e : _entries) {
                    if (e.id == holder.id) {
                        unseen = e.unseen;
                        break;
                    }
                }
                unseen = holder.sees ? 0.0f : unseen + a_delta;
                if (unseen >= kForgetAfter) {
                    forgive.push_back(holder.id);
                } else {
                    next.push_back({ holder.id, unseen });
                }
            }
            _entries = std::move(next);  // anyone no longer fighting him is forgotten too
            return forgive;
        }

        void Reset() { _entries.clear(); }

    private:
        struct Entry
        {
            std::uint32_t id;
            float         unseen;
        };
        std::vector<Entry> _entries;
    };

    // Whether one of the pursuit (a_pursues: a guard or one of ours) fighting CJ is called off: whenever no stars show.
    constexpr bool CallsOff(int a_stars, bool a_pursues, bool a_fightsCj) { return a_stars <= 0 && a_pursues && a_fightsCj; }

    // ---- Running over animals ----

    // Running over an animal or a creature (RunOver::CrimeToHit: a chicken, a cow, someone's horse) is no crime, whoever
    // owns it (0.1.1); hurting a person still is. Skyrim reports the crime itself as the hit lands (or a moment after, as
    // its witnesses raise the alarm), and never says whose it was, so each bounty that goes up is put down to the victim
    // of CJ's latest hit within kPardonSeconds that the faction could be raising it for: one of that crime faction
    // (Riverwood's chickens and people are Whiterun's), or of none (someone's dog, owned through its owner). When that
    // victim is an animal his vehicle hit, the bounty is wiped as no crime: no heat, no fine. It's a crime for a person,
    // an animal he shot, or no hit at all.
    // A person hit a moment before the chicken (Skyrim forgives a first bump on a person) doesn't make the chicken's
    // bounty a crime; a person hit after it does.
    inline constexpr double kPardonSeconds = 5.0;

    class Pardon
    {
    public:
        // CJ hurt someone at a_now (seconds): a_person, someone of a person's race; a_byVehicle, with his vehicle;
        // a_faction, its crime faction (0 for none).
        void Hurt(bool a_person, bool a_byVehicle, std::uint32_t a_faction, double a_now)
        {
            auto& slot = _hits[_next];
            _next = (_next + 1) % _hits.size();
            slot = { a_now, a_faction, !a_person && a_byVehicle, true };
        }

        // Whether a bounty a_faction put on CJ at a_now is undone: its latest victim was an animal run over.
        bool Forgives(std::uint32_t a_faction, double a_now) const
        {
            const Hit* latest = nullptr;
            for (const auto& hit : _hits) {
                if (!hit.used || a_now < hit.at || a_now - hit.at > kPardonSeconds || (hit.faction != 0 && hit.faction != a_faction)) {
                    continue;
                }
                // The latest; at the same moment a crime (a person) wins over an animal.
                if (!latest || hit.at > latest->at || (hit.at == latest->at && !hit.pardoned)) {
                    latest = &hit;
                }
            }
            return latest && latest->pardoned;
        }

        void Reset() { *this = {}; }

    private:
        struct Hit
        {
            double        at = 0.0;
            std::uint32_t faction = 0;
            bool          pardoned = false;  // an animal his vehicle hit
            bool          used = false;
        };
        std::array<Hit, 16> _hits{};  // the latest hits, oldest overwritten
        std::size_t         _next = 0;
    };

    // What a bounty that appeared on the player this frame is (Police's WatchCrimes wipes every one of them).
    enum class BountyKind : std::uint8_t
    {
        Before,    // there as CJ took the player: the Dragonborn's own
        Cheat,     // AEZAKMI is on
        Pardoned,  // an animal run over (Pardon)
        Crime,     // CJ's crime: its heat and price go to the pursuit
    };

    constexpr BountyKind KindOfBounty(bool a_seeded, bool a_neverWanted, bool a_pardoned)
    {
        return !a_seeded ? BountyKind::Before : a_neverWanted ? BountyKind::Cheat : a_pardoned ? BountyKind::Pardoned : BountyKind::Crime;
    }

    // A bounty of a_gold of a_kind on a_pursuit: only a crime adds heat and the fine. Returns the stars.
    inline int TakeBounty(Pursuit& a_pursuit, int a_gold, BountyKind a_kind)
    {
        return a_kind == BountyKind::Crime ? a_pursuit.Crime(a_gold, false) : a_pursuit.Stars();
    }

    // ---- Bystanders ----

    // A pursuit in a crowd: a wolf's bite, a giant's swing or a dragon's breath meant for CJ lands on someone beside him,
    // who fights back, and the guards and ours turn on them (at the Whiterun stables in 0.1.0, the carriage's invincible
    // horse among them, while nobody went for CJ). So while stars show, someone who forgives (Forgives) fighting a guard
    // or one of ours is called off, and a guard fighting someone who forgives is set on CJ, each at most once every
    // kBystanderGap seconds (stopping and starting fights every frame broke Skyrim's path search, see the Leash).
    inline constexpr float kBystanderGap = 5.0f;

    // Whether to call a_fighter off its fight with a_target, or set it on CJ instead.
    enum class Turn : std::uint8_t
    {
        None,
        CallOff,  // a bystander fighting the pursuit: stops
        OnCj,     // a guard fighting a bystander: back on CJ
    };

    // a_fighterPursues: a guard (any hold's) or one of ours; a_fighterForgives and a_targetForgives by Forgives; a_targetIsCj.
    constexpr Turn TurnOf(bool a_fighterPursues, bool a_fighterForgives, bool a_targetPursues, bool a_targetForgives, bool a_targetIsCj)
    {
        if (a_targetIsCj) {
            return Turn::None;
        }
        if (!a_fighterPursues && a_fighterForgives && a_targetPursues) {
            return Turn::CallOff;
        }
        if (a_fighterPursues && !a_targetPursues && a_targetForgives) {
            return Turn::OnCj;
        }
        return Turn::None;
    }

    // When each actor was last turned, so none is turned more often than every kBystanderGap.
    class Gaps
    {
    public:
        // Whether a_id may be turned at a_now (seconds); if so it counts as turned.
        bool Take(std::uint32_t a_id, double a_now)
        {
            std::erase_if(_last, [&](const auto& e) { return a_now - e.second >= kBystanderGap * 4.0; });
            for (auto& e : _last) {
                if (e.first == a_id) {
                    if (a_now - e.second < kBystanderGap) {
                        return false;
                    }
                    e.second = a_now;
                    return true;
                }
            }
            _last.emplace_back(a_id, a_now);
            return true;
        }

        void Reset() { _last.clear(); }

    private:
        std::vector<std::pair<std::uint32_t, double>> _last;
    };

    // ---- The response ----

    // Every hold's guards round about join the fight while stars show: this close, in Skyrim units. With none, a guard
    // fighting CJ is called off (CallsOff): stars only, no bounty, so nothing else makes him the guards' business.
    constexpr float JoinRadius(int a_stars)
    {
        switch (std::clamp(a_stars, 0, kMaxStars)) {
        case 1: return 1500.0f;
        case 2: return 2000.0f;
        case 3: return 4000.0f;
        case 4: return 6000.0f;
        case 5: return 8000.0f;
        case 6: return 12000.0f;
        default: return 0.0f;
        }
    }

    // What the director sends: copies of the hold's guards, the hold's tamed wolves (fast enough to run CJ down, on
    // foot or in a car), their captain, a guard wizard (the hold's battlemage), the hold's soldiers, from 5 stars a
    // dragon (San Andreas's helicopter: CJ's guns are made for it), and at 6 giants and a mammoth (its tanks).
    enum class Unit : std::uint8_t
    {
        Guard,
        Wolf,
        Captain,
        Wizard,
        Soldier,
        Dragon,
        Giant,
        Mammoth,
    };
    inline constexpr std::size_t kUnitCount = 8;

    // Dragons, giants and mammoths only come in the open world, not into a city.
    constexpr bool OpenWorldOnly(Unit a_unit) { return a_unit == Unit::Dragon || a_unit == Unit::Giant || a_unit == Unit::Mammoth; }

    constexpr const char* NameOf(Unit a_unit)
    {
        switch (a_unit) {
        case Unit::Guard: return "guard";
        case Unit::Wolf: return "wolf";
        case Unit::Captain: return "captain";
        case Unit::Wizard: return "wizard";
        case Unit::Soldier: return "soldier";
        case Unit::Dragon: return "dragon";
        case Unit::Giant: return "giant";
        case Unit::Mammoth: return "mammoth";
        default: return "?";
        }
    }

    // The force each star level keeps up: how many pursuers of ours at once, the seconds between one spawning and the
    // next, the breather after they're all dead (from the last one down to the next spawning), and how many of them are
    // of each kind besides plain guards. 1 star is Skyrim's own guards only.
    struct Force
    {
        int   total = 0;
        float cooldown = 0.0f;
        float breather = 0.0f;
        std::array<int, kUnitCount> most{};  // by Unit; Guard's is unused (the rest of total)
    };

    inline constexpr int kForceCap = 12;  // never more of ours alive at once

    constexpr Force ForceFor(int a_stars)
    {
        // The breather is short enough that the next ones are there before CJ, unseen, loses a star (kArriveSeconds).
        //                                          guard wolf captain wizard soldier dragon giant mammoth
        switch (std::clamp(a_stars, 0, kMaxStars)) {
        case 2: return { 5, 6.0f, 10.0f, { 0, 0, 0, 0, 0, 0, 0, 0 } };
        case 3: return { 7, 5.0f, 9.0f, { 0, 2, 0, 0, 0, 0, 0, 0 } };
        case 4: return { 9, 4.0f, 8.0f, { 0, 3, 1, 1, 0, 0, 0, 0 } };
        case 5: return { 11, 3.0f, 7.0f, { 0, 4, 1, 2, 2, 1, 0, 0 } };
        case 6: return { kForceCap, 2.5f, 6.0f, { 0, 4, 1, 1, 1, 1, 2, 1 } };
        default: return {};
        }
    }

    // The share of their damage guards and ours deal CJ, by the stars: Skyrim's guards hit far harder and more often than
    // San Andreas's cops, who miss most of their shots, so a fight in town starts gentler and gets deadly: a quarter when
    // they fight him with no stars (resisting arrest), 0.4 at 1 star, up by 0.15 a star to all of it from 5.
    constexpr float GuardDamage(int a_stars)
    {
        switch (std::clamp(a_stars, 0, kMaxStars)) {
        case 0: return 0.25f;
        case 1: return 0.4f;
        case 2: return 0.55f;
        case 3: return 0.7f;
        case 4: return 0.85f;
        default: return 1.0f;
        }
    }

    // What to give back of a hit of a_damage so CJ only takes a_share of it.
    inline float GiveBack(float a_damage, float a_share)
    {
        if (!std::isfinite(a_damage) || !std::isfinite(a_share)) {
            return 0.0f;
        }
        return std::abs(a_damage) * (1.0f - std::clamp(a_share, 0.0f, 1.0f));
    }

    // How many of ours are alive, by Unit.
    using Counts = std::array<int, kUnitCount>;

    constexpr int TotalOf(const Counts& a_counts)
    {
        int total = 0;
        for (const int n : a_counts) {
            total += n;
        }
        return total;
    }

    // The kind the next spawn is: the dragon first, then giants and the mammoth, wolves, the captain, wizards and soldiers
    // up to their counts, plain guards for the rest. Out of the open world (a city), no dragon, giants or mammoth. Guard
    // too when the force is full (the caller doesn't spawn then).
    constexpr Unit NextUnit(const Force& a_force, const Counts& a_counts, bool a_openWorld = true)
    {
        constexpr Unit kOrder[] = { Unit::Dragon, Unit::Giant, Unit::Mammoth, Unit::Wolf, Unit::Captain, Unit::Wizard, Unit::Soldier };
        for (const Unit unit : kOrder) {
            const auto i = static_cast<std::size_t>(unit);
            if ((a_openWorld || !OpenWorldOnly(unit)) && a_counts[i] < a_force.most[i]) {
                return unit;
            }
        }
        return Unit::Guard;
    }

    // Wolves are the hold's fast chasers, a pack from 3 stars that grows with them (ice wolves from 5). Skyrim's
    // runners by their movement types' run forward, in units a second: a wolf 556, a sabre cat 563 (but one is a match
    // for CJ alone, where wolves swarm), a horse 450 (600 sprinting, and our guards never got on theirs), a bear 638,
    // a deer 833 (prey), a guard 370 (500 sprinting). CJ sprints at about the wolf's run.
    constexpr std::uint32_t WolfFor(int a_stars) { return a_stars >= 5 ? kIceWolf : kWolf; }

    // Whether one of a_unit busts CJ (at his car's door, or on foot): only people, the guards, the captain, the wizards and
    // the soldiers; never a wolf, the dragon, a giant or the mammoth (in the first 0.1.1 test a giant's blow left CJ
    // standing still beside it, and it busted him at 6 stars).
    constexpr bool Arrests(Unit a_unit)
    {
        return a_unit == Unit::Guard || a_unit == Unit::Captain || a_unit == Unit::Wizard || a_unit == Unit::Soldier;
    }

    // Busted only up to kBustMostStars: above it the pursuit fights to the end, as San Andreas's SWAT and army do.
    inline constexpr int kBustMostStars = 3;
    constexpr bool       Busts(int a_stars) { return a_stars >= 1 && a_stars <= kBustMostStars; }

    inline constexpr float kWolfRun = 556.0f;     // Wolf_Default_MT's run forward, units a second
    inline constexpr float kChaseNear = 800.0f;   // this close a wolf goes as fast as CJ does
    inline constexpr float kChaseFar = 3000.0f;   // this far behind, half as fast again
    inline constexpr float kChaseMost = 600.0f;   // SpeedMult at most: about 48 m/s, a fast car's
    inline constexpr float kChaseStep = 10.0f;    // the SpeedMult goes in steps of this, so it isn't set every frame

    // The SpeedMult (100 is Skyrim's own) of a wolf a_distance units from CJ, who moves at a_cjSpeed units a second:
    // never slower than CJ (on foot that's the wolf's own run; on a bike or in a car it's the vehicle's), half as fast
    // again by kChaseFar behind so a pack left behind catches up, and kChaseMost at most.
    inline float ChaseSpeedMult(float a_distance, float a_cjSpeed)
    {
        if (!std::isfinite(a_distance) || !std::isfinite(a_cjSpeed)) {
            return 100.0f;
        }
        const float keepUp = (std::max)(kWolfRun, a_cjSpeed) / kWolfRun;
        const float behind = std::clamp((a_distance - kChaseNear) / (kChaseFar - kChaseNear), 0.0f, 1.0f);
        const float mult = 100.0f * keepUp * (1.0f + 0.5f * behind);
        return std::clamp(std::round(mult / kChaseStep) * kChaseStep, 100.0f, kChaseMost);
    }

    inline constexpr float kFirstSpawn = 1.5f;     // seconds from the stars calling for a force to its first one spawning
    inline constexpr float kRetrySeconds = 1.0f;   // a spawn with no spot is tried again this soon
    inline constexpr float kArriveSeconds = 4.0f;  // about how long one spawned takes to come into sight of CJ

    // When the next of ours spawns: the first soon after the stars call for them, then one per cooldown while fewer
    // than the force are alive. Killing them all buys the force's breather, so CJ can get away (onto a bike) before
    // the next wave; but the next wave is there before he loses a star just for nobody being left to see him.
    class Director
    {
    public:
        // A frame of a_delta seconds with a_alive of ours alive. Returns whether one spawns now.
        bool Tick(float a_delta, int a_stars, int a_alive)
        {
            const Force force = ForceFor(a_stars);
            if (force.total == 0) {
                Reset();
                return false;
            }
            if (!_active) {
                _active = true;
                _timer = force.cooldown - kFirstSpawn;
            }
            if (_had && a_alive == 0) {
                _timer = force.cooldown - force.breather;  // wiped out: a breather
            }
            _had = a_alive > 0;
            _cooldown = force.cooldown;
            _timer += a_delta;
            if (a_alive < (std::min)(force.total, kForceCap) && _timer >= force.cooldown) {
                _timer = 0.0f;
                return true;
            }
            return false;
        }

        // A spawn that didn't come off (no spot): try again soon.
        void Retry() { _timer = (std::max)(_timer, _cooldown - kRetrySeconds); }

        void Reset()
        {
            _timer = 0.0f;
            _had = false;
            _active = false;
        }

    private:
        float _timer = 0.0f;
        float _cooldown = 0.0f;
        bool  _had = false;
        bool  _active = false;  // the stars called for a force last frame
    };

    // Where ours spawn: on the ground 1200 to 2800 units (15 to 40 m) from CJ, never in view. The camera stands about kCameraBack
    // behind CJ along its heading (San Andreas's, which the player's follows) and sees a cone of kViewHalfAngle either
    // side of it (a wide screen's, and some), and anything within kViewNear of it.
    inline constexpr float kSpawnNear = 1200.0f;
    inline constexpr float kSpawnFar = 2800.0f;
    inline constexpr float kDragonDistance = 5000.0f;
    inline constexpr float kCameraBack = 300.0f;
    inline constexpr float kViewHalfAngle = 1.25f;  // radians, about 72 degrees
    inline constexpr float kViewNear = 600.0f;
    inline constexpr float kSightRange = 5000.0f;   // a pursuer further off doesn't count as seeing CJ

    // Where the camera stands for CJ at a_cj looking along a_heading (Skyrim radians: 0 north, clockwise).
    inline Point CameraOf(Point a_cj, float a_heading) { return { a_cj.x - std::sin(a_heading) * kCameraBack, a_cj.y - std::cos(a_heading) * kCameraBack }; }

    // Whether a_at is in view of a camera at a_camera looking along a_heading.
    inline bool InView(Point a_camera, float a_heading, Point a_at)
    {
        const float dx = a_at.x - a_camera.x;
        const float dy = a_at.y - a_camera.y;
        const float distance = std::hypot(dx, dy);
        if (distance <= kViewNear) {
            return true;
        }
        const float cosine = (dx * std::sin(a_heading) + dy * std::cos(a_heading)) / distance;
        return cosine >= std::cos(kViewHalfAngle);
    }

    // The a_try-th spot to try round CJ at a_cj, looking along a_heading: behind him first, then further round to
    // either side, near, middling and far in turn (eight turns and three distances: 24 spots before one comes again,
    // so a city's walls and terraces don't turn every try down). Out of view whichever (the turns stop short of the cone).
    inline Point SpawnSpot(Point a_cj, float a_heading, int a_try, float a_distance = 0.0f)
    {
        constexpr float kTurns[] = { 0.0f, 0.6f, -0.6f, 1.2f, -1.2f, 1.6f, -1.6f, 0.3f };
        constexpr float kDistances[] = { kSpawnNear + 100.0f, (kSpawnNear + kSpawnFar) * 0.5f, kSpawnFar - 300.0f };
        const auto      index = static_cast<std::size_t>(a_try < 0 ? 0 : a_try);
        const float     turn = kTurns[index % std::size(kTurns)];
        const float     distance = a_distance > 0.0f ? a_distance : kDistances[index % std::size(kDistances)];
        const float     away = a_heading + 3.14159265f + turn;  // behind
        return { a_cj.x + std::sin(away) * distance, a_cj.y + std::cos(away) * distance };
    }

    // ---- Copies left in a save ----

    // Earlier builds made some of ours as copies of a guard about, from the base Skyrim had built for him at runtime (form
    // ID FFxxxxxx). A save made while one was out holds that copy, mid-fight, and the runtime base; loading that save
    // crashes Skyrim now and then as it restores the copy's fight (SkyrimSE.exe+01DCDE4, +01DCB69, +1B75B78, +06C4F5A, in
    // its combat code, inside the load, before any of ours runs). Nothing can make loading such a save safe, but once it
    // has loaded the copy is found and taken out, so the next save is clean. Skyrim never makes an actor from a runtime
    // base, so a runtime actor whose base it was made from is runtime is one of those: taken out once a loaded game has
    // settled. a_madeFrom is the base it was made from (a levelled one's original base, else its own).
    constexpr bool LeftoverCopy(std::uint32_t a_actorID, std::uint32_t a_madeFrom) { return a_actorID >= 0xFF000000 && a_madeFrom >= 0xFF000000; }

    inline constexpr float kLeftoverSettle = 3.0f;  // seconds of a settled game after a load before they're looked for

    // ---- Quick save and quickload ----

    // As in San Andreas, no saving while wanted: no quick save or quickload while stars show or any of ours are still
    // out (fighting, or leaving), nor for kQuickAfterGone after the last of them was taken out, so Skyrim has let go of
    // them. Skyrim's load clears the world with ours mid-fight in it, and its combat code crashed on them
    // (SkyrimSE.exe+01DCDE4, a quickload at 6 stars). a_ours spawned and alive, a_leaving still to be taken out,
    // a_sinceGone seconds since the last one went.
    inline constexpr float kQuickAfterGone = 2.0f;
    inline constexpr float kQuickNagEvery = 4.0f;  // "Lose the heat first" at most this often, and only for a key pressed

    // Whether a refused F5 or F9 shows "Lose the heat first": only as the key goes down (not while it's held, nor for
    // anything the player didn't press), and not again within kQuickNagEvery.
    constexpr bool QuickNag(bool a_pressed, float a_sinceLast) { return a_pressed && a_sinceLast >= kQuickNagEvery; }

    constexpr bool QuickAllowed(int a_stars, int a_ours, int a_leaving, float a_sinceGone)
    {
        return a_stars <= 0 && a_ours <= 0 && a_leaving <= 0 && a_sinceGone >= kQuickAfterGone;
    }

    // ---- One side ----

    // Every one of ours (the guards, captain, wizards and soldiers, the giants, the mammoth, the dragon) is enlisted in the
    // hold's guards' factions, its crime faction among them, and taken out of its own (the giants', the dragons', the
    // predators'): friends with each other and with the hold's guards, with the criminal player their only enemy. Left as
    // they were, the giants and the dragon fought the guards and each other, and nobody fought CJ.
    inline constexpr float kOursAggression = 1.0f;  // aggressive: attacks enemies (the player) on sight, not everyone (a dragon's)

    struct Enlistment
    {
        std::vector<std::uint32_t> join;   // the factions it joins (rank 0)
        std::vector<std::uint32_t> leave;  // and those it leaves
    };

    // One of ours in factions a_own, the hold's guard in a_guards, the hold's crime faction a_crime (0 for none).
    inline Enlistment Enlist(const std::vector<std::uint32_t>& a_own, const std::vector<std::uint32_t>& a_guards, std::uint32_t a_crime)
    {
        Enlistment out;
        const auto add = [](std::vector<std::uint32_t>& a_to, std::uint32_t a_id) {
            if (a_id != 0 && std::find(a_to.begin(), a_to.end(), a_id) == a_to.end()) {
                a_to.push_back(a_id);
            }
        };
        for (const auto id : a_guards) {
            add(out.join, id);
        }
        add(out.join, a_crime);
        for (const auto id : a_own) {
            if (std::find(out.join.begin(), out.join.end(), id) == out.join.end()) {
                add(out.leave, id);
            }
        }
        return out;
    }

    // Ours are after CJ, but gently: one fighting someone else (a giant at its camp, the dragon) is set on CJ again only
    // after kStrayFor seconds of it, one out of any fight after kLostFor, and none more often than every kLeashGap. Their
    // fights are never stopped for it: stopping and starting everyone's every second, in a camp brawl, threw away the path
    // each one was having built, and Skyrim's path search crashed (a navmesh search on a tasklet thread).
    inline constexpr float kStrayFor = 6.0f;
    inline constexpr float kLostFor = 2.0f;
    inline constexpr float kLeashGap = 5.0f;

    enum class Target : std::uint8_t
    {
        Cj,     // fighting CJ (the player)
        Other,  // fighting someone else
        None,   // in no fight
    };

    class Leash
    {
    public:
        // A frame of a_delta seconds with one of ours fighting a_target. Returns whether to set it on CJ now.
        bool Tick(float a_delta, Target a_target)
        {
            _since += a_delta;
            if (a_target == Target::Cj) {
                _away = 0.0f;
                return false;
            }
            _away += a_delta;
            if (_away >= (a_target == Target::None ? kLostFor : kStrayFor) && _since >= kLeashGap) {
                _away = 0.0f;
                _since = 0.0f;
                return true;
            }
            return false;
        }

        // It was just set on CJ some other way (a knock-down's rejoin): the gap starts again.
        void Pulled() { _since = 0.0f; }

    private:
        float _away = 0.0f;         // seconds not on CJ
        float _since = kLeashGap;   // seconds since it was last set on him
    };

    // What ours are made from: a base record of the game's own (Skyrim.esm and the like), never a form Skyrim made at
    // runtime (form ID FFxxxxxx). A guard about who is levelled or built from a template has such a base of his own,
    // made for him and freed with him or with a load: copies of a guard about ran on it, and a quickload crashed in
    // their combat code on it (a runtime "Imperial Soldier" TESNPC on the stack). So ours are made from the hold's
    // guard record (Hold::guard) and the tables' records, never by copying someone about, which also keeps out a unique
    // or named one (four of Commander Caius came at 4 stars that way). a_unique the base's flag.
    constexpr bool Spawnable(std::uint32_t a_formID, bool a_unique) { return a_formID != 0 && (a_formID >> 24) != 0xFF && !a_unique; }

    // The soldiers' bases are levelled lists (LCharSoldier*, LVLN), and a reference made straight from one is no actor:
    // one of its entries is picked instead, as Skyrim levels a list (anyone up to the player's level; with nobody that
    // low, the lowest). a_levels are the entries' levels, a_roll any number (which of those it is). -1 for an empty list.
    inline int PickLeveled(const std::uint16_t* a_levels, int a_count, int a_playerLevel, unsigned a_roll)
    {
        if (!a_levels || a_count <= 0) {
            return -1;
        }
        int fits = 0;
        int lowest = 0;
        for (int i = 0; i < a_count; i++) {
            fits += a_levels[i] <= a_playerLevel ? 1 : 0;
            lowest = a_levels[i] < a_levels[lowest] ? i : lowest;
        }
        if (fits == 0) {
            return lowest;
        }
        int pick = static_cast<int>(a_roll % static_cast<unsigned>(fits));
        for (int i = 0; i < a_count; i++) {
            if (a_levels[i] <= a_playerLevel && pick-- == 0) {
                return i;
            }
        }
        return lowest;
    }

    // ---- Busted in a vehicle ----

    enum class Bust : std::uint8_t
    {
        None,     // a vehicle no guard busts CJ out of (a boat, an aircraft)
        Door,     // a car: a guard at the driver's door opens it and drags him out
        KnockOff, // a bike, bicycle or quad: a guard reaching him knocks him off
        OnFoot,   // on foot, empty-handed and standing still: a guard in reach puts his hands up, as San Andreas's cops do
                  // (no bounty, so Skyrim's own arrest never comes while CJ has the player)
    };

    constexpr Bust BustOf(VehicleKinds::Kind a_kind)
    {
        switch (a_kind) {
        case VehicleKinds::Kind::Car:
        case VehicleKinds::Kind::MonsterTruck: return Bust::Door;
        case VehicleKinds::Kind::Bike:
        case VehicleKinds::Kind::Bicycle:
        case VehicleKinds::Kind::Quad: return Bust::KnockOff;
        default: return Bust::None;
        }
    }

    inline constexpr float kStoppedSpeed = 140.0f;  // Skyrim units per second, 2 m/s: nearly stopped
    inline constexpr float kStoppedFor = 1.0f;      // seconds nearly stopped before a guard can bust him
    // On foot only standing still, empty-handed (BustOnFoot), for longer: in the first 0.1.1 test a guard busted CJ
    // at 3 stars as he stood shooting at him.
    inline constexpr float kStillSpeed = 50.0f;     // under 0.7 m/s: standing in one place
    inline constexpr float kStillFor = 3.0f;

    // Whether CJ on foot can be busted at all: with no weapon in his hands (a_weaponType 0, his fists). Holding a gun,
    // a bat or anything else, the guards fight him instead.
    constexpr Bust BustOnFoot(std::uint8_t a_weaponType) { return a_weaponType == 0 ? Bust::OnFoot : Bust::None; }
    inline constexpr float kReach = 150.0f;         // Skyrim units, about 2 m (a sword's reach): a guard this close to the door (or to CJ on a bike) has him
    inline constexpr float kDoorSide = 95.0f;       // the driver's door: this far left of the car's middle (San Andreas drives on the right, its driver sits left)
    inline constexpr float kDoorAhead = 15.0f;      // and this far forward

    // Where a guard has to stand to open the driver's door of a car whose middle is a_middle, heading a_heading
    // (Skyrim radians: 0 north, clockwise).
    inline Point DoorSpot(Point a_middle, float a_heading)
    {
        const float ahead[2] = { std::sin(a_heading), std::cos(a_heading) };
        const float right[2] = { std::cos(a_heading), -std::sin(a_heading) };
        return { a_middle.x + ahead[0] * kDoorAhead - right[0] * kDoorSide, a_middle.y + ahead[1] * kDoorAhead - right[1] * kDoorSide };
    }

    // How long CJ's vehicle has been nearly stopped while he's wanted; a guard within reach then busts him.
    class StopWatch
    {
    public:
        // A frame of a_delta seconds: a_wanted while stars show, a_speed the vehicle's (Skyrim units per second),
        // a_reach the nearest guard's distance to the door (to CJ on a bike), a_bust what the vehicle allows. Moving
        // keeps him safe. Returns whether he is busted now.
        bool Tick(float a_delta, bool a_wanted, Bust a_bust, float a_speed, float a_reach)
        {
            const bool onFoot = a_bust == Bust::OnFoot;
            if (!a_wanted || a_bust == Bust::None || !std::isfinite(a_speed) || a_speed > (onFoot ? kStillSpeed : kStoppedSpeed)) {
                _stopped = 0.0f;
                return false;
            }
            _stopped += a_delta;
            return _stopped >= (onFoot ? kStillFor : kStoppedFor) && std::isfinite(a_reach) && a_reach <= kReach;
        }

        float Stopped() const { return _stopped; }
        void  Reset() { _stopped = 0.0f; }

    private:
        float _stopped = 0.0f;
    };

    // ---- CJ's lines ----

    // InputState.lineKind (v22) values past the conversation's categories (dialogue.h): San Andreas's own lines of
    // CJ's for the pursuit, its CTX_GLOBAL_CHASED and CTX_GLOBAL_ARRESTED, played as San Andreas picks them.
    inline constexpr std::uint8_t kLineChased = 16;
    inline constexpr std::uint8_t kLineArrested = 17;

    inline constexpr float kChasedEvery = 20.0f;  // seconds at least between his chased lines while pursuers see him

    // ---- Busted ----

    enum class Arrest : std::uint8_t
    {
        OnFoot,    // Skyrim's "go to jail": CJ puts his hands up
        Door,      // dragged out of a car
        KnockOff,  // knocked off a bike
    };

    enum class Phase
    {
        Idle,
        Arrest,  // dragged out, knocked off, or his hands up
        Shown,   // "busted"
        Fading,  // to black, the text with it
        Moving,  // black, waiting for the player to be outside the barracks
        Waking,  // the fine paid, fading back in
    };

    enum class Action
    {
        None,
        Begin,
        Busted,   // "busted" comes up
        Move,     // take the player to the barracks
        Release,  // the fine, the bounty cleared, the stars gone
        Done,
    };

    // San Andreas's own (CGameLogic): "busted" up for 3 s, a 3 s fade out, a 2 s fade in. The arrest before
    // it as long as its animation: San Andreas's jacked one takes about 2.5 s, falling off a bike about 1.5 s.
    struct Timing
    {
        float dragged = 2.5f;
        float knocked = 1.5f;
        float handsUp = 1.0f;
        float shown = 3.0f;
        float fadeOut = 3.0f;
        float moveTimeout = 12.0f;
        float wake = 2.0f;
    };

    struct Frame
    {
        Action action = Action::None;
        bool   active = false;  // the player can't act
        bool   busted = false;  // San Andreas gets kInputBusted: CJ is dragged out, knocked off or holds his hands up
        float  fade = 0.0f;
    };

    // How long "busted" stays up, from Action::Busted: until the screen is black.
    inline float TextSeconds(const Timing& a_timing = {}) { return a_timing.shown + a_timing.fadeOut; }

    class Sequence
    {
    public:
        explicit Sequence(Timing a_timing = {}) : _t(a_timing) {}

        Phase  GetPhase() const { return _phase; }
        Arrest GetArrest() const { return _arrest; }
        bool   Running() const { return _phase != Phase::Idle; }

        Frame Start(Arrest a_arrest)
        {
            _arrest = a_arrest;
            _phase = Phase::Arrest;
            _time = 0.0f;
            Frame f = Shape(0.0f);
            f.action = Action::Begin;
            return f;
        }

        // a_arrived: the player is outside the barracks (or there is nowhere to go), only looked at once Move was asked.
        Frame Tick(float a_delta, bool a_arrived)
        {
            if (_phase == Phase::Idle) {
                return {};
            }
            _time += a_delta;
            Action action = Action::None;
            switch (_phase) {
            case Phase::Arrest:
                if (_time >= ArrestSeconds()) {
                    _phase = Phase::Shown;
                    _time = 0.0f;
                    action = Action::Busted;
                }
                break;
            case Phase::Shown:
                if (_time >= _t.shown) {
                    _phase = Phase::Fading;
                    _time = 0.0f;
                }
                break;
            case Phase::Fading:
                if (_time >= _t.fadeOut) {
                    _phase = Phase::Moving;
                    _time = 0.0f;
                    action = Action::Move;
                }
                break;
            case Phase::Moving:
                if (a_arrived || _time >= _t.moveTimeout) {
                    _phase = Phase::Waking;
                    _time = 0.0f;
                    action = Action::Release;
                }
                break;
            case Phase::Waking:
                if (_time >= _t.wake) {
                    _phase = Phase::Idle;
                    Frame done;
                    done.action = Action::Done;
                    return done;
                }
                break;
            default: break;
            }
            Frame f = Shape(_time);
            f.action = action;
            return f;
        }

        void Cancel() { _phase = Phase::Idle; }

    private:
        float ArrestSeconds() const { return _arrest == Arrest::Door ? _t.dragged : _arrest == Arrest::KnockOff ? _t.knocked : _t.handsUp; }

        Frame Shape(float a_time) const
        {
            Frame f;
            f.active = _phase != Phase::Idle && _phase != Phase::Waking;
            f.busted = _phase == Phase::Arrest || _phase == Phase::Shown || _phase == Phase::Fading;
            switch (_phase) {
            case Phase::Fading: f.fade = (std::min)(a_time / _t.fadeOut, 1.0f); break;
            case Phase::Moving: f.fade = 1.0f; break;
            case Phase::Waking: f.fade = 1.0f - (std::min)(a_time / _t.wake, 1.0f); break;
            default: break;
            }
            return f;
        }

        Timing _t;
        Phase  _phase = Phase::Idle;
        Arrest _arrest = Arrest::OnFoot;
        float  _time = 0.0f;
    };

    // The fine Busted takes: the crimes' prices since the pursuit began (Pursuit::Fine, what Skyrim would have put on the
    // bounty), or all the gold if that's short.
    constexpr int FineFor(int a_fine, int a_gold) { return (std::max)(0, (std::min)(a_fine, a_gold)); }

    // ---- The co-save ----

    inline constexpr std::uint32_t kRecordType = 0x4C575341;  // "ASWL"
    inline constexpr std::uint32_t kVersion = 3;
    inline constexpr std::size_t   kSizeV1 = 1 + 4 + 4;      // the stars (u8), the faction, the seconds unseen
    inline constexpr std::size_t   kSizeV2 = 4 + 4 + 4;      // the heat (f32), the faction, the seconds unseen
    inline constexpr std::size_t   kSizeV3 = 4 + 4 + 4 + 4;  // and the fine so far (u32)

    struct Record
    {
        float         heat = 0.0f;
        std::uint32_t faction = 0;  // the hold's crime faction, 0 for none
        float         unseen = 0.0f;
        std::uint32_t fine = 0;  // the crimes' prices since the pursuit began
    };

    inline std::vector<std::uint8_t> Write(const Record& a_record)
    {
        std::vector<std::uint8_t> out(kSizeV3);
        std::memcpy(out.data(), &a_record.heat, 4);
        std::memcpy(out.data() + 4, &a_record.faction, 4);
        std::memcpy(out.data() + 8, &a_record.unseen, 4);
        std::memcpy(out.data() + 12, &a_record.fine, 4);
        return out;
    }

    // Reads a record of any version up to the current one (version 1's stars as the least heat they need); false if it
    // doesn't read (a_out is left empty).
    inline bool Read(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size, Record& a_out)
    {
        a_out = {};
        Record record;
        if (a_version == 1 && a_size >= kSizeV1 && a_data[0] <= kMaxStars) {
            record.heat = HeatFor(a_data[0]);
            std::memcpy(&record.faction, a_data + 1, 4);
            std::memcpy(&record.unseen, a_data + 5, 4);
        } else if ((a_version == 2 && a_size >= kSizeV2) || (a_version == 3 && a_size >= kSizeV3)) {
            std::memcpy(&record.heat, a_data, 4);
            std::memcpy(&record.faction, a_data + 4, 4);
            std::memcpy(&record.unseen, a_data + 8, 4);
            if (a_version == 3) {
                std::memcpy(&record.fine, a_data + 12, 4);
            }
        } else {
            return false;
        }
        if (!std::isfinite(record.heat) || record.heat < 0.0f || !std::isfinite(record.unseen) || record.unseen < 0.0f) {
            return false;
        }
        a_out = record;
        return true;
    }
}
