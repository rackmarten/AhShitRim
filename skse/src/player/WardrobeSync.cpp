#include "player/WardrobeSync.h"

#include "characters.h"
#include "hud/SaHud.h"
#include "player/PlayerSync.h"

#include <fstream>

namespace AhShitRim::Wardrobe
{
    namespace
    {
        struct State
        {
            Catalogue     catalogue;
            Outfit        outfit;
            Queue         queue;
            bool          sent = false;       // the outfit was queued for sentFor
            std::uint32_t sentFor = 0;
            int           character = Characters::kNobody;
        } state;

        Request SkinRequest(int a_character)
        {
            const auto index = Characters::At(a_character) ? static_cast<std::uint16_t>(a_character) : Protocol::kSkinCj;
            return { Protocol::kWearSkin, static_cast<std::uint8_t>(index & 0xFF), static_cast<std::uint8_t>(index >> 8) };
        }

        std::string ReadText(const std::filesystem::path& a_path)
        {
            std::ifstream file(a_path, std::ios::binary);
            return file ? std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()) : std::string();
        }
    }

    void OnDataLoaded(const std::filesystem::path& a_sa, const Catalogue::TextOf& a_text)
    {
        const auto shopping = ReadText(a_sa / "data" / "shopping.dat");
        if (!state.catalogue.Load(shopping, a_text)) {
            SKSE::log::warn("wardrobe: no clothes in {}, the Wardrobe row stays grey", (a_sa / "data" / "shopping.dat").string());
            return;
        }
        SKSE::log::info("wardrobe: {} clothes and haircuts", state.catalogue.Size());
    }

    const Catalogue& Clothes() { return state.catalogue; }

    std::array<std::uint32_t, kPartCount> Worn() { return state.outfit.Worn(); }

    void Wear(std::uint16_t a_index)
    {
        const auto* item = state.catalogue.At(a_index);
        if (!item) {
            return;
        }
        state.outfit.Wear(*item);
        state.queue.Push(WearRequest(a_index));
        SKSE::log::info("wardrobe: CJ puts on {} ({}, part {})", item->name, item->texture, item->part);
    }

    void TakeOff(std::uint8_t a_part)
    {
        state.outfit.TakeOff(a_part);
        state.queue.Push(TakeOffRequest(a_part));
        SKSE::log::info("wardrobe: CJ takes off part {}", a_part);
    }

    int Character() { return state.character; }

    void Become(int a_character)
    {
        state.character = Characters::At(a_character) ? a_character : Characters::kNobody;
        state.queue.Push(SkinRequest(state.character));
        SKSE::log::info("characters: CJ looks like {}", Characters::LabelOf(state.character));
    }

    void Update(bool a_owned, std::uint32_t a_handover, bool a_posed, std::uint32_t a_poseFrame, std::uint16_t a_refused)
    {
        if (!a_owned) {
            state.sent = false;  // the next handover puts it on again
            return;
        }
        if (!state.sent || state.sentFor != a_handover) {
            state.sent = true;
            state.sentFor = a_handover;
            state.queue.Clear();
            state.queue.Push(SkinRequest(state.character));  // himself too: San Andreas may still have the last game's
            for (const auto& request : state.outfit.Requests(state.catalogue)) {
                state.queue.Push(request);
            }
            SKSE::log::info("wardrobe: handover {}: sending the outfit ({} requests, {} changed from his start)", a_handover, state.queue.Size(),
                state.outfit.Entries().size());
        }
        if (a_posed && a_refused != Protocol::kSkinCj && a_refused == state.character) {
            const auto name = Characters::LabelOf(state.character);
            SKSE::log::warn("characters: San Andreas couldn't make CJ look like {} (its AhShitRim.log says why)", name);
            SaHud::ShowHelp(name + " doesn't load from your San Andreas, so CJ is himself.", 4.0f);
            Become(Characters::kNobody);
        }
        Request request;
        if (a_posed && state.queue.Step(a_poseFrame, request)) {
            PlayerSync::RequestTune(request.kind, request.arg0, request.arg1);
        }
    }

    std::vector<std::string> DebugOutfit()
    {
        std::vector<std::string> out;
        for (const auto& entry : state.outfit.Entries()) {
            const auto* item = state.catalogue.Find(entry.key, entry.part);
            out.push_back(std::to_string(entry.part) + " " + (item ? item->texture : std::to_string(entry.key)));
        }
        return out;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        if (state.character != Characters::kNobody) {
            const auto name = Characters::Write(state.character);
            if (!a_intfc->WriteRecord(Characters::kRecordType, Characters::kVersion, name.data(), static_cast<std::uint32_t>(name.size()))) {
                SKSE::log::error("characters: the co-save record could not be written");
            }
        }
        if (state.outfit.Empty()) {
            return;  // nothing changed: a save without the record loads as CJ's start (Revert empties the outfit, the handover sends it)
        }
        const auto bytes = state.outfit.Write();
        if (!a_intfc->WriteRecord(kRecordType, kVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
            SKSE::log::error("wardrobe: the co-save record could not be written");
            return;
        }
        SKSE::log::info("wardrobe: saved {} clothes worn", state.outfit.Entries().size());
    }

    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size)
    {
        if (!state.outfit.Read(a_version, a_data, a_size)) {
            SKSE::log::warn("wardrobe: the co-save record (version {}, {} bytes) doesn't read, CJ keeps his start", a_version, a_size);
            return;
        }
        state.sent = false;  // put on again at the next handover
        SKSE::log::info("wardrobe: loaded {} clothes worn", state.outfit.Entries().size());
    }

    void LoadCharacter(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size)
    {
        if (!Characters::Read(a_version, a_data, a_size, state.character)) {
            SKSE::log::warn("characters: the co-save record (version {}, {} bytes) names nobody in the list, CJ is himself", a_version, a_size);
            return;
        }
        state.sent = false;
        SKSE::log::info("characters: the loaded save has CJ look like {}", Characters::LabelOf(state.character));
    }

    void Revert()
    {
        state.character = Characters::kNobody;
        state.outfit.Clear();
        state.queue.Clear();
        state.sent = false;
    }
}
