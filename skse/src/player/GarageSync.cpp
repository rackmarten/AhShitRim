#include "player/GarageSync.h"

#include "debug_menu.h"
#include "link/LinkService.h"

namespace AhShitRim::Garage
{
    namespace
    {
        constexpr float kDressWithin = 60.0f;  // seconds a loaded car's tuning waits for CJ to sit in it

        struct State
        {
            Places places;
            Car    dress;  // model 0: nothing waits
            float  dressFor = 0.0f;
        } state;

        bool Send(const Car& a_car, std::uint8_t a_flags)
        {
            const auto command = CommandFor(a_car, a_flags);
            return LinkService::Get().Send(Protocol::MessageType::VehicleCommand, &command, sizeof(command));
        }
    }

    const Places& All() { return state.places; }

    std::string Store(std::size_t a_place, const Car& a_car)
    {
        if (!state.places.Store(a_place, a_car)) {
            return "This vehicle can't be stored.";
        }
        SKSE::log::info("garage: model {} stored in place {} ({} parts, paint job {}, colours {}/{})", a_car.model, a_place + 1, PartCount(a_car), a_car.paintJob,
            a_car.colours[0], a_car.colours[1]);
        return std::format("Stored in place {} of your garage.", a_place + 1);
    }

    std::string Fetch(std::size_t a_place)
    {
        const auto& car = state.places.At(a_place);
        if (!car.model) {
            return "This place is empty.";
        }
        const bool plane = DebugMenu::CategoryOf(VehicleKinds::KindOf(car.model)) == DebugMenu::Category::Planes;
        if (!Send(car, plane ? Protocol::kVehicleAirborne : std::uint8_t{ 0 })) {
            return "San Andreas isn't listening. Try again.";
        }
        SKSE::log::info("garage: model {} asked out of place {}", car.model, a_place + 1);
        return {};
    }

    void Discard(std::size_t a_place)
    {
        SKSE::log::info("garage: place {} emptied (model {})", a_place + 1, state.places.At(a_place).model);
        state.places.Clear(a_place);
    }

    void DressWhenDriven(const Car& a_car)
    {
        state.dress = Tuned(a_car) ? a_car : Car{};
        state.dressFor = kDressWithin;
    }

    void Update(const Protocol::PlayerState* a_pose, float a_delta)
    {
        if (!state.dress.model) {
            return;
        }
        if (a_pose && (a_pose->flags & Protocol::kPlayerInVehicle) != 0 && a_pose->vehicleModel == state.dress.model) {
            if (Send(state.dress, Protocol::kVehicleDress)) {
                SKSE::log::info("garage: the save's car (model {}) gets its {} parts and paint job back", state.dress.model, PartCount(state.dress));
                state.dress = Car{};
            }
        } else if ((state.dressFor -= a_delta) <= 0.0f) {
            state.dress = Car{};  // it never came back: nothing of it goes onto a later one
        }
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        if (state.places.Count() == 0) {
            return;  // a save without the record loads as an empty garage (Revert)
        }
        const auto bytes = state.places.Write();
        if (!a_intfc->WriteRecord(kRecordType, kVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
            SKSE::log::error("garage: the co-save record could not be written");
            return;
        }
        SKSE::log::info("garage: saved {} vehicles", state.places.Count());
    }

    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size)
    {
        if (!state.places.Read(a_version, a_data, a_size)) {
            SKSE::log::warn("garage: the co-save record (version {}, {} bytes) doesn't read, the garage is empty", a_version, a_size);
            return;
        }
        SKSE::log::info("garage: loaded {} vehicles", state.places.Count());
    }

    void Revert()
    {
        state.places.ClearAll();
        state.dress = Car{};
    }
}
