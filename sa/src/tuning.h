#pragma once

#include <cstdint>

#include "../ahshitrim_protocol.h"

class CPlayerPed;
class CVehicle;

// Tuning for CJ's vehicle (protocol v41, the \ menu): the colours, the paint job and the upgrade parts San Andreas's
// TransFender, Loco Low Co and Pay 'n' Spray give, each by its own call (CVehicle::AddVehicleUpgrade,
// RemoveVehicleUpgrade, SetRemap and the colour fields). The vehicle's model is built and sent again after each, as
// PAINT does. The tuning stays on the vehicle, which keeps it wherever it is left. Game thread only.
namespace AhShitRim::Tuning
{
    // A request from Skyrim (InputState.tuneKind and tuneArg) for the vehicle CJ drives; refused (logged) on foot, in
    // anything but a car, in a wreck, or for a part the model has no place for.
    void Apply(CPlayerPed* a_ped, std::uint8_t a_kind, const std::uint8_t (&a_arg)[2]);

    // A VehicleCommand message from Skyrim (v45), kept until UpdateGarage runs.
    void Queue(const std::uint8_t* a_data, std::uint32_t a_size);

    // Once a frame while San Andreas has the player: makes the vehicles asked for out of CJ's garage in front of him (as
    // Vehicles::Spawn) with their colours, paint job and parts on, or dresses the one he drives (kVehicleDress: the car the save
    // brought back). a_owned false drops what waits.
    void UpdateGarage(CPlayerPed* a_ped, bool a_owned);

    // Once a frame: a colour or paint job stepped through (a key held on a colour row) builds the vehicle's model again once
    // the steps stop for a third of a second, not on every step; a part does at once.
    void Update();

    // The vehicle's tuning into the pose (PlayerState.vehicleUpgrades, paintJob, paintJobs), for Skyrim's menu.
    void Fill(CVehicle* a_vehicle, Protocol::PlayerState& a_pose);
}
