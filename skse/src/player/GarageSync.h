#pragma once

#include <cstdint>
#include <string>

#include "garage.h"

namespace SKSE
{
    class SerializationInterface;
}

// CJ's garage, Skyrim's half (the rules and the co-save record are in protocol/cpp/garage.h): the ten places the \ menu's
// Garage shows, kept in the save as a record of their own ("ASGA"). A vehicle comes out as a VehicleCommand message San Andreas
// makes it from. The same message puts the tuning back on the car a save was made in. Main thread only.
namespace AhShitRim::Garage
{
    const Places& All();

    // The menu's actions. Each returns the help box's line, "" for none.
    std::string Store(std::size_t a_place, const Car& a_car);
    std::string Fetch(std::size_t a_place);  // CJ is on foot (the caller has checked)
    void        Discard(std::size_t a_place);

    // The car the loaded save was made in, back with the next handover: its tuning goes on once CJ sits in it.
    void DressWhenDriven(const Car& a_car);
    // Every frame San Andreas has the player, with its pose (null: none this frame).
    void Update(const Protocol::PlayerState* a_pose, float a_delta);

    // The co-save (SaveState).
    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size);
    void Revert();
}
