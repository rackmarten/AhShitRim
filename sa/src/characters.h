#pragma once

#include <cstdint>

class CPlayerPed;

namespace AhShitRim::Protocol
{
    struct PlayerState;
}

// Who CJ looks like (protocol v45, the \ menu's Characters): one of San Andreas's own people's models on his ped, picked by its
// index in protocol/cpp/characters.h's list. Only the model changes, the way CClothes::RebuildPlayer changes it for new
// clothes (his animations carried over, the ped out of the world and back in): he keeps CJ's moves, stats, voice, weapons
// and clothes. CjBody sends the new geometry to Skyrim as it does new clothes. Game thread only.
namespace AhShitRim::CharacterModels
{
    void Install();

    // A request from Skyrim (InputState.tuneKind kWearSkin): refused (logged) for an index the list doesn't have. Skyrim asks
    // again at every handover, and asking for the one he is does nothing.
    void Apply(const std::uint8_t (&a_arg)[2]);

    // Once a frame while San Andreas has the player: makes the change when he isn't a_busy (as the wardrobe's builds wait).
    void Update(CPlayerPed* a_ped, bool a_busy);

    // Who he looks like and who was refused, into the pose for Skyrim (PlayerState.character, characterRefused).
    void Fill(Protocol::PlayerState& a_pose);

    // Whether CJ is himself: his clothes can only be built onto his own model.
    bool Himself(const CPlayerPed* a_ped);
}
