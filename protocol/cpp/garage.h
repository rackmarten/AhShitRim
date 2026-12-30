// CJ's garage (v45, the \ menu's Garage), the game-free half: ten places that remember a vehicle with everything done to it
// (its colours, paint job and upgrade parts), so a car CJ spent time on is never lost. Storing one takes a picture of the
// vehicle he drives; bringing one out makes a new one from it, and its place keeps it. The places are the save's own, in a
// co-save record. Header-only and free of game types; skse/src/player/GarageSync.cpp keeps them, sa/src/tuning.cpp dresses
// the vehicle San Andreas makes.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

#include "../ahshitrim_protocol.h"
#include "vehicle_kinds.h"

namespace AhShitRim::Garage
{
    inline constexpr std::size_t   kPlaces = 10;
    inline constexpr std::uint32_t kRecordType = 0x41475341;  // "ASGA"
    inline constexpr std::uint32_t kVersion = 1;

    // A vehicle as the garage keeps it; model 0 is an empty place.
    struct Car
    {
        std::uint16_t model = 0;
        std::uint8_t  colours[4] = {};
        std::uint8_t  paintJob = Protocol::kTunePaintJobNone;
        std::uint16_t upgrades[Protocol::kUpgradeMax] = {};

        bool operator==(const Car&) const = default;
    };

    // The vehicle CJ drives, from San Andreas's pose; an empty Car on foot.
    inline Car CarOf(const Protocol::PlayerState& a_pose)
    {
        Car car;
        if ((a_pose.flags & Protocol::kPlayerInVehicle) == 0 || !a_pose.vehicleModel) {
            return car;
        }
        car.model = a_pose.vehicleModel;
        std::copy(std::begin(a_pose.vehicleColours), std::end(a_pose.vehicleColours), car.colours);
        car.paintJob = a_pose.paintJob;
        std::copy(std::begin(a_pose.vehicleUpgrades), std::end(a_pose.vehicleUpgrades), car.upgrades);
        return car;
    }

    inline std::size_t PartCount(const Car& a_car)
    {
        return static_cast<std::size_t>(std::count_if(std::begin(a_car.upgrades), std::end(a_car.upgrades), [](std::uint16_t a_part) { return a_part != 0; }));
    }

    // Whether there is more to it than its colours (the save's car gets those with the handover).
    inline bool Tuned(const Car& a_car) { return a_car.paintJob != Protocol::kTunePaintJobNone || PartCount(a_car) > 0; }

    // The message that has San Andreas make a_car (kVehicleAirborne: a plane comes flying), or with kVehicleDress put its
    // colours, paint job and parts on the vehicle CJ drives.
    inline Protocol::VehicleCommand CommandFor(const Car& a_car, std::uint8_t a_flags)
    {
        Protocol::VehicleCommand command{};
        command.model = a_car.model;
        command.flags = a_flags;
        command.paintJob = a_car.paintJob;
        std::copy(std::begin(a_car.colours), std::end(a_car.colours), command.colours);
        std::copy(std::begin(a_car.upgrades), std::end(a_car.upgrades), command.upgrades);
        return command;
    }

    // ---- The co-save's bytes ----

    inline constexpr std::size_t kCarBytes = 2 + 4 + 1 + Protocol::kUpgradeMax * 2;

    inline void Put(std::vector<std::uint8_t>& a_out, const Car& a_car)
    {
        const auto put16 = [&](std::uint16_t a_value) {
            a_out.push_back(static_cast<std::uint8_t>(a_value & 0xFF));
            a_out.push_back(static_cast<std::uint8_t>(a_value >> 8));
        };
        put16(a_car.model);
        a_out.insert(a_out.end(), std::begin(a_car.colours), std::end(a_car.colours));
        a_out.push_back(a_car.paintJob);
        for (const auto part : a_car.upgrades) {
            put16(part);
        }
    }

    // kCarBytes from a_at. A part that isn't one is left out.
    inline Car Get(const std::uint8_t* a_at)
    {
        const auto get16 = [](const std::uint8_t* a_from) { return static_cast<std::uint16_t>(a_from[0] | (a_from[1] << 8)); };
        Car        car;
        car.model = get16(a_at);
        std::copy(a_at + 2, a_at + 6, car.colours);
        car.paintJob = a_at[6];
        for (std::size_t i = 0; i < Protocol::kUpgradeMax; i++) {
            const auto part = get16(a_at + 7 + i * 2);
            car.upgrades[i] = part >= Protocol::kUpgradeFirst && part <= Protocol::kUpgradeLast ? part : std::uint16_t{ 0 };
        }
        return car;
    }

    // A vehicle San Andreas can make again (not the jetpack or the parachute).
    constexpr bool Keeps(std::uint16_t a_model) { return a_model != 0 && !VehicleKinds::IsGear(a_model) && VehicleKinds::Spawnable(a_model); }

    class Places
    {
    public:
        // The car in place a_place (0 based); an empty Car for an empty place or one that isn't there.
        const Car& At(std::size_t a_place) const
        {
            static constexpr Car kEmpty{};
            return a_place < kPlaces ? _cars[a_place] : kEmpty;
        }
        bool Taken(std::size_t a_place) const { return At(a_place).model != 0; }

        std::size_t Count() const
        {
            return static_cast<std::size_t>(std::count_if(_cars.begin(), _cars.end(), [](const Car& a_car) { return a_car.model != 0; }));
        }

        // Puts a_car in the place, over what was there. False for no car, no such place, or a vehicle that can't be made again.
        bool Store(std::size_t a_place, const Car& a_car)
        {
            if (a_place >= kPlaces || !Keeps(a_car.model)) {
                return false;
            }
            _cars[a_place] = a_car;
            return true;
        }

        void Clear(std::size_t a_place)
        {
            if (a_place < kPlaces) {
                _cars[a_place] = Car{};
            }
        }
        void ClearAll() { _cars.fill(Car{}); }

        // Version 1: a u8 count, then for each taken place its u8 number and the car.
        std::vector<std::uint8_t> Write() const
        {
            std::vector<std::uint8_t> out;
            out.push_back(static_cast<std::uint8_t>(Count()));
            for (std::size_t i = 0; i < kPlaces; i++) {
                if (_cars[i].model) {
                    out.push_back(static_cast<std::uint8_t>(i));
                    Put(out, _cars[i]);
                }
            }
            return out;
        }

        // False for a record of a later version, a short or a broken one; the garage is empty then. A vehicle San Andreas
        // can't make is left out.
        bool Read(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size)
        {
            ClearAll();
            if (a_version == 0 || a_version > kVersion || !a_data || a_size < 1) {
                return false;
            }
            const std::size_t count = a_data[0];
            if (count > kPlaces || a_size < 1 + count * (1 + kCarBytes)) {
                return false;
            }
            std::array<Car, kPlaces> cars{};
            for (std::size_t i = 0; i < count; i++) {
                const auto* at = a_data + 1 + i * (1 + kCarBytes);
                if (at[0] >= kPlaces) {
                    return false;
                }
                if (const auto car = Get(at + 1); Keeps(car.model)) {
                    cars[at[0]] = car;
                }
            }
            _cars = cars;
            return true;
        }

    private:
        std::array<Car, kPlaces> _cars{};
    };
}
