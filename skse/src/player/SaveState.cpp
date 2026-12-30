#include "player/SaveState.h"

#include "characters.h"
#include "cosave.h"
#include "mercy.h"
#include "revive.h"
#include "player/CheatCodes.h"
#include "player/GarageSync.h"
#include "player/Homies.h"
#include "player/PlayerSync.h"
#include "player/Police.h"
#include "player/Respawns.h"
#include "player/Turf.h"
#include "player/WardrobeSync.h"
#include "wanted.h"

#include <algorithm>
#include <iterator>

namespace AhShitRim::SaveState
{
    namespace
    {
        // Each part of the save finds its record by its type: two sharing one would read each other's.
        constexpr std::uint32_t kRecordTypes[] = { Cosave::kRecordType, Mercy::kRecordType, Wanted::kRecordType, Revive::kRecordType, Homies::kRecordType,
            Wardrobe::kRecordType, Turf::kRecordType, Characters::kRecordType, Garage::kRecordType };

        constexpr bool AllDiffer()
        {
            for (std::size_t i = 0; i < std::size(kRecordTypes); i++) {
                for (std::size_t j = i + 1; j < std::size(kRecordTypes); j++) {
                    if (kRecordTypes[i] == kRecordTypes[j]) {
                        return false;
                    }
                }
            }
            return true;
        }
        static_assert(AllDiffer(), "two co-save records share a type");

        int WeaponCount(const Cosave::Record& a_record)
        {
            int count = 0;
            for (const auto& entry : a_record.weapons.entries) {
                count += entry.type != 0;
            }
            return count;
        }

        void Save(SKSE::SerializationInterface* a_intfc)
        {
            CheatCodes::Save(a_intfc);  // NOMERCY, a record of its own
            Police::Save(a_intfc);      // the wanted level, another
            Respawns::Save(a_intfc);    // the dead waiting to come back, another
            Homies::Save(a_intfc);      // v39: the crew, another
            Wardrobe::Save(a_intfc);    // v42: CJ's clothes, another; v45: who he looks like, one more
            Garage::Save(a_intfc);      // v45: the vehicles in his garage, another
            Turf::Save(a_intfc);        // the zones Grove Street holds, another
            Cosave::Record record;
            PlayerSync::Snapshot(record);
            const auto bytes = Cosave::Write(record);
            if (!a_intfc->WriteRecord(Cosave::kRecordType, Cosave::kVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
                SKSE::log::error("save state: the co-save record could not be written");
                return;
            }
            SKSE::log::info("save state: saved (San Andreas {} the player, armour {:.0f}, {} weapons{}, {} one-off pickups taken)",
                record.handover ? "has" : "doesn't have", record.armor, WeaponCount(record),
                record.car.model ? std::format(", in a vehicle of model {}", record.car.model) : std::string(), record.pickupsTaken.size());
        }

        void Load(SKSE::SerializationInterface* a_intfc)
        {
            std::uint32_t type = 0, version = 0, length = 0;
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (std::find(std::begin(kRecordTypes), std::end(kRecordTypes), type) == std::end(kRecordTypes)) {
                    continue;
                }
                std::vector<std::uint8_t> bytes(length);
                if (length && a_intfc->ReadRecordData(bytes.data(), length) != length) {
                    SKSE::log::warn("save state: the co-save record {:08X} is cut short, ignored", type);
                    continue;
                }
                if (type == Mercy::kRecordType) {
                    CheatCodes::Load(version, bytes.data(), bytes.size());
                    continue;
                }
                if (type == Wanted::kRecordType) {
                    Police::Load(version, bytes.data(), bytes.size());
                    continue;
                }
                if (type == Homies::kRecordType) {
                    Homies::Load(version, bytes.data(), bytes.size());
                    continue;
                }
                if (type == Wardrobe::kRecordType) {
                    Wardrobe::Load(version, bytes.data(), bytes.size());
                    continue;
                }
                if (type == Characters::kRecordType) {
                    Wardrobe::LoadCharacter(version, bytes.data(), bytes.size());
                    continue;
                }
                if (type == Garage::kRecordType) {
                    Garage::Load(version, bytes.data(), bytes.size());
                    continue;
                }
                if (type == Turf::kRecordType) {
                    Turf::Load(version, bytes.data(), bytes.size());
                    continue;
                }
                if (type == Revive::kRecordType) {
                    Respawns::Load(version, bytes.data(), bytes.size());
                    continue;
                }
                Cosave::Record record;
                switch (Cosave::Read(version, bytes.data(), bytes.size(), record)) {
                case Cosave::Result::Ok:
                    SKSE::log::info("save state: loaded version {} (San Andreas {} the player, armour {:.0f}, {} weapons{})", version,
                        record.handover ? "has" : "doesn't have", record.armor, WeaponCount(record),
                        record.car.model ? std::format(", in a vehicle of model {}", record.car.model) : std::string());
                    PlayerSync::Restore(record);
                    break;
                case Cosave::Result::TooNew:
                    SKSE::log::warn("save state: the co-save record is version {}, newer than this AhShitRim's {}, ignored", version, Cosave::kVersion);
                    break;
                default:
                    SKSE::log::warn("save state: the co-save record (version {}, {} bytes) doesn't read, ignored", version, length);
                    break;
                }
            }
        }

        void Revert(SKSE::SerializationInterface*)
        {
            PlayerSync::Revert();
            CheatCodes::Revert();
            Police::Revert();
            Respawns::Revert();
            Homies::Revert();
            Wardrobe::Revert();
            Garage::Revert();
            Turf::Revert();
        }
    }

    void Install()
    {
        const auto* serialization = SKSE::GetSerializationInterface();
        serialization->SetUniqueID(Cosave::kRecordType);
        serialization->SetSaveCallback(Save);
        serialization->SetLoadCallback(Load);
        serialization->SetRevertCallback(Revert);
        SKSE::log::info("save state: co-save record ASRM version {}", Cosave::kVersion);
    }
}
