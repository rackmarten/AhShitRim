#pragma once

class CPlayerPed;

// The passengers' pose (protocol v41, the rules in protocol/cpp/seat_pose.h). While CJ is in a vehicle with passenger
// seats, a hidden ped of San Andreas's own plays the in-car animation its passengers sit in there (a bike's pillion sit,
// a car's or a low car's seat), and its joints go to Skyrim relative to its own matrix every frame (RiderPose). San
// Andreas keeps a seated passenger's matrix on its seat, turned as the vehicle (CPed::SetPedPositionInCar), so a pose
// relative to the ped's own matrix is the seat's, wherever the ped stands: Skyrim turns its followers in CJ's vehicle
// to it. The ped has no collision, no gravity and no decisions, as the crew's puppets. Game thread only.
namespace AhShitRim::SeatPuppet
{
    // Once a frame after the vehicles are posed. Everything goes while a_owned is false.
    void Update(CPlayerPed* a_cj, unsigned a_handover, unsigned a_frame, bool a_owned);

    // Whether a_entity is the puppet (CjBody's UpdateAnim hook animates it fully, as the crew's).
    bool IsPuppet(const void* a_entity);

    // Right before that hook updates it by a_step seconds: its sit put on again if nothing would outlive the update.
    void KeepAnimated(void* a_ped, float a_step);

    void Clear();
}
