#include "tuning.h"

#include "log.h"
#include "vehicles.h"

#include <plugin.h>

#include <CAutomobile.h>
#include <CModelInfo.h>
#include <CPlayerPed.h>
#include <CStreaming.h>
#include <CVehicleModelInfo.h>
#include <common.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <format>

namespace AhShitRim::Tuning
{
    namespace
    {
        constexpr int kFirstPart = 1000;  // veh_mods.ide's parts
        constexpr int kLastPart = 1193;
        constexpr int kLoaded = 1;        // LOADSTATE_LOADED
        constexpr int kSettleFrames = 10;  // a colour or paint job step waits this many frames for another before the model is built again

        CVehicle* pending = nullptr;  // a vehicle whose colour or paint job changed, its model not yet built again
        int       idle = 0;

        std::deque<Protocol::VehicleCommand> commands;  // v45: what Skyrim asked of the garage

        CVehicleModelInfo* InfoOf(const CVehicle* a_vehicle)
        {
            auto* info = CModelInfo::GetModelInfo(a_vehicle->m_nModelIndex);
            return info && info->GetModelType() == MODEL_INFO_VEHICLE ? static_cast<CVehicleModelInfo*>(info) : nullptr;
        }

        // The wheels of carmods.dat's wheel section: Offroad, the sixteen of the Wheel Arch Angels and Loco Low Co, and Ahab,
        // Virtual and Access.
        bool IsWheel(int a_part) { return a_part == 1025 || (a_part >= 1073 && a_part <= 1085) || (a_part >= 1096 && a_part <= 1098); }

        // Whether the model has a place for the part: it is in the model's list (carmods.dat's mods section), or a wheel
        // of a model that takes wheels at all.
        bool Allowed(CVehicleModelInfo* a_info, int a_part)
        {
            if (a_part == 1087) {
                return true;  // hydraulics: carmods.dat lists none; the handling decides (PartOn)
            }
            if (IsWheel(a_part)) {
                return a_info->m_nWheelUpgradeClass != 0xFF;
            }
            for (const short listed : a_info->m_anUpgrades) {
                if (listed == a_part) {
                    return true;
                }
            }
            return false;
        }

        bool Wears(const CVehicle* a_vehicle, int a_part)
        {
            return std::any_of(std::begin(a_vehicle->m_anUpgrades), std::end(a_vehicle->m_anUpgrades), [&](short a_worn) { return a_worn == a_part; });
        }

        // Whether the part's model is in memory with its geometry: AddVehicleUpgrade makes an atomic from it and crashes on none.
        bool Ready(int a_part)
        {
            auto* info = CModelInfo::GetModelInfo(a_part);
            return info && CStreaming::ms_aInfoForModel[a_part].m_nLoadState == kLoaded && info->m_pRwObject;
        }

        // The part and, for a left or right one (side skirts, bumper halves), the one carmods.dat links to it: AddVehicleUpgrade
        // puts both on and makes an atomic of each.
        bool Load(int a_part)
        {
            // CVehicleModelInfo::ms_linkedUpgrades (0xB4E6D8) is declared by plugin-sdk but not linked: call the game's own (1.0 US).
            const int other = plugin::CallMethodAndReturn<short, 0x4C74D0, void*, short>(reinterpret_cast<void*>(0xB4E6D8), static_cast<short>(a_part));
            CStreaming::RequestModel(a_part, 0x2 | 0x8);  // game required, keep in memory
            if (other >= kFirstPart && other <= kLastPart) {
                CStreaming::RequestModel(other, 0x2 | 0x8);
            }
            CStreaming::LoadAllRequestedModels(false);
            return Ready(a_part) && !(other >= kFirstPart && other <= kLastPart && !Ready(other));
        }

        void PartOn(CVehicle* a_vehicle, CVehicleModelInfo* a_info, int a_part)
        {
            if (!Allowed(a_info, a_part)) {
                Log(std::format("tuning: the part {} has no place on model {}", a_part, a_vehicle->m_nModelIndex));
                return;
            }
            if (Wears(a_vehicle, a_part)) {
                return;
            }
            if (a_part == 1087 && a_vehicle->m_nHandlingFlags.bHydraulicNone) {
                Log(std::format("tuning: model {}'s handling takes no hydraulics", a_vehicle->m_nModelIndex));
                return;
            }
            if (!Load(a_part)) {
                Log(std::format("tuning: the part {} did not load", a_part));
                return;
            }
            a_vehicle->AddVehicleUpgrade(a_part);
            Log(std::format("tuning: part {} {} on model {}", a_part, Wears(a_vehicle, a_part) ? "on" : "did not go on", a_vehicle->m_nModelIndex));
        }

        void PartOff(CVehicle* a_vehicle, int a_part)
        {
            if (!Wears(a_vehicle, a_part)) {
                return;
            }
            a_vehicle->RemoveVehicleUpgrade(a_part);
            Log(std::format("tuning: part {} {} on model {}", a_part, Wears(a_vehicle, a_part) ? "stayed" : "off", a_vehicle->m_nModelIndex));
        }
    }

