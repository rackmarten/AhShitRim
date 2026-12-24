#pragma once

#include <vector>

#include "../../../protocol/cpp/spawner.h"  // by path: "spawner.h" would find player/Spawner.h first on Windows

// What the wanted level's force (Police.cpp) and the turf's counter-attacks (Turf.cpp) share when they bring people
// into Skyrim: a base made into an actor round a spot, on the nearest navmesh, never in view of the player's camera and
// never on a tower or a ledge; a levelled list's NPC picked as Skyrim levels it. The rules (the ring of spots, the view
// cone, which bases may be made) are game-free in protocol/cpp/spawner.h. Main thread.
namespace AhShitRim::Spawner
{
    // Whether a_base is a unique NPC (never made again: Wanted::Spawnable keeps them out).
    bool Unique(RE::TESBoundObject* a_base);

    // a_base as an NPC: a levelled list (the soldiers' LCharSoldier*) is picked from a few lists deep for the player's
    // level, since a reference made straight from one is no actor. Anything else as it is; null when it ends in no NPC.
    RE::TESBoundObject* Resolve(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base);

    // A new reference of a_base at a_at, as it is. In the player's cell, or (a_byPosition) the exterior cell the point is
    // in, which is the one to ask for when the spot may be far from the player.
    RE::NiPointer<RE::TESObjectREFR> Create(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base, const RE::NiPoint3& a_at, bool a_byPosition = false);

    // One of a_base at a_at (on the nearest navmesh when a_snap), or nothing when the spot turns out in view of the
    // player's camera or more than a tower's height above or below a_referenceZ (unless a_anyHeight): those are found
    // out before anything is made there.
    RE::TESObjectREFR* Place(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base, const RE::NiPoint3& a_at, bool a_snap, bool a_anyHeight, float a_referenceZ,
        bool a_byPosition = false, float a_seenWithin = 1.0e9f);

    // One of a_base on the ground round a_centre, out of the player's view: the ring of Spawner::SpawnSpot turned away
    // from a_heading, a few spots tried, a_tries counting on so the next call tries the next ones. A spot further than
    // a_seenWithin from the player's camera is out of view whichever way he looks.
    RE::TESObjectREFR* PlaceRound(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base, const RE::NiPoint3& a_centre, float a_heading, int& a_tries,
        bool a_byPosition = false, float a_seenWithin = 1.0e9f);

    // a_actor put at a_at, in the exterior cell that is in. False when that cell isn't loaded.
    bool Move(RE::PlayerCharacter* a_player, RE::Actor* a_actor, const RE::NiPoint3& a_at);

    // Before one of the made goes: nobody is left fighting it (Skyrim drops a disabled actor later, and a fight with it
    // kept in someone's AI is a freed actor then), and it fights nobody.
    void Unlink(RE::Actor* a_gone);

    // The ground probes made along the way go a step a frame (Sweep, every frame) and are dropped on a load (Reset).
    void Sweep();
    void Reset();
}
