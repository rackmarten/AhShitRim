#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../../../protocol/cpp/turf.h"  // by path: "turf.h" would find player/Turf.h first on Windows

// Grove Street's turf (docs/DESIGN.md, Grove Street crew, Turf; the rules in protocol/cpp/turf.h). Skyrim's
// clearable places in Tamriel (BGSLocation with LocTypeClearable and a map marker in Tamriel, never a dragon lair or a
// civil war fort) are found once a game has loaded. Once a second the player's location and the ones it is inside are
// looked at: a place whose cleared flag comes on while CJ has the player takes its 6 x 6 cell zone for Grove Street
// (a help box, "Grove Street took <place>."), or, in a zone already held, adds one more spot of homies. Whoever died in
// the place while CJ had the player is kept as whose it was (their leveled lists), for counter-attacks. A held place
// never resets: its encounter zones get NeverResets, set again after every load since Skyrim doesn't save the flag.
// The held zones are kept in the co-save (Turf::kRecordType, ASGT). Main thread, but Squares and Attacked, which the HUD reads.
//
// Counter-attacks (docs/DESIGN.md, Counter-attacks; the rules in protocol/cpp/turf.h): from 3 zones held the owners of a
// zone's places come back on a clock that runs on game time while CJ has the player. The help box says which place is under
// attack, its zone blinks on the radar and the place has a destination blip; CJ has 12 game hours to defend it. Within
// 200 m of it the old owners come in waves out of view (Spawner.h), and with the last one down it's "Turf defended." Past
// the deadline "Grove Street lost <place>.": the zone is let go (its places not cleared, no more NeverResets, its homies
// gone) and CJ can take it again.
namespace AhShitRim::Turf
{
    void OnDataLoaded();  // listens to Skyrim's deaths

    // Every frame on the main thread, whoever has the player (a_cjHasPlayer: San Andreas has it now).
    void Update(bool a_cjHasPlayer, float a_delta);

    // After a save loaded or a new game started: NeverResets on the held places again, the clears looked at afresh.
    void OnGameLoad();

    // A held place's spot of homies: its map marker.
    struct Spot
    {
        std::uint32_t location = 0;
        RE::NiPoint3  at;
        float         heading = 0.0f;
        std::string   name;
    };
    // The held places whose marker is within a_radius (units) of a_at in Tamriel.
    std::vector<Spot> SpotsNear(const RE::NiPoint3& a_at, float a_radius);

    // How many of the attackers are standing (the quick save waits for them as it does for the wanted level's force).
    int Attackers();
    // Whether a_actor is one of those who came back for the place under attack.
    bool IsAttacker(const RE::Actor* a_actor);

    // The fight for the place under attack, while CJ is near it: where its marker is and its attackers standing. Its homies
    // move by it.
    struct Battle
    {
        RE::NiPoint3            at;
        std::vector<RE::Actor*> attackers;
        float                   press = 0.0f;  // how far the homies go after them (Walk::Press)
    };
    std::optional<Battle> Fighting();

    // The green squares in Tamriel units, for the radar and the map (PaintedZones): the held zones, the capitals of the
    // holds the player is Thane of, and the gaps most of whose neighbours are green. Square::attacked is set on the zone a
    // counter-attack is on (it blinks). Any thread.
    std::vector<Square> Squares();

    // The other squares that can be taken, each with the gang who has it (GangOfZone), a capital whose title the player
    // hasn't in the guards' colour. Any thread.
    std::vector<Square> Rivals();

    // What the map says about the square a point of Tamriel is in; nothing over the sea. Main thread.
    struct About
    {
        struct Spot
        {
            RE::NiPoint3 at;
            bool         held = false, cleared = false;  // as Sight's
        };
        Square            square;  // as Squares() or Rivals() has it; land that's nobody's isn't in either
        Caption           caption;
        std::vector<Spot> spots;  // its places
    };
    std::optional<About> AboutAt(float a_x, float a_y);

    // Whether a_actor stands on green ground in Tamriel or a city's own worldspace (they share its map).
    bool Ours(const RE::Actor* a_actor);

    // The place under attack: where its map marker is in Tamriel and its name, for a destination blip on the radar and the
    // map. Nothing while no attack is on. Any thread.
    struct UnderAttack
    {
        RE::NiPoint3 at;
        std::string  name;
    };
    std::optional<UnderAttack> Attacked();

    // The test kit (asr.turf).
    struct DebugPlace
    {
        std::uint32_t location = 0;
        std::string   name;
        Zone          zone;
        RE::NiPoint3  marker;
        bool          cleared = false;
        bool          held = false;
        bool          neverResets = false;  // every encounter zone of it has the flag
        int           encounterZones = 0;
        std::vector<std::uint32_t> bases;  // whose it was, if held
    };
    int                     DebugPlaceCount();
    int                     DebugPainted(Paint a_why);  // how many squares are green for that reason
    std::vector<DebugPlace> DebugHeld();
    bool                    DebugFind(std::uint32_t a_location, DebugPlace& a_out);
    // Takes a_location as if CJ had cleared it; what it did (Taken), or false for a place that isn't takeable.
    bool                    DebugTake(std::uint32_t a_location, Taken& a_taken);
    void                    DebugClear();  // lets every zone go, NeverResets off

    // What the attacks are doing, for the kit.
    struct DebugAttack
    {
        bool          on = false;
        std::uint32_t location = 0;  // the place under attack
        std::string   name;
        Zone          zone;
        float         hoursLeft = 0.0f;      // game hours to the deadline
        float         hoursToNext = -1.0f;   // game hours to the next attack, under 0 while none is waited for
        bool          fighting = false;      // CJ is near enough: the waves come
        int           waves = 0;             // of this many
        int           launched = 0;          // sent so far
        int           alive = 0;             // of theirs standing now
        int           toBring = 0;           // of the wave being sent, not yet in
        int           made = 0;              // theirs made in all, alive or not
        std::vector<std::uint32_t> standing;  // those of theirs alive now
        int           ground = 0;            // spots to walk to round the place
        int           broughtBack = 0;       // attackers who had lost their way, put back in near the place
        float         farthest = 0.0f;       // metres to walk to the place from where the one furthest out came in
        std::vector<Zone> recent;            // the zones attacked lately, the last one first
        float         rest = 0.0f;           // seconds of play before the next may come
    };
    DebugAttack DebugAttackNow();
    // Starts an attack on a_location's zone as the clock would; false if a_location isn't held.
    bool DebugStartAttack(std::uint32_t a_location);

    // The co-save (SaveState).
    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size);
    void Revert();
}
