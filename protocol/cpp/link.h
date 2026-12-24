// C++ end of the AhShitRim link, used by both halves (the SKSE plugin builds it 64-bit, the
// San Andreas ASI plugin 32-bit) and by the protocol tests. Windows-only; the implementation lives
// in link.cpp so this header stays free of <Windows.h>.
//
// Threading: Tick() may run on its own thread; GetState() and the slot reads and writes are safe
// from any thread.

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "../ahshitrim_protocol.h"
#include "handshake.h"

namespace AhShitRim
{
    class Link
    {
    public:
        enum class State
        {
            Detached,  // no mapping yet (or mapping failed, or the section isn't ours; retried)
            Waiting,   // mapped, waiting for the creator to finish or the peer to show up
            Up,        // both sides attached, same version, peer heartbeat alive
            Mismatch,  // the other half (or the section) is another version; watched until it restarts with ours
        };

        using LogFn = std::function<void(std::string_view)>;

        Link(Protocol::Side a_side, LogFn a_log, std::wstring a_mappingName = Protocol::kMappingName);
        ~Link();

        Link(const Link&) = delete;
        Link& operator=(const Link&) = delete;

        // Attaches, bumps our heartbeat and checks the peer. Call regularly (10+ times a second).
        void Tick(std::uint64_t a_nowMs);

        State GetState() const { return _state.load(std::memory_order_acquire); }
        bool  IsUp() const { return GetState() == State::Up; }
        // The other half's protocol version while it differs from ours, else 0.
        std::uint32_t MismatchVersion() const { return _otherVersion.load(std::memory_order_acquire); }

        // Latest-value slots. Writes need our side attached (they're dropped otherwise), reads need
        // the link up; a read returns false when the slot was never written or stayed torn.
        void WriteInput(const Protocol::InputState& a_value);
        bool ReadInput(Protocol::InputState& a_out) const;
        void WritePlayer(const Protocol::PlayerState& a_value);
        bool ReadPlayer(Protocol::PlayerState& a_out) const;
        void WriteAudio(const Protocol::AudioState& a_value);  // v7
        bool ReadAudio(Protocol::AudioState& a_out) const;
        void WriteBody(const Protocol::BodyState& a_value);
        bool ReadBody(Protocol::BodyState& a_out) const;
        // Vehicle slot a_index (< kVehicleMax, v6); out-of-range indices are ignored.
        void WriteVehicle(std::uint32_t a_index, const Protocol::BodyState& a_value);
        bool ReadVehicle(std::uint32_t a_index, Protocol::BodyState& a_out) const;
        // Weapon slot a_hand (< kWeaponHandMax, v12): the model in CJ's right (0) or left (1) hand, posed
        // like a body (feet are CJ's, the bones the weapon's parts); out-of-range hands are ignored.
        void WriteWeapon(std::uint32_t a_hand, const Protocol::BodyState& a_value);
        bool ReadWeapon(std::uint32_t a_hand, Protocol::BodyState& a_out) const;
        // The gear slot (v19): the jetpack or the open parachute on CJ, posed like a body (feet are CJ's).
        void WriteGear(const Protocol::BodyState& a_value);
        bool ReadGear(Protocol::BodyState& a_out) const;
        // The proxy slot (v28): Skyrim's actors near CJ's vehicle, for San Andreas to test it against.
        void WriteProxies(const Protocol::ProxyState& a_value);
        bool ReadProxies(Protocol::ProxyState& a_out) const;
        void WriteCrewInput(const Protocol::CrewInput& a_value);  // v39, Skyrim
        bool ReadCrewInput(Protocol::CrewInput& a_out) const;
        void WriteCrew(std::uint32_t a_index, const Protocol::CrewBody& a_value);  // v39, San Andreas: a_index < kCrewMax
        bool ReadCrew(std::uint32_t a_index, Protocol::CrewBody& a_out) const;
        void WriteRiderPose(const Protocol::RiderPose& a_value);  // v41, San Andreas: its passengers' pose
        bool ReadRiderPose(Protocol::RiderPose& a_out) const;

        // The rings: Send puts a message in the ring to the other side, and returns false when the
        // link is down, the ring is full or the message can never fit. Receive drains the ring to
        // our side, calling a_handler(type, payload, size) per message, and returns the message count.
        bool        Send(Protocol::MessageType a_type, const void* a_payload, std::uint32_t a_size);
        std::size_t Receive(const std::function<void(Protocol::MessageType, const std::uint8_t*, std::uint32_t)>& a_handler);

    private:
        void TryMap(std::uint64_t a_nowMs);
        void Release(std::uint64_t a_nowMs);
        void Detach();
        void Mismatched(std::uint32_t a_otherVersion, std::uint64_t a_nowMs);
        std::uint8_t* Base() const { return _base.load(std::memory_order_acquire); }

        const Protocol::Side _side;
        const LogFn          _log;
        const std::wstring   _name;

        void*                      _mapping = nullptr;
        std::atomic<std::uint8_t*> _base{ nullptr };
        std::atomic<State>         _state{ State::Detached };
        std::atomic<bool>          _attached{ false };  // our PeerInfo is published and the section is ours to use
        std::atomic<std::uint32_t> _otherVersion{ 0 };
        bool                       _mapFailLogged = false;
        bool                       _foreignLogged = false;
        bool                       _joined = false;  // the section was there before us
        std::uint64_t              _mappedMs = 0;
        std::uint64_t              _retryAtMs = 0;  // when a section we let go of is opened again
        Handshake::Notice          _notice{ Handshake::kLogRepeatMs };
        bool                       _peerSeeded = false;  // first heartbeat read only seeds, so a dead peer never looks alive
        bool                       _peerSeen = false;
        std::uint64_t              _peerHeartbeat = 0;
        std::uint64_t              _peerSeenMs = 0;
        std::vector<std::uint8_t>  _receiveBuffer;
    };
}
