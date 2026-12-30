#include "wardrobe.h"

#include "../../protocol/cpp/wardrobe.h"
#include "characters.h"
#include "cj_body.h"
#include "log.h"

#include <plugin.h>

#include <CClothes.h>
#include <CPedClothesDesc.h>
#include <CPlayerPed.h>
#include <common.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>

namespace AhShitRim::Wardrobe
{
    namespace
    {
        constexpr int kSettleFrames = 6;  // a batch is built once this many frames pass without a request (about 0.2 s)

        Catalogue catalogue;
        bool      loaded = false;
        bool      pending = false;
        int       idle = 0;

        // San Andreas's own shopping.dat, read once from the folder of the game's exe (the folder Skyrim's plugin reads its copy from:
        // [SanAndreas] Path, which is where the launcher starts the game).
        void EnsureLoaded()
        {
            if (loaded) {
                return;
            }
            loaded = true;
            wchar_t exe[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            const auto path = std::filesystem::path(exe).parent_path() / "data" / "shopping.dat";
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                Log(std::format("wardrobe: {} can't be read, no clothes to put on", path.string()));
                return;
            }
            const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            catalogue.Load(text, nullptr);  // the names are Skyrim's to show
            Log(std::format("wardrobe: {} clothes and haircuts in shopping.dat", catalogue.Size()));
        }

        CPedClothesDesc* DescOf(CPlayerPed* a_ped)
        {
            return a_ped && a_ped->m_pPlayerData ? a_ped->m_pPlayerData->m_pPedClothesDesc : nullptr;
        }
    }

    void Apply(CPlayerPed* a_ped, std::uint8_t a_kind, const std::uint8_t (&a_arg)[2])
    {
        EnsureLoaded();
        auto* clothes = DescOf(a_ped);
        if (!clothes) {
            Log(std::format("wardrobe: request {} refused: CJ has no clothes to change", a_kind));
            return;
        }
        if (a_kind == Protocol::kWearItem) {
            const int   index = a_arg[0] | (a_arg[1] << 8);
            const auto* item = catalogue.At(static_cast<std::size_t>(index));
            if (!item) {
                Log(std::format("wardrobe: item {} is not in the list of {}", index, catalogue.Size()));
                return;
            }
            if (clothes->m_anTextureKeys[item->part] == item->key) {
                return;  // already on: the outfit comes again at every handover, and nothing is built for it
            }
            clothes->SetTextureAndModel(item->texture.c_str(), item->model.c_str(), item->part);
            Log(std::format("wardrobe: {} ({}) goes on part {}", item->texture, item->model, item->part));
        } else if (a_kind == Protocol::kWearOff) {
            const auto part = a_arg[0];
            if (SlotOf(part) == Slot::Count || !Optional(SlotOf(part))) {
                Log(std::format("wardrobe: part {} can't be taken off", part));
                return;
            }
            if (clothes->m_anTextureKeys[part] == 0) {
                return;  // already bare
            }
            clothes->SetTextureAndModel(0u, 0u, part);  // no texture and no model: the part is bare
            Log(std::format("wardrobe: part {} comes off", part));
        } else {
            Log(std::format("wardrobe: request {} is not one San Andreas knows", a_kind));
            return;
        }
        pending = true;
        idle = 0;
    }

    void Update(CPlayerPed* a_ped, bool a_busy)
    {
        if (!pending || ++idle < kSettleFrames || a_busy || !CharacterModels::Himself(a_ped)) {
            return;
        }
        pending = false;
        if (!DescOf(a_ped)) {
            return;
        }
        CClothes::RebuildPlayer(a_ped, false);
        CjBody::Rebuild();
        Log("wardrobe: CJ's model is built again");
    }
}
