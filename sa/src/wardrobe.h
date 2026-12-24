#pragma once

#include <cstdint>

class CPlayerPed;

// CJ's wardrobe (protocol v42, the \ menu): the clothes San Andreas's Binco, Zip and barbers sell, each put on by a request
// from Skyrim. An item is an index into shopping.dat's Clothes and Haircuts sections (protocol/cpp/wardrobe.h parses the
// file the same way on both sides). Putting one on sets it in CJ's CPedClothesDesc (CPedClothesDesc::SetTextureAndModel,
// as the game's shops do) and has CClothes::RebuildPlayer build his model again, which CjBody then sends to Skyrim as it
// does for any new geometry. A request for what he already wears does nothing, so the outfit sent again at every handover
// (and every load door's) costs no build. A batch of requests (the outfit put on again at a handover) builds once, when they stop for a
// few frames. Game thread only.
namespace AhShitRim::Wardrobe
{
    // A request from Skyrim (InputState.tuneKind kWearItem or kWearOff and tuneArg); refused (logged) for an item the list
    // doesn't have or a clothes part that isn't one of the menu's.
    void Apply(CPlayerPed* a_ped, std::uint8_t a_kind, const std::uint8_t (&a_arg)[2]);

    // Once a frame: builds CJ's model once the requests of a batch have stopped, and he isn't a_busy (getting in or out of a
    // vehicle, Wasted or Busted: the build waits).
    void Update(CPlayerPed* a_ped, bool a_busy);
}