    void Apply(CPlayerPed* a_ped, std::uint8_t a_kind, const std::uint8_t (&a_arg)[2])
    {
        CVehicle* vehicle = Vehicles::Driven(a_ped);
        auto*     info = vehicle ? InfoOf(vehicle) : nullptr;
        if (!vehicle || !info || info->m_nVehicleType != VEHICLE_AUTOMOBILE || vehicle->m_nStatus == STATUS_WRECKED) {
            Log(std::format("tuning: request {} refused: CJ is not driving a car that can be tuned", a_kind));
            return;
        }
        switch (a_kind) {
        case Protocol::kTuneColour: {
            const auto colour = static_cast<unsigned char>((std::min)(static_cast<int>(a_arg[0]), 125));
            (a_arg[1] == 0 ? vehicle->m_nPrimaryColor : vehicle->m_nSecondaryColor) = colour;
            Log(std::format("tuning: colour {} {}", a_arg[1] == 0 ? "1" : "2", colour));
            break;
        }
        case Protocol::kTunePaintJob:
            if (a_arg[0] == Protocol::kTunePaintJobNone) {
                vehicle->SetRemap(-1);
                vehicle->m_nRemapTxd = -1;  // SetRemap(-1) does nothing while the game has taken no job yet (nothing drawn), and would leave a pending one
            } else if (a_arg[0] < info->GetNumRemaps()) {
                vehicle->SetRemap(a_arg[0]);
            } else {
                Log(std::format("tuning: model {} has no paint job {}", vehicle->m_nModelIndex, a_arg[0]));
                return;
            }
            Log(std::format("tuning: paint job {}", a_arg[0]));
            break;
        case Protocol::kTunePartOn:
        case Protocol::kTunePartOff: {
            const int part = a_arg[0] | (a_arg[1] << 8);
            if (part < kFirstPart || part > kLastPart) {
                Log(std::format("tuning: {} is no upgrade part", part));
                return;
            }
            if (a_kind == Protocol::kTunePartOn) {
                PartOn(vehicle, info, part);
            } else {
                PartOff(vehicle, part);
            }
            break;
        }
        default:
            Log(std::format("tuning: request {} is not one San Andreas knows", a_kind));
            return;
        }
        if (a_kind == Protocol::kTuneColour || a_kind == Protocol::kTunePaintJob) {
            pending = vehicle;  // built once the steps stop
            idle = 0;
            return;
        }
        pending = nullptr;
        Vehicles::Rebuild(vehicle);
    }

    void Queue(const std::uint8_t* a_data, std::uint32_t a_size)
    {
        if (a_size != sizeof(Protocol::VehicleCommand)) {
            Log(std::format("garage: a command of {} bytes (expected {}), ignored", a_size, sizeof(Protocol::VehicleCommand)));
            return;
        }
        Protocol::VehicleCommand command{};
        std::memcpy(&command, a_data, sizeof(command));
        commands.push_back(command);
    }

    namespace
    {
        // Everything a stored vehicle wears, onto one of its model. Parts and paint jobs are a car's only, as in the menu.
        void Dress(CVehicle* a_vehicle, const Protocol::VehicleCommand& a_command)
        {
            auto* info = InfoOf(a_vehicle);
            if (!info) {
                return;
            }
            a_vehicle->m_nPrimaryColor = a_command.colours[0];
            a_vehicle->m_nSecondaryColor = a_command.colours[1];
            a_vehicle->m_nTertiaryColor = a_command.colours[2];
            a_vehicle->m_nQuaternaryColor = a_command.colours[3];
            if (info->m_nVehicleType == VEHICLE_AUTOMOBILE) {
                for (const auto part : a_command.upgrades) {
                    if (part >= kFirstPart && part <= kLastPart) {
                        PartOn(a_vehicle, info, part);
                    }
                }
                if (a_command.paintJob != Protocol::kTunePaintJobNone && a_command.paintJob < info->GetNumRemaps()) {
                    a_vehicle->SetRemap(a_command.paintJob);
                }
            }
            Vehicles::Rebuild(a_vehicle);
            pending = a_vehicle;  // and once more when the paint job's texture is in
            idle = 0;
        }
    }

    void UpdateGarage(CPlayerPed* a_ped, bool a_owned)
    {
        if (!a_owned) {
            commands.clear();
            return;
        }
        while (!commands.empty()) {
            const auto command = commands.front();
            commands.pop_front();
            const bool dress = (command.flags & Protocol::kVehicleDress) != 0;
            CVehicle*  vehicle = dress ? Vehicles::Driven(a_ped) : Vehicles::Spawn(a_ped, command.model, (command.flags & Protocol::kVehicleAirborne) != 0);
            if (!vehicle || vehicle->m_nModelIndex != command.model) {
                Log(std::format("garage: no model {} {}", command.model, dress ? "under CJ to dress" : "made"));
                continue;
            }
            Dress(vehicle, command);
            Log(std::format("garage: model {} {}, colours {}/{}, paint job {}", command.model, dress ? "dressed as the save had it" : "brought out",
                command.colours[0], command.colours[1], command.paintJob));
        }
    }

    void Update()
    {
        if (pending && ++idle >= kSettleFrames) {
            Vehicles::Rebuild(pending);  // a vehicle gone since matches no slot, and nothing is built
            pending = nullptr;
        }
    }

    void Fill(CVehicle* a_vehicle, Protocol::PlayerState& a_pose)
    {
        for (std::uint32_t i = 0; i < Protocol::kUpgradeMax; i++) {
            const short worn = a_vehicle->m_anUpgrades[i];
            a_pose.vehicleUpgrades[i] = worn >= kFirstPart && worn <= kLastPart ? static_cast<std::uint16_t>(worn) : 0;
        }
        auto* info = InfoOf(a_vehicle);
        const int jobs = info ? info->GetNumRemaps() : 0;
        const int job = a_vehicle->GetRemapIndex();
        a_pose.paintJobs = static_cast<std::uint8_t>(std::clamp(jobs, 0, static_cast<int>(Protocol::kPaintJobsCount)) |
                                                     (a_vehicle->m_nHandlingFlags.bHydraulicNone ? 0 : Protocol::kPaintJobsHydraulics));
        a_pose.paintJob = job >= 0 && job < jobs ? static_cast<std::uint8_t>(job) : Protocol::kTunePaintJobNone;
    }
}
