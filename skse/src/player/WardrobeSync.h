#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "wardrobe.h"

namespace SKSE
{
    class SerializationInterface;
}

// CJ's clothes (the rules and the co-save record are in protocol/cpp/wardrobe.h): the catalogue of what San Andreas's shops
// sell, read from the player's own install for the \ menu's Wardrobe, and the outfit CJ wears over what he started in. The
// outfit is Skyrim's to keep: a choice in the menu is sent to San Andreas as a request over the input slot, the whole
// outfit again at every handover (a loaded save, a fast travel, F10 and back), whole, a request at a time. It is in the co-save as
// its own record ("ASOF"). Main thread only.
namespace AhShitRim::Wardrobe
{
    // Reads shopping.dat for the list of clothes and the GXT's texts for their names, from the San Andreas folder (nothing
    // there leaves the catalogue empty and the menu's row greyed). a_text: a GXT entry by key.
    void OnDataLoaded(const std::filesystem::path& a_sa, const Catalogue::TextOf& a_text);

    const Catalogue& Clothes();

    // The texture key CJ wears in each part, as the menu lights them.
    std::array<std::uint32_t, kPartCount> Worn();

    // The menu's actions: the outfit changes and a request is queued.
    void Wear(std::uint16_t a_index);
    void TakeOff(std::uint8_t a_part);

    // Who CJ looks like (v45, the \ menu's Characters): an index into Characters::kList, kNobody for himself. Sent as the outfit
    // is, and in the co-save as a record of its own ("ASLK").
    int  Character();
    void Become(int a_character);

    // Every frame San Andreas has the player: queues the whole outfit again for a new handover, and sends the queued requests
    // once San Andreas has posed CJ for this handover (a_posed, a_poseFrame: its frame counter), a few of its frames apart.
    // a_refused: the pose's characterRefused. When that's who CJ should look like he is himself again, and this says so once.
    void Update(bool a_owned, std::uint32_t a_handover, bool a_posed, std::uint32_t a_poseFrame, std::uint16_t a_refused);

    // The test kit: what CJ wears over his start, as the texture names ("part texture").
    std::vector<std::string> DebugOutfit();

    // The co-save (SaveState).
    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size);
    void LoadCharacter(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size);
    void Revert();
}
