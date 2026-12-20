#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../../../protocol/cpp/turf.h"  // by path: "turf.h" would find player/Turf.h first on Windows

// Grove Street's turf (docs/DESIGN.md, Grove Street crew, Turf; the rules in protocol/cpp/turf.h). Skyrim's
// clearable places in Tamriel (BGSLocation with LocTypeClearable and a map marker in Tamriel, never a dragon lair or a
// civil war fort) are found once a game has loaded. Once a second the player's location and the ones it is inside are
// looked at: a place whose cleared flag comes on while CJ has the player takes its 12 x 12 cell zone for Grove Street
// (a help box, "Grove Street took <place>."), or, in a zone already held, adds one more spot of homies. Whoever died in
// the place while CJ had the player is kept as whose it was (their leveled lists), for counter-attacks. A held place
// never resets: its encounter zones get NeverResets, set again after every load since Skyrim doesn't save the flag.
// The held zones are kept in the co-save (Turf::kRecordType, ASGT). Main thread, but Squares, which the HUD reads.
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

    // The held zones' squares in Tamriel units, for the radar. Any thread.
    std::vector<Square> Squares();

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
    std::vector<DebugPlace> DebugHeld();
    bool                    DebugFind(std::uint32_t a_location, DebugPlace& a_out);
    // Takes a_location as if CJ had cleared it; what it did (Taken), or false for a place that isn't takeable.
    bool                    DebugTake(std::uint32_t a_location, Taken& a_taken);
    void                    DebugClear();  // lets every zone go, NeverResets off

    // The co-save (SaveState).
    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size);
    void Revert();
}
