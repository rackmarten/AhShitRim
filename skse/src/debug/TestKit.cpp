// Built only with AHSHITRIM_TEST_KIT (dev builds); TestKitOff.cpp stands in otherwise.
#include "debug/TestKit.h"

#include "Ini.h"
#include "aim.h"
#include "ini_text.h"
#include "body/ModelView.h"
#include "body/MuzzleFlash.h"
#include "debug/HitTest.h"
#include "debug/LoadTest.h"
#include "debug/StreamTest.h"
#include "hud/Overlay.h"
#include "hud/RadarScene.h"
#include "hud/SaHud.h"
#include "hud/SkyrimMessages.h"
#include "hud/WorldMap.h"
#include "input.h"
#include "cheats.h"
#include "link/LinkService.h"
#include "player/Activation.h"
#include "player/Arms.h"
#include "player/Ground.h"
#include "player/DebugMenu.h"
#include "player/GarageSync.h"
#include "player/WardrobeSync.h"
#include "characters.h"
#include "player/Headlights.h"
#include "player/LockOn.h"
#include "player/Missions.h"
#include "player/ObjectHits.h"
#include "player/PlayerSync.h"
#include "ride.h"
#include "player/Riders.h"
#include "player/Shots.h"
#include "player/StealthKills.h"
#include "player/Respawns.h"
#include "player/Turf.h"
#include "passengers.h"
#include "pose.h"
#include "player/Riders.h"
#include "player/Projectiles.h"
#include "player/Vitals.h"
#include "vehicle_hits.h"
#include "vehicle_kinds.h"
#include "wanted.h"
#include "wasted.h"
#include "weapons.h"

// The Grove Street crew's command builds once the crew is in (player/Homies.h, protocol v39); before, asr.crew isn't
// there and scenarios/crew-follow.json fails at its first asr.crew step.
#if __has_include("player/Homies.h")
#    include "player/Homies.h"
#    define AHSHITRIM_TEST_CREW 1
#endif

#include <skse_test_kit/Kit.h>

#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <regex>
#include <vector>

namespace AhShitRim::TestKit
{
    namespace
    {
        using SkseTestKit::Call;
        using SkseTestKit::Error;
        using SkseTestKit::Json;
        using SkseTestKit::JsonArray;
        using SkseTestKit::JsonObject;
        using SkseTestKit::Step;

        bool g_cj = false;
        int  g_wait = 0;  // frames until the next try at the handover
        std::optional<std::uint32_t> g_spawned;  // the slot asr.spawn found last, for the asr.vehicle target

        // San Andreas's log (scripts/AhShitRim.log beside its exe): the link's header names its process and the exe's
        // folder is where the .asi writes it. Empty while San Andreas isn't attached or can't be asked.
        std::filesystem::path SaLogPath()
        {
            const HANDLE mapping = ::OpenFileMappingW(FILE_MAP_READ, FALSE, Protocol::kMappingName);
            if (!mapping) {
                return {};
            }
            std::uint32_t pid = 0;
            if (const void* view = ::MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(Protocol::LinkHeader))) {
                pid = static_cast<const Protocol::LinkHeader*>(view)->peers[static_cast<std::uint32_t>(Protocol::Side::SanAndreas)].pid;
                ::UnmapViewOfFile(view);
            }
            ::CloseHandle(mapping);
            const HANDLE process = pid ? ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
            if (!process) {
                return {};
            }
            wchar_t buffer[MAX_PATH * 2] = {};
            DWORD   size = static_cast<DWORD>(std::size(buffer));
            const bool ok = ::QueryFullProcessImageNameW(process, 0, buffer, &size) != 0;
            ::CloseHandle(process);
            return ok ? std::filesystem::path(buffer).parent_path() / "scripts" / "AhShitRim.log" : std::filesystem::path{};
        }

        // A console command, on a_ref as if it were selected when given.
        void RunConsole(const std::string& a_command, RE::TESObjectREFR* a_ref = nullptr)
        {
            auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
            auto* script = factory ? factory->Create() : nullptr;
            if (!script) {
                throw Error("no console script to run it with");
            }
            script->SetCommand(a_command);
            script->CompileAndRun(a_ref);
            delete script;
            SKSE::log::info("test kit: asr ran '{}'{}", a_command, a_ref ? " on " + SkseTestKit::FormId(a_ref->GetFormID()) : "");
        }

        void Arrived(const SkseTestKit::Settings& a_settings)
        {
            const auto cj = a_settings.values.find("CJ");
            g_cj = cj != a_settings.values.end() && cj->second == "1";
        }

        // [Test] CJ=1: San Andreas takes the player as F10 hands it over, once the link is up (San Andreas may still be
        // starting), tried again every 2 s until it has it.
        bool CjReady()
        {
            if (!g_cj || PlayerSync::DebugOwned()) {
                return true;
            }
            if (g_wait > 0) {
                --g_wait;
                return false;
            }
            g_wait = 120;
            if (LinkService::Get().IsUp()) {
                SKSE::log::info("test kit: handing the player to San Andreas ([Test] CJ=1)");
                PlayerSync::DebugToggle();
            }
            return PlayerSync::DebugOwned();
        }

        Json Point(const float (&a_point)[3])
        {
            return JsonObject{ { "x", a_point[0] }, { "y", a_point[1] }, { "z", a_point[2] } };
        }

        // What each vehicle slot holds: its streamed model (BodyState.model, not San Andreas's model id), 0 when empty.
        using Slots = std::array<std::uint32_t, Protocol::kVehicleMax>;

        Slots ReadSlots()
        {
            Slots slots{};
            for (std::uint32_t i = 0; i < Protocol::kVehicleMax; i++) {
                Protocol::BodyState vehicle{};
                if (LinkService::Get().ReadVehicle(i, vehicle) && (vehicle.flags & Protocol::kBodyValid)) {
                    slots[i] = vehicle.model;
                }
            }
            return slots;
        }

        void RequireCj()
        {
            if (!PlayerSync::DebugOwned()) {
                throw Error("San Andreas doesn't have the player: asr.cj first");
            }
        }

        const char* CueName(std::uint8_t a_cue)
        {
            switch (a_cue) {
            case Protocol::kCueMissionPassed: return "mission passed tune";
            case Protocol::kCueIntroLine: return "intro line";
            default: return "";
            }
        }

        Json Percent(int a_part, int a_whole) { return a_whole ? std::round(a_part * 1000.0 / a_whole) / 10.0 : 0.0; }

        Json DescribeSecond(const StreamTest::Second& a_s)
        {
            return JsonObject{ { "at", a_s.at }, { "frames", a_s.frames }, { "fps", a_s.window > 0.0f ? a_s.frames / a_s.window : 0.0f },
                { "worstMs", a_s.worst * 1000.0f }, { "over50", a_s.over50 }, { "over100", a_s.over100 },
                { "underAttached", Percent(a_s.underAttached, a_s.samples) }, { "underLand", Percent(a_s.underLand, a_s.samples) },
                { "ahead1Attached", Percent(a_s.ahead1Attached, a_s.samples) }, { "ahead1Land", Percent(a_s.ahead1Land, a_s.samples) },
                { "ahead2Attached", Percent(a_s.ahead2Attached, a_s.samples) }, { "ahead2Land", Percent(a_s.ahead2Land, a_s.samples) } };
        }

        // ---- The feature checks (scenarios/vehicle-lights.json, muzzle-flash.json, crew-follow.json) ----

        // The vehicle slot CJ drives in this handover, if any.
        std::optional<std::uint32_t> DrivenSlot()
        {
            for (std::uint32_t i = 0; i < Protocol::kVehicleMax; i++) {
                Protocol::BodyState vehicle{};
                if (LinkService::Get().ReadVehicle(i, vehicle) && (vehicle.flags & Protocol::kBodyValid) && (vehicle.flags & Protocol::kBodyDriven) &&
                    vehicle.handover == PlayerSync::DebugHandover()) {
                    return i;
                }
            }
            return std::nullopt;
        }

        Json Point(const RE::NiPoint3& a_p) { return JsonObject{ { "x", a_p.x }, { "y", a_p.y }, { "z", a_p.z } }; }
        Json Point(const Body::Vec3& a_p) { return JsonObject{ { "x", a_p.x }, { "y", a_p.y }, { "z", a_p.z } }; }
        double Round(double a_v, double a_step = 0.01) { return std::round(a_v / a_step) * a_step; }

        // Whether this build's vehicle slots carry their lamps (BodyState.lights, protocol v36): asr.lamps and the lamp
        // details of asr.vehicle work once they do. A variable template, so the check compiles either way.
        template <class T>
        constexpr bool kHasLamps = requires(T& a_pose) {
            a_pose.lights.lit;
            a_pose.lights.state;
            a_pose.lights.front[0];
            a_pose.lights.rear[0];
        };

        // What each vehicle slot drew in the last frame, seen through PlayerSync's vehicle hook.
        struct Seen
        {
            bool               on = false;
            VehicleHits::Frame frame;
            std::uint32_t      flags = 0;
            float              health = 0.0f;       // San Andreas's vehicle health (1000 new)
            float              boxBottom = 0.0f;    // the collision box's bottom, in the vehicle's frame, Skyrim units
            std::uint32_t      model = 0;      // its ModelView model
            bool               lamps = false;  // the slot carries lamps (kHasLamps)
            std::uint8_t       lit = 0;        // the lamps burning as San Andreas sent them (asr.lamps off draws none of them)
            std::uint8_t       lampState = 0;
            Body::Vec3         front{}, rear{};  // the headlight and tail light dummies, in the vehicle's frame
        };
        std::array<Seen, Protocol::kVehicleMax> g_seen;
        bool                                    g_lampsOff = false;  // asr.lamps off: drawn and lit as if every lamp were out
        // asr.keyhold's key while its hold runs: marked held for PlayerSync (DebugKey), whose stuck key check would let go of
        // it every frame (the keyboard itself doesn't hold it). A hold cut short is let go by the next asr.keyhold, asr.key
        // or asr.cj.
        std::optional<std::uint32_t> g_keyHeld;

        void LetGoOfHeldKey()
        {
            if (g_keyHeld) {
                PlayerSync::DebugKey(*g_keyHeld, false);
                g_keyHeld.reset();
            }
        }
        std::optional<bool>                     g_braking;            // asr.lamps brake / nobrake: drawn and lit as if braking, or not

        template <class T>
        void SeeVehicle(std::uint32_t a_slot, T& a_pose, const RE::NiPoint3& a_feet)
        {
            if (a_slot >= g_seen.size()) {
                return;
            }
            auto& seen = g_seen[a_slot];
            seen.on = true;
            seen.frame = VehicleHits::FrameOf(a_pose.vehicleFrame, { a_feet.x, a_feet.y, a_feet.z });
            seen.flags = a_pose.flags;
            seen.health = a_pose.health;
            seen.boxBottom = a_pose.boxMin[2];
            seen.model = a_pose.model;
            if constexpr (kHasLamps<T>) {
                seen.lamps = true;
                seen.lit = a_pose.lights.lit;
                seen.lampState = a_pose.lights.state;
                seen.front = { static_cast<float>(a_pose.lights.front[0]), static_cast<float>(a_pose.lights.front[1]), static_cast<float>(a_pose.lights.front[2]) };
                seen.rear = { static_cast<float>(a_pose.lights.rear[0]), static_cast<float>(a_pose.lights.rear[1]), static_cast<float>(a_pose.lights.rear[2]) };
                if (g_lampsOff) {
                    a_pose.lights.lit = 0;
                }
                if (g_braking) {
                    a_pose.lights.state = static_cast<std::uint8_t>(*g_braking ? (a_pose.lights.state | Protocol::kLightBraking) : (a_pose.lights.state & ~Protocol::kLightBraking));
                    // The tail lamps burn for the brake by day too (VehicleLights::Lit). Both bits: a bike's one tail light
                    // sits on its middle line, where the mirrored one falls too.
                    const bool rear = a_pose.lights.rear[0] != 0 || a_pose.lights.rear[1] != 0 || a_pose.lights.rear[2] != 0;
                    if (*g_braking && rear && !g_lampsOff && (a_pose.flags & Protocol::kBodyWrecked) == 0) {
                        a_pose.lights.lit |= static_cast<std::uint8_t>(Protocol::kLightRearRight | Protocol::kLightRearLeft);
                    }
                }
            }
        }

        // Skyrim's ground under a point: what a ray down through the line-of-sight layer hits first, from a_above units above
        // it to a_below below: the land and the statics on it (the cobbles of a village), not what grows or stands on it
        // (trees, bushes, clutter, people), which the ray goes on through.
        std::optional<float> GroundUnder(const RE::NiPoint3& a_at, float a_above = 20.0f, float a_below = 600.0f) { return Ground::Under(a_at, a_above, a_below); }

        RE::NiNode* WorldScene()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* root = player ? player->Get3D() : nullptr;
            return root ? root->parent : nullptr;
        }

        // How well a lamp light at a_world fits a vehicle drawn with a_frame: player/Headlights.cpp puts each on the
        // vehicle's middle line (x 0), ahead of the headlights or behind the tail lights at about their height. Lower fits
        // better.
        double LampFit(const VehicleHits::Frame& a_frame, const RE::NiPoint3& a_world)
        {
            const auto local = VehicleHits::ToLocal(a_frame, { a_world.x, a_world.y, a_world.z });
            return std::abs(local.x) + std::abs(local.z) + (std::max)(0.0, std::abs(static_cast<double>(local.y)) - 1200.0);
        }

        // Vehicle slot a_slot's scene lights: AhShitRim's headlight and tail light point lights (named so by
        // player/Headlights.cpp), which hang in the world's scene graph, not under the vehicle's node. A slot has one of
        // each; the lights of other slots stay where they were last put (out, once their vehicle goes), so of each name
        // the one that fits this vehicle best, and only one no other drawn vehicle fits better.
        std::vector<RE::NiPointLight*> LampLightsOf(std::uint32_t a_slot)
        {
            std::vector<RE::NiPointLight*> out;
            auto*                          scene = WorldScene();
            if (!scene || !g_seen[a_slot].on) {
                return out;
            }
            for (const std::string_view wanted : { std::string_view("AhShitRimHeadlight"), std::string_view("AhShitRimTailLight") }) {
                RE::NiPointLight* best = nullptr;
                double            bestFit = 400.0;
                for (auto& child : scene->GetChildren()) {
                    auto* light = child ? netimmerse_cast<RE::NiPointLight*>(child.get()) : nullptr;
                    if (!light || std::string_view(light->name.c_str()) != wanted) {
                        continue;
                    }
                    const double fit = LampFit(g_seen[a_slot].frame, light->world.translate);
                    if (fit >= bestFit) {
                        continue;
                    }
                    bool theirs = false;
                    for (std::uint32_t other = 0; !theirs && other < Protocol::kVehicleMax; other++) {
                        RE::NiPoint3 position;
                        float        heading = 0.0f;
                        theirs = other != a_slot && g_seen[other].on && PlayerSync::DebugVehicle(other, position, heading) &&
                                 LampFit(g_seen[other].frame, light->world.translate) < fit;
                    }
                    if (!theirs) {
                        best = light;
                        bestFit = fit;
                    }
                }
                if (best) {
                    out.push_back(best);
                }
            }
            return out;
        }

        // A whole number from a target's argument text ("" or anything else after the number refuses).
        std::optional<std::uint32_t> WholeNumber(std::string_view a_text)
        {
            std::uint32_t n = 0;
            const auto [end, error] = std::from_chars(a_text.data(), a_text.data() + a_text.size(), n);
            if (a_text.empty() || error != std::errc{} || end != a_text.data() + a_text.size()) {
                return std::nullopt;
            }
            return n;
        }

        // A hand from a target's argument: "" or 0 the right, 1 the left.
        std::uint32_t HandOfTarget(std::string_view a_text)
        {
            if (a_text.empty()) {
                return 0;
            }
            const auto hand = WholeNumber(a_text);
            if (!hand || *hand > 1) {
                throw Error("the hand is 0 (right) or 1 (left)");
            }
            return *hand;
        }

        std::array<RE::FormID, 8> g_homies{};  // asr.homie:<n>'s follower, pinned the first time it's found (asr.crew lets go)

#ifdef AHSHITRIM_TEST_CREW
        // The leans of CJ's vehicle, CJ and the homie riding with him (asr.lean, asr.ride), degrees across the vehicle
        // (positive right), and where the homie's pelvis sits on his seat. The bones San Andreas sends are skinning
        // transforms (its bind pose to the world), not joints, so a bone's turn is read from its rotation (how far it has
        // turned from the bind pose, which stands upright), and its translation is where the model's origin, near the
        // pelvis, goes with it. The vehicle by its seat's frame (a bike's lean matrix, as it's drawn, not its own barely
        // rolling one); CJ's and the homie's upper bodies by the upper torso bone's up; the homie's pelvis by its bone's
        // up, against the seat's (pelvisDiff); and in the world as Skyrim draws them (the homie at his actor, the seat
        // on CJ's vehicle where Riders held him), his pelvis bone's place in the seat's own frame, metres (seatOff: right,
        // forward, up), which stays put while he sits on it however the bike leans.
        struct Lean
        {
            float        vehicle = 0.0f, cj = 0.0f, homie = 0.0f, pelvis = 0.0f, pelvisDiff = 0.0f;
            RE::NiPoint3 seatOff;
            RE::FormID   ref = 0;
            bool         follower = false;  // a Skyrim follower (no homie's upper body to set against CJ's: homie stays 0)
            bool         posed = false;     // v43: a follower in San Andreas's passenger pose; then how far from its joints, metres
            float        pelvisErr = 0.0f, handErr = 0.0f, footErr = 0.0f;  // the hips, the furthest hand, the furthest foot
            float        torsoErr = 0.0f;  // degrees: its spine or shoulders off the pose's
        };

        constexpr std::uint32_t kPelvisBone = 2, kTorsoBone = 4;  // San Andreas's BONE_PELVIS, BONE_UPPERTORSO

        RE::NiPoint3 Turned(const float* a_q, const RE::NiPoint3& a_v)  // a_v turned by quaternion x, y, z, w
        {
            const float x = a_q[0], y = a_q[1], z = a_q[2], w = a_q[3];
            const float tx = 2.0f * (y * a_v.z - z * a_v.y), ty = 2.0f * (z * a_v.x - x * a_v.z), tz = 2.0f * (x * a_v.y - y * a_v.x);
            return RE::NiPoint3(a_v.x + w * tx + (y * tz - z * ty), a_v.y + w * ty + (z * tx - x * tz), a_v.z + w * tz + (x * ty - y * tx));
        }

        std::optional<Lean> LeanNow()
        {
            std::optional<Protocol::BodyState> vehicle;
            for (std::uint32_t i = 0; i < Protocol::kVehicleMax && !vehicle; i++) {
                Protocol::BodyState v{};
                if (LinkService::Get().ReadVehicle(i, v) && (v.flags & Protocol::kBodyValid) && (v.flags & Protocol::kBodyDriven) &&
                    v.handover == PlayerSync::DebugHandover()) {
                    vehicle = v;
                }
            }
            // As drawn this frame: the vehicle's seat as Riders held him on it, a homie's body as Homies drew it at his
            // actor (both sampled a moment back, as everything San Andreas sends is; the raw newest ones are a frame apart,
            // 25 cm at speed), a Skyrim follower's skeleton as it will render, and CJ's newest.
            const auto          riding = Riders::Riding();
            Protocol::BodyBone  seat{};
            RE::NiPoint3        vehicleFeet;
            Protocol::BodyState cj{};
            if (!vehicle || riding.empty() || !Riders::DebugSeatOf(riding.front(), seat, vehicleFeet) || !LinkService::Get().ReadBody(cj) ||
                !(cj.flags & Protocol::kBodyValid)) {
                return std::nullopt;
            }
            const auto bone = [](const Protocol::BodyState& a_body, std::uint32_t a_id) -> const Protocol::BodyBone* {
                const int i = ModelView::DebugBoneIndex(a_body.model, a_id);
                return i >= 0 && static_cast<std::uint32_t>(i) < (std::min)(a_body.boneCount, Protocol::kBodyBoneMax) ? &a_body.bones[i] : nullptr;
            };
            const auto* cjPelvis = bone(cj, kPelvisBone);
            const auto* cjTorso = bone(cj, kTorsoBone);
            if (!cjPelvis || !cjTorso) {
                return std::nullopt;
            }
            const auto   right = Turned(seat.rotation, { 1.0f, 0.0f, 0.0f });  // X right, Y forward, Z up
            const auto   forward = Turned(seat.rotation, { 0.0f, 1.0f, 0.0f });
            const auto   up = Turned(seat.rotation, { 0.0f, 0.0f, 1.0f });
            RE::NiPoint3 across(right.x, right.y, 0.0f);
            across.Unitize();
            constexpr float kDegrees = 180.0f / std::numbers::pi_v<float>;
            const auto lean = [&](const RE::NiPoint3& a_up) { return std::atan2(a_up.Dot(across), a_up.z) * kDegrees; };
            // A body's up: whichever of its pelvis's axes (either way) is nearest the seat's up. San Andreas's peds aren't
            // all modelled the same way round (a homie's came out 90 degrees off CJ's), nor are Skyrim's bones (its pelvis
            // node's axes aren't the model's), so a bone's up is that axis as it turns it.
            const auto modelUp = [&](const auto& a_turn) {
                RE::NiPoint3 best(0.0f, 0.0f, 1.0f);
                float        bestDot = -2.0f;
                for (const RE::NiPoint3 axis : { RE::NiPoint3(1.0f, 0.0f, 0.0f), RE::NiPoint3(-1.0f, 0.0f, 0.0f), RE::NiPoint3(0.0f, 1.0f, 0.0f),
                         RE::NiPoint3(0.0f, -1.0f, 0.0f), RE::NiPoint3(0.0f, 0.0f, 1.0f), RE::NiPoint3(0.0f, 0.0f, -1.0f) }) {
                    const float dot = a_turn(axis).Dot(up);
                    if (dot > bestDot) {
                        bestDot = dot;
                        best = axis;
                    }
                }
                return best;
            };
            const auto byBone = [](const Protocol::BodyBone& a_bone) { return [&a_bone](const RE::NiPoint3& a_v) { return Turned(a_bone.rotation, a_v); }; };
            const auto cjUp = modelUp(byBone(*cjPelvis));
            Lean out;
            out.vehicle = lean(up);
            out.cj = lean(Turned(cjTorso->rotation, cjUp));
            RE::NiPoint3 pelvisUp, pelvisAt;
            Protocol::BodyState body{};
            RE::NiPoint3        homieFeet;
            if (Homies::DebugSlotOf(riding.front()) >= 0) {
                if (!Homies::DebugDrawnOf(riding.front(), body, homieFeet)) {
                    return std::nullopt;  // a homie with no body drawn this frame
                }
                const auto* pelvis = bone(body, kPelvisBone);
                const auto* torso = bone(body, kTorsoBone);
                if (!pelvis || !torso) {
                    return std::nullopt;
                }
                const auto homieUp = modelUp(byBone(*pelvis));
                pelvisUp = Turned(pelvis->rotation, homieUp);
                out.homie = lean(Turned(torso->rotation, homieUp));
                // Drawn: his bones from his actor's place.
                pelvisAt = homieFeet + RE::NiPoint3(pelvis->translation[0], pelvis->translation[1], pelvis->translation[2]);
            } else {
                // A Skyrim follower (Lydia): her own skeleton, as Riders turned it for this frame's render; her pelvis node
                // is the joint itself.
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(riding.front());
                auto* root = actor ? actor->Get3D() : nullptr;
                auto* pelvis = root ? root->GetObjectByName("NPC Pelvis [Pelv]") : nullptr;
                if (!pelvis) {
                    return std::nullopt;
                }
                const auto& m = pelvis->world.rotate;
                const auto  byNode = [&m](const RE::NiPoint3& a_v) { return m * a_v; };
                pelvisUp = m * modelUp(byNode);
                pelvisAt = pelvis->world.translate;
                out.follower = true;
                float hips = 0.0f, hands[2]{}, feet[2]{}, torso = 0.0f;
                if (Riders::DebugContactOf(riding.front(), hips, hands, feet, torso)) {
                    out.torsoErr = torso;
                    out.posed = true;
                    out.pelvisErr = hips * Pose::kMetersPerUnit;
                    out.handErr = (std::max)(hands[0], hands[1]) * Pose::kMetersPerUnit;
                    out.footErr = (std::max)(feet[0], feet[1]) * Pose::kMetersPerUnit;
                }
            }
            out.pelvis = lean(pelvisUp);
            out.pelvisDiff = std::atan2(pelvisUp.Dot(right), pelvisUp.Dot(up)) * kDegrees;
            // The seat from the vehicle's feet, where Riders held the vehicle.
            const RE::NiPoint3 seatAt = vehicleFeet + RE::NiPoint3(seat.translation[0], seat.translation[1], seat.translation[2]);
            const RE::NiPoint3 fromSeat = pelvisAt - seatAt;
            out.seatOff = RE::NiPoint3(fromSeat.Dot(right), fromSeat.Dot(forward), fromSeat.Dot(up)) * Pose::kMetersPerUnit;
            out.ref = riding.front();
            return out;
        }

        // Every frame's leans over a drive: the most each leaned, the homie's upper body off CJ's and his pelvis off the
        // vehicle's roll at most and on average, and how far his pelvis moved on his seat (seatSpread: the span of its
        // place in the seat's frame, metres).
        struct LeanStats
        {
            int          frames = 0;
            float        vehicleMax = 0.0f, cjMax = 0.0f, homieMax = 0.0f, pelvisMax = 0.0f, diffMax = 0.0f, diffSum = 0.0f;
            float        pelvisDiffMax = 0.0f, pelvisDiffSum = 0.0f, seatDistMax = 0.0f;
            int          diffFrames = 0;  // a homie's (a Skyrim follower's upper body isn't set against CJ's)
            RE::NiPoint3 seatLow, seatHigh;
            int          posedFrames = 0;  // v43: a follower's frames in San Andreas's passenger pose, and its worst contacts
            float        pelvisErrMax = 0.0f, handErrMax = 0.0f, footErrMax = 0.0f, torsoErrMax = 0.0f;

            void Add(const Lean& a_lean)
            {
                if (frames++ == 0) {
                    seatLow = seatHigh = a_lean.seatOff;
                }
                vehicleMax = (std::max)(vehicleMax, std::abs(a_lean.vehicle));
                cjMax = (std::max)(cjMax, std::abs(a_lean.cj));
                pelvisMax = (std::max)(pelvisMax, std::abs(a_lean.pelvis));
                if (!a_lean.follower) {
                    homieMax = (std::max)(homieMax, std::abs(a_lean.homie));
                    const float diff = std::abs(a_lean.homie - a_lean.cj);
                    diffMax = (std::max)(diffMax, diff);
                    diffSum += diff;
                    diffFrames++;
                }
                pelvisDiffMax = (std::max)(pelvisDiffMax, std::abs(a_lean.pelvisDiff));
                pelvisDiffSum += std::abs(a_lean.pelvisDiff);
                seatDistMax = (std::max)(seatDistMax, a_lean.seatOff.Length());
                if (a_lean.posed) {
                    posedFrames++;
                    pelvisErrMax = (std::max)(pelvisErrMax, a_lean.pelvisErr);
                    handErrMax = (std::max)(handErrMax, a_lean.handErr);
                    footErrMax = (std::max)(footErrMax, a_lean.footErr);
                    torsoErrMax = (std::max)(torsoErrMax, a_lean.torsoErr);
                }
                seatLow = RE::NiPoint3((std::min)(seatLow.x, a_lean.seatOff.x), (std::min)(seatLow.y, a_lean.seatOff.y), (std::min)(seatLow.z, a_lean.seatOff.z));
                seatHigh = RE::NiPoint3((std::max)(seatHigh.x, a_lean.seatOff.x), (std::max)(seatHigh.y, a_lean.seatOff.y), (std::max)(seatHigh.z, a_lean.seatOff.z));
            }
            void Into(JsonObject& a_out) const
            {
                a_out.Set("leanFrames", frames);
                a_out.Set("vehicleLeanMax", Round(vehicleMax, 0.1));
                a_out.Set("cjLeanMax", Round(cjMax, 0.1));
                a_out.Set("homieLeanMax", Round(homieMax, 0.1));
                a_out.Set("pelvisLeanMax", Round(pelvisMax, 0.1));
                a_out.Set("diffMax", Round(diffMax, 0.1));
                a_out.Set("diffMean", Round(diffFrames ? diffSum / diffFrames : 0.0f, 0.1));
                a_out.Set("pelvisDiffMax", Round(pelvisDiffMax, 0.1));
                a_out.Set("pelvisDiffMean", Round(frames ? pelvisDiffSum / frames : 0.0f, 0.1));
                a_out.Set("seatSpread", Round(frames ? (seatHigh - seatLow).Length() : 0.0f, 0.01));
                a_out.Set("seatDistMax", Round(seatDistMax, 0.01));
                a_out.Set("posedFrames", posedFrames);
                a_out.Set("pelvisErrMax", Round(pelvisErrMax, 0.01));
                a_out.Set("handErrMax", Round(handErrMax, 0.01));
                a_out.Set("footErrMax", Round(footErrMax, 0.01));
                a_out.Set("torsoErrMax", Round(torsoErrMax, 0.1));
            }
        };

        // What a homie carries and runs (Homies::DebugProbeOf), into a target's details: gear (Skyrim weapons, ammo,
        // shields, torches in his inventory, names), hands (what his hands hold), weaponDrawn, followPackage (Skyrim's
        // follower package running), canTalk (to the player: his hellos), rides (in CJ's vehicle), target (his crew target).
        void AddProbe(JsonObject& a_details, RE::Actor* a_actor)
        {
            const auto probe = Homies::DebugProbeOf(a_actor);
            JsonArray  gear, hands;
            for (const auto& name : probe.gear) {
                gear.emplace_back(name);
            }
            for (const auto& name : probe.hands) {
                hands.emplace_back(name);
            }
            a_details.Set("gear", std::move(gear));
            a_details.Set("hands", std::move(hands));
            a_details.Set("weaponDrawn", probe.weaponDrawn);
            a_details.Set("followPackage", probe.followPackage);
            a_details.Set("canTalk", probe.canTalk);
            a_details.Set("rides", probe.rides);
            a_details.Set("target", probe.target ? SkseTestKit::FormId(probe.target) : std::string());
            a_details.Set("waiting", probe.waiting);
            a_details.Set("sitState", probe.sitState);
            a_details.Set("graphSitting", probe.graphSitting);
            a_details.Set("greetingTimer", probe.greetingTimer);
            a_details.Set("detectGreetTimer", probe.detectGreetTimer);
            a_details.Set("checkToTalkTimer", probe.checkToTalkTimer);
            a_details.Set("voiceTimer", probe.voiceTimer);
            a_details.Set("greeting", probe.greeting);
            a_details.Set("greetingPlayer", probe.greetingPlayer);
        }
#endif

        Json LampNames(std::uint8_t a_bits)
        {
            JsonArray                                          out;
            const std::pair<std::uint8_t, const char*> names[] = { { 0x1, "frontRight" }, { 0x2, "frontLeft" }, { 0x4, "rearRight" }, { 0x8, "rearLeft" } };
            for (const auto& [bit, name] : names) {
                if (a_bits & bit) {
                    out.emplace_back(name);
                }
            }
            return out;
        }

        // asr.vehicle's details beyond slot and model: wrecked, its lamps (which burn, the dummies in its frame: x right,
        // y forward, z up) and its scene lights, each with where it is in the vehicle's frame.
        void DescribeLamps(std::uint32_t a_slot, JsonObject& a_details, std::vector<RE::NiLight*>& a_lights)
        {
            const auto& seen = g_seen[a_slot];
            if (!seen.on) {
                return;
            }
            a_details.Set("wrecked", (seen.flags & Protocol::kBodyWrecked) != 0);
            if (!seen.lamps) {
                return;
            }
            a_details.Set("lamps", JsonObject{ { "lit", LampNames(seen.lit) }, { "litCount", std::popcount(seen.lit) }, { "braking", (seen.lampState & 0x1) != 0 },
                                       { "forcedOff", g_lampsOff }, { "forcedBraking", g_braking ? Json(*g_braking) : Json() }, { "frontDummy", Point(seen.front) }, { "rearDummy", Point(seen.rear) } });
            JsonArray lights;
            for (auto* light : LampLightsOf(a_slot)) {
                const auto& data = light->GetLightRuntimeData();
                const auto& w = light->world.translate;
                const auto  local = VehicleHits::ToLocal(seen.frame, { w.x, w.y, w.z });
                lights.emplace_back(JsonObject{ { "name", light->name.c_str() }, { "fade", Round(data.fade) }, { "radius", Round(data.radius.x, 0.1) },
                    { "color", JsonObject{ { "r", Round(data.diffuse.red) }, { "g", Round(data.diffuse.green) }, { "b", Round(data.diffuse.blue) } } },
                    { "world", Point(w) }, { "local", Point(local) } });
                a_lights.push_back(light);
            }
            a_details.Set("lights", std::move(lights));
        }

        // CJ's pose for this handover, or nothing.
        std::optional<Protocol::PlayerState> CjPose()
        {
            Protocol::PlayerState pose{};
            if (!LinkService::Get().ReadPlayer(pose) || pose.handover != PlayerSync::DebugHandover() || (pose.flags & Protocol::kPlayerValid) == 0) {
                return std::nullopt;
            }
            return pose;
        }

        // How far the camera sees along San Andreas's camera's forward before something solid (land, a tree, a building;
        // not people, the hidden player among them), from the camera the frame is rendered with; a_max when nothing is.
        float ClearAhead(const float a_forward[3], float a_max)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* camera = RE::Main::WorldRootCamera();
            auto* cell = player ? player->GetParentCell() : nullptr;
            auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            auto* world = bhk ? bhk->GetWorld1() : nullptr;
            if (!camera || !world) {
                return -1.0f;
            }
            const auto&              from = camera->world.translate;
            const RE::NiPoint3       to = from + RE::NiPoint3(a_forward[0], a_forward[1], a_forward[2]) * a_max;
            const float              scale = RE::bhkWorld::GetWorldScale();
            RE::hkpWorldRayCastInput input;
            input.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
            RE::BSReadLockGuard lock(bhk->worldLock);
            float               start = 0.0f;
            for (int i = 0; i < 4 && start < 1.0f; i++) {
                const RE::NiPoint3 a = from + (to - from) * start;
                input.from = RE::hkVector4(a.x * scale, a.y * scale, a.z * scale, 0.0f);
                input.to = RE::hkVector4(to.x * scale, to.y * scale, to.z * scale, 0.0f);
                RE::hkpWorldRayCastOutput output;
                world->CastRay(input, output);
                if (!output.HasHit()) {
                    return a_max;
                }
                const float at = start + (1.0f - start) * output.hitFraction;
                auto*       hit = output.rootCollidable ? RE::TESHavokUtilities::FindCollidableRef(*output.rootCollidable) : nullptr;
                if (!hit || !hit->IsActor()) {
                    return at * a_max;
                }
                start = at + 1.0f / a_max;
            }
            return a_max;
        }

        // asr.camera: San Andreas's camera against CJ and his vehicle, from the pose and the body (both relative to the
        // handover's anchor, Skyrim units).
        Json CameraNow()
        {
            const auto pose = CjPose();
            Protocol::BodyState body{};
            if (!pose || !LinkService::Get().ReadBody(body) || (body.flags & Protocol::kBodyValid) == 0) {
                throw Error("San Andreas has no pose or camera for CJ (asr.cj first)");
            }
            const float cam[3] = { body.cameraPosition[0] - pose->offset[0], body.cameraPosition[1] - pose->offset[1],
                body.cameraPosition[2] - pose->offset[2] };  // from CJ's feet
            JsonObject out{ { "mode", static_cast<int>(pose->cameraMode) }, { "firstPerson", pose->cameraMode == Weapons::kCamFirstPerson },
                { "fromFeet", Round(std::hypot(cam[0], cam[1]), 0.1) }, { "height", Round(cam[2], 0.1) },
                { "forward3", JsonObject{ { "x", Round(body.cameraForward[0]) }, { "y", Round(body.cameraForward[1]) }, { "z", Round(body.cameraForward[2]) } } },
                { "inVehicle", (pose->flags & Protocol::kPlayerInVehicle) != 0 }, { "model", static_cast<int>(pose->vehicleModel) },
                { "ahead", Round(ClearAhead(body.cameraForward, 3000.0f), 1.0) } };
            const auto scope = Weapons::ScopeOf(pose->cameraMode, (pose->flags & Protocol::kPlayerInVehicle) ? pose->vehicleModel : 0);
            constexpr const char* kScopes[] = { "none", "sniper", "rocket", "rifle", "camera", "aim" };
            out.Set("scope", static_cast<std::size_t>(scope) < std::size(kScopes) ? kScopes[static_cast<std::size_t>(scope)] : "?");
            if ((pose->flags & Protocol::kPlayerInVehicle) && pose->vehicleModel) {
                const float h = pose->vehicleHeading;
                const float rel[3] = { cam[0] - pose->vehicleOffset[0], cam[1] - pose->vehicleOffset[1], cam[2] - pose->vehicleOffset[2] };
                out.Set("forward", Round(rel[0] * std::sin(h) + rel[1] * std::cos(h), 0.1));
                out.Set("right", Round(rel[0] * std::cos(h) - rel[1] * std::sin(h), 0.1));
                out.Set("up", Round(rel[2], 0.1));
                out.Set("looksAhead", Round(body.cameraForward[0] * std::sin(h) + body.cameraForward[1] * std::cos(h)));
            }
            return out;
        }

        std::uint32_t HandOf(Call& a_call)
        {
            const double hand = a_call.Number("hand", 0.0);
            if (hand != 0.0 && hand != 1.0) {
                throw Error("hand is 0 (right) or 1 (left, twin guns)");
            }
            return static_cast<std::uint32_t>(hand);
        }

        // The weapon in a hand as drawn, in its own frame (the barrel along its X: San Andreas fires along the hand's X,
        // and the gun's model sits on it as it is): the muzzle's end is the farthest vertex along X, at the middle of the
        // ring of vertices within 1 unit of it.
        struct Barrel
        {
            Protocol::BodyState pose{};
            VehicleHits::Frame  frame;
            Body::Vec3          tipLocal{};
            Body::Vec3          tip{};  // world
            std::size_t         vertices = 0;
            double              heading = 0.0;  // the barrel's, radians as a reference's angle z
            double              pitch = 0.0;    // degrees above level
            double              roll = 0.0;     // degrees the gun's top leans right of up about its barrel (Aim::RollOf)
            bool                turned = false; // its first part faces back along the barrel, read turned round
        };

        Barrel BarrelOf(std::uint32_t a_hand)
        {
            Barrel       out;
            RE::NiPoint3 feet;
            if (!Arms::DebugWeapon(a_hand, out.pose, feet)) {
                throw Error(std::format("no weapon is drawn in hand {} (asr.give, asr.fire weapon=)", a_hand));
            }
            const auto& t = out.pose.bones[0].translation;
            out.frame = VehicleHits::FrameOf(out.pose.bones[0], { feet.x + t[0], feet.y + t[1], feet.z + t[2] });
            // A model whose first part faces back along the barrel (the sawn-off's) is turned round about its Z, so its
            // X points where San Andreas's camera looks, the way the gun fires: otherwise its stock would read as the muzzle.
            // Only while he aims: then the gun points where the camera looks, hanging down or from the hip it needn't.
            if (const auto pose = CjPose(); pose && (pose->weaponFlags & Protocol::kWeaponAiming) != 0) {
                const auto& b = out.frame.right;
                if (b.x * std::sin(pose->viewHeading) + b.y * std::cos(pose->viewHeading) < 0.0f) {
                    out.frame.right = Body::Scale(out.frame.right, -1.0f);
                    out.frame.forward = Body::Scale(out.frame.forward, -1.0f);
                    out.turned = true;
                }
            }
            std::vector<RE::NiPoint3> vertices;
            if (!ModelView::DebugPosed(out.pose.model, vertices) || vertices.empty()) {
                throw Error("the weapon's model isn't drawn");
            }
            std::vector<Body::Vec3> local;
            local.reserve(vertices.size());
            float maxX = -(std::numeric_limits<float>::max)();
            for (const auto& v : vertices) {
                local.push_back(VehicleHits::ToLocal(out.frame, { feet.x + v.x, feet.y + v.y, feet.z + v.z }));
                maxX = (std::max)(maxX, local.back().x);
            }
            double y = 0.0, z = 0.0;
            int    ring = 0;
            for (const auto& l : local) {
                if (l.x >= maxX - 1.0f) {
                    y += l.y;
                    z += l.z;
                    ring++;
                }
            }
            out.tipLocal = { maxX, static_cast<float>(y / ring), static_cast<float>(z / ring) };
            out.tip = VehicleHits::ToWorld(out.frame, out.tipLocal);
            out.vertices = vertices.size();
            const auto& b = out.frame.right;  // its X
            out.heading = std::atan2(b.x, b.y);
            out.pitch = std::atan2(b.z, std::hypot(b.x, b.y)) * 180.0 / std::numbers::pi;
            // Its top is its Z, the left hand's gun included: the drawn gun's frame is already turned over for it.
            out.roll = Aim::RollOf(out.frame.right, out.frame.up) * 180.0 / std::numbers::pi;
            return out;
        }

        // asr.muzzle's answer: the weapon's barrel, the flash, and the flash against the muzzle's end (units; 1 unit = 1.43 cm).
        Json MuzzleCheck(std::uint32_t a_hand)
        {
            const auto barrel = BarrelOf(a_hand);
            const auto flash = MuzzleFlash::Debug(a_hand);
            JsonObject out{ { "hand", a_hand },
                { "weapon", JsonObject{ { "model", std::format("{:08X}", barrel.pose.model) }, { "vertices", barrel.vertices },
                                { "origin", Point(barrel.frame.pos) }, { "tip", Point(barrel.tip) }, { "tipLocal", Point(barrel.tipLocal) },
                                { "heading", Round(barrel.heading * 180.0 / std::numbers::pi, 0.1) }, { "pitch", Round(barrel.pitch, 0.1) }, { "roll", Round(barrel.roll, 0.1) }, { "turned", barrel.turned } } } };
            JsonObject flashJson{ { "shown", flash.shown }, { "fired", flash.fired }, { "left", Round(flash.left, 0.001) }, { "strength", Round(flash.strength) } };
            if (flash.fired > 0) {
                flashJson.Set("at", Point(flash.at));
            }
            // The offsets only for a flash shown in the last frame: an older one's place says nothing of the gun now.
            if (flash.shown) {
                const auto local = VehicleHits::ToLocal(barrel.frame, { flash.at.x, flash.at.y, flash.at.z });
                flashJson.Set("local", Point(local));
                // along: past the muzzle's end (+) or short of it (-); across: off the barrel's line through the muzzle.
                const double along = local.x - barrel.tipLocal.x;
                const double across = std::hypot(local.y - barrel.tipLocal.y, local.z - barrel.tipLocal.z);
                out.Set("along", Round(along));
                out.Set("across", Round(across));
                out.Set("distance", Round(std::hypot(along, across)));
            }
            if (flash.light) {
                const auto& data = flash.light->GetLightRuntimeData();
                flashJson.Set("light", JsonObject{ { "fade", Round(data.fade) }, { "at", Point(flash.light->world.translate) },
                                           { "fromFlash", Round(flash.light->world.translate.GetDistance(flash.at)) } });
            }
            out.Set("flash", std::move(flashJson));
            return out;
        }

        struct Waypoint
        {
            float x = 0.0f;
            float y = 0.0f;
        };

        float ParseFloat(std::string_view a_s)
        {
            while (!a_s.empty() && a_s.front() == ' ') {
                a_s.remove_prefix(1);
            }
            while (!a_s.empty() && a_s.back() == ' ') {
                a_s.remove_suffix(1);
            }
            float      value = 0.0f;
            const auto [end, error] = std::from_chars(a_s.data(), a_s.data() + a_s.size(), value);
            if (a_s.empty() || error != std::errc{} || end != a_s.data() + a_s.size()) {
                throw Error(std::format("'{}' isn't a number", a_s));
            }
            return value;
        }

        // "x,y; x,y; ..."
        std::vector<Waypoint> ParseWaypoints(std::string_view a_text)
        {
            std::vector<Waypoint> out;
            while (!a_text.empty()) {
                const auto end = a_text.find(';');
                const auto point = a_text.substr(0, end);
                a_text = end == std::string_view::npos ? std::string_view{} : a_text.substr(end + 1);
                if (point.find_first_not_of(' ') == std::string_view::npos) {
                    continue;  // a trailing ';'
                }
                const auto comma = point.find(',');
                if (comma == std::string_view::npos) {
                    throw Error("points are x,y; x,y; ...");
                }
                out.push_back({ ParseFloat(point.substr(0, comma)), ParseFloat(point.substr(comma + 1)) });
            }
            if (out.empty()) {
                throw Error("no points");
            }
            return out;
        }

        void AddFeatureChecks()
        {
            PlayerSync::SetDebugVehicleHook([](std::uint32_t a_slot, Protocol::BodyState& a_pose, const RE::NiPoint3& a_feet) { SeeVehicle(a_slot, a_pose, a_feet); });

            SkseTestKit::AddCommand("asr.lamps", "<state>",
                "Vehicle lamps for an A/B pair: off draws and lights every vehicle as if none of its lamps burned (their glow and their "
                "scene lights), brake as if its driver braked (the tail lamps' brake glow and light), nobrake as if he didn't; on gives "
                "San Andreas's back. Needs a build whose vehicles carry their lamps (protocol v36)",
                [](Call& a_call) -> Json {
                    if constexpr (!kHasLamps<Protocol::BodyState>) {
                        throw Error("this build's vehicles carry no lamps (the headlights, protocol v36, aren't in it)");
                    } else {
                        const auto which = a_call.Text("state");
                        if (which == "on") {
                            g_lampsOff = false;
                            g_braking.reset();
                        } else if (which == "off") {
                            g_lampsOff = true;
                        } else if (which == "brake" || which == "nobrake") {
                            g_braking = which == "brake";
                        } else {
                            throw Error("asr.lamps on, off, brake or nobrake");
                        }
                        return JsonObject{ { "lampsOff", g_lampsOff }, { "braking", g_braking ? Json(*g_braking) : Json() } };
                    }
                });

            SkseTestKit::AddTask("asr.oil", "[seconds=<s>]",
                "Oil burning GTA style: places three fresh oil pools (TrapOilPool01) at three of the pools on Bleak Falls Barrow's "
                "first floor (the player there first: coc BleakFallsBarrow01, player.moveto 0009B0E6), lights the first by a "
                "bullet landing, the second by a Molotov's burst and the third by a rocket's blast, through what CJ's own "
                "shots and projectiles call (ObjectHits), and answers once all three burnt out, or after seconds (30): per "
                "pool its lowest health (of 100; it bursts into flame at 94 and is gone at 7) and whether it burned",
                [](Call& a_call) -> Step {
                    constexpr std::uint32_t kOilPool = 0x000862CC;
                    constexpr std::uint32_t kSpots[3] = { 0x0009B0E6, 0x0009B0E0, 0x0009B0DE };
                    const char*             by[3] = { "a bullet", "a Molotov", "a rocket" };
                    auto*                   base = RE::TESForm::LookupByID<RE::TESBoundObject>(kOilPool);
                    if (!base) {
                        throw Error("no TrapOilPool01 (000862CC)");
                    }
                    struct Pool
                    {
                        RE::ObjectRefHandle ref;
                        const char*         by = "";
                        float               lowest = 100.0f;
                        bool                burned = false;
                        bool                gone = false;
                    };
                    auto pools = std::make_shared<std::vector<Pool>>();
                    for (int i = 0; i < 3; i++) {
                        auto* at = RE::TESForm::LookupByID<RE::TESObjectREFR>(kSpots[i]);
                        auto  made = at ? at->PlaceObjectAtMe(base, false) : nullptr;
                        if (!made) {
                            throw Error(std::format("couldn't place oil at {:08X}: not in Bleak Falls Barrow (coc BleakFallsBarrow01)?", kSpots[i]));
                        }
                        pools->push_back({ made->GetHandle(), by[i] });
                    }
                    const double seconds = a_call.Number("seconds", 30.0);
                    a_call.DefaultTimeout(seconds + 15.0);
                    auto lit = std::make_shared<bool>(false);
                    const auto health = [](RE::TESObjectREFR* a_ref) {
                        const auto* extra = a_ref->extraList.GetByType<RE::ExtraObjectHealth>();
                        return extra ? extra->health : 100.0f;
                    };
                    return [=](Call& a_call) -> std::optional<Json> {
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        if (!*lit) {
                            if (a_call.Seconds() < 4.0) {
                                return std::nullopt;  // the pools' 3D loads
                            }
                            for (std::size_t i = 0; i < pools->size(); i++) {
                                auto  ref = (*pools)[i].ref.get();
                                auto* root = ref ? ref->Get3D() : nullptr;
                                if (!root) {
                                    throw Error(std::format("the oil for {} has no 3D", (*pools)[i].by));
                                }
                                const auto at = root->worldBound.center;
                                if (i == 0) {
                                    ObjectHits::BulletLanded(player, at, Weapons::Pistol);
                                } else {
                                    ObjectHits::Around(player, at, 5.0f, i == 1 ? Traps::Hit::Fire : Traps::Hit::Blast, 0.0f);  // just this pool
                                }
                            }
                            *lit = true;
                            return std::nullopt;
                        }
                        bool all = true;
                        for (auto& pool : *pools) {
                            const auto ref = pool.ref.get();
                            if (!ref || ref->IsDisabled()) {
                                pool.gone = true;
                                continue;
                            }
                            const float h = health(ref.get());
                            pool.lowest = (std::min)(pool.lowest, h);
                            pool.burned = pool.burned || (h < 94.0f && h > 7.0f);
                            all = false;
                        }
                        if (!all && a_call.Seconds() < seconds + 4.0) {
                            return std::nullopt;
                        }
                        JsonArray out;
                        int       burned = 0;
                        for (const auto& pool : *pools) {
                            burned += pool.burned ? 1 : 0;
                            out.push_back(JsonObject{ { "by", pool.by }, { "lowest", Round(pool.lowest, 0.1) }, { "burned", pool.burned }, { "gone", pool.gone } });
                        }
                        return JsonObject{ { "pools", std::move(out) }, { "burned", burned }, { "seconds", Round(a_call.Seconds()) } };
                    };
                });

            SkseTestKit::AddCommand("asr.lampfit", "<lamp> [slot]",
                "Whether a vehicle's corona sits on its lamp as drawn: the middle of the lamp's posed mesh (frontRight, frontLeft, "
                "rearRight, rearLeft) against its corona, in the world (units) and on screen (pixels, from the camera of the last frame), "
                "and the mesh in the vehicle's own upright frame (x across: a bike leaning in a turn has its lamps off its middle line). "
                "A model with no mesh for the lamp (a Sanchez) gives the lamp's point instead, and how far it is from the nearest vertex "
                "of the vehicle as drawn (nearest: on the bike, not hanging beside it)",
                [](Call& a_call) -> Json {
                    const auto name = a_call.Text("lamp");
                    const std::pair<const char*, std::uint8_t> lamps[] = { { "frontRight", Protocol::kLightFrontRight }, { "frontLeft", Protocol::kLightFrontLeft },
                        { "rearRight", Protocol::kLightRearRight }, { "rearLeft", Protocol::kLightRearLeft } };
                    std::uint8_t bit = 0;
                    for (const auto& [n, b] : lamps) {
                        bit = name == n ? b : bit;
                    }
                    if (!bit) {
                        throw Error("the lamp is frontRight, frontLeft, rearRight or rearLeft");
                    }
                    std::uint32_t slot = 0;
                    if (a_call.Has("slot")) {
                        slot = static_cast<std::uint32_t>(a_call.Number("slot"));
                    } else if (g_spawned) {
                        slot = *g_spawned;
                    } else {
                        throw Error("asr.spawn hasn't made a vehicle yet: name a slot");
                    }
                    if (slot >= g_seen.size() || !g_seen[slot].on) {
                        throw Error(std::format("vehicle slot {} isn't drawn", slot));
                    }
                    const auto&  seen = g_seen[slot];
                    RE::NiPoint3 mesh, corona;
                    if (!Headlights::DebugCoronaAt(slot, bit, corona)) {
                        throw Error("its corona doesn't show (the lamp out, or seen from behind its end)");
                    }
                    JsonObject out;
                    if (!ModelView::DebugLampCentre(seen.model, bit, mesh)) {
                        // No lamp mesh: the lamp's point (its dummy, the left one mirrored) against the vehicle as drawn.
                        const bool  front = bit == Protocol::kLightFrontRight || bit == Protocol::kLightFrontLeft;
                        const bool  left = bit == Protocol::kLightFrontLeft || bit == Protocol::kLightRearLeft;
                        const auto& dummy = front ? seen.front : seen.rear;
                        const auto  at = VehicleHits::ToWorld(seen.frame, { left ? -dummy.x : dummy.x, dummy.y, dummy.z });
                        mesh = RE::NiPoint3(at.x, at.y, at.z);
                        std::vector<RE::NiPoint3> posed;
                        auto*                     node = ModelView::Node(seen.model);
                        if (!node || !ModelView::DebugPosed(seen.model, posed) || posed.empty()) {
                            throw Error(std::format("the vehicle in slot {} isn't drawn", slot));
                        }
                        float nearest = (std::numeric_limits<float>::max)();
                        for (const auto& v : posed) {
                            nearest = (std::min)(nearest, (node->world.translate + v - mesh).Length());
                        }
                        out.Set("nearest", Round(nearest, 0.1));
                        out.Set("lampMesh", false);
                    } else {
                        out.Set("lampMesh", true);
                    }
                    out.Set("mesh", Point(mesh));
                    out.Set("corona", Point(corona));
                    out.Set("distance", Round((corona - mesh).Length(), 0.1));
                    const auto local = VehicleHits::ToLocal(seen.frame, { mesh.x, mesh.y, mesh.z });
                    out.Set("meshInVehicle", Point(local));
                    // On screen: a corona sits on the line from the camera to its lamp, so there it should cover the lamp.
                    auto* camera = RE::Main::WorldRootCamera();
                    float width = 0.0f, height = 0.0f;
                    float mx = 0.0f, my = 0.0f, mz = 0.0f, cx = 0.0f, cy = 0.0f, cz = 0.0f;
                    if (camera && Overlay::ScreenSize(width, height) && camera->WorldPtToScreenPt3(mesh, mx, my, mz, 1e-5f) &&
                        camera->WorldPtToScreenPt3(corona, cx, cy, cz, 1e-5f)) {
                        out.Set("pixels", Round(std::hypot((cx - mx) * width, (cy - my) * height), 0.1));
                        out.Set("meshOnScreen", JsonObject{ { "x", Round(mx * width, 0.1) }, { "y", Round((1.0f - my) * height, 0.1) } });
                    }
                    return out;
                });

            SkseTestKit::AddCommand("asr.lamptune", "[key] [value]",
                "Sets one of AhShitRim.ini's [Headlights] values (Intensity, Radius, Ahead, Raise, TailRadius, TailIntensity, TailDrop, TailBack, "
                "BrakeRadius, BrakeIntensity, LampGlow, BrakeGlow; metres for the distances) until the game closes, for trying values; "
                "answers every value as it is now",
                [](Call& a_call) -> Json {
                    if (a_call.Has("key")) {
                        const auto key = a_call.Text("key");
                        if (!Headlights::DebugTune(key, static_cast<float>(a_call.Number("value")))) {
                            throw Error(std::format("no [Headlights] key {} (or a negative value)", key));
                        }
                    }
                    JsonObject out;
                    for (const auto& [key, value] : Headlights::DebugTuning()) {
                        out.Set(key, Round(value, 0.001));
                    }
                    return out;
                });

            SkseTestKit::AddCommand("asr.pedals", "[gas=<bool>] [brake=<bool>] [handbrake=<bool>] [steer=<-1..1>] [seconds=<s>]",
                "Holds CJ's vehicle controls (W, S, Space, the stick sideways) for seconds (10, at most 30) or until the next asr.pedals; "
                "with none of them it lets go",
                [](Call& a_call) -> Json {
                    RequireCj();
                    std::uint32_t buttons = 0;
                    buttons |= a_call.Flag("gas", false) ? Protocol::kButtonAccelerate : 0;
                    buttons |= a_call.Flag("brake", false) ? Protocol::kButtonBrake : 0;
                    buttons |= a_call.Flag("handbrake", false) ? Protocol::kButtonHandbrake : 0;
                    const float steer = std::clamp(static_cast<float>(a_call.Number("steer", 0.0)), -1.0f, 1.0f);
                    const auto  hold = std::chrono::milliseconds(static_cast<long long>(std::clamp(a_call.Number("seconds", 10.0), 0.1, 30.0) * 1000.0));
                    // moveY with W and S as Skyrim's keys give it: forward for W, back for S, nothing for both.
                    const float move = ((buttons & Protocol::kButtonAccelerate) ? 1.0f : 0.0f) - ((buttons & Protocol::kButtonBrake) ? 1.0f : 0.0f);
                    if (buttons == 0 && steer == 0.0f) {
                        PlayerSync::DebugHold(std::nullopt);
                    } else {
                        PlayerSync::DebugHold(PlayerSync::DebugInput{ .moveX = steer, .moveY = move, .buttons = buttons }, hold);
                    }
                    return JsonObject{ { "gas", (buttons & Protocol::kButtonAccelerate) != 0 }, { "brake", (buttons & Protocol::kButtonBrake) != 0 },
                        { "handbrake", (buttons & Protocol::kButtonHandbrake) != 0 }, { "steer", steer } };
                });

            SkseTestKit::AddCommand("asr.map", "[what] [name]",
                "Skyrim's world map and the territory map on it. what: state (default: whether the last frame showed the territory map "
                "(picture), the zones on it, the local map, the map's worldspace, the camera and Tamriel's camera data), open, close; "
                "markers [match] with where they are on the screen and on the picture (off: the farthest apart, pixels); project x= y= z= (the map camera's screen pixels); cursor <marker> "
                "(or x= y= z=) puts the menu cursor there; waypoint: the player's own marker",
                [](Call& a_call) -> Json {
                    const auto what = a_call.Text("what", "state");
                    const auto round = [](float a_value) { return std::round(a_value * 10.0f) / 10.0f; };
                    if (what == "open" || what == "close") {
                        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                            queue->AddMessage(RE::MapMenu::MENU_NAME, what == "open" ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
                        }
                        return JsonObject{ { what == "open" ? "opening" : "closing", true } };
                    }
                    if (what == "markers") {
                        JsonArray out;
                        float     off = 0.0f;  // how far the worst marker stands from its place on the picture, pixels
                        for (const auto& marker : WorldMap::Markers(a_call.Text("name"))) {
                            JsonObject entry{ { "name", marker.name }, { "x", round(marker.x) }, { "y", round(marker.y) }, { "z", round(marker.z) }, { "type", marker.type } };
                            // The same place on the picture, which lies at sea level.
                            const auto at = WorldMap::Project(marker.x, marker.y, marker.z), flat = WorldMap::Project(marker.x, marker.y, 0.0f);
                            if (at && flat) {
                                entry.Set("screenX", round(at->x));
                                entry.Set("screenY", round(at->y));
                                entry.Set("pictureX", round(flat->x));
                                entry.Set("pictureY", round(flat->y));
                                off = (std::max)(off, std::hypot(at->x - flat->x, at->y - flat->y));
                            }
                            out.push_back(entry);
                        }
                        return JsonObject{ { "off", round(off) }, { "markers", out } };
                    }
                    if (what == "waypoint") {
                        auto*      player = RE::PlayerCharacter::GetSingleton();
                        const auto marker = player ? player->GetInfoRuntimeData().playerMapMarker.get() : nullptr;
                        if (!marker) {
                            return JsonObject{ { "set", false } };
                        }
                        const auto at = marker->GetPosition();
                        return JsonObject{ { "set", true }, { "x", round(at.x) }, { "y", round(at.y) }, { "z", round(at.z) } };
                    }
                    if (what == "project" || what == "cursor") {
                        RE::NiPoint3 world{ static_cast<float>(a_call.Number("x", 0.0)), static_cast<float>(a_call.Number("y", 0.0)), static_cast<float>(a_call.Number("z", 0.0)) };
                        if (what == "cursor" && !a_call.Has("x")) {
                            const auto markers = WorldMap::Markers(a_call.Text("name"));
                            if (markers.empty()) {
                                throw Error("no such marker on the open map");
                            }
                            world = { markers.front().x, markers.front().y, markers.front().z };
                        }
                        const auto at = WorldMap::Project(world.x, world.y, world.z);
                        if (!at) {
                            throw Error("the map isn't open, or the point is behind its camera");
                        }
                        if (what == "cursor") {
                            auto* cursor = RE::MenuCursor::GetSingleton();
                            if (!cursor) {
                                throw Error("no menu cursor");
                            }
                            cursor->GetRuntimeData().cursorPosX = at->x;
                            cursor->GetRuntimeData().cursorPosY = at->y;
                        }
                        return JsonObject{ { "x", round(at->x) }, { "y", round(at->y) }, { "depth", at->depth } };
                    }
                    if (what != "state") {
                        throw Error("what is state, open, close, markers, waypoint, project or cursor");
                    }
                    const auto d = WorldMap::DebugState();
                    JsonObject out{ { "hooked", d.hooked }, { "open", d.open }, { "picture", d.picture }, { "zones", d.zones }, { "rivals", d.rivals },
                        { "square", JsonObject{ { "shown", !d.title.empty() }, { "title", d.title }, { "line", d.line }, { "places", d.spots } } }, { "pictures", d.pictures },
                        { "localMap", d.localMap }, { "flat", d.flat }, { "worldSpace", d.worldSpace }, { "state", d.state },
                        { "camera", JsonObject{ { "x", round(d.cameraX) }, { "y", round(d.cameraY) }, { "z", round(d.cameraZ) } } },
                        { "forward", JsonObject{ { "x", d.forwardX }, { "y", d.forwardY }, { "z", d.forwardZ } } }, { "north", d.north },
                        { "data", JsonObject{ { "pitch", d.pitch }, { "min", d.minHeight }, { "max", d.maxHeight }, { "held", d.cameraHeld } } },
                        { "target", JsonObject{ { "width", d.targetWidth }, { "height", d.targetHeight }, { "format", d.targetFormat } } } };
                    if (auto* cursor = RE::MenuCursor::GetSingleton()) {
                        out.Set("cursor", JsonObject{ { "x", round(cursor->GetRuntimeData().cursorPosX) }, { "y", round(cursor->GetRuntimeData().cursorPosY) } });
                    }
                    return out;
                });

            SkseTestKit::AddCommand("asr.cheat", "<code>", "Types a cheat code for CJ, as its letters (CPKTNWT blows up every vehicle)", [](Call& a_call) -> Json {
                RequireCj();
                std::string code = a_call.Text("code");
                for (auto& c : code) {
                    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                }
                PlayerSync::DebugType(code.c_str());
                return JsonObject{ { "typed", code } };
            });

            SkseTestKit::AddTask("asr.exit", "[until=<out|start>]",
                "CJ gets out of the vehicle he's in (the enter/exit key pressed); answers once he's on foot, or with until=start in the "
                "frame San Andreas's get-out begins (to pause on it)",
                [](Call& a_call) -> Step {
                    RequireCj();
                    a_call.DefaultTimeout(15.0);
                    const bool start = a_call.Text("until", "out") == "start";
                    return [start](Call& a_call) -> std::optional<Json> {
                        const auto pose = CjPose();
                        if (pose && (pose->flags & Protocol::kPlayerInVehicle) == 0) {
                            PlayerSync::DebugHold(std::nullopt);
                            return JsonObject{ { "onFoot", true }, { "seconds", Round(a_call.Seconds()) } };
                        }
                        if (start && pose && (pose->flags & Protocol::kPlayerGettingInOut) && a_call.Seconds() > 0.25) {
                            PlayerSync::DebugHold(std::nullopt);
                            return JsonObject{ { "onFoot", false }, { "gettingOut", true }, { "seconds", Round(a_call.Seconds()) } };
                        }
                        // Held 0.2 s, again every 5 s should he still sit in it: getting out takes about 2 s, and a press
                        // once he's out would put him back in.
                        const bool press = std::fmod(a_call.Seconds(), 5.0) < 0.2;
                        PlayerSync::DebugHold(press ? std::optional(PlayerSync::DebugInput{ .buttons = Protocol::kButtonEnterExit }) : std::nullopt);
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddTask("asr.walk", "<points> [gait=<walk|run|sprint>] [arrive=<units>] [stuck=<seconds>] [untilZone=<bool>]",
                "Walks CJ (San Andreas's stick, from its camera's view) through waypoints x,y; x,y; ... at a gait (run, the default, is San "
                "Andreas's jog), answering once he's within arrive (100) of the last; fails when he gets no closer to the next for stuck (5) s. "
                "untilZone=true stops him and answers as soon as Skyrim names a location he walks into (San Andreas's zone name, zone: its "
                "text), and fails when he reaches the last point without one",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const auto    points = ParseWaypoints(a_call.Text("points"));
                    const auto    gait = a_call.Text("gait", "run");
                    std::uint32_t buttons = 0;
                    if (gait == "walk") {
                        buttons = Protocol::kButtonWalk;
                    } else if (gait == "sprint") {
                        buttons = Protocol::kButtonSprint;
                    } else if (gait != "run") {
                        throw Error("gait is walk, run or sprint");
                    }
                    const float  arrive = static_cast<float>(a_call.Number("arrive", 100.0));
                    const double stuck = a_call.Number("stuck", 5.0);
                    const bool   untilZone = a_call.Flag("untilZone", false);
                    const auto   zonesBefore = SkyrimMessages::DebugCounted().zones;
                    double       length = 0.0;
                    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                        Waypoint from{ player->GetPosition().x, player->GetPosition().y };
                        for (const auto& p : points) {
                            length += std::hypot(p.x - from.x, p.y - from.y);
                            from = p;
                        }
                    }
                    a_call.DefaultTimeout(length / 80.0 + 30.0);  // CJ walks about 100 units/s
                    struct Walk
                    {
                        std::size_t  next = 0;
                        float        best = (std::numeric_limits<float>::max)();
                        double       bestAt = 0.0;
                        double       path = 0.0;
                        RE::NiPoint3 last;
                        bool         haveLast = false;
                    };
                    auto walk = std::make_shared<Walk>();
                    return [=](Call& a_call) -> std::optional<Json> {
                        auto*      player = RE::PlayerCharacter::GetSingleton();
                        const auto pose = CjPose();
                        if (!player || !pose || SkseTestKit::Paused()) {
                            walk->bestAt = a_call.Seconds();  // no time counts towards stuck while nothing can move
                            return std::nullopt;
                        }
                        if (pose->flags & Protocol::kPlayerInVehicle) {
                            PlayerSync::DebugHold(std::nullopt);
                            throw Error("CJ is in a vehicle (asr.exit first)");
                        }
                        const auto at = player->GetPosition();
                        if (walk->haveLast) {
                            walk->path += std::hypot(at.x - walk->last.x, at.y - walk->last.y);
                        }
                        walk->last = at;
                        walk->haveLast = true;
                        const auto& p = points[walk->next];
                        const float d = std::hypot(p.x - at.x, p.y - at.y);
                        if (d <= arrive) {
                            walk->next++;
                            walk->best = (std::numeric_limits<float>::max)();
                            walk->bestAt = a_call.Seconds();
                            if (walk->next == points.size()) {
                                PlayerSync::DebugHold(std::nullopt);
                                if (untilZone) {
                                    throw Error("CJ reached the last point and Skyrim named no location on the way");
                                }
                                return JsonObject{ { "points", points.size() }, { "seconds", Round(a_call.Seconds()) }, { "path", Round(walk->path, 0.1) },
                                    { "at", Point(at) }, { "gait", gait } };
                            }
                            return std::nullopt;
                        }
                        if (untilZone) {
                            if (const auto counts = SkyrimMessages::DebugCounted(); counts.zones != zonesBefore) {
                                PlayerSync::DebugHold(std::nullopt);
                                return JsonObject{ { "zone", counts.lastZone }, { "rule", counts.lastRule }, { "seconds", Round(a_call.Seconds()) },
                                    { "at", Point(at) } };
                            }
                        }
                        if (d < walk->best - 10.0f) {
                            walk->best = d;
                            walk->bestAt = a_call.Seconds();
                        } else if (a_call.Seconds() - walk->bestAt > stuck) {
                            PlayerSync::DebugHold(std::nullopt);
                            throw Error(std::format("CJ got no closer to point {} ({:.0f}, {:.0f}) for {:.0f} s: {:.0f} units from it, at {:.0f}, {:.0f}", walk->next + 1,
                                p.x, p.y, stuck, d, at.x, at.y));
                        }
                        // The stick from San Andreas's camera: forward is where it looks.
                        const float rel = std::atan2(p.x - at.x, p.y - at.y) - pose->viewHeading;
                        PlayerSync::DebugHold(PlayerSync::DebugInput{ .moveX = std::sin(rel), .moveY = std::cos(rel), .buttons = buttons });
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddCommand("asr.muzzle", "[hand] [release=<bool>]",
                "The weapon drawn in a hand (0 right, 1 left) against its muzzle flash: the barrel's end (its farthest vertex along the "
                "barrel), the flash as last shown (shown in the last frame, seconds left, where), along (units the flash is past the "
                "muzzle's end) and across (off the barrel's line), and weapon.roll (degrees its top leans right of up about the barrel; weapon.turned: a model whose first part faces back, read turned round while he aims). release=true lets go of a flash asr.fire hold=true kept, after measuring",
                [](Call& a_call) -> Json {
                    auto out = MuzzleCheck(HandOf(a_call));
                    if (a_call.Flag("release", false)) {
                        MuzzleFlash::DebugHold(false);
                    }
                    return out;
                });

            SkseTestKit::AddTask("asr.fire", "[weapon] [hand=<0|1>] [aim=<bool>] [shots=<n>] [settle=<seconds>] [hold=<bool>]",
                "CJ fires: takes the weapon (a type he carries: asr.give first) if given, aims (the right button, aim=true) for settle (1) s, "
                "then holds fire until shots (1) shots flashed, and answers in the frame of the last flash with asr.muzzle's numbers. "
                "hold=true keeps that flash from running out (for a pause and shots of it) until asr.muzzle release=true or the next asr.fire",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const auto   hand = HandOf(a_call);
                    const bool   aim = a_call.Flag("aim", true);
                    const auto   shots = static_cast<std::uint32_t>((std::max)(1.0, a_call.Number("shots", 1.0)));
                    const double settle = a_call.Number("settle", 1.0);
                    const bool   hold = a_call.Flag("hold", false);
                    MuzzleFlash::DebugHold(false);
                    std::uint8_t weapon = 0;
                    if (a_call.Has("weapon")) {
                        const double number = a_call.Number("weapon");
                        if (number < 1 || number > 46 || number != std::floor(number)) {
                            throw Error("weapon is a San Andreas weapon type, 1 to 46");
                        }
                        weapon = static_cast<std::uint8_t>(number);
                        if (!Arms::DebugHoldWeapon(weapon)) {
                            throw Error(std::format("CJ doesn't carry weapon {} (asr.give {} first)", weapon, weapon));
                        }
                    }
                    a_call.DefaultTimeout(settle + 15.0);
                    struct Fire
                    {
                        bool          held = false;  // the weapon's in his hands
                        double        heldAt = 0.0;
                        std::uint32_t firedBefore = 0;
                    };
                    auto fire = std::make_shared<Fire>();
                    return [=](Call& a_call) -> std::optional<Json> {
                        const auto pose = CjPose();
                        if (!pose) {
                            return std::nullopt;
                        }
                        if (!fire->held) {
                            if (weapon != 0 && pose->weaponType != weapon) {
                                return std::nullopt;  // San Andreas hasn't put it in his hands yet
                            }
                            fire->held = true;
                            fire->heldAt = a_call.Seconds();
                            fire->firedBefore = MuzzleFlash::Debug(hand).fired;
                        }
                        const std::uint32_t aimBit = aim ? Protocol::kButtonAim : 0u;
                        if (a_call.Seconds() - fire->heldAt < settle) {
                            PlayerSync::DebugHold(PlayerSync::DebugInput{ .buttons = aimBit });
                            return std::nullopt;
                        }
                        const auto flash = MuzzleFlash::Debug(hand);
                        if (flash.fired - fire->firedBefore >= shots && flash.shown) {
                            PlayerSync::DebugHold(std::nullopt);
                            MuzzleFlash::DebugHold(hold);
                            auto out = MuzzleCheck(hand);
                            out["weaponType"] = static_cast<int>(pose->weaponType);
                            out["aimed"] = (pose->weaponFlags & Protocol::kWeaponAiming) != 0;
                            out["twin"] = (pose->weaponFlags & Protocol::kWeaponTwin) != 0;
                            out["shots"] = flash.fired - fire->firedBefore;
                            return out;
                        }
                        PlayerSync::DebugHold(PlayerSync::DebugInput{ .buttons = aimBit | Protocol::kButtonFire });
                        return std::nullopt;
                    };
                });

            // A lamp's dummy in the vehicle's whole frame (its slope too, which a target's offset= leaves out), for regions round
            // the lamps: asr.lamp:rearLeft is the tail light on the left of the vehicle asr.spawn made last, @<slot> another's.
            SkseTestKit::AddTarget("asr.lamp", "<frontRight|frontLeft|rearRight|rearLeft>[@<slot>]",
                "A vehicle's lamp where San Andreas's dummy puts it (a pair mirrored across its middle), facing the vehicle's way",
                [](std::string_view a_spec) -> SkseTestKit::Place {
                    const auto  at = a_spec.find('@');
                    const auto  lamp = a_spec.substr(0, at);
                    std::uint32_t slot = 0;
                    if (at != std::string_view::npos) {
                        const auto number = a_spec.substr(at + 1);
                        const auto whole = WholeNumber(number);
                        slot = whole.value_or(Protocol::kVehicleMax);
                        if (slot >= Protocol::kVehicleMax) {
                            throw Error("asr.lamp:<lamp>@<slot>, the slot 0 to " + std::to_string(Protocol::kVehicleMax - 1));
                        }
                    } else if (g_spawned) {
                        slot = *g_spawned;
                    } else {
                        throw Error("asr.spawn hasn't made a vehicle yet: name a slot (asr.lamp:rearLeft@0)");
                    }
                    const bool front = lamp == "frontRight" || lamp == "frontLeft";
                    const bool left = lamp == "frontLeft" || lamp == "rearLeft";
                    if (!front && lamp != "rearRight" && !left) {
                        throw Error("the lamp is frontRight, frontLeft, rearRight or rearLeft");
                    }
                    RE::NiPoint3 position;
                    float        heading = 0.0f;
                    if (!PlayerSync::DebugVehicle(slot, position, heading) || !g_seen[slot].on) {
                        throw Error(std::format("vehicle slot {} isn't drawn", slot));
                    }
                    const auto& seen = g_seen[slot];
                    if (!seen.lamps) {
                        throw Error("this build's vehicles carry no lamps (the headlights, protocol v36, aren't in it)");
                    }
                    auto dummy = front ? seen.front : seen.rear;
                    if (dummy.x == 0.0f && dummy.y == 0.0f && dummy.z == 0.0f) {
                        throw Error(std::format("the vehicle has no {} dummy", front ? "headlight" : "tail light"));
                    }
                    dummy.x = left ? -std::abs(dummy.x) : std::abs(dummy.x);  // the dummy is one of the pair; X runs to the right
                    const auto world = VehicleHits::ToWorld(seen.frame, dummy);
                    return SkseTestKit::Place{ .x = world.x, .y = world.y, .z = world.z, .heading = heading,
                        .details = JsonObject{ { "slot", slot }, { "lamp", std::string(lamp) }, { "local", Point(dummy) },
                            { "lit", (seen.lit & (front ? (left ? 0x2 : 0x1) : (left ? 0x8 : 0x4))) != 0 } } };
                });

            // Cameras and probes at the flash and at the gun's muzzle.
            SkseTestKit::AddTarget("asr.flash", "[hand]", "A hand's muzzle flash where it was last shown, facing along the barrel (its model and light inside)",
                [](std::string_view a_hand) -> SkseTestKit::Place {
                    const std::uint32_t hand = HandOfTarget(a_hand);
                    const auto          flash = MuzzleFlash::Debug(hand);
                    if (flash.fired == 0) {
                        throw Error("CJ hasn't fired yet");
                    }
                    double heading = 0.0;
                    try {
                        heading = BarrelOf(hand).heading;
                    } catch (const Error&) {
                        // no weapon drawn now: facing north
                    }
                    SkseTestKit::Place place{ .x = flash.at.x, .y = flash.at.y, .z = flash.at.z, .heading = heading, .root = ModelView::Node(flash.model),
                        .details = JsonObject{ { "shown", flash.shown }, { "left", Round(flash.left, 0.001) }, { "fired", flash.fired } } };
                    if (flash.light) {
                        place.lights.push_back(flash.light);
                    }
                    return place;
                });
            SkseTestKit::AddTarget("asr.weapon", "[hand]", "The muzzle of the weapon drawn in a hand, facing along its barrel (the gun's model inside)",
                [](std::string_view a_hand) -> SkseTestKit::Place {
                    const auto barrel = BarrelOf(HandOfTarget(a_hand));
                    return SkseTestKit::Place{ .x = barrel.tip.x, .y = barrel.tip.y, .z = barrel.tip.z, .heading = barrel.heading,
                        .root = ModelView::Node(barrel.pose.model), .details = JsonObject{ { "model", std::format("{:08X}", barrel.pose.model) } } };
                });

#ifdef AHSHITRIM_TEST_CREW
            SkseTestKit::AddCommand("asr.crewkey", "[at] [aim=<bool>]",
                "G as if pressed on foot: aim (true) says CJ aims, along the way from the player to at (a target spec, asr.homie:<n> or "
                "asr.free:<n>; without it CJ's heading), his lock-on on nobody, so the crew's own pick by the aim line decides. "
                "Answers with how many follow and stand about after",
                [](Call& a_call) -> Json {
                    RequireCj();
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    const bool aim = a_call.Flag("aim", true);
                    float      heading = player->GetAngleZ();
                    if (const auto pose = CjPose()) {
                        heading = pose->heading;
                    }
                    if (a_call.Has("at")) {
                        const auto place = SkseTestKit::Locate(a_call.Text("at"));
                        const auto feet = player->GetPosition();
                        heading = Pose::HeadingOf(static_cast<float>(place.x) - feet.x, static_cast<float>(place.y) - feet.y);
                    }
                    const int following = Homies::DebugCount(true), about = Homies::DebugCount(false);
                    Homies::DebugKey(player, aim, heading, 0);
                    return JsonObject{ { "aim", aim }, { "heading", Round(heading, 0.001) }, { "followingBefore", following }, { "aboutBefore", about },
                        { "following", Homies::DebugCount(true) }, { "about", Homies::DebugCount(false) } };
                });

            SkseTestKit::AddCommand("asr.hurt", "<ref> [damage=<n>]",
                "CJ's pistol shot on an actor (Shots::Hurt, the player the aggressor, damage (5) in San Andreas's terms): an animal runs from him",
                [](Call& a_call) -> Json {
                    auto* actor = SkseTestKit::FindRef(a_call.Text("ref"));
                    auto* hurt = actor ? actor->As<RE::Actor>() : nullptr;
                    if (!hurt) {
                        throw Error("ref is an actor");
                    }
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    const auto at = hurt->GetPosition() + RE::NiPoint3(0.0f, 0.0f, 0.6f * hurt->GetHeight());
                    auto       dir = at - player->GetPosition();
                    dir.Unitize();
                    Shots::Hurt(player, hurt, 22, static_cast<float>(a_call.Number("damage", 5.0)), at, dir, true);
                    return JsonObject{ { "ref", SkseTestKit::FormId(hurt->GetFormID()) }, { "dead", hurt->IsDead() } };
                });

            SkseTestKit::AddCommand("asr.damage", "<amount> [ref=<ref>] [follower=<n>]",
                "Takes amount off an actor's health (ref) as Skyrim's own damage does (DamageActorValue: no attacker, no hit), and answers with what "
                "is left. follower=<n> takes it off the nth (from 0, lowest form id first) of CJ's crew following him",
                [](Call& a_call) -> Json {
                    RE::Actor* actor = nullptr;
                    if (a_call.Has("follower")) {
                        std::vector<RE::Actor*> crew;
                        if (auto* processes = RE::ProcessLists::GetSingleton()) {
                            for (auto& handle : processes->highActorHandles) {
                                auto found = handle.get();
                                if (found && Homies::IsHomie(found.get()) && found->IsPlayerTeammate() && !found->IsDead()) {
                                    crew.push_back(found.get());
                                }
                            }
                        }
                        std::sort(crew.begin(), crew.end(), [](const RE::Actor* x, const RE::Actor* y) { return x->GetFormID() < y->GetFormID(); });
                        const auto n = static_cast<std::size_t>(a_call.Number("follower"));
                        if (n >= crew.size()) {
                            throw Error(std::format("{} follow CJ: no follower {}", crew.size(), n));
                        }
                        actor = crew[n];
                    } else {
                        auto* ref = SkseTestKit::FindRef(a_call.Text("ref"));
                        actor = ref ? ref->As<RE::Actor>() : nullptr;
                    }
                    if (!actor) {
                        throw Error("ref is an actor");
                    }
                    auto* values = actor->AsActorValueOwner();
                    values->DamageActorValue(RE::ActorValue::kHealth, static_cast<float>(a_call.Number("amount")));
                    return JsonObject{ { "ref", SkseTestKit::FormId(actor->GetFormID()) }, { "health", Round(values->GetActorValue(RE::ActorValue::kHealth), 1.0) },
                        { "dead", actor->IsDead() } };
                });

            SkseTestKit::AddCommand("asr.stray", "[metres]",
                "Puts CJ's first follower metres (70) behind the player, as a car ride or a sprint leaves one: the regroup should bring him "
                "back near CJ, and he walks up. Answers with how far he was put",
                [](Call& a_call) -> Json {
                    RequireCj();
                    const float put = Homies::DebugStray(RE::PlayerCharacter::GetSingleton(), static_cast<float>(a_call.Number("metres", 70.0)));
                    if (put < 0.0f) {
                        throw Error("no follower, or no ground that far behind the player");
                    }
                    return JsonObject{ { "metres", Round(put, 0.1) } };
                });

            SkseTestKit::AddTask("asr.ride", "[seconds] [steer=<-1..1>] [throttle=<0..1>] [hold=<bool>]",
                "CJ drives the vehicle he's in for seconds (3): the stick held at throttle (1) forward and steer (0) to the side (positive "
                "right), as a pad's left stick or the keys. With a homie or a Skyrim follower riding along, every frame's lean (asr.lean) "
                "is sampled (a follower's upper body isn't set against CJ's: homieLeanMax and diff stay 0): the "
                "most each of CJ, the homie, his pelvis and the vehicle leaned, how far the homie's upper body was off CJ's (diff) and "
                "his pelvis off the vehicle's roll (pelvisDiff), at most and on average, "
                "how far his pelvis moved on the seat and the furthest it was from it (seatSpread, seatDistMax, metres), and for a follower in "
                "San Andreas's passenger pose its frames so (posedFrames) and how far its hips, hands and feet got from that pose's "
                "(pelvisErrMax, handErrMax, footErrMax, metres; torsoErrMax, degrees). hold: the stick stays held after (a screenshot in the turn) till the next asr.ride",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const auto pose = CjPose();
                    if (!pose || !(pose->flags & Protocol::kPlayerInVehicle)) {
                        throw Error("CJ isn't in a vehicle");
                    }
                    const double seconds = a_call.Number("seconds", 3.0);
                    const float  steer = static_cast<float>(std::clamp(a_call.Number("steer", 0.0), -1.0, 1.0));
                    const float  throttle = static_cast<float>(std::clamp(a_call.Number("throttle", 1.0), 0.0, 1.0));
                    const bool   hold = a_call.Flag("hold", false);
                    a_call.DefaultTimeout(seconds + 10.0);
                    auto stats = std::make_shared<LeanStats>();
                    return [seconds, steer, throttle, hold, stats](Call& a_call) -> std::optional<Json> {
                        if (const auto lean = LeanNow()) {
                            stats->Add(*lean);
                        }
                        if (a_call.Seconds() >= seconds) {
                            if (!hold) {
                                PlayerSync::DebugHold(std::nullopt);
                            }
                            JsonObject out{ { "seconds", Round(a_call.Seconds()) } };
                            stats->Into(out);
                            return out;
                        }
                        PlayerSync::DebugHold(PlayerSync::DebugInput{ .moveX = steer, .moveY = throttle });
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddCommand("asr.lean", "",
                "How a homie riding with CJ leans against CJ and CJ's vehicle (asr.ride samples it every frame), degrees to the side "
                "(positive right): the vehicle by its seat's up (a bike's lean matrix, as it's drawn), CJ's and the homie's upper "
                "bodies by the upper torso bone, the homie's pelvis by its bone's up (pelvisDiff: off the seat's), all across the "
                "vehicle; diff: the homie's upper body off CJ's; where his pelvis bone sits in the seat's frame (seatRight, "
                "seatForward, seatUp, seatDist), metres; posed: a follower in San Andreas's passenger pose, and how far its hips, "
                "furthest hand and furthest foot are from that pose's (pelvisErr, handErr, footErr, metres) and its spine or shoulders "
                "(torsoErr, degrees)",
                [](Call&) -> Json {
                    RequireCj();
                    const auto lean = LeanNow();
                    if (!lean) {
                        throw Error("CJ drives no vehicle, or no homie rides with him (or San Andreas sends none of their bones)");
                    }
                    return JsonObject{ { "vehicle", Round(lean->vehicle, 0.1) }, { "vehicleAbs", Round(std::abs(lean->vehicle), 0.1) },
                        { "cj", Round(lean->cj, 0.1) }, { "cjAbs", Round(std::abs(lean->cj), 0.1) }, { "homie", Round(lean->homie, 0.1) },
                        { "diff", lean->follower ? Json() : Json(Round(std::abs(lean->homie - lean->cj), 0.1)) }, { "pelvis", Round(lean->pelvis, 0.1) },
                        { "pelvisDiff", Round(std::abs(lean->pelvisDiff), 0.1) }, { "seatRight", Round(lean->seatOff.x, 0.01) },
                        { "seatForward", Round(lean->seatOff.y, 0.01) }, { "seatUp", Round(lean->seatOff.z, 0.01) },
                        { "seatDist", Round(lean->seatOff.Length(), 0.01) }, { "follower", lean->follower }, { "posed", lean->posed },
                        { "pelvisErr", Round(lean->pelvisErr, 0.01) }, { "handErr", Round(lean->handErr, 0.01) }, { "footErr", Round(lean->footErr, 0.01) },
                        { "torsoErr", Round(lean->torsoErr, 0.1) }, { "ref", SkseTestKit::FormId(lean->ref) } };
                });

            SkseTestKit::AddCommand("asr.backup", "[most=<n>]",
                "The homies who come when CJ fights on Grove Street's turf: how many help now (helping), hang about after (after), the calls so far "
                "(calls), whether one is on (out), who fights CJ (people, and anything else but small animals; animals, the small ones), whether he stands on green ground (ours) and how many homies ride with him (riding). most= sets how "
                "many come at the most ([Crew] BackupHomies; 0 for nobody) and forgets the rest between calls and the count",
                [](Call& a_call) -> Json {
                    if (a_call.Has("most")) {
                        Homies::DebugBackupMost(static_cast<int>(a_call.Number("most", 3.0)));
                    }
                    const auto now = Homies::DebugBackupNow();
                    int        riding = 0;
                    if (auto* lists = RE::ProcessLists::GetSingleton()) {
                        for (auto& handle : lists->highActorHandles) {
                            const auto actor = handle.get();
                            riding += actor && Homies::IsHomie(actor.get()) && Homies::DebugProbeOf(actor.get()).rides ? 1 : 0;
                        }
                    }
                    return JsonObject{ { "helping", now.helping }, { "after", now.after }, { "calls", now.calls }, { "out", now.out }, { "people", now.people },
                        { "animals", now.animals }, { "ours", now.ours }, { "riding", riding }, { "following", Homies::DebugCount(true) }, { "about", Homies::DebugCount(false) },
                        { "help", SaHud::DebugHelp() } };
                });

            SkseTestKit::AddCommand("asr.stroll", "",
                "Every homie standing about is due a stroll now (one in four of a group at a time sets off); answers with who strolls and how many did",
                [](Call&) -> Json {
                    Homies::DebugStrollNow();
                    const auto feet = Homies::DebugFeetNow();
                    return JsonObject{ { "strolling", feet.strolling }, { "strolls", feet.strolls }, { "about", Homies::DebugCount(false) } };
                });

            SkseTestKit::AddCommand("asr.crewstats", "[reset=<bool>]",
                "The crew's counters since the last reset: Skyrim subtitles of theirs taken off and voice handles stopped (Hush), puts "
                "of the follow package, gear taken off, and everyone a homie has had as his target (targeted, refs)",
                [](Call& a_call) -> Json {
                    const auto stats = Homies::DebugStatsOf(a_call.Flag("reset", false));
                    JsonArray  targeted;
                    int        dead = 0;
                    for (const auto id : stats.targeted) {
                        targeted.emplace_back(SkseTestKit::FormId(id));
                        auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                        dead += actor && actor->IsDead() ? 1 : 0;
                    }
                    return JsonObject{ { "hushedLines", stats.hushedLines }, { "hushedSounds", stats.hushedSounds }, { "followPuts", stats.followPuts },
                        { "gearStripped", stats.gearStripped }, { "drawnFrames", stats.drawnFrames }, { "fistsFrames", stats.fistsFrames },
                        { "unwaited", stats.unwaited }, { "shots", stats.shots }, { "hits", stats.hits },
                        { "hitShare", stats.shots ? Round(static_cast<double>(stats.hits) / stats.shots, 0.01) : 0.0 }, { "targetedDead", dead }, { "targeted", std::move(targeted) }, { "following", Homies::DebugCount(true) },
                        { "about", Homies::DebugCount(false) }, { "immortal", Homies::Immortal() } };
                });

            SkseTestKit::AddCommand("asr.crewleft", "[metres=<m>] [make=<bool>]",
                "Actors made from the homies' soldier within metres (default 150) of the player that the crew doesn't track (strays, refs; "
                "frozen: their AI off; leftovers: in the player's faction or named a homie), and how many such homies were taken out so far "
                "(taken). make=true first makes a homie 3 m ahead and forgets him, as a save could leave one",
                [](Call& a_call) -> Json {
                    auto*       player = RE::PlayerCharacter::GetSingleton();
                    std::string made;
                    if (a_call.Flag("make", false)) {
                        auto* actor = Homies::DebugMakeLeftover(player);
                        if (!actor) {
                            throw Error("no homie could be made");
                        }
                        made = SkseTestKit::FormId(actor->GetFormID());
                    }
                    const auto left = Homies::DebugLeftoversOf(player, static_cast<float>(a_call.Number("metres", 150.0)));
                    JsonArray  strays;
                    for (const auto id : left.strays) {
                        strays.emplace_back(SkseTestKit::FormId(id));
                    }
                    return JsonObject{ { "strays", static_cast<int>(left.strays.size()) }, { "frozen", left.frozen }, { "leftovers", left.leftovers },
                        { "taken", left.taken }, { "made", made }, { "about", Homies::DebugCount(false) }, { "refs", std::move(strays) } };
                });

            SkseTestKit::AddCommand("asr.foe", "<ref>",
                "Why the crew shoots an actor or not (Crew::IsFoe's inputs, its combat target, and each follower's distance, sight and range)",
                [](Call& a_call) -> Json {
                    auto* ref = SkseTestKit::FindRef(a_call.Text("ref"));
                    auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                    if (!actor) {
                        throw Error("ref is an actor");
                    }
                    const auto info = Homies::DebugFoe(RE::PlayerCharacter::GetSingleton(), actor);
                    JsonArray  followers;
                    for (const auto& f : info.followers) {
                        followers.emplace_back(JsonObject{ { "ref", SkseTestKit::FormId(f.id) }, { "metres", Round(f.metres, 0.1) }, { "sight", f.sight },
                            { "mayShoot", f.mayShoot }, { "weapon", f.weapon } });
                    }
                    return JsonObject{ { "ref", SkseTestKit::FormId(actor->GetFormID()) }, { "dead", actor->IsDead() }, { "foe", info.foe }, { "hostile", info.hostile },
                        { "fightsUs", info.fightsUs }, { "fleeing", info.fleeing }, { "animal", info.animal }, { "aggressive", info.aggressive },
                        { "combatTarget", info.combatTarget ? SkseTestKit::FormId(info.combatTarget) : std::string() }, { "metres", Round(info.metres, 0.1) },
                        { "followers", std::move(followers) } };
                });

            SkseTestKit::AddTarget("asr.free", "<n>", "The nth (from 0) nearest homie standing about (not of the crew): where he is, facing his way",
                [](std::string_view a_index) -> SkseTestKit::Place {
                    const auto n = WholeNumber(a_index);
                    auto*      actor = n ? Homies::DebugFree(RE::PlayerCharacter::GetSingleton(), static_cast<int>(*n)) : nullptr;
                    if (!actor) {
                        throw Error(std::format("no homie stands about as asr.free:{}", a_index));
                    }
                    const auto at = actor->GetPosition();
                    JsonObject details{ { "ref", SkseTestKit::FormId(actor->GetFormID()) } };
                    AddProbe(details, actor);
                    return SkseTestKit::Place{ .x = at.x, .y = at.y, .z = at.z, .heading = actor->GetAngleZ(), .root = actor->Get3D(), .details = std::move(details) };
                });

            SkseTestKit::AddTask("asr.crew", "[recruit=<n>] [thanes=<n>] [dismiss=<bool>]",
                "The Grove Street crew: plays as a Thane of thanes (1) holds (-1: the titles the game has), waits for the spots round CJ to fill, has the recruit (2) nearest "
                "homies join and answers once they follow, with each follower's reference (refs, for record start) and what he carries and "
                "runs (gear, hands, weaponDrawn, followPackage, canTalk, rides, target)",
                [](Call& a_call) -> Step {
                    RequireCj();
                    if (a_call.Flag("dismiss", false)) {
                        Homies::DebugDismissAll();  // a scenario's crew from scratch: the one an earlier scenario left sent off
                    }
                    const int recruit = static_cast<int>(a_call.Number("recruit", 2.0));
                    Homies::DebugThanes(static_cast<int>(a_call.Number("thanes", 1.0)));
                    g_homies = {};
                    a_call.DefaultTimeout(40.0);
                    auto joined = std::make_shared<std::optional<int>>();
                    return [recruit, joined](Call& a_call) -> std::optional<Json> {
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        if (!*joined) {
                            // The spots near CJ fill first, also where the camera looks (a spot fills out of view, and
                            // after another scenario the camera may face the stables: the nearest homies would be
                            // the gate's, 58 m off, and the regroup would leave them 18 m behind CJ).
                            if (recruit > 0 && (a_call.Frames() == 0 || (Homies::DebugCount(false) < recruit && a_call.Frames() % 120 == 0))) {
                                Homies::DebugFresh();
                            }
                            if (recruit > 0 && a_call.Seconds() < 1.5) {
                                return std::nullopt;
                            }
                            if (Homies::DebugCount(false) < recruit && a_call.Seconds() < 25.0) {
                                return std::nullopt;  // the spots fill out of view, a few seconds after the Thane read
                            }
                            *joined = Homies::DebugRecruit(player, recruit);
                        }
                        if (Homies::DebugCount(true) < **joined && a_call.Seconds() < 35.0) {
                            return std::nullopt;
                        }
                        JsonArray   followers;
                        std::string refs;
                        int         riding = 0;
                        // The followers: the loaded homies on the player's team (Homies' Join makes them teammates).
                        if (auto* processes = RE::ProcessLists::GetSingleton()) {
                            for (auto& handle : processes->highActorHandles) {
                                auto actor = handle.get();
                                if (actor && Homies::IsHomie(actor.get()) && actor->IsPlayerTeammate() && !actor->IsDead()) {
                                    const auto ref = SkseTestKit::FormId(actor->GetFormID());
                                    refs += (refs.empty() ? "" : ",") + ref;
                                    JsonObject follower{ { "ref", ref }, { "distance", Round(actor->GetPosition().GetDistance(player->GetPosition()), 1.0) } };
                                    AddProbe(follower, actor.get());
                                    riding += Homies::DebugProbeOf(actor.get()).rides ? 1 : 0;
                                    followers.emplace_back(std::move(follower));
                                }
                            }
                        }
                        return JsonObject{ { "about", Homies::DebugCount(false) }, { "joined", **joined }, { "following", Homies::DebugCount(true) },
                            { "followers", std::move(followers) }, { "riding", riding }, { "refs", refs } };
                    };
                });

            // The followers as targets, so a scenario file can record them (their references are made at run time):
            // asr.homie:0 is the follower with the lowest form id. A target is sampled for its place alone, so its details
            // carry what the recorder reads of a reference's character controller (want, got, obstacle: asked for over 30
            // units/s and moving at under half of it), its AI package and whether it fights.
            SkseTestKit::AddTarget("asr.homie", "<n>",
                "The nth (from 0) of CJ's crew following him, by form id when first asked for (the same homie after that, until asr.crew): "
                "where he is, facing his way",
                [](std::string_view a_index) -> SkseTestKit::Place {
                    const auto n = WholeNumber(a_index);
                    if (!n || *n >= g_homies.size()) {
                        throw Error(std::format("asr.homie:<n>, n from 0 to {}", g_homies.size() - 1));
                    }
                    auto& pinned = g_homies[*n];
                    if (!pinned) {
                        std::vector<RE::Actor*> crew;
                        if (auto* processes = RE::ProcessLists::GetSingleton()) {
                            for (auto& handle : processes->highActorHandles) {
                                auto actor = handle.get();
                                if (actor && Homies::IsHomie(actor.get()) && actor->IsPlayerTeammate() && !actor->IsDead()) {
                                    crew.push_back(actor.get());
                                }
                            }
                        }
                        std::sort(crew.begin(), crew.end(), [](const RE::Actor* a, const RE::Actor* b) { return a->GetFormID() < b->GetFormID(); });
                        if (*n >= crew.size()) {
                            throw Error(std::format("{} follow CJ: no asr.homie:{}", crew.size(), *n));
                        }
                        pinned = crew[*n]->GetFormID();
                    }
                    auto* actor = RE::TESForm::LookupByID<RE::Actor>(pinned);
                    if (!actor || !actor->Is3DLoaded()) {
                        throw Error(std::format("asr.homie:{} ({}) isn't loaded any more", *n, SkseTestKit::FormId(pinned)));
                    }
                    const auto at = actor->GetPosition();
                    JsonObject details{ { "ref", SkseTestKit::FormId(actor->GetFormID()) }, { "following", actor->IsPlayerTeammate() },
                        { "dead", actor->IsDead() }, { "combat", actor->IsInCombat() } };
                    if (auto* package = actor->GetCurrentPackage()) {
                        details.Set("package", static_cast<int>(package->packData.packType.get()));
                    }
                    AddProbe(details, actor);
                    if (auto* controller = actor->GetCharController()) {
                        RE::NiPoint3 velocity;
                        actor->GetLinearVelocity(velocity);
                        const auto*  out = reinterpret_cast<const float*>(&controller->outVelocity);
                        const double want = std::hypot(out[0], out[1]) * RE::bhkWorld::GetWorldScaleInverse();
                        const double got = std::hypot(velocity.x, velocity.y);
                        details.Set("want", Round(want, 0.1));
                        details.Set("got", Round(got, 0.1));
                        details.Set("obstacle", want > 30.0 && got < 0.5 * want);
                    }
                    return SkseTestKit::Place{ .x = at.x, .y = at.y, .z = at.z, .heading = actor->GetAngleZ(), .root = actor->Get3D(), .details = std::move(details) };
                });
#endif
        }

        // AhShitRim's in-game tests (scenarios/README.md): each a scenario whose rows go to
        // skytest run's CSV; the game logic is in skse/src/debug/ (HitTest, LoadTest, StreamTest) and Missions.
        void AddTests()
        {
            SkseTestKit::AddScenario("asr.hits", "[bust=<bool>] [seconds=<s>]",
                "The hit test: with CJ in a vehicle (asr.spawn 495 in=true), a giant and two guards set on him (or two stars with bust=true, "
                "so a guard runs to the door to bust him) for seconds (90) of game time; a row every 2 s (car and player health, in the car, "
                "wasted, busted), then the attackers go and the stars are cleared",
                [](Call& a_call) -> Step {
                    const double seconds = a_call.Number("seconds", 90.0);
                    if (seconds < 1.0 || seconds > 1800.0) {
                        throw Error("seconds is 1 to 1800");
                    }
                    if (const auto refusal = HitTest::Begin(a_call.Flag("bust", false), static_cast<float>(seconds)); !refusal.empty()) {
                        throw Error(refusal);
                    }
                    a_call.DefaultTimeout(seconds * 2.0 + 60.0);  // game seconds: a pausing menu stops them
                    return [](Call& a_call) -> std::optional<Json> {
                        while (const auto s = HitTest::NextSample()) {
                            a_call.Row(JsonObject{ { "seconds", s->seconds }, { "carHealth", s->carHealth }, { "playerHealth", s->playerHealth },
                                { "inCar", s->inCar }, { "wasted", s->wasted }, { "busted", s->busted } });
                        }
                        if (HitTest::Running()) {
                            return std::nullopt;
                        }
                        const auto& r = HitTest::Last();
                        if (!r.done) {
                            throw Error(r.stopped.empty() ? "the hit test was stopped before its end" : r.stopped);
                        }
                        return JsonObject{ { "seconds", r.seconds }, { "attackers", r.attackers }, { "carStart", r.carStart }, { "carMin", r.carMin },
                            { "carEnd", r.carEnd }, { "carLost", r.carStart - r.carMin },
                            { "playerMin", r.playerMin }, { "inCarAtEnd", r.inCarAtEnd }, { "wasted", r.wasted }, { "busted", r.busted } };
                    };
                });

            SkseTestKit::AddScenario("asr.load", "<save> <scenario> [saveAs=<name>]",
                "One cycle of the load test: loads the save (Saves/<save>.ess) through the console's load, lets it settle, hands the player to "
                "San Andreas, then the scenario (" + LoadTest::Scenarios() + "); a row per step. saveAs saves the settled game under that name "
                "first. scripts/load-test.ps1 runs hundreds",
                [](Call& a_call) -> Step {
                    LoadTest::Stop();  // a cycle whose request went away
                    if (const auto refusal = LoadTest::Begin(a_call.Text("save"), a_call.Text("scenario"), a_call.Text("saveAs")); !refusal.empty()) {
                        throw Error(refusal);
                    }
                    a_call.DefaultTimeout(180.0);
                    return [save = a_call.Text("save"), scenario = a_call.Text("scenario")](Call& a_call) -> std::optional<Json> {
                        while (const auto note = LoadTest::NextNote()) {
                            a_call.Row(JsonObject{ { "time", note->time }, { "seconds", note->seconds }, { "what", note->what } });
                        }
                        if (LoadTest::Done()) {
                            return JsonObject{ { "save", save }, { "scenario", scenario }, { "cj", PlayerSync::DebugOwned() } };
                        }
                        if (!LoadTest::Running()) {
                            throw Error("the cycle was stopped");
                        }
                        // The player died and Skyrim had no save to load: the cycle would wait for nothing.
                        if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::MainMenu::MENU_NAME) && a_call.Seconds() > 5.0) {
                            LoadTest::Stop();
                            throw Error("Skyrim is back at its main menu (the player died?)");
                        }
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddScenario("asr.stream", "<speed> [heading=<degrees>] [height=<metres>] [seconds=<s>]",
                "The stream test: carries the player (Skyrim's: asr.cj on=false first) in a straight line at speed m/s, heading degrees from "
                "north (0), height metres up (30), for seconds (60); a row a second (frames, the worst frame, the land loaded under and ahead), "
                "the whole flight as the answer",
                [](Call& a_call) -> Step {
                    const double seconds = a_call.Number("seconds", 60.0);
                    if (const auto refusal = StreamTest::Begin(static_cast<float>(a_call.Number("speed")), static_cast<float>(a_call.Number("heading", 0.0)),
                            static_cast<float>(a_call.Number("height", 30.0)), static_cast<float>(seconds));
                        !refusal.empty()) {
                        throw Error(refusal);
                    }
                    a_call.DefaultTimeout(seconds * 2.0 + 60.0);
                    return [](Call& a_call) -> std::optional<Json> {
                        while (const auto s = StreamTest::NextSecond()) {
                            a_call.Row(DescribeSecond(*s));
                        }
                        if (StreamTest::Running()) {
                            return std::nullopt;
                        }
                        const auto total = StreamTest::Total();
                        if (!total) {
                            throw Error("the stream test was stopped before its end");
                        }
                        return DescribeSecond(*total);
                    };
                });

            SkseTestKit::AddTask("asr.intro", "",
                "CJ's intro line, as if Ralof's line in the cart had just ended; answers once San Andreas was given the cue to play it",
                [](Call& a_call) -> Step {
                    const auto before = Missions::DebugShown().cues;
                    Missions::TestIntro();
                    a_call.DefaultTimeout(10.0);
                    return [before](Call&) -> std::optional<Json> {
                        const auto& shown = Missions::DebugShown();
                        if (shown.cues == before) {
                            return std::nullopt;
                        }
                        return JsonObject{ { "cue", CueName(shown.cue) }, { "cj", PlayerSync::DebugOwned() } };
                    };
                });

            SkseTestKit::AddTask("asr.quest", "<command...>",
                "Runs a console command (setstage MQ103 10, completequest MQ103) and answers once San Andreas's HUD shows what Skyrim announced: "
                "the mission title or mission passed, with the quest's name and the cue it started",
                [](Call& a_call) -> Step {
                    const auto before = Missions::DebugShown();
                    RunConsole(a_call.Text("command"));
                    a_call.DefaultTimeout(20.0);
                    return [before](Call&) -> std::optional<Json> {
                        const auto& shown = Missions::DebugShown();
                        if (shown.steps == before.steps) {
                            return std::nullopt;
                        }
                        return JsonObject{ { "shown", shown.last }, { "name", shown.name },
                            { "cue", shown.cues != before.cues ? Json(CueName(shown.cue)) : Json() }, { "cj", PlayerSync::DebugOwned() } };
                    };
                });
        }

        // ---- The controller checks (scenarios/pad-*.json): CJ's pose, and what changed between two steps ----
        //
        // The kit's pad, stick and mouse commands feed Skyrim's input queue; these read back what San Andreas made of it.

        double Degrees(float a_radians) { return a_radians * 180.0 / std::numbers::pi; }

        // a_to - a_from, -180 to 180 degrees.
        double Turned(float a_from, float a_to)
        {
            double d = Degrees(a_to - a_from);
            while (d > 180.0) {
                d -= 360.0;
            }
            while (d < -180.0) {
                d += 360.0;
            }
            return d;
        }

        double KmH(const float (&a_velocity)[3]) { return std::hypot(a_velocity[0], a_velocity[1]) * Pose::kMetersPerUnit * 3.6; }

        // Which way CJ faces: his vehicle's heading in one, else his body's (radians, Skyrim's: 0 north, clockwise).
        float Facing(const Protocol::PlayerState& a_pose) { return (a_pose.flags & Protocol::kPlayerInVehicle) ? a_pose.vehicleHeading : a_pose.heading; }

        // His speed along the way he faces, km/h: below 0 reversing.
        double Ahead(const Protocol::PlayerState& a_pose)
        {
            const float h = Facing(a_pose);
            return (a_pose.velocity[0] * std::sin(h) + a_pose.velocity[1] * std::cos(h)) * Pose::kMetersPerUnit * 3.6;
        }

        // Skyrim's menus a pad opens, by name, those open now.
        JsonArray OpenMenus()
        {
            static constexpr std::string_view kMenus[] = { RE::TweenMenu::MENU_NAME, RE::JournalMenu::MENU_NAME, RE::SleepWaitMenu::MENU_NAME,
                RE::DialogueMenu::MENU_NAME, RE::MapMenu::MENU_NAME, RE::InventoryMenu::MENU_NAME, RE::MagicMenu::MENU_NAME, RE::StatsMenu::MENU_NAME,
                RE::FavoritesMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME, RE::BarterMenu::MENU_NAME, RE::MessageBoxMenu::MENU_NAME,
                RE::Console::MENU_NAME, RE::CraftingMenu::MENU_NAME };
            JsonArray open;
            if (auto* ui = RE::UI::GetSingleton()) {
                for (const auto name : kMenus) {
                    if (ui->IsMenuOpen(name)) {
                        open.emplace_back(std::string(name));
                    }
                }
            }
            return open;
        }

        // The pitch of the vehicle CJ drives, degrees (its nose up above 0: a wheelie; down below: a stoppie), from its frame;
        // nullopt on foot.
        std::optional<double> VehiclePitch()
        {
            for (std::uint32_t i = 0; i < Protocol::kVehicleMax; i++) {
                Protocol::BodyState v{};
                if (LinkService::Get().ReadVehicle(i, v) && (v.flags & Protocol::kBodyValid) && (v.flags & Protocol::kBodyDriven) &&
                    v.handover == PlayerSync::DebugHandover()) {
                    const auto& q = v.vehicleFrame.rotation;  // x, y, z, w; its Y axis is forward
                    const double forwardZ = 2.0 * (q[1] * q[2] + q[3] * q[0]);
                    return Degrees(static_cast<float>(std::asin(std::clamp(forwardZ, -1.0, 1.0))));
                }
            }
            return std::nullopt;
        }

        Json DescribePose(const Protocol::PlayerState& a_pose)
        {
            const bool inVehicle = (a_pose.flags & Protocol::kPlayerInVehicle) != 0;
            return JsonObject{ { "onFoot", !inVehicle }, { "inVehicle", inVehicle }, { "vehicleModel", inVehicle ? Json(a_pose.vehicleModel) : Json() },
                { "gettingInOut", (a_pose.flags & Protocol::kPlayerGettingInOut) != 0 }, { "grounded", (a_pose.flags & Protocol::kPlayerGrounded) != 0 },
                { "crouching", (a_pose.flags & Protocol::kPlayerCrouching) != 0 }, { "at", Point(a_pose.offset) }, { "speed", Round(KmH(a_pose.velocity), 0.1) },
                { "ahead", Round(Ahead(a_pose), 0.1) }, { "heading", Round(Degrees(Facing(a_pose)), 0.1) }, { "view", Round(Degrees(a_pose.viewHeading), 0.1) },
                { "pitch", Round(Degrees(a_pose.viewPitch), 0.1) }, { "weapon", a_pose.weaponType },
                { "aiming", (a_pose.weaponFlags & Protocol::kWeaponAiming) != 0 }, { "shots", a_pose.shots }, { "cameraMode", a_pose.cameraMode },
                { "radio", a_pose.radioStation } };
        }

        // asr.mark's pose and when, and asr.since's and asr.watch's results kept by name for vs=.
        struct Mark
        {
            Protocol::PlayerState                 pose{};
            std::chrono::steady_clock::time_point at{};
            std::uint32_t                         handover = 0;
            RE::FormID                            gunTarget = 0;  // the pad's gun lock (LockOn), 0 for none
            int                                   padCheats = 0;  // console cheat sequences finished on the pad so far
        };
        std::optional<Mark>         g_mark;
        std::optional<double>       g_markCamera;  // Skyrim's camera's heading at asr.mark, degrees

        // Skyrim's camera's heading now, degrees (0 north, clockwise): AhShitRim puts it where San Andreas's camera is,
        // so it shows what San Andreas's camera does that CJ's view heading doesn't (a vehicle's look behind).
        std::optional<double> CameraHeading()
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* root = camera ? camera->cameraRoot.get() : nullptr;
            if (!root) {
                return std::nullopt;
            }
            const auto& m = root->world.rotate;
            return std::atan2(m.entry[0][1], m.entry[1][1]) * 180.0 / std::numbers::pi;  // its forward, the Y axis
        }
        std::map<std::string, Json> g_kept;

        Mark TakeMark()
        {
            const auto pose = CjPose();
            if (!pose) {
                throw Error("San Andreas has no pose of CJ for this handover (asr.cj first, or wait for it)");
            }
            return Mark{ .pose = *pose, .at = std::chrono::steady_clock::now(), .handover = PlayerSync::DebugHandover(), .gunTarget = LockOn::DebugGunTarget(),
                .padCheats = PlayerSync::DebugPadCheats() };
        }

        // Since a_mark: seconds, metres moved (on the ground's plane) and climbed, degrees the camera turned (either way:
        // turnedBy) and pitched and CJ or his vehicle turned (bodyTurned), shots fired, the speed now (ahead: along the way
        // he faces), the weapon and radio station then and now.
        // The pad's gun lock's target as a form id, null for none.
        Json GunTarget(RE::FormID a_id) { return a_id ? Json(SkseTestKit::FormId(a_id)) : Json(); }

        JsonObject Since(const Mark& a_mark, const Protocol::PlayerState& a_now)
        {
            const auto gunTarget = LockOn::DebugGunTarget();
            const float dx = a_now.offset[0] - a_mark.pose.offset[0], dy = a_now.offset[1] - a_mark.pose.offset[1];
            return JsonObject{ { "seconds", Round(std::chrono::duration<double>(std::chrono::steady_clock::now() - a_mark.at).count()) },
                { "moved", Round(std::hypot(dx, dy) * Pose::kMetersPerUnit) },
                { "climbed", Round((a_now.offset[2] - a_mark.pose.offset[2]) * Pose::kMetersPerUnit) },
                { "turned", Round(Turned(a_mark.pose.viewHeading, a_now.viewHeading), 0.1) },
                { "turnedBy", Round(std::abs(Turned(a_mark.pose.viewHeading, a_now.viewHeading)), 0.1) },
                { "bodyTurned", Round(Turned(Facing(a_mark.pose), Facing(a_now)), 0.1) },
                { "pitched", Round(Turned(a_mark.pose.viewPitch, a_now.viewPitch), 0.1) },
                { "shots", static_cast<std::uint16_t>(a_now.shots - a_mark.pose.shots) }, { "speed", Round(KmH(a_now.velocity), 0.1) },
                { "ahead", Round(Ahead(a_now), 0.1) }, { "weaponFrom", a_mark.pose.weaponType }, { "weapon", a_now.weaponType },
                { "weaponChanged", a_now.weaponType != a_mark.pose.weaponType }, { "radioFrom", a_mark.pose.radioStation },
                { "radio", a_now.radioStation }, { "radioChanged", a_now.radioStation != a_mark.pose.radioStation },
                { "gunTargetFrom", GunTarget(a_mark.gunTarget) }, { "gunTarget", GunTarget(gunTarget) }, { "gunTargetChanged", gunTarget != a_mark.gunTarget },
                { "padCheats", PlayerSync::DebugPadCheats() - a_mark.padCheats } };
        }

        // keep=<name> keeps a_result; vs=<name> adds "vs": each of its numbers over the same one in the result kept as that
        // name (0 over 0 is 1, anything else over 0 null).
        void Compare(JsonObject& a_result, Call& a_call)
        {
            if (const auto keep = a_call.Text("keep"); !keep.empty()) {
                g_kept[keep] = Json(a_result);
            }
            const auto vs = a_call.Text("vs");
            if (vs.empty()) {
                return;
            }
            const auto kept = g_kept.find(vs);
            if (kept == g_kept.end()) {
                throw Error(std::format("nothing kept as {} (an earlier asr.since or asr.watch with keep={})", vs, vs));
            }
            JsonObject ratios;
            for (const auto& [key, value] : a_result) {
                const auto* other = kept->second.Find(key);
                if (!value.IsNumber() || !other || !other->IsNumber()) {
                    continue;
                }
                const double a = value.AsNumber(), b = other->AsNumber();
                ratios[key] = b != 0.0 ? Json(Round(a / b, 0.001)) : a == 0.0 ? Json(1.0) : Json();
            }
            a_result["vs"] = Json(std::move(ratios));
        }

        void AddPadChecks()
        {
            SkseTestKit::AddCommand("asr.pose", "",
                "CJ as San Andreas has him now: on foot or in a vehicle (its model), getting in or out, grounded, crouching, where (units from the "
                "handover's anchor), speed (km/h; ahead: along the way he faces), his (or his vehicle's) and the camera's heading and the camera's pitch (degrees), weapon, aiming, shots, radio "
                "station; the pad's gun lock's target (gunTarget, a form id, null for none); console cheat sequences finished on the pad (padCheats); the pitch of the vehicle he drives (vehiclePitch, degrees, nose up above 0); whether San Andreas has the player, and "
                "Skyrim's open menus",
                [](Call&) -> Json {
                    const auto pose = CjPose();
                    Json       out = pose ? DescribePose(*pose) : Json(JsonObject{});
                    out["cj"] = PlayerSync::DebugOwned();
                    out["posed"] = pose.has_value();
                    out["gunTarget"] = GunTarget(LockOn::DebugGunTarget());
                    out["padCheats"] = PlayerSync::DebugPadCheats();
                    if (const auto pitch = VehiclePitch()) {
                        out["vehiclePitch"] = Round(*pitch, 0.1);
                    }
                    out["menus"] = Json(OpenMenus());
                    return out;
                });

            SkseTestKit::AddTask("asr.menus", "[close=<bool>]",
                "Skyrim's menus a pad opens that are open now (as asr.pose's menus); close=true closes them first, as their own close does "
                "(a run that stopped early leaves one open, and a menu pauses San Andreas), answering once they're gone",
                [](Call& a_call) -> Step {
                    if (a_call.Flag("close", false)) {
                        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                            for (const auto& menu : OpenMenus()) {
                                queue->AddMessage(menu.AsString(), RE::UI_MESSAGE_TYPE::kHide, nullptr);
                            }
                        }
                    }
                    a_call.DefaultTimeout(5.0);
                    return [close = a_call.Flag("close", false)](Call&) -> std::optional<Json> {
                        auto open = OpenMenus();
                        if (close && !open.empty()) {
                            return std::nullopt;
                        }
                        return JsonObject{ { "menus", Json(std::move(open)) } };
                    };
                });

            SkseTestKit::AddCommand("asr.salog", "[lines] [match=<regex>]",
                "The last lines (default 20) of San Andreas's AhShitRim.log, only those matching when match= is given, as the kit's log does for Skyrim's; "
                "for what only San Andreas says (the line CJ has said: 'scenes: CJ shouts (...), bank 700 sound 63')",
                [](Call& a_call) -> Json {
                    const auto path = SaLogPath();
                    if (path.empty()) {
                        throw Error("San Andreas isn't attached to the link: no log to read");
                    }
                    std::ifstream in(path, std::ios::binary);
                    if (!in) {
                        throw Error(std::format("can't read {}", path.string()));
                    }
                    std::vector<std::string> lines;
                    for (std::string line; std::getline(in, line);) {
                        if (!line.empty() && line.back() == '\r') {
                            line.pop_back();
                        }
                        lines.push_back(std::move(line));
                    }
                    const auto count = static_cast<std::size_t>((std::max)(1.0, a_call.Number("lines", 20.0)));
                    std::optional<std::regex> pattern;
                    if (a_call.Has("match")) {
                        try {
                            pattern = std::regex(a_call.Text("match"), std::regex::ECMAScript);
                        } catch (const std::regex_error& e) {
                            throw Error(std::format("bad match regex: {}", e.what()));
                        }
                    }
                    JsonArray out;
                    for (auto it = lines.rbegin(); it != lines.rend() && out.size() < count; ++it) {
                        if (!pattern || std::regex_search(*it, *pattern)) {
                            out.emplace_back(*it);
                        }
                    }
                    std::ranges::reverse(out);
                    return JsonObject{ { "file", path.string() }, { "lines", Json(std::move(out)) } };
                });

            SkseTestKit::AddCommand("asr.equipshout", "<form>",
                "Equips a shout the player knows (its form id, hex) as its power, as the favourites menu does; the console has no command for it",
                [](Call& a_call) -> Json {
                    const auto text = a_call.Text("form");
                    RE::FormID id = 0;
                    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), id, 16);
                    auto*      shout = error == std::errc{} ? RE::TESForm::LookupByID<RE::TESShout>(id) : nullptr;
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    if (!shout || !player) {
                        throw Error(std::format("'{}' isn't a shout", text));
                    }
                    RE::ActorEquipManager::GetSingleton()->EquipShout(player, shout);
                    auto*     power = player->GetActorRuntimeData().selectedPower;
                    JsonArray words;  // for the console's teachword and unlockword
                    for (const auto& variation : shout->variations) {
                        if (variation.word) {
                            words.push_back(Json(std::format("{:X}", variation.word->GetFormID())));
                        }
                    }
                    return JsonObject{ { "shout", shout->GetName() }, { "equipped", power == shout }, { "words", Json(std::move(words)) } };
                });

            SkseTestKit::AddCommand("asr.activation", "",
                "What E would act on now: the target (its form id, whether the crosshair is on it, its prompt) and every candidate round CJ "
                "(form id, name, kind: person, body, furniture, item, other)",
                [](Call&) -> Json {
                    const auto debug = Activation::Debug();
                    JsonArray  candidates;
                    for (const auto& c : debug.candidates) {
                        candidates.push_back(JsonObject{ { "id", std::format("{:08X}", c.id) }, { "name", c.name }, { "kind", std::string(c.kind) },
                            { "enter", c.enter }, { "leave", c.leave },
                            { "box", std::format("{:.0f},{:.0f},{:.0f} half {:.1f},{:.1f},{:.1f}", c.box[0], c.box[1], c.box[2], c.box[3], c.box[4], c.box[5]) } });
                    }
                    return JsonObject{ { "target", debug.target ? Json(std::format("{:08X}", debug.target)) : Json(nullptr) }, { "aimed", debug.aimed },
                        { "prompt", debug.prompt }, { "hit", debug.hit ? Json(std::format("{:08X}", debug.hit)) : Json(nullptr) },
                        { "hitDistance", debug.hitDistance }, { "hitLayer", debug.hitLayer }, { "candidates", Json(std::move(candidates)) } };
                });

            SkseTestKit::AddCommand("asr.mark", "", "Marks CJ's pose now, for asr.since", [](Call&) -> Json {
                g_mark = TakeMark();
                g_markCamera = CameraHeading();
                return DescribePose(g_mark->pose);
            });

            SkseTestKit::AddCommand("asr.since", "[keep=<name>] [vs=<name>]",
                "What changed since asr.mark: seconds, moved and climbed (metres), turned (turnedBy: either way) and pitched (degrees, the camera), "
                "bodyTurned (CJ's or his vehicle's heading), the gun lock's target then and now (gunTargetFrom, gunTarget, gunTargetChanged), console cheat sequences finished on the pad (padCheats), shots, the speed now (km/h; ahead: along the way he faces, below 0 reversing), the "
                "weapon and radio station then and now; cameraTurned (cameraTurnedBy: either way): Skyrim's camera, which follows San Andreas's (a "
                "vehicle's look behind turns it, not CJ's view). keep=<name> keeps the result, vs=<name> adds each number over the kept one's",
                [](Call& a_call) -> Json {
                    if (!g_mark) {
                        throw Error("no asr.mark yet");
                    }
                    const auto pose = CjPose();
                    if (!pose || g_mark->handover != PlayerSync::DebugHandover()) {
                        throw Error("the handover changed since asr.mark (or San Andreas has no pose of CJ): mark again");
                    }
                    auto out = Since(*g_mark, *pose);
                    if (const auto now = CameraHeading(); now && g_markCamera) {
                        double d = *now - *g_markCamera;
                        d -= 360.0 * std::round(d / 360.0);
                        out["cameraTurned"] = Round(d, 0.1);
                        out["cameraTurnedBy"] = Round(std::abs(d), 0.1);
                    }
                    Compare(out, a_call);
                    return out;
                });

            SkseTestKit::AddTask("asr.watch", "[seconds] [keep=<name>] [vs=<name>]",
                "Watches CJ for seconds (1) from now and answers with asr.since's numbers over that time and their peaks: the most he rose "
                "above where he started (metres), his top and lowest speed (km/h), the lowest and highest speed along the way he faces (aheadLow, aheadHigh: below 0 reversing), the most the camera turned either way, whether he left the "
                "ground, and the menus that were open; in a vehicle the most its nose went up and down from where it was when the watch started (pitchUp, pitchDown, degrees). keep= and vs= as asr.since",
                [](Call& a_call) -> Step {
                    const double seconds = a_call.Number("seconds", 1.0);
                    if (seconds <= 0.0 || seconds > 600.0) {
                        throw Error("seconds is up to 600");
                    }
                    a_call.DefaultTimeout(seconds + 10.0);
                    struct Watch
                    {
                        Mark      mark;
                        double    rose = 0.0;
                        double    top = 0.0;
                        double    low = 1e9;
                        double    aheadLow = 1e9;   // the speed along the way he faces, its lowest and highest (km/h)
                        double    aheadHigh = -1e9;
                        double    left = 0.0;
                        double    right = 0.0;
                        double    pitchUp = -1e9;    // the driven vehicle's pitch, its highest and lowest, from where it started
                        double    pitchDown = 1e9;
                        std::optional<double> pitchFrom;
                        bool      airborne = false;
                        JsonArray menus;
                    };
                    auto watch = std::make_shared<Watch>(Watch{ .mark = TakeMark() });
                    return [watch, seconds](Call& a_call) -> std::optional<Json> {
                        const auto pose = CjPose();
                        if (!pose || watch->mark.handover != PlayerSync::DebugHandover()) {
                            throw Error("the handover changed while watching (or San Andreas lost CJ's pose)");
                        }
                        const double speed = KmH(pose->velocity);
                        const double turned = Turned(watch->mark.pose.viewHeading, pose->viewHeading);
                        watch->rose = (std::max)(watch->rose, static_cast<double>(pose->offset[2] - watch->mark.pose.offset[2]) * Pose::kMetersPerUnit);
                        watch->top = (std::max)(watch->top, speed);
                        watch->low = (std::min)(watch->low, speed);
                        watch->aheadLow = (std::min)(watch->aheadLow, Ahead(*pose));
                        watch->aheadHigh = (std::max)(watch->aheadHigh, Ahead(*pose));
                        watch->left = (std::min)(watch->left, turned);
                        watch->right = (std::max)(watch->right, turned);
                        watch->airborne = watch->airborne || (pose->flags & Protocol::kPlayerGrounded) == 0;
                        if (const auto pitch = VehiclePitch()) {
                            // From its pitch when the watch started, so the road's slope doesn't count.
                            if (!watch->pitchFrom) {
                                watch->pitchFrom = *pitch;
                            }
                            watch->pitchUp = (std::max)(watch->pitchUp, *pitch - *watch->pitchFrom);
                            watch->pitchDown = (std::min)(watch->pitchDown, *pitch - *watch->pitchFrom);
                        }
                        for (auto& menu : OpenMenus()) {
                            if (std::ranges::find(watch->menus, menu) == watch->menus.end()) {
                                watch->menus.push_back(std::move(menu));
                            }
                        }
                        if (a_call.Seconds() < seconds) {
                            return std::nullopt;
                        }
                        auto out = Since(watch->mark, *pose);
                        out["rose"] = Round(watch->rose);
                        out["topSpeed"] = Round(watch->top, 0.1);
                        out["lowSpeed"] = Round(watch->low, 0.1);
                        out["aheadLow"] = Round(watch->aheadLow, 0.1);
                        out["aheadHigh"] = Round(watch->aheadHigh, 0.1);
                        out["turnedLeft"] = Round(watch->left, 0.1);
                        out["turnedRight"] = Round(watch->right, 0.1);
                        out["airborne"] = watch->airborne;
                        if (watch->pitchUp > -1e8) {
                            out["pitchUp"] = Round(watch->pitchUp, 0.1);
                            out["pitchDown"] = Round(watch->pitchDown, 0.1);
                        }
                        out["menusSeen"] = Json(watch->menus);
                        Compare(out, a_call);
                        return Json(std::move(out));
                    };
                });

            // Actors for the activation and the gun lock: placed in front of San Andreas's camera, where CJ looks.
            SkseTestKit::AddCommand("asr.place", "[count] [base=<form>] [ref=<form>] [distance=<units>] [angle=<degrees>] [spread=<degrees>] [combat=<bool>] [still=<bool>] [clear=<bool>]",
                "Places count (1) actors of base (a Whiterun guard) distance (700) in front of San Andreas's camera, angle (0) degrees right of "
                "its middle, spread (25) degrees apart about that, facing CJ; combat=true sets them on the player; still=true keeps them where they're put (setdontmove: placed guards wander off, or come up to a drawn gun). ref=<form> moves that reference there instead (one, never disabled by clear=). clear=true first disables the ones placed before. Answers "
                "with their form ids",
                [](Call& a_call) -> Json {
                    static std::vector<RE::ObjectRefHandle> placed;
                    const bool clear = a_call.Flag("clear", false);
                    if (clear) {
                        for (const auto& handle : placed) {
                            if (auto ref = handle.get(); ref && !ref->IsDisabled()) {
                                ref->Disable();
                            }
                        }
                        placed.clear();
                    }
                    const double count = a_call.Number("count", clear ? 0.0 : 1.0);
                    if (count < 0.0 || count > 10.0 || count != std::floor(count)) {
                        throw Error("count is 0 to 10");
                    }
                    JsonArray ids;
                    if (count > 0.0) {
                        RequireCj();
                        auto*      player = RE::PlayerCharacter::GetSingleton();
                        const auto pose = CjPose();
                        if (!player || !pose) {
                            throw Error("no pose of CJ to place them by");
                        }
                        auto hex = [&](std::string_view a_key, std::uint32_t a_default) {
                            const auto    text = a_call.Text(a_key);
                            std::uint32_t id = a_default;
                            if (!text.empty()) {
                                const auto [end, error] = std::from_chars(text.data() + (text.starts_with("0x") ? 2 : 0), text.data() + text.size(), id, 16);
                                if (error != std::errc{} || end != text.data() + text.size()) {
                                    throw Error(std::format("{} is a form id in hex", a_key));
                                }
                            }
                            return id;
                        };
                        RE::TESObjectREFR* existing = nullptr;
                        if (a_call.Has("ref")) {
                            existing = RE::TESForm::LookupByID<RE::TESObjectREFR>(hex("ref", 0));
                            if (!existing || count != 1.0) {
                                throw Error("ref= moves one loaded reference (count 1)");
                            }
                            if (existing->IsDisabled() || existing->IsDeleted() || !existing->Is3DLoaded()) {
                                throw Error(std::format("{} is disabled, deleted or not loaded (console ref={} enable)", SkseTestKit::FormId(existing->GetFormID()),
                                    SkseTestKit::FormId(existing->GetFormID())));
                            }
                        }
                        const auto baseId = hex("base", Wanted::kHolds[0].guard);
                        auto*      base = RE::TESForm::LookupByID<RE::TESBoundObject>(baseId);
                        if (!base && !existing) {
                            throw Error(std::format("no base form {:08X}", baseId));
                        }
                        const float distance = static_cast<float>(a_call.Number("distance", 700.0));
                        const float angle = static_cast<float>(a_call.Number("angle", 0.0) * std::numbers::pi / 180.0);
                        const float spread = static_cast<float>(a_call.Number("spread", 25.0) * std::numbers::pi / 180.0);
                        const bool  combat = a_call.Flag("combat", false);
                        const bool  still = a_call.Flag("still", false);
                        const int   n = static_cast<int>(count);
                        for (int i = 0; i < n; ++i) {
                            auto ref = existing ? RE::NiPointer<RE::TESObjectREFR>(existing) : player->PlaceObjectAtMe(base, false);
                            if (!ref) {
                                throw Error("PlaceObjectAtMe failed");
                            }
                            // The pose's view heading is Skyrim's convention (0 north, clockwise).
                            const float h = pose->viewHeading + angle + (static_cast<float>(i) - static_cast<float>(n - 1) / 2.0f) * spread;
                            ref->SetPosition(player->GetPosition() + RE::NiPoint3(std::sin(h) * distance, std::cos(h) * distance, 0.0f));
                            ref->SetAngle(RE::NiPoint3(0.0f, 0.0f, h + std::numbers::pi_v<float>));  // facing CJ
                            if (auto* actor = ref->As<RE::Actor>(); actor && combat) {
                                actor->StartCombat(player);
                            }
                            if (still && ref->As<RE::Actor>()) {
                                RunConsole("setdontmove 1", ref.get());
                            }
                            if (!existing) {
                                placed.push_back(ref->GetHandle());
                            }
                            ids.emplace_back(SkseTestKit::FormId(ref->GetFormID()));
                        }
                    }
                    return JsonObject{ { "placed", std::move(ids) }, { "total", placed.size() } };
                });
        }

        // AhShitRim's commands on the kit's command pipe (docs/DEV_SETUP.md, "Test sessions").
        void AddCommands()
        {
            SkseTestKit::AddTask("asr.cj", "[on]",
                "Hands the player to San Andreas (on=true, the default) or back to Skyrim, as F10 does; answers once it's done",
                [](Call& a_call) -> Step {
                    const bool want = a_call.Flag("on", true);
                    LetGoOfHeldKey();
                    g_lampsOff = false;  // a run that stopped between asr.lamps off and on leaves nothing behind a new handover
                    g_braking.reset();
                    PlayerSync::DebugHold(std::nullopt);  // nor held pedals
                    if (want && !PlayerSync::DebugOwned() && !LinkService::Get().IsUp()) {
                        throw Error("San Andreas isn't linked (not running, or still starting): nothing to hand the player to");
                    }
                    auto wait = std::make_shared<int>(0);
                    // Done when the player is where asked and, for CJ, San Andreas has answered the handover with a pose.
                    auto done = [want]() {
                        if (PlayerSync::DebugOwned() != want) {
                            return false;
                        }
                        Protocol::PlayerState pose{};
                        return !want || (LinkService::Get().ReadPlayer(pose) && pose.handover == PlayerSync::DebugHandover());
                    };
                    return [want, wait, done](Call&) -> std::optional<Json> {
                        if (done()) {
                            return JsonObject{ { "cj", want } };
                        }
                        if (PlayerSync::DebugOwned() == want) {
                            return std::nullopt;  // handed over, San Andreas's first pose still to come
                        }
                        if ((*wait)-- > 0) {
                            return std::nullopt;
                        }
                        *wait = 120;  // a handover takes a moment: again in 2 s
                        if (!want || LinkService::Get().IsUp()) {
                            PlayerSync::DebugToggle();
                        }
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddTask("asr.spawn", "<model> [in=<bool>] [tries=<n>]",
                "Spawns a San Andreas vehicle by model id (400 to 611) where San Andreas puts a cheat's vehicle, in front of CJ; in=true puts CJ "
                "in a new one where he stands (handing him the player if he hasn't it). San Andreas spawns nothing without a flat, clear spot "
                "in front of him: with tries (1) over 1, CJ walks on a second and it's asked for again. Answers with its slot and where it is "
                "from the player",
                [](Call& a_call) -> Step {
                    const double number = a_call.Number("model");
                    if (number < 400 || number > 611 || number != std::floor(number)) {
                        throw Error("model is a San Andreas vehicle model id, 400 to 611");
                    }
                    const auto model = static_cast<std::uint16_t>(number);
                    if (!VehicleKinds::Spawnable(model) || VehicleKinds::IsGear(model)) {
                        throw Error(std::format("{} can't spawn: {}", VehicleKinds::Label(model), VehicleKinds::TraitsOf(VehicleKinds::KindOf(model)).refusal));
                    }
                    const bool in = a_call.Flag("in", false);
                    if (!in) {
                        RequireCj();
                    } else if (auto* player = RE::PlayerCharacter::GetSingleton(); !player || !player->GetParentCell() || !LinkService::Get().IsUp()) {
                        throw Error("in=true needs the player in the world and San Andreas linked");
                    }
                    const auto before = ReadSlots();
                    if (in) {
                        PlayerSync::TakeOverInVehicle(model);  // a new handover: San Andreas starts over with CJ in one
                    } else if (const auto refusal = PlayerSync::DebugSpawn(model); !refusal.empty()) {
                        throw Error(refusal);
                    }
                    const auto handover = PlayerSync::DebugHandover();
                    const int  tries = (std::max)(1, static_cast<int>(a_call.Number("tries", 1.0)));
                    a_call.DefaultTimeout(20.0 + 7.0 * (tries - 1));
                    struct Retry
                    {
                        int    tried = 1;
                        double askedAt = 0.0;
                        double walkUntil = -1.0;
                    };
                    auto retry = std::make_shared<Retry>();
                    return [model, before, in, handover, tries, retry](Call& a_call) -> std::optional<Json> {
                        if (PlayerSync::DebugHandover() != handover) {
                            throw Error("the handover changed while waiting (a load door, fast travel, F10): its vehicles are gone");
                        }
                        // Only San Andreas's answers to this handover: older poses and slots are another anchor's.
                        Protocol::PlayerState pose{};
                        if (!LinkService::Get().ReadPlayer(pose) || pose.handover != handover) {
                            return std::nullopt;
                        }
                        if (in && (!(pose.flags & Protocol::kPlayerInVehicle) || pose.vehicleModel != model)) {
                            return std::nullopt;
                        }
                        // This handover's vehicles, each slot read once.
                        std::array<std::optional<Protocol::BodyState>, Protocol::kVehicleMax> slots;
                        for (std::uint32_t slot = 0; slot < Protocol::kVehicleMax; slot++) {
                            Protocol::BodyState vehicle{};
                            if (LinkService::Get().ReadVehicle(slot, vehicle) && (vehicle.flags & Protocol::kBodyValid) && vehicle.handover == handover) {
                                slots[slot] = vehicle;
                            }
                        }
                        auto first = [&](auto a_rule) -> std::optional<std::uint32_t> {
                            for (std::uint32_t slot = 0; slot < Protocol::kVehicleMax; slot++) {
                                if (slots[slot] && a_rule(slot, *slots[slot])) {
                                    return slot;
                                }
                            }
                            return std::nullopt;
                        };
                        // in=true: the one CJ drives. Else one in a slot that was empty before, or failing that one whose
                        // model changed (San Andreas reuses the oldest slot when all are taken).
                        auto found = in ? first([](std::uint32_t, const Protocol::BodyState& a_v) { return (a_v.flags & Protocol::kBodyDriven) != 0; })
                                        : first([&](std::uint32_t a_slot, const Protocol::BodyState&) { return before[a_slot] == 0; });
                        if (!found && !in) {
                            found = first([&](std::uint32_t a_slot, const Protocol::BodyState& a_v) { return a_v.model != before[a_slot]; });
                        }
                        if (!found) {
                            // San Andreas answers in a few frames; when it finds no flat, clear spot in front of CJ (another
                            // vehicle in the way) it spawns nothing and only its own log says so.
                            if (!in && retry->walkUntil >= 0.0) {
                                if (a_call.Seconds() < retry->walkUntil) {
                                    PlayerSync::DebugHold(PlayerSync::DebugInput{ .moveY = 1.0f });
                                    return std::nullopt;
                                }
                                PlayerSync::DebugHold(std::nullopt);
                                retry->walkUntil = -1.0;
                                retry->askedAt = a_call.Seconds();
                                retry->tried++;
                                if (const auto refusal = PlayerSync::DebugSpawn(model); !refusal.empty()) {
                                    throw Error(refusal);
                                }
                                SKSE::log::info("test kit: asr.spawn: nothing spawned, CJ walked on and asked again ({} of {})", retry->tried, tries);
                                return std::nullopt;
                            }
                            if (!in && a_call.Seconds() - retry->askedAt > 5.0) {
                                if (retry->tried < tries) {
                                    retry->walkUntil = a_call.Seconds() + 1.0;  // a second on, then again
                                    return std::nullopt;
                                }
                                throw Error(std::format("San Andreas spawned nothing in 5 s, {} time(s): no clear spot in front of CJ? (its AhShitRim.log says why)", tries));
                            }
                            return std::nullopt;
                        }
                        const auto& vehicle = *slots[*found];
                        g_spawned = *found;
                        // Both relative to the handover's anchor: the difference is the vehicle from CJ, whom the player follows.
                        const float offset[3] = { vehicle.feet[0] - pose.offset[0], vehicle.feet[1] - pose.offset[1], vehicle.feet[2] - pose.offset[2] };
                        return JsonObject{ { "model", model }, { "label", VehicleKinds::Label(model) }, { "slot", *found },
                            { "driven", (vehicle.flags & Protocol::kBodyDriven) != 0 }, { "offset", Point(offset) },
                            { "distance", std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]) }, { "health", vehicle.health } };
                    };
                });

            SkseTestKit::AddCommand("asr.tune", "<what> <value> [which=<1|2>]",
                "Tunes the vehicle CJ drives as the \\ menu does (v41): what is colour <0..125> [which=1|2], paintjob <n|none>, on <part id> and off <part id> "
                "(San Andreas upgrade model ids, 1000 to 1193). Answers with the upgrades and paint job San Andreas reports now",
                [](Call& a_call) -> Json {
                    RequireCj();
                    const auto what = a_call.Text("what");
                    const auto value = a_call.Text("value");
                    const auto number = [&] { return static_cast<unsigned>(std::stoul(value, nullptr, 0)); };
                    if (what == "colour") {
                        PlayerSync::RequestTune(Protocol::kTuneColour, static_cast<std::uint8_t>(number()), a_call.Number("which", 1.0) == 2.0 ? 1 : 0);
                    } else if (what == "paintjob") {
                        PlayerSync::RequestTune(Protocol::kTunePaintJob, value == "none" ? Protocol::kTunePaintJobNone : static_cast<std::uint8_t>(number()));
                    } else if (what == "on" || what == "off") {
                        const auto part = number();
                        PlayerSync::RequestTune(what == "on" ? Protocol::kTunePartOn : Protocol::kTunePartOff, static_cast<std::uint8_t>(part & 0xFF),
                            static_cast<std::uint8_t>(part >> 8));
                    } else {
                        throw Error("asr.tune colour, paintjob, on or off");
                    }
                    return JsonObject{ { "asked", what + " " + value } };
                });

            SkseTestKit::AddCommand("asr.tuning", "",
                "The tuning San Andreas reports for the vehicle CJ drives (v41): its colours, the upgrade parts it wears (San Andreas model ids), its "
                "paint job (-1 none) and how many paint jobs its model has",
                [](Call&) -> Json {
                    RequireCj();
                    const auto pose = CjPose();
                    if (!pose || (pose->flags & Protocol::kPlayerInVehicle) == 0) {
                        return JsonObject{ { "driving", false } };
                    }
                    JsonArray upgrades;
                    for (const auto part : pose->vehicleUpgrades) {
                        if (part) {
                            upgrades.emplace_back(static_cast<double>(part));
                        }
                    }
                    return JsonObject{ { "driving", true }, { "model", pose->vehicleModel }, { "colour1", pose->vehicleColours[0] }, { "colour2", pose->vehicleColours[1] },
                        { "upgrades", std::move(upgrades) }, { "paintJob", pose->paintJob == Protocol::kTunePaintJobNone ? -1 : static_cast<int>(pose->paintJob) },
                        { "paintJobs", pose->paintJobs & Protocol::kPaintJobsCount },
                        { "hydraulics", (pose->paintJobs & Protocol::kPaintJobsHydraulics) != 0 } };
                });

            SkseTestKit::AddCommand("asr.menu", "[goto=<row>] [index=<n>]",
                "The \\ menu as it shows now: whether it is open, its page's title, each row (the highlighted one with a '>', a greyed one in brackets) and "
                "the help box's reason for the highlighted row if it can't be used. goto puts the highlight on the row of that name first (index: the nth "
                "row from 0), as a player scrolling to it would",
                [](Call& a_call) -> Json {
                    const auto row = a_call.Text("goto", "");
                    if (!row.empty() || a_call.Number("index", -1.0) >= 0.0) {
                        if (!DebugMenu::DebugSelect(row, static_cast<std::size_t>((std::max)(0.0, a_call.Number("index", 0.0))))) {
                            throw Error("the menu isn't open, or has no such row");
                        }
                    }
                    const auto view = DebugMenu::DebugShow();
                    JsonArray  rows;
                    for (const auto& row : view.rows) {
                        rows.emplace_back(row);
                    }
                    return JsonObject{ { "open", view.open }, { "title", view.title }, { "rows", std::move(rows) }, { "selected", view.selected },
                        { "depth", view.depth }, { "why", view.help } };
                });

            SkseTestKit::AddCommand("asr.outfit", "",
                "What CJ wears over the clothes San Andreas starts him in (v42, the \\ menu's wardrobe), as Skyrim keeps it for the co-save: each as "
                "\"<clothes part> <texture name>\" (part 0 torso, 1 hair, 2 legs, 3 shoes, 13 chains, 14 watches, 15 glasses, 16 hats), and how many "
                "clothes the install's shops list",
                [](Call&) -> Json {
                    JsonArray worn;
                    for (const auto& entry : Wardrobe::DebugOutfit()) {
                        worn.emplace_back(entry);
                    }
                    return JsonObject{ { "worn", std::move(worn) }, { "catalogue", Wardrobe::Clothes().Size() } };
                });

            SkseTestKit::AddCommand("asr.garage", "",
                "CJ's garage (v45, the \\ menu's): how many places are taken, and each taken one's number, model, colours, paint job (-1 none) and "
                "upgrade parts; who CJ should look like (character, \"CJ\" himself) and who San Andreas has him as (looksLike)",
                [](Call&) -> Json {
                    JsonArray places;
                    for (std::size_t i = 0; i < Garage::kPlaces; i++) {
                        const auto& car = Garage::All().At(i);
                        if (!car.model) {
                            continue;
                        }
                        JsonArray parts;
                        for (const auto part : car.upgrades) {
                            if (part) {
                                parts.emplace_back(static_cast<double>(part));
                            }
                        }
                        places.emplace_back(JsonObject{ { "place", i + 1 }, { "model", car.model }, { "colour1", car.colours[0] }, { "colour2", car.colours[1] },
                            { "paintJob", car.paintJob == Protocol::kTunePaintJobNone ? -1 : static_cast<int>(car.paintJob) }, { "upgrades", std::move(parts) } });
                    }
                    Protocol::PlayerState pose{};
                    const bool            posed = LinkService::Get().ReadPlayer(pose);
                    return JsonObject{ { "count", Garage::All().Count() }, { "places", std::move(places) }, { "character", Characters::LabelOf(Wardrobe::Character()) },
                        { "looksLike", posed ? Json(Characters::LabelOf(pose.character == Protocol::kSkinCj ? Characters::kNobody : pose.character)) : Json() } };
                });

            SkseTestKit::AddTask("asr.burn", "[seconds]",
                "Skyrim's fire (Flames, twice a second) on the player for seconds (3) while CJ has it: whether Skyrim's fire effect was on the "
                "player (inSkyrim), whether San Andreas had CJ on fire at any time (burned), whether he sat in a vehicle at the end, and its health "
                "then (1000 new)",
                [](Call& a_call) -> Step {
                    RequireCj();
                    struct Run
                    {
                        double next = 0.0;
                        bool   inSkyrim = false, burned = false;
                    };
                    const double seconds = a_call.Number("seconds", 3.0);
                    a_call.DefaultTimeout(seconds * 2.0 + 20.0);
                    return [seconds, run = std::make_shared<Run>()](Call& a_call) -> std::optional<Json> {
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        if (a_call.Seconds() >= run->next && a_call.Seconds() < seconds) {
                            run->next = a_call.Seconds() + 0.5;
                            if (!Projectiles::DebugFire(player)) {
                                throw Error("nobody near to cast it");
                            }
                        }
                        run->inSkyrim = run->inSkyrim || Vitals::DebugBurning(player);
                        Protocol::PlayerState pose{};
                        const bool            posed = LinkService::Get().ReadPlayer(pose) && pose.handover == PlayerSync::DebugHandover();
                        run->burned = run->burned || (posed && (pose.flags & Protocol::kPlayerOnFire) != 0);
                        if (a_call.Seconds() < seconds + 1.0) {
                            return std::nullopt;  // San Andreas's answer takes a few frames
                        }
                        const auto slot = DrivenSlot();
                        return JsonObject{ { "inSkyrim", run->inSkyrim }, { "burned", run->burned }, { "inVehicle", slot.has_value() },
                            { "carHealth", slot ? Json(g_seen[*slot].health) : Json() } };
                    };
                });

            SkseTestKit::AddCommand("asr.arms", "",
                "CJ's weapons as San Andreas reports them: the type in his hands (weapon, 0 fists), the types he carries and their rounds, in the same order",
                [](Call&) -> Json {
                    RequireCj();
                    const auto pose = CjPose();
                    if (!pose) {
                        throw Error("no pose of CJ's yet");
                    }
                    JsonArray types, rounds;
                    for (const auto& entry : pose->loadout) {
                        if (entry.type) {
                            types.emplace_back(static_cast<double>(entry.type));
                            rounds.emplace_back(static_cast<double>(entry.ammo));
                        }
                    }
                    return JsonObject{ { "weapon", pose->weaponType }, { "types", std::move(types) }, { "rounds", std::move(rounds) } };
                });

            SkseTestKit::AddCommand("asr.models", "",
                "What Skyrim has built of San Andreas's models: how many (each homie draws a copy of his own), how many textures they use and their "
                "pixels' bytes (copies share them)",
                [](Call&) -> Json {
                    const auto counts = ModelView::DebugCounts();
                    return JsonObject{ { "models", counts.models }, { "textures", counts.textures }, { "bytes", counts.textureBytes } };
                });

            SkseTestKit::AddTask("asr.give", "<weapon> [ammo=<n>]",
                "Gives CJ a weapon by San Andreas's weapon type (22 pistol, 25 shotgun, 31 M4...) with ammo rounds (default 500); answers with "
                "his loadout once San Andreas has the gift",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const double number = a_call.Number("weapon");
                    if (number < 1 || number > 46 || number != std::floor(number) || !Weapons::Carried(static_cast<std::uint8_t>(number))) {
                        throw Error("weapon is a San Andreas weapon type CJ can carry");
                    }
                    const auto type = static_cast<std::uint8_t>(number);
                    const auto rounds = static_cast<std::uint32_t>((std::max)(0.0, a_call.Number("ammo", 500.0)));
                    // What he has of it now: the answer waits for the gift on top (or the weapon itself, when he hasn't it).
                    std::optional<std::uint32_t> had;
                    for (const auto& entry : Arms::Loadout()) {
                        if (entry.type == type) {
                            had = entry.ammo;
                        }
                    }
                    Arms::Give(type, rounds);
                    a_call.DefaultTimeout(10.0);
                    return [type, had, rounds](Call&) -> std::optional<Json> {
                        JsonArray                    loadout;
                        std::optional<std::uint32_t> has;
                        for (const auto& entry : Arms::Loadout()) {
                            if (entry.type == 0) {
                                continue;
                            }
                            if (entry.type == type) {
                                has = entry.ammo;
                            }
                            loadout.emplace_back(JsonObject{ { "type", entry.type }, { "clip", entry.clip }, { "ammo", entry.ammo } });
                        }
                        const bool arrived = has && (!had || rounds == 0 || *has > *had || *has >= 99999);
                        if (!arrived) {
                            return std::nullopt;
                        }
                        return JsonObject{ { "weapon", type }, { "loadout", std::move(loadout) } };
                    };
                });

            SkseTestKit::AddCommand("asr.ground", "<x> <y> [radius] [step]",
                "Skyrim's ground height (a ray down from 400 above the player to 800 below) on a square of sample points round x, y: rows of "
                "heights, and the lowest, the highest and the steepest slope between neighbours (degrees)",
                [](Call& a_call) -> Json {
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    const auto from = player ? player->GetPosition() : RE::NiPoint3{};
                    const float x = static_cast<float>(a_call.Number("x", from.x)), y = static_cast<float>(a_call.Number("y", from.y));
                    const float radius = static_cast<float>(a_call.Number("radius", 200.0));
                    const float step = (std::max)(10.0f, static_cast<float>(a_call.Number("step", 50.0)));
                    const int   n = static_cast<int>(radius / step);
                    JsonArray   rows;
                    float       low = 1e9f, high = -1e9f, steepest = 0.0f;
                    std::vector<std::vector<float>> grid;
                    for (int j = -n; j <= n; j++) {
                        JsonArray   row;
                        std::vector<float> line;
                        for (int i = -n; i <= n; i++) {
                            const auto ground = GroundUnder({ x + i * step, y + j * step, from.z }, 400.0f, 800.0f);
                            line.push_back(ground ? *ground : std::nanf(""));
                            row.emplace_back(ground ? Json(Round(*ground, 0.1)) : Json());
                            if (ground) {
                                low = (std::min)(low, *ground);
                                high = (std::max)(high, *ground);
                            }
                        }
                        rows.emplace_back(std::move(row));
                        grid.push_back(std::move(line));
                    }
                    for (std::size_t j = 0; j < grid.size(); j++) {
                        for (std::size_t i = 0; i < grid[j].size(); i++) {
                            for (const auto& [dj, di] : { std::pair{ 0, 1 }, std::pair{ 1, 0 } }) {
                                if (j + dj < grid.size() && i + di < grid[j].size() && !std::isnan(grid[j][i]) && !std::isnan(grid[j + dj][i + di])) {
                                    const float rise = std::fabs(grid[j + dj][i + di] - grid[j][i]);
                                    steepest = (std::max)(steepest, static_cast<float>(std::atan2(rise, step) * 57.29578));
                                }
                            }
                        }
                    }
                    return JsonObject{ { "step", step }, { "low", low }, { "high", high }, { "steepest", Round(steepest, 0.1) }, { "rows", std::move(rows) } };
                });

            SkseTestKit::AddCommand("asr.night", "[hour]", "Sets the game's hour (default 23, night for the lights and the HUD clock)", [](Call& a_call) -> Json {
                const double hour = a_call.Number("hour", 23.0);
                if (hour < 0.0 || hour >= 24.0) {
                    throw Error("hour is 0 to 24");
                }
                auto* calendar = RE::Calendar::GetSingleton();
                if (!calendar || !calendar->gameHour) {
                    throw Error("no calendar yet");
                }
                calendar->gameHour->value = static_cast<float>(hour);
                return JsonObject{ { "hour", calendar->GetHour() } };
            });

            SkseTestKit::AddCommand("asr.camera", "",
                "San Andreas's camera now: its mode (eCamMode), where it is from CJ's feet (distance on the ground, height) and, in a "
                "vehicle, in the vehicle's frame from its middle (forward, right, up: forward > 0 is in front of it); its scope; and ahead: how far "
                "the rendered camera sees that way before land, a tree or a building (3000 for nothing within 3000 units)",
                [](Call&) -> Json { return CameraNow(); });

            SkseTestKit::AddTask("asr.view", "[settle=<seconds>] [untilFirstPerson=<bool>] [presses=<n>]",
                "Presses San Andreas's camera key (V, select on its pad) once, as the player would, and answers settle seconds (1.5) later "
                "with asr.camera's numbers, before (fromFeet's before the press) and changed (the camera moved more than 20 units). "
                "untilFirstPerson=true presses again every settle seconds, up to presses (6) times, until the first-person view is up "
                "(presses: how many it took), and fails when it never comes",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const double settle = a_call.Number("settle", 1.5);
                    const bool   untilFirst = a_call.Flag("untilFirstPerson", false);
                    const int    most = static_cast<int>(a_call.Number("presses", 6.0));
                    a_call.DefaultTimeout(settle * (untilFirst ? most : 1) + 10.0);
                    struct View
                    {
                        Json   before;
                        int    pressed = 0;
                        double pressedAt = -1.0;
                    };
                    auto view = std::make_shared<View>();
                    view->before = CameraNow();
                    return [=](Call& a_call) -> std::optional<Json> {
                        const double now = a_call.Seconds();
                        if (view->pressedAt < 0.0 || (now - view->pressedAt >= settle)) {
                            if (view->pressedAt >= 0.0) {
                                auto after = CameraNow();
                                const auto* first = after.AsObject().Find("firstPerson");
                                const bool  done = !untilFirst || (first && first->AsBool());
                                if (done) {
                                    PlayerSync::DebugHold(std::nullopt);
                                    const auto num = [](const Json& a_json, std::string_view a_key) {
                                        const auto* v = a_json.AsObject().Find(a_key);
                                        return v && v->IsNumber() ? v->AsNumber() : 0.0;
                                    };
                                    const double moved = std::hypot(num(after, "fromFeet") - num(view->before, "fromFeet"), num(after, "height") - num(view->before, "height"),
                                        num(after, "forward") - num(view->before, "forward"));
                                    auto& out = after.AsObject();
                                    out.Set("before", num(view->before, "fromFeet"));
                                    out.Set("changed", moved > 20.0);
                                    out.Set("presses", view->pressed);
                                    return after;
                                }
                                if (view->pressed >= most) {
                                    PlayerSync::DebugHold(std::nullopt);
                                    throw Error(std::format("no first-person view after {} presses", view->pressed));
                                }
                            }
                            view->pressed++;
                            view->pressedAt = now;
                        }
                        const bool press = now - view->pressedAt < 0.15;
                        PlayerSync::DebugHold(press ? std::optional(PlayerSync::DebugInput{ .buttons = Protocol::kButtonCameraView }) : std::nullopt);
                        return std::nullopt;
                    };
                });

            // San Andreas's zone and vehicle names and help box, and what became of Skyrim's HUD messages
            // (hud/SkyrimMessages: counts since the game started, the last of each).
            SkseTestKit::AddCommand("asr.hud", "",
                "San Andreas's zone name, vehicle name and help box as drawn last frame (text, alpha 0 to 1, phase), and Skyrim's HUD messages "
                "restyled or hidden so far (zones, helps, hidden, the last of each and the rule it went by), the quests with targets (questsRunning) and "
                "those on the radar (questsShown), and the player's Skyrim location",
                [](Call&) -> Json {
                    const auto text = SaHud::DebugTexts();
                    const auto counts = SkyrimMessages::DebugCounted();
                    const auto quests = RadarScene::DebugQuestCount();
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    auto*      location = player ? player->GetCurrentLocation() : nullptr;
                    std::string where = location && location->GetName() ? location->GetName() : "";
                    return JsonObject{ { "zone", text.zone }, { "zoneAlpha", Round(text.zoneAlpha) }, { "zonePhase", text.zonePhase },
                        { "vehicle", text.vehicle }, { "vehicleAlpha", Round(text.vehicleAlpha) }, { "vehiclePhase", text.vehiclePhase },
                        { "help", text.help }, { "helpAlpha", Round(text.helpAlpha) }, { "zones", counts.zones }, { "helps", counts.helps },
                        { "hidden", counts.hidden }, { "lastZone", counts.lastZone }, { "lastHelp", counts.lastHelp },
                        { "lastHidden", counts.lastHidden }, { "lastRule", counts.lastRule }, { "kept", counts.kept }, { "lastKept", counts.lastKept },
                        { "restyled", SkyrimMessages::Restyled() }, { "questsRunning", quests.running }, { "questsShown", quests.shown }, { "location", where }, { "cj", PlayerSync::DebugOwned() } };
                });

            SkseTestKit::AddCommand("asr.restyle", "[on=<bool>]",
                "[Hud] RestyleSkyrimText: whether Skyrim's subtitles, location names, quest titles and notifications show in San Andreas's "
                "styles and font (on) or stay Skyrim's (off); on= sets it until the game closes. Answers it and Skyrim's subtitle settings as they are now",
                [](Call& a_call) -> Json {
                    if (a_call.Has("on")) {
                        SkyrimMessages::DebugRestyle(a_call.Flag("on"));
                    }
                    auto*       prefs = RE::INIPrefSettingCollection::GetSingleton();
                    auto* const general = prefs ? prefs->GetSetting("bGeneralSubtitles:Interface") : nullptr;
                    auto* const dialogue = prefs ? prefs->GetSetting("bDialogueSubtitles:Interface") : nullptr;
                    return JsonObject{ { "on", SkyrimMessages::Restyled() }, { "generalSubtitles", general && general->GetBool() },
                        { "dialogueSubtitles", dialogue && dialogue->GetBool() } };
                });

            SkseTestKit::AddCommand("asr.cleo", "[on=<bool>]",
                "[Experimental] CleoScripts: whether San Andreas runs the player's CLEO scripts while CJ has the player; on= sets it until the "
                "game closes. Answers it as it is now",
                [](Call& a_call) -> Json {
                    return JsonObject{ { "on", PlayerSync::DebugCleoScripts(a_call.Has("on") ? (a_call.Flag("on") ? 1 : 0) : -1) } };
                });

            SkseTestKit::AddCommand("asr.rename", "<ref> <name...>",
                "Gives a reference another display name (SetDisplayName, which a save keeps), for text checks: a translated name in the "
                "activation prompt; answers its name now",
                [](Call& a_call) -> Json {
                    auto* ref = SkseTestKit::FindRef(a_call.Text("ref"));
                    if (!ref) {
                        throw Error("no such reference");
                    }
                    ref->SetDisplayName(RE::BSFixedString(a_call.Text("name").c_str()), true);
                    const char* name = ref->GetDisplayFullName();
                    return JsonObject{ { "name", std::string(name ? name : "") } };
                });

            SkseTestKit::AddTask("asr.notify", "<text...>",
                "Shows a Skyrim notification (Debug.Notification's way: SendHUDMessage::ShowHUDMessage, through Skyrim's HUD) and answers with what became of it: "
                "hidden, help (San Andreas's help box) or kept (Skyrim's, when nothing took it within 3 s), and the rule it went by",
                [](Call& a_call) -> Step {
                    const auto text = a_call.Text("text");
                    if (text.empty()) {
                        throw Error("no text");
                    }
                    const auto before = SkyrimMessages::DebugCounted();
                    RE::SendHUDMessage::ShowHUDMessage(text.c_str());
                    a_call.DefaultTimeout(10.0);
                    return [before](Call& a_call) -> std::optional<Json> {
                        const auto now = SkyrimMessages::DebugCounted();
                        if (now.hidden != before.hidden) {
                            return JsonObject{ { "action", "hidden" }, { "text", now.lastHidden }, { "rule", now.lastRule } };
                        }
                        if (now.helps != before.helps) {
                            return JsonObject{ { "action", "help" }, { "text", now.lastHelp }, { "rule", now.lastRule } };
                        }
                        if (now.kept != before.kept) {
                            return JsonObject{ { "action", "kept" }, { "text", now.lastKept }, { "rule", now.lastRule } };
                        }
                        if (a_call.Seconds() > 3.0) {
                            return JsonObject{ { "action", "kept" } };
                        }
                        return std::nullopt;
                    };
                });

            // A camera target (asr.vehicle:<slot>, asr.vehicle:driven, asr.vehicle: for the one asr.spawn made last): San Andreas's
            // vehicles are drawn by ModelView, not references, and their node isn't turned (the parts are), so the kit
            // can't find them or their heading itself. Its root is the node ModelView draws it under, so the kit's node
            // and probe commands see its parts and shapes.
            SkseTestKit::AddTarget("asr.vehicle", "[slot|driven|last]",
                "A San Andreas vehicle where it's drawn, facing its way: a slot (asr.spawn answers it), the one CJ drives, or (the default) "
                "the one asr.spawn made last",
                [](std::string_view a_which) -> SkseTestKit::Place {
                    std::optional<std::uint32_t> slot;
                    if (a_which.empty() || a_which == "last") {
                        if (!g_spawned) {
                            throw Error("asr.spawn hasn't made a vehicle yet: name a slot");
                        }
                        slot = g_spawned;
                    } else if (a_which == "driven") {
                        slot = DrivenSlot();
                        if (!slot) {
                            throw Error("CJ isn't driving");
                        }
                    } else {
                        std::uint32_t number = 0;
                        const auto [end, error] = std::from_chars(a_which.data(), a_which.data() + a_which.size(), number);
                        if (error != std::errc{} || end != a_which.data() + a_which.size() || number >= Protocol::kVehicleMax) {
                            throw Error(std::format("asr.vehicle takes a slot from 0 to {}, driven or last", Protocol::kVehicleMax - 1));
                        }
                        slot = number;
                    }
                    RE::NiPoint3  position;
                    float         heading = 0.0f;
                    std::uint32_t model = 0;
                    if (!PlayerSync::DebugVehicle(*slot, position, heading, &model)) {
                        throw Error(std::format("vehicle slot {} isn't drawn (asr.cj and asr.spawn first)", *slot));
                    }
                    JsonObject                details{ { "slot", *slot }, { "model", std::format("{:08X}", model) } };
                    std::vector<RE::NiLight*> lights;
                    DescribeLamps(*slot, details, lights);
                    return SkseTestKit::Place{ .x = position.x, .y = position.y, .z = position.z, .heading = heading, .root = ModelView::Node(model),
                        .lights = std::move(lights), .details = std::move(details) };
                });

            // A scenario: CJ drives his vehicle with keys held, a row a frame, and how it rode (protocol/cpp/ride.h).
            SkseTestKit::AddScenario("asr.drive", "[steer=<-1..1>] [gas=<forward|back|none>] [handbrake=<bool>] [seconds=<s>] [minSpeed=<m/s>]",
                "Holds the driving keys for seconds (3): steer (-1 full left, A; 1 full right, D; 0), gas (forward W, back S, none) and the "
                "handbrake (Space). A row a frame of the driven vehicle where it's drawn (its position, heading, pitch, roll, tilt, speed and "
                "slip off its heading); answers with the leg: turned (degrees, right positive), path, moved, radius (units), top speed, mean, median "
                "and max slip (degrees, counted while faster than minSpeed, 2 m/s), impacts (stopped short by something), max tilt, roll and pitch, the height range and the fastest rise",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const float steer = static_cast<float>(a_call.Number("steer", 0.0));
                    if (!(steer >= -1.0f && steer <= 1.0f)) {
                        throw Error("steer is -1 to 1");
                    }
                    const auto    gas = a_call.Text("gas", "forward");
                    float         moveY = 0.0f;
                    std::uint32_t buttons = 0;
                    if (gas == "forward") {
                        moveY = 1.0f;
                        buttons = Protocol::kButtonAccelerate;
                    } else if (gas == "back") {
                        moveY = -1.0f;
                        buttons = Protocol::kButtonBrake;
                    } else if (gas != "none") {
                        throw Error("gas is forward, back or none");
                    }
                    if (a_call.Flag("handbrake", false)) {
                        buttons |= Protocol::kButtonHandbrake;
                    }
                    const double seconds = a_call.Number("seconds", 3.0);
                    if (!(seconds > 0.0 && seconds <= 120.0)) {
                        throw Error("seconds is over 0, up to 120");
                    }
                    const auto slot = DrivenSlot();
                    if (!slot) {
                        throw Error("CJ isn't driving (asr.spawn <model> in=true first)");
                    }
                    a_call.DefaultTimeout(seconds * 3.0 + 15.0);
                    const PlayerSync::DebugInput input{ .moveX = steer, .moveY = moveY, .buttons = buttons };
                    const double minSpeed = a_call.Number("minSpeed", 2.0);
                    if (!(minSpeed > 0.0)) {
                        throw Error("minSpeed is over 0 (m/s)");
                    }
                    auto leg = std::make_shared<Ride::Leg>(static_cast<float>(minSpeed) * Pose::kUnitsPerMeter);
                    auto held = std::make_shared<double>(0.0);  // seconds held while the world ran
                    auto last = std::make_shared<double>(a_call.Seconds());
                    return [=](Call& a_call) -> std::optional<Json> {
                        const double now = a_call.Seconds();
                        const double step = now - *last;
                        *last = now;
                        if (SkseTestKit::Paused()) {
                            PlayerSync::DebugHold(std::nullopt);
                            return std::nullopt;
                        }
                        if (a_call.Frames() > 0) {
                            *held += step;  // the time since the last sample: the first one is this one's own frame
                        }
                        RE::NiPoint3 at;
                        float        heading = 0.0f;
                        float        rotation[4]{};
                        if (!PlayerSync::DebugVehicle(*slot, at, heading, nullptr, &rotation)) {
                            PlayerSync::DebugHold(std::nullopt);
                            throw Error(std::format("vehicle slot {} isn't drawn any more", *slot));
                        }
                        Protocol::BodyBone frame{};
                        std::copy(std::begin(rotation), std::end(rotation), std::begin(frame.rotation));
                        const auto attitude = Ride::AttitudeOf(Body::ToMatrix(frame));
                        leg->Add(*held, at.x, at.y, at.z, heading, attitude);
                        a_call.Row(JsonObject{ { "t", Round(*held, 0.001) }, { "frame", a_call.Frames() }, { "x", Round(at.x, 0.1) }, { "y", Round(at.y, 0.1) },
                            { "z", Round(at.z, 0.1) }, { "heading", Round(heading * Ride::kDegrees, 0.1) }, { "pitch", Round(attitude.pitch, 0.1) },
                            { "roll", Round(attitude.roll, 0.1) }, { "tilt", Round(attitude.tilt, 0.1) }, { "speed", Round(leg->LastSpeed() / Pose::kUnitsPerMeter, 0.01) },
                            { "slip", Round(leg->LastSlip(), 0.1) } });
                        if (*held >= seconds) {
                            PlayerSync::DebugHold(std::nullopt);
                            const float m = Pose::kUnitsPerMeter;
                            return JsonObject{ { "slot", *slot }, { "samples", leg->Samples() }, { "turned", Round(leg->Turned(), 0.1) },
                                { "path", Round(leg->Path(), 0.1) }, { "moved", Round(leg->Moved(), 0.1) }, { "radius", Round(leg->Radius(), 0.1) },
                                { "radiusM", Round(leg->Radius() / m, 0.01) }, { "topSpeed", Round(leg->TopSpeed() / m, 0.01) },
                                { "slip", Round(leg->MeanSlip(), 0.1) }, { "medianSlip", Round(leg->MedianSlip(), 0.1) }, { "maxSlip", Round(leg->MaxSlip(), 0.1) }, { "impacts", leg->Impacts() }, { "slipSamples", leg->SlipSamples() },
                                { "maxTilt", Round(leg->MaxTilt(), 0.1) }, { "maxRoll", Round(leg->MaxRoll(), 0.1) }, { "maxPitch", Round(leg->MaxPitch(), 0.1) },
                                { "heightRange", Round(leg->HeightRange() / m, 0.01) }, { "maxRise", Round(leg->MaxRise() / m, 0.01) },
                                { "at", Point(at) }, { "heading", Round(heading * Ride::kDegrees, 0.1) } };
                        }
                        PlayerSync::DebugHold(input);
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddCommand("asr.vehicles", "[within=<units>]",
                "San Andreas's vehicles drawn now (every slot, a parked one too): count, and each one's slot, model (ModelView's id), where "
                "and how far from the player, its health (1000 new), wrecked, burning, smoking (health under 650), up (1 upright: its frame's Z) "
                "and above (how far its box's bottom is over Skyrim's ground there, units; missing with no ground); within (default everywhere) "
                "counts only those that close",
                [](Call& a_call) -> Json {
                    RequireCj();
                    const double within = a_call.Number("within", (std::numeric_limits<double>::max)());
                    auto*        player = RE::PlayerCharacter::GetSingleton();
                    const auto   from = player ? player->GetPosition() : RE::NiPoint3{};
                    JsonArray    vehicles;
                    for (std::uint32_t i = 0; i < Protocol::kVehicleMax; i++) {
                        RE::NiPoint3  at;
                        float         heading = 0.0f;
                        std::uint32_t model = 0;
                        if (!PlayerSync::DebugVehicle(i, at, heading, &model)) {
                            continue;
                        }
                        const double distance = std::hypot(at.x - from.x, at.y - from.y);
                        if (distance <= within) {
                            const auto& seen = g_seen[i];
                            const bool  wrecked = seen.on && (seen.flags & Protocol::kBodyWrecked) != 0;
                            JsonObject  one{ { "slot", i }, { "model", std::format("{:08X}", model) }, { "at", Point(at) }, { "distance", Round(distance, 1.0) },
                                { "health", seen.health }, { "wrecked", wrecked }, { "burning", seen.on && (seen.flags & Protocol::kBodyBurning) != 0 },
                                { "smoking", seen.on && !wrecked && seen.health < 650.0f }, { "up", seen.frame.up.z } };
                            if (const auto ground = GroundUnder(at)) {
                                one.Set("above", at.z + seen.boxBottom - *ground);
                            }
                            vehicles.emplace_back(std::move(one));
                        }
                    }
                    const auto count = vehicles.size();
                    return JsonObject{ { "count", count }, { "vehicles", std::move(vehicles) } };
                });

            // A scenario: a row a frame, for skytest run's CSV.
            SkseTestKit::AddScenario("asr.track", "[frames]",
                "Records CJ for frames frames (default 60), a row a frame: where San Andreas has him from the handover's anchor, and his vehicle",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const double frames = a_call.Number("frames", 60.0);
                    if (frames < 1.0 || frames > 36000.0) {
                        throw Error("frames is 1 to 36000");
                    }
                    a_call.DefaultTimeout(frames / 30.0 + 30.0);
                    return [count = static_cast<std::uint64_t>(frames)](Call& a_call) -> std::optional<Json> {
                        Protocol::PlayerState pose{};
                        if (LinkService::Get().ReadPlayer(pose) && pose.handover == PlayerSync::DebugHandover()) {
                            const bool inVehicle = (pose.flags & Protocol::kPlayerInVehicle) != 0;
                            a_call.Row(JsonObject{ { "frame", a_call.Frames() }, { "saFrame", pose.frame }, { "cj", Point(pose.offset) },
                                { "inVehicle", inVehicle }, { "vehicleModel", inVehicle ? Json(pose.vehicleModel) : Json() } });
                        }
                        if (a_call.Frames() + 1 < count) {
                            return std::nullopt;
                        }
                        return JsonObject{ { "frames", count } };
                    };
                });
        }

        // ---- The knife stealth kill (v36): scenarios/stealth-kill.json ----

        struct Kill
        {
            RE::FormID   victim = 0;
            RE::NiPoint3 victimAt;  // where it stood at the grab
            RE::NiPoint3 cjAt;      // CJ's feet then
        } g_kill;
        float      g_lastPerLanded = 0.0f;  // asr.swing's last health drop per landed (Damage::Blows), for vsLast
        RE::FormID g_victim = 0;            // the last asr.victim placed or asr.seated found: asr.victim:, and ref's default
        RE::FormID g_placed = 0;            // the last guard asr.victim placed, taken out by the next
        RE::ObjectRefHandle g_station;      // the last crafting station asr.station found, for asr.use

        // Skyrim's camera state now, by name.
        std::string CameraStateName()
        {
            static constexpr const char* kNames[] = { "firstPerson", "autoVanity", "vats", "free", "iron sights", "furniture", "pcTransition",
                "tween", "animated", "thirdPerson", "mount", "bleedout", "dragon" };
            auto*      camera = RE::PlayerCamera::GetSingleton();
            const auto id = camera && camera->currentState ? static_cast<std::size_t>(camera->currentState->id) : std::size(kNames);
            return id < std::size(kNames) ? kNames[id] : "none";
        }

        // A furniture's kind for asr.station: its workbench type, a create-object bench by its keyword, else a chair.
        std::string StationKind(RE::TESFurniture* a_furniture)
        {
            using Bench = RE::TESFurniture::WorkBenchData::BenchType;
            switch (a_furniture->workBenchData.benchType.get()) {
            case Bench::kEnchanting: return "enchanting";
            case Bench::kAlchemy: return "alchemy";
            case Bench::kSmithingWeapon: return "grindstone";
            case Bench::kSmithingArmor: return "workbench";
            case Bench::kCreateObject:
                if (a_furniture->HasKeywordString("CraftingSmithingForge")) {
                    return "forge";
                }
                if (a_furniture->HasKeywordString("CraftingSmelter")) {
                    return "smelter";
                }
                if (a_furniture->HasKeywordString("CraftingTanningRack")) {
                    return "tanning";
                }
                if (a_furniture->HasKeywordString("CraftingCookpot")) {
                    return "cooking";
                }
                return "other";
            case Bench::kNone:
                return a_furniture->furnFlags.any(RE::TESFurniture::ActiveMarker::kCanSit) && a_furniture->furnFlags.none(RE::TESFurniture::ActiveMarker::kCanLean) ?
                           "chair" :
                           "other";
            default:
                return "other";
            }
        }

        RE::NiPoint3 CjFeet()
        {
            RE::NiPoint3 feet;
            float        heading = 0.0f;
            if (!PlayerSync::DebugCj(feet, heading)) {
                throw Error("San Andreas doesn't have the player: asr.cj first");
            }
            return feet;
        }

        float Flat(const RE::NiPoint3& a_a, const RE::NiPoint3& a_b) { return std::hypot(a_a.x - a_b.x, a_a.y - a_b.y); }

        Json Spot(const RE::NiPoint3& a_p) { return JsonObject{ { "x", Round(a_p.x, 0.1) }, { "y", Round(a_p.y, 0.1) }, { "z", Round(a_p.z, 0.1) } }; }

        RE::Actor* ActorArg(Call& a_call)
        {
            if (!a_call.Has("ref") || a_call.Text("ref") == "victim") {
                auto* victim = g_victim ? RE::TESForm::LookupByID<RE::Actor>(g_victim) : nullptr;
                if (!victim) {
                    throw Error("no victim: asr.victim or asr.seated first, or ref=");
                }
                return victim;
            }
            auto* ref = SkseTestKit::FindRef(a_call.Text("ref"));
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor) {
                throw Error("ref isn't an actor");
            }
            return actor;
        }

        // Whether there's room to stand behind a_actor, from half a metre (its seat's back) to a_meters + 0.35, at
        // waist height: nothing in the way on Skyrim's line-of-sight layer (walls, tables, doors).
        bool RoomBehind(RE::Actor* a_actor, float a_meters)
        {
            auto* cell = a_actor->GetParentCell();
            auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            auto* world = bhk ? bhk->GetWorld1() : nullptr;
            if (!world) {
                return false;
            }
            const float        heading = a_actor->GetAngleZ();
            const RE::NiPoint3 back(-std::sin(heading), -std::cos(heading), 0.0f);
            const RE::NiPoint3 waist = a_actor->GetPosition() + RE::NiPoint3(0.0f, 0.0f, 60.0f);
            const auto         from = waist + back * (0.5f * Pose::kUnitsPerMeter);
            const auto         to = waist + back * ((a_meters + 0.35f) * Pose::kUnitsPerMeter);
            const float        scale = RE::bhkWorld::GetWorldScale();
            RE::hkpWorldRayCastInput input;
            input.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
            input.from = RE::hkVector4(from.x * scale, from.y * scale, from.z * scale, 0.0f);
            input.to = RE::hkVector4(to.x * scale, to.y * scale, to.z * scale, 0.0f);
            RE::hkpWorldRayCastOutput output;
            RE::BSReadLockGuard       lock(bhk->worldLock);
            world->CastRay(input, output);
            return !output.HasHit();
        }

        // Whether the furniture a_actor uses is a seat (a chair, a bench), not something to lean on.
        bool OnASeat(RE::Actor* a_actor)
        {
            const auto furniture = a_actor->GetOccupiedFurniture().get();
            auto*      base = furniture ? furniture->GetBaseObject() : nullptr;
            auto*      seat = base ? base->As<RE::TESFurniture>() : nullptr;
            return seat && seat->furnFlags.any(RE::TESFurniture::ActiveMarker::kCanSit) && seat->furnFlags.none(RE::TESFurniture::ActiveMarker::kCanLean);
        }

        float HealthOf(RE::Actor* a_actor) { return a_actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth); }

        // CJ crouched (San Andreas toggles it on the press) or standing, as Skyrim's player sneaks: presses crouch every
        // 1.5 s until Skyrim's player is as asked. True once it is.
        bool Crouch(Call& a_call, bool a_crouch)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (player && player->IsSneaking() == a_crouch) {
                return true;
            }
            const bool press = std::fmod(a_call.Seconds(), 1.5) < 0.15;
            PlayerSync::DebugHold(press ? std::optional(PlayerSync::DebugInput{ .buttons = Protocol::kButtonCrouch }) : std::nullopt);
            return false;
        }

        // The knife in CJ's hands (asr.give 4 first): asks San Andreas for it; true once his pose holds it.
        bool KnifeInHands()
        {
            const auto pose = CjPose();
            if (pose && pose->weaponType == Weapons::Knife) {
                return true;
            }
            if (!Arms::DebugHoldWeapon(Weapons::Knife)) {
                throw Error("CJ doesn't carry the knife: asr.give 4 first");
            }
            return false;
        }

        // The victim and CJ against where they stood at the grab, flat, in units.
        JsonObject KillState(RE::Actor* a_victim)
        {
            auto*      player = RE::PlayerCharacter::GetSingleton();
            const auto cj = CjFeet();
            const auto debug = StealthKills::DebugState();
            JsonObject out{ { "victim", SkseTestKit::FormId(g_kill.victim) }, { "sneaking", player->IsSneaking() }, { "cj", Spot(cj) },
                { "cjMoved", Round(Flat(cj, g_kill.cjAt), 0.1) }, { "playerFromCj", Round(Flat(player->GetPosition(), cj), 0.1) },
                { "grabs", debug.grabs }, { "stabs", debug.stabs }, { "held", debug.held != 0 }, { "killMove", debug.killMove }, { "idle", std::string(debug.idle) },
                { "moveSeconds", Round(debug.moveSeconds) } };
            if (a_victim) {
                const auto at = a_victim->GetPosition();
                out.Set("at", Spot(at));
                out.Set("victimMoved", Round(Flat(at, g_kill.victimAt), 0.1));
                out.Set("cjToVictim", Round(Flat(cj, at) * Pose::kMetersPerUnit, 0.01));
                out.Set("victimDead", a_victim->IsDead());
                out.Set("health", Round(HealthOf(a_victim), 0.1));
                out.Set("inKillMove", a_victim->IsInKillMove());
                out.Set("ragdoll", a_victim->IsInRagdollState());
            }
            return out;
        }

        void AddStealthKills()
        {
            SkseTestKit::AddTarget("asr.cj", "", "CJ's feet in Skyrim's world, where San Andreas's last pose puts him, facing his way", [](std::string_view) {
                RE::NiPoint3 feet;
                float        heading = 0.0f;
                if (!PlayerSync::DebugCj(feet, heading)) {
                    throw Error("San Andreas doesn't have the player");
                }
                return SkseTestKit::Place{ .x = feet.x, .y = feet.y, .z = feet.z, .heading = heading };
            });

            SkseTestKit::AddTarget("asr.victim", "", "The last guard asr.victim placed or person asr.seated found: its feet, facing its way",
                [](std::string_view) {
                    auto* victim = g_victim ? RE::TESForm::LookupByID<RE::Actor>(g_victim) : nullptr;
                    if (!victim) {
                        throw Error("no victim: asr.victim or asr.seated first");
                    }
                    const auto at = victim->GetPosition();
                    return SkseTestKit::Place{ .x = at.x, .y = at.y, .z = at.z, .heading = victim->GetAngleZ(),
                        .details = JsonObject{ { "dead", victim->IsDead() }, { "inKillMove", victim->IsInKillMove() }, { "ragdoll", victim->IsInRagdollState() } } };
                });

            SkseTestKit::AddCommand("asr.victim", "[meters] [toward=<bool>]",
                "Places a Whiterun guard meters (1.05) ahead of CJ, his back to him (toward=true: facing him), and takes out the one it placed "
                "before (dead or alive); answers with the guard",
                [](Call& a_call) -> Json {
                    RE::NiPoint3 feet;
                    float        heading = 0.0f;
                    if (!PlayerSync::DebugCj(feet, heading)) {
                        throw Error("San Andreas doesn't have the player: asr.cj first");
                    }
                    if (auto* before = g_placed ? RE::TESForm::LookupByID<RE::Actor>(g_placed) : nullptr; before && !before->IsDisabled()) {
                        before->Disable();
                        before->SetDelete(true);
                    }
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(Wanted::kHolds[0].guard);
                    auto  placed = player && base ? player->PlaceObjectAtMe(base, false) : nullptr;
                    auto* ref = placed ? placed->As<RE::Actor>() : nullptr;
                    if (!ref) {
                        throw Error("couldn't place a Whiterun guard");
                    }
                    const float meters = static_cast<float>(a_call.Number("meters", 1.05));
                    const auto  at = feet + RE::NiPoint3(std::sin(heading), std::cos(heading), 0.0f) * (meters * Pose::kUnitsPerMeter);
                    ref->SetPosition(at, true);
                    ref->SetHeading(a_call.Flag("toward", false) ? heading + std::numbers::pi_v<float> : heading);
                    // Calm: a guard placed while the last kill's alarm still runs would come out fighting CJ (whom a stealth
                    // kill rightly refuses, as San Andreas does someone attacking him).
                    ref->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAggression, 0.0f);
                    ref->StopCombat();
                    g_victim = ref->GetFormID();
                    g_placed = g_victim;
                    return JsonObject{ { "ref", SkseTestKit::FormId(ref->GetFormID()) }, { "name", ref->GetName() }, { "at", Spot(at) },
                        { "distance", Round(Flat(at, feet) * Pose::kMetersPerUnit) } };
                });

            SkseTestKit::AddCommand("asr.seated", "[radius] [lean=<bool>]",
                "The nearest loaded person sitting on furniture within radius (4000) of the player that a stealth kill may take (not a "
                "child, not essential; not a guard, who leans on a wall; on a chair or a bench, or with lean=true leaning on a counter; with "
                "room to stand behind them), with its sit state",
                [](Call& a_call) -> Json {
                    auto*       player = RE::PlayerCharacter::GetSingleton();
                    auto*       lists = RE::ProcessLists::GetSingleton();
                    const float radius = static_cast<float>(a_call.Number("radius", 4000.0));
                    const bool  lean = a_call.Flag("lean", false);  // also someone leaning on a counter (the same sit state)
                    if (!player || !lists) {
                        throw Error("no player yet");
                    }
                    RE::Actor*  best = nullptr;
                    float       bestDistance = radius;
                    std::string others;  // the seated it can't take, and why
                    for (auto& handle : lists->highActorHandles) {
                        auto  actor = handle.get();
                        auto* state = actor ? actor->AsActorState() : nullptr;
                        if (!actor || actor.get() == player || !state || !StealthKill::Seated(static_cast<std::uint32_t>(state->GetSitSleepState()))) {
                            continue;
                        }
                        if (std::string_view(actor->GetName()).find("Guard") != std::string_view::npos) {
                            continue;  // guards lean on walls, where nobody stands behind them
                        }
                        // On a chair or a bench, not leaning on a counter or a wall (the same sit state): its furniture
                        // a seat, not a lean.
                        if (!lean && !OnASeat(actor.get())) {
                            others += std::format("{}{} (leaning, not on a seat)", others.empty() ? "" : ", ", actor->GetName());
                            continue;
                        }
                        if (!RoomBehind(actor.get(), 1.05f)) {
                            others += std::format("{}{} (no room behind)", others.empty() ? "" : ", ", actor->GetName());
                            continue;
                        }
                        if (const auto why = StealthKill::Excluded(Weapons::Knife, StealthKills::TargetOf(actor.get(), player)); why != StealthKill::Verdict::Yes) {
                            others += std::format("{}{} ({})", others.empty() ? "" : ", ", actor->GetName(), StealthKill::Why(why));
                            continue;
                        }
                        const float d = actor->GetPosition().GetDistance(player->GetPosition());
                        if (d < bestDistance) {
                            best = actor.get();
                            bestDistance = d;
                        }
                    }
                    if (!best) {
                        throw Error(std::format("nobody a stealth kill may take sits within {:.0f} of the player (seated: {})", radius, others.empty() ? "none" : others));
                    }
                    g_victim = best->GetFormID();
                    return JsonObject{ { "ref", SkseTestKit::FormId(best->GetFormID()) }, { "name", best->GetName() }, { "at", Spot(best->GetPosition()) },
                        { "heading", Round(best->GetAngleZ()) }, { "sitState", static_cast<int>(best->AsActorState()->GetSitSleepState()) },

                        { "distance", Round(bestDistance, 1.0) } };
                });

            SkseTestKit::AddCommand("asr.behind", "[ref] [meters]",
                "Puts Skyrim's player (asr.cj on=false first) meters (1.05) behind ref (the last asr.victim or asr.seated), facing the way it faces, for a handover there",
                [](Call& a_call) -> Json {
                    if (PlayerSync::DebugOwned()) {
                        throw Error("San Andreas has the player: asr.cj on=false first");
                    }
                    auto*       player = RE::PlayerCharacter::GetSingleton();
                    auto*       victim = ActorArg(a_call);
                    const float meters = static_cast<float>(a_call.Number("meters", 1.05));
                    const float heading = victim->GetAngleZ();
                    const auto  at = victim->GetPosition() - RE::NiPoint3(std::sin(heading), std::cos(heading), 0.0f) * (meters * Pose::kUnitsPerMeter);
                    player->SetPosition(at, true);
                    player->SetHeading(heading);
                    return JsonObject{ { "at", Spot(at) }, { "heading", Round(heading) } };
                });

            SkseTestKit::AddCommand("asr.station", "<kind> [radius] [meters=] [bearing=] [base=]",
                "The nearest loaded crafting station of a kind within radius (6000) of the player: enchanting, alchemy, forge, smelter, tanning, "
                "grindstone, workbench, cooking, chair (a seat that isn't one), or name:<text> (a furniture whose name has it); Skyrim's player (asr.cj on=false first) put meters (1) from it "
                "(from where it stands, or at bearing: degrees from north, clockwise), facing it, for asr.use; base=<form id, hex>: the nearest "
                "furniture of that base instead (kind is then only a label)",
                [](Call& a_call) -> Json {
                    if (PlayerSync::DebugOwned()) {
                        throw Error("San Andreas has the player: asr.cj on=false first");
                    }
                    auto*       player = RE::PlayerCharacter::GetSingleton();
                    auto*       tes = RE::TES::GetSingleton();
                    const auto  kind = a_call.Text("kind");
                    const float radius = static_cast<float>(a_call.Number("radius", 6000.0));
                    const float meters = static_cast<float>(a_call.Number("meters", 1.0));
                    if (!player || !tes) {
                        throw Error("no player yet");
                    }
                    // base=<form id>: the nearest of that furniture instead (one placed with the console's placeatme).
                    const RE::FormID   base_ = a_call.Has("base") ? static_cast<RE::FormID>(std::stoul(a_call.Text("base"), nullptr, 16)) : 0;
                    RE::TESObjectREFR* best = nullptr;
                    float              bestDistance = radius;
                    tes->ForEachReferenceInRange(player, radius, [&](RE::TESObjectREFR* a_ref) {
                        auto* base = a_ref && !a_ref->IsDisabled() && !a_ref->IsDeleted() && a_ref->Is3DLoaded() ? a_ref->GetBaseObject() : nullptr;
                        auto* furniture = base ? base->As<RE::TESFurniture>() : nullptr;
                        const bool named = kind.starts_with("name:") && furniture && std::string_view(furniture->GetName()).find(kind.substr(5)) != std::string_view::npos;
                        if (furniture && (base_ ? furniture->GetFormID() == base_ : named || StationKind(furniture) == kind)) {
                            if (const float d = a_ref->GetPosition().GetDistance(player->GetPosition()); d < bestDistance) {
                                best = a_ref;
                                bestDistance = d;
                            }
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                    if (!best) {
                        throw Error(std::format("no {} within {:.0f} of the player", kind, radius));
                    }
                    g_station = best->GetHandle();
                    // From where the player stands, toward it: meters short of its middle.
                    const auto middle = best->Get3D() ? best->Get3D()->worldBound.center : best->GetPosition();
                    auto       way = middle - player->GetPosition();
                    if (a_call.Has("bearing")) {  // from that compass bearing (degrees, 0 north, clockwise) instead
                        const float bearing = static_cast<float>(a_call.Number("bearing", 0.0)) * std::numbers::pi_v<float> / 180.0f;
                        way = RE::NiPoint3(-std::sin(bearing), -std::cos(bearing), 0.0f);
                    }
                    way.z = 0.0f;
                    const float length = std::hypot(way.x, way.y);
                    way = length > 0.001f ? way / length : RE::NiPoint3(0.0f, 1.0f, 0.0f);
                    const auto at = RE::NiPoint3(middle.x, middle.y, best->GetPosition().z) - way * (meters * Pose::kUnitsPerMeter);
                    const float heading = std::atan2(way.x, way.y);
                    player->SetPosition(at, true);
                    player->SetHeading(heading);
                    return JsonObject{ { "ref", SkseTestKit::FormId(best->GetFormID()) }, { "name", best->GetName() }, { "kind", StationKind(best->GetBaseObject()->As<RE::TESFurniture>()) },
                        { "distance", Round(bestDistance, 1.0) }, { "at", Spot(at) }, { "heading", Round(heading) } };
                });

            SkseTestKit::AddCommand("asr.use", "[third=<bool>]",
                "Activates the station asr.station found by the player, as E on it does (Activation::Activate: Skyrim's own activation); "
                "with CJ on the player, he takes it. third=true puts Skyrim's camera in third person first",
                [](Call& a_call) -> Json {
                    auto  station = g_station.get();
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!station || !player) {
                        throw Error("no station: asr.station first");
                    }
                    if (a_call.Flag("third", false)) {
                        if (auto* camera = RE::PlayerCamera::GetSingleton()) {
                            camera->ForceThirdPerson();
                        }
                    }
                    station->ActivateRef(player, 0, nullptr, 1, false);
                    return JsonObject{ { "ref", SkseTestKit::FormId(station->GetFormID()) }, { "name", station->GetName() } };
                });

            SkseTestKit::AddCommand("asr.benches", "",
                "Every loaded furniture form with a workbench type: its form id, name, bench type (1 create object, 2 grindstone, 3 enchanting, "
                "4 enchanting experiment, 5 alchemy, 6 alchemy experiment, 7 workbench) and its keywords",
                [](Call&) -> Json {
                    auto*     data = RE::TESDataHandler::GetSingleton();
                    JsonArray out;
                    if (data) {
                        for (auto* furniture : data->GetFormArray<RE::TESFurniture>()) {
                            const auto type = furniture ? static_cast<int>(furniture->workBenchData.benchType.get()) : 0;
                            if (type == 0) {
                                continue;
                            }
                            JsonArray keywords;
                            for (std::uint32_t i = 0; i < furniture->numKeywords; ++i) {
                                if (auto* keyword = furniture->keywords[i]) {
                                    keywords.push_back(Json(std::string(keyword->GetFormEditorID())));
                                }
                            }
                            out.push_back(JsonObject{ { "id", SkseTestKit::FormId(furniture->GetFormID()) }, { "name", furniture->GetName() },
                                { "bench", type }, { "keywords", Json(std::move(keywords)) } });
                        }
                    }
                    return JsonObject{ { "count", static_cast<double>(out.size()) }, { "benches", Json(std::move(out)) } };
                });

            SkseTestKit::AddCommand("asr.answer", "[button] [ifOpen=true]",
                "Answers Skyrim's open message box with the button of that text (Yes), as a click on it does (alchemy's \"Quit alchemy?\"); "
                "the kit's keys and pad don't reach a message box. ifOpen: with none open it passes (a prompt that may come, Survival Mode's)",
                [](Call& a_call) -> Json {
                    auto*      box = RE::MessageBoxMenu::GetCurrentMessageBoxData();
                    const auto text = a_call.Text("button", "Yes");
                    if (!box && a_call.Flag("ifOpen", false)) {
                        return JsonObject{ { "box", Json() }, { "button", Json() } };
                    }
                    if (!box) {
                        throw Error("no message box open");
                    }
                    for (std::int32_t i = 0; i < static_cast<std::int32_t>(box->buttonText.size()); ++i) {
                        if (_stricmp(box->buttonText[i].c_str(), text.c_str()) == 0) {
                            const std::string body = box->bodyText.c_str();  // read first: answering closes the box
                            RE::MessageBoxMenu::SelectOption(i);
                            return JsonObject{ { "box", body }, { "button", text } };
                        }
                    }
                    throw Error(std::format("the message box \"{}\" has no button {}", box->bodyText.c_str(), text));
                });

            SkseTestKit::AddCommand("asr.sit", "",
                "Skyrim's player and furniture now: its sit state (0 normal, 1 to 4 getting on, seated, standing up), the furniture it "
                "uses, who moves it (CJ, scripted, seated, dashing), whether CJ has it, Skyrim's open menus (asr.pose's) and its camera "
                "state (firstPerson, animated for a crafting station's)",
                [](Call&) -> Json {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!player) {
                        throw Error("no player yet");
                    }
                    auto*      state = player->AsActorState();
                    const auto furniture = player->GetOccupiedFurniture().get();
                    return JsonObject{ { "sitState", state ? static_cast<int>(state->GetSitSleepState()) : -1 },
                        { "furniture", furniture ? Json(SkseTestKit::FormId(furniture->GetFormID())) : Json() },
                        { "control", std::string(PlayerSync::DebugControl()) }, { "cj", PlayerSync::DebugOwned() },
                        { "menus", Json(OpenMenus()) }, { "camera", CameraStateName() } };
                });

            SkseTestKit::AddTask("asr.stealth", "[until] [crouch=<bool>] [aim=<seconds>]",
                "CJ's knife stealth kill on his lock-on target, as a player does it. until=grab (crouched first with crouch=true, the right "
                "button held aim (1.2) s, then the left one clicked) answers in the frame Skyrim takes the grab; until=stab in the frame of "
                "the stab; until=over once the victim is dead and let go. Each answers with the victim and CJ (cjMoved, victimMoved: flat "
                "units from where they stood at the grab; playerFromCj: Skyrim's hidden player from CJ)",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const auto   until = a_call.Text("until", "grab");
                    const bool   crouch = a_call.Flag("crouch", false);
                    const double aim = a_call.Number("aim", 1.2);
                    if (until != "grab" && until != "stab" && until != "over") {
                        throw Error("until is grab, stab or over");
                    }
                    if (until != "grab" && !g_kill.victim) {
                        throw Error("no grab yet: asr.stealth until=grab first");
                    }
                    a_call.DefaultTimeout(15.0);
                    struct Run
                    {
                        int    grabs = 0;
                        int    stabs = 0;
                        bool   ready = false;
                        double readyAt = 0.0;
                    };
                    const auto before = StealthKills::DebugState();
                    auto       run = std::make_shared<Run>(Run{ .grabs = before.grabs, .stabs = before.stabs });
                    return [=](Call& a_call) -> std::optional<Json> {
                        if (SkseTestKit::Paused()) {
                            return std::nullopt;
                        }
                        const auto debug = StealthKills::DebugState();
                        if (until == "grab") {
                            if (debug.grabs > run->grabs) {
                                PlayerSync::DebugHold(std::nullopt);
                                g_kill = { debug.victim, debug.grabbedAt, CjFeet() };
                                return KillState(RE::TESForm::LookupByID<RE::Actor>(debug.victim));
                            }
                            if (!run->ready) {
                                if (!KnifeInHands() || (crouch && !Crouch(a_call, true))) {
                                    return std::nullopt;
                                }
                                run->ready = true;
                                run->readyAt = a_call.Seconds();
                            }
                            const double held = a_call.Seconds() - run->readyAt;
                            if (held > aim + 3.0) {
                                PlayerSync::DebugHold(std::nullopt);
                                std::string why = "no victim placed";
                                if (auto* victim = g_victim ? RE::TESForm::LookupByID<RE::Actor>(g_victim) : nullptr) {
                                    const auto feet = CjFeet();
                                    const auto target = StealthKills::TargetOf(victim, RE::PlayerCharacter::GetSingleton());
                                    const auto verdict = StealthKill::Check({ feet.x, feet.y, feet.z }, Weapons::Knife, target);
                                    why = std::format("{} is {} ({}{:.2f} m, {})", victim->GetName(), StealthKill::Why(verdict),
                                        verdict == StealthKill::Verdict::NotStanding ? StealthKills::OffItsFeet(victim) + ", " : std::string(),
                                        StealthKill::Distance({ feet.x, feet.y, feet.z }, target.feet), victim->IsInCombat() ? "in combat" : "not in combat");
                                }
                                throw Error("no grab: " + why);
                            }
                            const bool click = held >= aim && held < aim + 0.25;
                            PlayerSync::DebugHold(PlayerSync::DebugInput{ .buttons = Protocol::kButtonAim | (click ? Protocol::kButtonFire : 0u) });
                            return std::nullopt;
                        }
                        auto* victim = RE::TESForm::LookupByID<RE::Actor>(g_kill.victim);
                        if (until == "stab") {
                            return debug.stabs > run->stabs ? std::optional<Json>(KillState(victim)) : std::nullopt;
                        }
                        if (victim && victim->IsDead() && debug.held == 0 && !victim->IsInKillMove() && !debug.killMove) {
                            return KillState(victim);
                        }
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddTask("asr.swing", "[ref] [crouch=<bool>]",
                "CJ swings the knife once (the left button) at ref (the last asr.victim), crouched or standing (crouch, false) as Skyrim's player "
                "sneaks; answers once the blow lands with ref's health before and after, the drop, the blow's sneak attack multiplier, how "
                "well it landed (Damage::Blows), and vsLast: this drop per landed against the last asr.swing's",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const auto id = ActorArg(a_call)->GetFormID();
                    const bool crouch = a_call.Flag("crouch", false);
                    a_call.DefaultTimeout(12.0);
                    struct Swing
                    {
                        bool             ready = false;
                        double           readyAt = 0.0;
                        int              blows = 0;
                        float            before = 0.0f;
                        int              after = -1;  // frames since it landed
                        Shots::BlowDebug blow;
                    };
                    auto swing = std::make_shared<Swing>();
                    return [=](Call& a_call) -> std::optional<Json> {
                        if (SkseTestKit::Paused()) {
                            return std::nullopt;
                        }
                        auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        if (!actor || !player) {
                            throw Error("ref is gone");
                        }
                        if (!swing->ready) {
                            if (!KnifeInHands() || !Crouch(a_call, crouch)) {
                                return std::nullopt;
                            }
                            swing->ready = true;
                            swing->readyAt = a_call.Seconds();
                            swing->blows = Shots::DebugLastBlow().blows;
                            swing->before = HealthOf(actor);
                        }
                        if (swing->after < 0) {
                            const auto blow = Shots::DebugLastBlow();
                            if (blow.blows > swing->blows && blow.victim == id) {
                                PlayerSync::DebugHold(std::nullopt);
                                swing->blow = blow;
                                swing->after = 0;
                                return std::nullopt;
                            }
                            const double held = a_call.Seconds() - swing->readyAt;
                            if (held > 4.0) {
                                PlayerSync::DebugHold(std::nullopt);
                                throw Error("CJ's blow never landed on ref");
                            }
                            const bool press = held > 0.5 && held < 0.7;  // settled in the stance first
                            PlayerSync::DebugHold(press ? std::optional(PlayerSync::DebugInput{ .buttons = Protocol::kButtonFire }) : std::nullopt);
                            return std::nullopt;
                        }
                        if (++swing->after < 3) {
                            return std::nullopt;  // Skyrim's hit applied
                        }
                        const float now = HealthOf(actor);
                        const float drop = swing->before - now;
                        const float perLanded = swing->blow.landed > 0.0f ? drop / swing->blow.landed : 0.0f;
                        JsonObject  out{ { "before", Round(swing->before, 0.1) }, { "after", Round(now, 0.1) }, { "drop", Round(drop, 0.01) },
                            { "sneak", Round(swing->blow.sneak) }, { "landed", Round(swing->blow.landed, 0.001) }, { "saDamage", Round(swing->blow.saDamage) },
                            { "weapon", static_cast<int>(swing->blow.weapon) }, { "sneaking", player->IsSneaking() },
                            { "detection", actor->RequestDetectionLevel(player) } };
                        if (g_lastPerLanded > 0.0f) {
                            out.Set("vsLast", Round(perLanded / g_lastPerLanded, 0.01));
                        }
                        g_lastPerLanded = perLanded;
                        return out;
                    };
                });
        }

        // ---- Coming back (player/Respawns.cpp) ----

        struct Victim
        {
            std::uint32_t id = 0;
            std::string   name;
            std::string   verdict;  // Respawns' own words for what the kill does
        };
        std::vector<Victim> g_victims;  // asr.kill's, for asr.killed

        // How far a_actor stands from its editor spot, when both are in the same interior or worldspace.
        std::optional<double> FromSpot(RE::Actor* a_actor)
        {
            RE::NiPoint3 position;
            RE::NiPoint3 angle;
            RE::TESForm* where = nullptr;
            const auto*  cell = a_actor->GetParentCell();
            if (!cell || !a_actor->GetEditorLocation(position, angle, where, nullptr) || !where) {
                return std::nullopt;
            }
            const bool same = where->Is(RE::FormType::Cell) ? where == cell : !cell->IsInteriorCell() && where == a_actor->GetWorldspace();
            if (!same) {
                return std::nullopt;
            }
            return static_cast<double>(a_actor->GetPosition().GetDistance(position));
        }

        void AddRespawnChecks()
        {
            SkseTestKit::AddTask("asr.kill", "<ref> [all=<radius>]",
                "The player kills an actor, as CJ's blow would (the player's kill, Skyrim's death event); all=<radius> kills every living actor of "
                "the same name within that many units of the player too. The kills run from SKSE's task queue (a kill from the kit's point in "
                "the frame once waited on the engine for good); answers once all are dead, with each one's verdict (what Respawns says the "
                "death does), and keeps them for asr.killed",
                [](Call& a_call) -> Step {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    auto* first = SkseTestKit::FindRef(a_call.Text("ref"))->As<RE::Actor>();
                    if (!first || !player) {
                        throw Error("not an actor");
                    }
                    std::vector<RE::Actor*> targets{ first };
                    if (const double radius = a_call.Number("all", 0.0); radius > 0.0) {
                        const std::string name = first->GetDisplayFullName();
                        if (auto* lists = RE::ProcessLists::GetSingleton()) {
                            for (auto& handle : lists->highActorHandles) {
                                auto  held = handle.get();
                                auto* other = held.get();
                                if (other && other != first && !other->IsDead() && name == other->GetDisplayFullName() &&
                                    other->GetPosition().GetDistance(player->GetPosition()) <= radius) {
                                    targets.push_back(other);
                                }
                            }
                        }
                    }
                    auto killed = std::make_shared<JsonArray>();
                    std::vector<std::uint32_t> ids;
                    for (auto* actor : targets) {
                        if (actor->IsDead()) {
                            throw Error(std::format("{} ({}) is dead already", actor->GetDisplayFullName(), SkseTestKit::FormId(actor->GetFormID())));
                        }
                        Victim victim{ actor->GetFormID(), actor->GetDisplayFullName(), Respawns::DryRun(actor, player) };
                        killed->push_back(JsonObject{ { "id", SkseTestKit::FormId(victim.id) }, { "name", victim.name }, { "verdict", victim.verdict } });
                        ids.push_back(victim.id);
                        std::erase_if(g_victims, [&](const Victim& a_v) { return a_v.id == victim.id; });
                        g_victims.push_back(std::move(victim));
                    }
                    SKSE::GetTaskInterface()->AddTask([ids] {
                        auto* killer = RE::PlayerCharacter::GetSingleton();
                        for (const auto id : ids) {
                            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && killer && !actor->IsDead()) {
                                actor->KillImpl(killer, 100000.0f, true, true);
                            }
                        }
                    });
                    a_call.DefaultTimeout(10.0);
                    return [ids, killed](Call&) -> std::optional<Json> {
                        for (const auto id : ids) {
                            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                            if (actor && !actor->IsDead()) {
                                return std::nullopt;
                            }
                        }
                        return JsonObject{ { "count", killed->size() }, { "killed", *killed } };
                    };
                });

            // The form ids Wasted's temples and the guards' holds go by (protocol/cpp/wasted.h, wanted.h), as this game has
            // them: each location's name and editor id, the player's location chain, the temple now, and MQ101.
            SkseTestKit::AddCommand("asr.places", "",
                "Every hold's and city's location Wasted and the wanted level go by: its form id, whether it's a location here, its name, the "
                "temple and hold it maps to; the player's location chain, the temple Wasted would use now, and the Helgen intro quest",
                [](Call&) -> Json {
                    const auto describe = [](std::uint32_t a_id) -> JsonObject {
                        auto*       location = RE::TESForm::LookupByID<RE::BGSLocation>(a_id);
                        const auto* temple = Wasted::ForLocation(a_id);
                        const auto* hold = Wanted::HoldAtLocation(a_id);
                        return JsonObject{ { "id", std::format("{:08X}", a_id) }, { "found", location != nullptr },
                            { "name", std::string(location && location->GetName() ? location->GetName() : "") },
                            { "parent", location && location->parentLoc ? Json(std::format("{:08X}", location->parentLoc->GetFormID())) : Json(nullptr) },
                            { "temple", std::string(temple ? temple->cell : "") }, { "hold", std::string(hold ? hold->name : "") } };
                    };
                    JsonArray holds;
                    std::size_t missing = 0;
                    for (const auto& hold : Wanted::kHolds) {
                        for (const auto id : { hold.location, hold.city }) {
                            auto entry = describe(id);
                            missing += RE::TESForm::LookupByID<RE::BGSLocation>(id) ? 0 : 1;
                            holds.push_back(std::move(entry));
                        }
                    }
                    for (const auto& temple : Wasted::kTemples) {
                        for (const auto id : temple.locations) {
                            missing += id && !RE::TESForm::LookupByID<RE::BGSLocation>(id) ? 1 : 0;
                        }
                    }
                    JsonArray chain;
                    auto*     player = RE::PlayerCharacter::GetSingleton();
                    for (auto* location = player ? player->GetCurrentLocation() : nullptr; location; location = location->parentLoc) {
                        chain.push_back(describe(location->GetFormID()));
                    }
                    auto*       intro = RE::TESForm::LookupByID<RE::TESQuest>(0x0003372B);
                    auto*       cell = player ? player->GetParentCell() : nullptr;
                    return JsonObject{ { "locations", Json(std::move(holds)) }, { "missing", missing }, { "chain", Json(std::move(chain)) },
                        { "temple", std::string(Vitals::DebugTempleCell()) }, { "cell", std::string(cell && cell->GetFormEditorID() ? cell->GetFormEditorID() : "") },
                        { "introQuest", std::string(intro && intro->GetFormEditorID() ? intro->GetFormEditorID() : "") },
                        { "introName", std::string(intro && intro->GetName() ? intro->GetName() : "") }, { "introRunning", Vitals::DebugUnbound() },
                        { "wasted", Vitals::IsWasted() } };
                });

            SkseTestKit::AddCommand("asr.vitals", "",
                "The player's life as Wasted goes by: its level, health, bleedout, its base's essential flag, whether that flag is "
                "AhShitRim's own, whether San Andreas has the player and Wasted runs",
                [](Call&) -> Json {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    auto* base = player ? player->GetActorBase() : nullptr;
                    if (!player || !base) {
                        throw Error("no player");
                    }
                    auto*      values = player->AsActorValueOwner();
                    const auto life = player->AsActorState() ? player->AsActorState()->GetLifeState() : RE::ACTOR_LIFE_STATE::kAlive;
                    return JsonObject{ { "level", static_cast<int>(player->GetLevel()) }, { "health", values->GetActorValue(RE::ActorValue::kHealth) },
                        { "maxHealth", player->GetActorValueMax(RE::ActorValue::kHealth) }, { "bleedout", life == RE::ACTOR_LIFE_STATE::kBleedout },
                        { "dead", player->IsDead() }, { "essential", base->actorData.actorBaseFlags.any(RE::ACTOR_BASE_DATA::Flag::kEssential) },
                        { "ours", Vitals::EssentialOurs() }, { "cj", PlayerSync::DebugOwned() }, { "wasted", Vitals::IsWasted() },
                        { "inCombat", player->IsInCombat() } };
                });

            SkseTestKit::AddCommand("asr.judge", "<ref>", "What a kill of an actor by CJ would do, as Respawns judges it (nobody killed)", [](Call& a_call) -> Json {
                auto* actor = SkseTestKit::FindRef(a_call.Text("ref"))->As<RE::Actor>();
                if (!actor) {
                    throw Error("not an actor");
                }
                auto*      player = RE::PlayerCharacter::GetSingleton();
                const auto read = Respawns::DebugJudge(actor, player);
                return JsonObject{ { "id", SkseTestKit::FormId(actor->GetFormID()) }, { "name", actor->GetDisplayFullName() },
                    { "verdict", Respawns::DryRun(actor, player) }, { "baseAggression", read.baseAggression }, { "aggression", read.aggression },
                    { "reaction", read.reaction }, { "hostile", read.hostile }, { "lawful", read.lawful } };
            });

            SkseTestKit::AddCommand("asr.killed", "[forget=<bool>]",
                "Everyone asr.kill killed, in that order: dead or up, waiting to come back (and held in view), how far from their editor spot; "
                "with the counts. forget=true clears the list after answering",
                [](Call& a_call) -> Json {
                    JsonArray victims;
                    int       alive = 0;
                    int       waiting = 0;
                    for (const auto& victim : g_victims) {
                        auto*      actor = RE::TESForm::LookupByID<RE::Actor>(victim.id);
                        const bool dead = !actor || actor->IsDead();
                        const bool waits = Respawns::DebugWaiting(victim.id);
                        alive += dead ? 0 : 1;
                        waiting += waits ? 1 : 0;
                        const auto from = actor ? FromSpot(actor) : std::nullopt;
                        victims.push_back(JsonObject{ { "id", SkseTestKit::FormId(victim.id) }, { "name", victim.name }, { "verdict", victim.verdict },
                            { "dead", dead }, { "waiting", waits }, { "held", Respawns::DebugHeld(victim.id) }, { "fromSpot", from ? Json(*from) : Json() },
                            { "loaded", actor && actor->Is3DLoaded() } });
                    }
                    const int  count = static_cast<int>(g_victims.size());
                    JsonObject out{ { "count", count }, { "alive", alive }, { "dead", count - alive }, { "waiting", waiting }, { "victims", std::move(victims) } };
                    if (a_call.Flag("forget", false)) {
                        g_victims.clear();
                    }
                    return out;
                });

            // Grove Street's turf (player/Turf.h): what it holds, one place in detail, taking a place or letting it all go.
            // scenarios/turf.json drives it.
            SkseTestKit::AddCommand("asr.turf", "[location] [take=<bool>] [attack=<bool>] [clear=<bool>] [days=<n>] [hours=<n>] [fresh=<bool>]",
                "Grove Street's turf: how many places there are to take, the zones and places held, the green squares (squares: the zones held, and of the rest the "
                "cities by a Thane title and the gaps filled), and the help box's text. With a "
                "location (its name, a form id, or here: the player's) that place too: its zone, map marker, cleared, held, NeverResets "
                "on all its encounter zones, whose it was, and the living and dead actors in the player's cell. take=true takes it as if CJ "
                "had cleared it, attack=true starts a counter-attack on its zone (it has to be held) as the clock would, clear=true lets every zone "
                "go first, and every Thane title (asr.crew thanes=-1 has the game's own back), days= and hours= move Skyrim's clock that long on (the attack clock runs on it while CJ has the player), fresh=true has "
                "the crew's spots fill in view for 3 s (as after a handover). With homies, the crew's homies made (standing and following), and "
                "attack: the counter-attack on now (its place, zone, game hours left, whether CJ is near enough for the waves, how many of "
                "how many came and how many of them stand), the hours to the next one, the seconds of play it takes too (rest) and the zone attacked last",
                [](Call& a_call) -> Json {
                    if (a_call.Flag("clear", false)) {
                        Turf::DebugClear();
                    }
                    if (a_call.Flag("fresh", false)) {
                        Homies::DebugFresh();
                    }
                    auto* calendar = RE::Calendar::GetSingleton();
                    if (a_call.Has("days") || a_call.Has("hours")) {
                        if (!calendar || !calendar->gameDaysPassed) {
                            throw Error("no calendar yet");
                        }
                        const double days = (a_call.Has("days") ? a_call.Number("days") : 0.0) + (a_call.Has("hours") ? a_call.Number("hours") / 24.0 : 0.0);
                        if (days <= 0.0 || days > 400.0) {
                            throw Error("days and hours together go from just over 0 to 400 days");
                        }
                        // Skyrim works the days passed out of its own running total (rawDaysPassed) every frame, so a jump has to
                        // move that and nothing else: with the days passed or the hour moved too it was counted twice, or taken back
                        // over midnight. The hour of day stays where it was (the days passed move, as a wait's would).
                        calendar->rawDaysPassed += static_cast<float>(days);
                    }
                    const auto describe = [](const Turf::DebugPlace& a_place) {
                        JsonArray bases;
                        for (const auto base : a_place.bases) {
                            bases.push_back(SkseTestKit::FormId(base));
                        }
                        return JsonObject{ { "location", SkseTestKit::FormId(a_place.location) }, { "name", a_place.name },
                            { "zone", JsonArray{ a_place.zone.x, a_place.zone.y } },
                            { "marker", JsonArray{ Round(a_place.marker.x, 1.0), Round(a_place.marker.y, 1.0), Round(a_place.marker.z, 1.0) } },
                            { "cleared", a_place.cleared }, { "held", a_place.held }, { "neverResets", a_place.neverResets },
                            { "encounterZones", a_place.encounterZones }, { "bases", std::move(bases) } };
                    };
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    JsonObject out;
                    if (const auto spec = a_call.Text("location"); !spec.empty()) {
                        RE::BGSLocation* location = nullptr;
                        if (spec == "here") {
                            location = player ? player->GetCurrentLocation() : nullptr;
                        } else if (spec.starts_with("0x")) {
                            RE::FormID id = 0;
                            const auto [end, error] = std::from_chars(spec.data() + 2, spec.data() + spec.size(), id, 16);
                            location = error == std::errc{} ? RE::TESForm::LookupByID<RE::BGSLocation>(id) : nullptr;
                        } else if (auto* data = RE::TESDataHandler::GetSingleton()) {
                            for (auto* candidate : data->GetFormArray<RE::BGSLocation>()) {
                                if (candidate && candidate->GetName() && spec == candidate->GetName()) {
                                    location = candidate;
                                    break;
                                }
                            }
                        }
                        // Inside a place (a mine's own sub-location), the takeable one it's in.
                        Turf::DebugPlace place;
                        while (location && !Turf::DebugFind(location->GetFormID(), place)) {
                            location = location->parentLoc;
                        }
                        if (!location) {
                            throw Error(std::format("no takeable place {}", spec));
                        }
                        if (a_call.Flag("take", false)) {
                            Turf::Taken taken{};
                            Turf::DebugTake(location->GetFormID(), taken);
                            out["taken"] = taken == Turf::Taken::Zone ? "zone" : taken == Turf::Taken::Place ? "place" : "already";
                            Turf::DebugFind(location->GetFormID(), place);
                        }
                        if (a_call.Flag("attack", false)) {
                            if (!Turf::DebugStartAttack(location->GetFormID())) {
                                throw Error(std::format("{} isn't held: take it first", place.name));
                            }
                        }
                        out["place"] = describe(place);
                        int   alive = 0, dead = 0;
                        auto* cell = player ? player->GetParentCell() : nullptr;
                        if (cell) {
                            cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                                auto* actor = a_ref ? a_ref->As<RE::Actor>() : nullptr;
                                if (actor && actor != player && !actor->IsDisabled()) {
                                    (actor->IsDead() ? dead : alive)++;
                                }
                                return RE::BSContainer::ForEachResult::kContinue;
                            });
                        }
                        out["cell"] = cell && cell->GetFormEditorID() ? Json(std::string(cell->GetFormEditorID())) : Json(nullptr);
                        out["alive"] = alive;
                        out["dead"] = dead;
                    }
                    JsonArray held;
                    std::vector<Turf::Zone> zones;
                    for (const auto& place : Turf::DebugHeld()) {
                        if (std::ranges::none_of(zones, [&](const Turf::Zone& a_z) { return a_z.x == place.zone.x && a_z.y == place.zone.y; })) {
                            zones.push_back(place.zone);
                        }
                        held.push_back(describe(place));
                    }
                    out["places"] = Turf::DebugPlaceCount();
                    out["zones"] = static_cast<int>(zones.size());
                    out["held"] = std::move(held);
                    out["squares"] = static_cast<int>(Turf::Squares().size());
                    out["rivals"] = static_cast<int>(Turf::Rivals().size());
                    out["cities"] = Turf::DebugPainted(Turf::Paint::City);
                    out["gaps"] = Turf::DebugPainted(Turf::Paint::Gap);
                    const auto squares = Turf::Squares();
                    out["attackedSquares"] = static_cast<int>(std::ranges::count_if(squares, [](const Turf::Square& a_square) { return a_square.attacked; }));
                    const auto attack = Turf::DebugAttackNow();
                    JsonArray  them;  // theirs standing: whom they fight, and how many homies see them (of about), the nearest's distance
                    for (const auto id : attack.standing) {
                        auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                        if (!actor) {
                            continue;
                        }
                        const auto sights = Homies::DebugSightsOf(actor);
                        double     nearest = -1.0;
                        int        see = 0, aim = 0;
                        for (const auto& sight : sights) {
                            nearest = nearest < 0.0 ? sight.metres : (std::min)(nearest, static_cast<double>(sight.metres));
                            see += sight.sees ? 1 : 0;
                            aim += sight.targets ? 1 : 0;
                        }
                        auto* target = actor->GetActorRuntimeData().currentCombatTarget.get().get();
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        const auto* arms = actor->GetEquippedObject(false);
                        them.emplace_back(JsonObject{ { "ref", SkseTestKit::FormId(id) }, { "inCombat", actor->IsInCombat() },
                            { "target", target ? (target == player ? std::string("player") : Homies::IsHomie(target) ? std::string("homie") : SkseTestKit::FormId(target->GetFormID())) : std::string() },
                            { "metresToCj", Round(actor->GetPosition().GetDistance(player->GetPosition()) * Pose::kMetersPerUnit) },
                            { "metresToHomie", Round(nearest) }, { "seenBy", see }, { "targetOf", aim }, { "health", Round(actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth)) }, { "arms", arms ? std::string(arms->GetName()) : std::string() },
                            { "at", JsonArray{ std::round(actor->GetPositionX()), std::round(actor->GetPositionY()), std::round(actor->GetPositionZ()) } } });
                    }
                    out["attack"] = JsonObject{ { "on", attack.on }, { "location", SkseTestKit::FormId(attack.location) }, { "name", attack.name },
                        { "zone", JsonArray{ attack.zone.x, attack.zone.y } }, { "hoursLeft", Round(attack.hoursLeft) },
                        { "hoursToNext", Round(attack.hoursToNext) }, { "fighting", attack.fighting }, { "waves", attack.waves },
                        { "launched", attack.launched }, { "alive", attack.alive }, { "toBring", attack.toBring }, { "made", attack.made }, { "them", std::move(them) },
                        { "ground", attack.ground }, { "broughtBack", attack.broughtBack }, { "farthest", Round(attack.farthest) },
                        { "last", !attack.recent.empty() ? Json(JsonArray{ attack.recent.front().x, attack.recent.front().y }) : Json() }, { "rest", Round(attack.rest) },
                        { "blip", Turf::Attacked() ? Json(Turf::Attacked()->name) : Json() } };
                    out["homies"] = Homies::DebugCount(false);
                    const auto feet = Homies::DebugFeetNow();
                    JsonArray each;
                    for (const auto& line : feet.each) {
                        each.emplace_back(line);
                    }
                    out["feet"] = JsonObject{ { "each", std::move(each) }, { "apart", Round(feet.apart) }, { "walking", feet.walking }, { "walks", feet.walks }, { "arrived", feet.arrived },
                        { "atPost", feet.atPost }, { "strolling", feet.strolling }, { "strolls", feet.strolls },
                        { "lastStroll", Round(feet.lastStroll) } };
                    out["help"] = SaHud::DebugHelp();
                    out["daysPassed"] = calendar ? Json(calendar->GetDaysPassed()) : Json(nullptr);
                    return out;
                });

            // A spike for turf (docs/DESIGN.md, Grove Street crew, "No reset"): can a cleared place be kept from resetting at
            // runtime, and made to reset again? scenarios/turf-noreset.json drives it.
            SkseTestKit::AddCommand("asr.turf.noreset", "<location> [on=<bool>] [cleared=<bool>] [persist=<bool>] [days=<n>]",
                "A location (its name, a form id, or here: the player's) with its encounter zones (every zone whose location is it or one "
                "inside it, and the player's cell's when the cell is inside it): each zone's NeverResets flag and times. on= sets or "
                "clears NeverResets on them, cleared= marks the location cleared or not, persist=true marks what changed for the save "
                "(the forms' change flags; NeverResets is lost on a load even so), days= moves Skyrim's clock that many days on first. "
                "With the player's cell (its zone, detach time) and the living and dead actors in it, the game's hours and the respawn settings",
                [](Call& a_call) -> Json {
                    auto*      player = RE::PlayerCharacter::GetSingleton();
                    const auto spec = a_call.Text("location");
                    RE::BGSLocation* location = nullptr;
                    if (spec == "here") {
                        location = player ? player->GetCurrentLocation() : nullptr;
                    } else if (spec.starts_with("0x")) {
                        RE::FormID id = 0;
                        const auto [end, error] = std::from_chars(spec.data() + 2, spec.data() + spec.size(), id, 16);
                        location = error == std::errc{} ? RE::TESForm::LookupByID<RE::BGSLocation>(id) : nullptr;
                    } else if (auto* data = RE::TESDataHandler::GetSingleton()) {
                        for (auto* candidate : data->GetFormArray<RE::BGSLocation>()) {
                            if (candidate && candidate->GetName() && spec == candidate->GetName()) {
                                location = candidate;
                                break;
                            }
                        }
                    }
                    if (!location) {
                        throw Error(std::format("no location {}", spec));
                    }
                    auto* calendar = RE::Calendar::GetSingleton();
                    if (a_call.Has("days")) {
                        if (!calendar || !calendar->gameDaysPassed) {
                            throw Error("no calendar yet");
                        }
                        const double days = a_call.Number("days");
                        if (days <= 0.0 || days > 400.0) {
                            throw Error("days goes from just over 0 to 400");
                        }
                        calendar->gameDaysPassed->value += static_cast<float>(days);
                    }
                    const bool persist = a_call.Flag("persist", false);
                    auto*      cell = player ? player->GetParentCell() : nullptr;

                    std::vector<RE::BGSEncounterZone*> zones;
                    const auto inside = [&](RE::BGSLocation* a_of) { return a_of && (a_of == location || location->IsChild(a_of)); };
                    if (auto* data = RE::TESDataHandler::GetSingleton()) {
                        for (auto* zone : data->GetFormArray<RE::BGSEncounterZone>()) {
                            if (zone && inside(zone->data.location)) {
                                zones.push_back(zone);
                            }
                        }
                    }
                    auto* cellZone = cell ? cell->extraList.GetEncounterZone() : nullptr;
                    if (cellZone && std::ranges::find(zones, cellZone) == zones.end() && inside(cell->GetLocation())) {
                        zones.push_back(cellZone);
                    }

                    if (a_call.Has("on")) {
                        const bool on = a_call.Flag("on", true);
                        for (auto* zone : zones) {
                            if (on) {
                                zone->data.flags.set(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets);
                            } else {
                                zone->data.flags.reset(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets);
                            }
                            if (persist) {
                                zone->AddChange(RE::BGSEncounterZone::ChangeFlags::kZoneFlags);
                            }
                        }
                    }
                    if (a_call.Has("cleared")) {
                        location->cleared = a_call.Flag("cleared", true);
                        if (persist) {
                            location->AddChange(RE::BGSLocation::ChangeFlags::kCleared);
                        }
                    }

                    JsonArray zoneRows;
                    for (auto* zone : zones) {
                        zoneRows.push_back(JsonObject{ { "id", SkseTestKit::FormId(zone->GetFormID()) },
                            { "location", zone->data.location ? Json(SkseTestKit::FormId(zone->data.location->GetFormID())) : Json(nullptr) },
                            { "neverResets", zone->data.flags.all(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets) },
                            { "flags", static_cast<int>(zone->data.flags.underlying()) }, { "detachTime", static_cast<double>(zone->gameData.detachTime) },
                            { "attachTime", static_cast<double>(zone->gameData.attachTime) }, { "resetTime", static_cast<double>(zone->gameData.resetTime) },
                            { "zoneLevel", static_cast<int>(zone->gameData.zoneLevel) }, { "isCells", zone == cellZone } });
                    }

                    int       alive = 0;
                    int       dead = 0;
                    JsonArray living;
                    if (cell) {
                        cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                            auto* actor = a_ref ? a_ref->As<RE::Actor>() : nullptr;
                            if (!actor || actor == player || actor->IsDisabled()) {
                                return RE::BSContainer::ForEachResult::kContinue;
                            }
                            if (actor->IsDead()) {
                                dead++;
                            } else {
                                alive++;
                                if (living.size() < 12) {
                                    living.push_back(JsonObject{ { "id", SkseTestKit::FormId(actor->GetFormID()) }, { "name", actor->GetDisplayFullName() } });
                                }
                            }
                            return RE::BSContainer::ForEachResult::kContinue;
                        });
                    }
                    const auto* detach = cell ? cell->extraList.GetByType<RE::ExtraDetachTime>() : nullptr;
                    const auto  setting = [](const char* a_name) -> Json {
                        auto* settings = RE::GameSettingCollection::GetSingleton();
                        auto* found = settings ? settings->GetSetting(a_name) : nullptr;
                        return found ? Json(static_cast<int>(found->GetInteger())) : Json(nullptr);
                    };
                    return JsonObject{ { "location", SkseTestKit::FormId(location->GetFormID()) },
                        { "name", std::string(location->GetName() ? location->GetName() : "") }, { "cleared", location->IsCleared() },
                        { "everCleared", location->everCleared }, { "zoneCount", static_cast<int>(zones.size()) }, { "zones", std::move(zoneRows) },
                        { "neverResets", !zones.empty() && std::ranges::all_of(zones, [](auto* z) { return z->data.flags.all(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets); }) },
                        { "cell", cell ? Json(std::string(cell->GetFormEditorID())) : Json(nullptr) },
                        { "cellZone", cellZone ? Json(SkseTestKit::FormId(cellZone->GetFormID())) : Json(nullptr) },
                        { "cellDetachTime", detach ? Json(static_cast<double>(detach->time)) : Json(nullptr) },
                        { "cellLocation", cell && cell->GetLocation() ? Json(SkseTestKit::FormId(cell->GetLocation()->GetFormID())) : Json(nullptr) },
                        { "alive", alive }, { "dead", dead }, { "living", std::move(living) },
                        { "hoursPassed", calendar ? Json(calendar->GetHoursPassed()) : Json(nullptr) },
                        { "hoursToRespawnCell", setting("iHoursToRespawnCell") }, { "hoursToRespawnCellCleared", setting("iHoursToRespawnCellCleared") } };
                });

            SkseTestKit::AddCommand("asr.later", "<hours>",
                "Moves Skyrim's clock on by that many game hours (days passed and the hour), as a wait would, without the wait menu",
                [](Call& a_call) -> Json {
                    const double hours = a_call.Number("hours");
                    if (hours <= 0.0 || hours > 48.0) {
                        throw Error("hours is over 0, up to 48");
                    }
                    auto* calendar = RE::Calendar::GetSingleton();
                    if (!calendar || !calendar->gameDaysPassed || !calendar->gameHour) {
                        throw Error("no calendar yet");
                    }
                    calendar->gameDaysPassed->value += static_cast<float>(hours / 24.0);
                    calendar->gameHour->value = static_cast<float>(std::fmod(calendar->gameHour->value + hours, 24.0));
                    return JsonObject{ { "daysPassed", calendar->GetDaysPassed() }, { "hour", calendar->GetHour() } };
                });

            SkseTestKit::AddCommand("asr.objectives", "<quest>",
                "A quest (editor id) as Respawns reads it: running, its stage, and each objective's index, state and the references its "
                "target aliases hold",
                [](Call& a_call) -> Json {
                    const auto id = a_call.Text("quest");
                    auto*      quest = RE::TESForm::LookupByEditorID<RE::TESQuest>(id);
                    if (!quest) {
                        throw Error(std::format("no quest {}", id));
                    }
                    JsonArray objectives;
                    for (auto* objective : quest->objectives) {
                        if (!objective) {
                            continue;
                        }
                        JsonArray targets;
                        for (std::uint32_t i = 0; i < objective->numTargets; i++) {
                            const auto* target = objective->targets[i];
                            if (!target) {
                                continue;
                            }
                            JsonObject row{ { "alias", target->alias } };
                            for (auto* alias : quest->aliases) {
                                if (!alias || alias->aliasID != target->alias) {
                                    continue;
                                }
                                row["aliasName"] = alias->aliasName.c_str();
                                if (alias->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
                                    if (auto* held = static_cast<RE::BGSRefAlias*>(alias)->GetReference()) {
                                        row["ref"] = SkseTestKit::FormId(held->GetFormID());
                                        row["refName"] = held->GetDisplayFullName();
                                    }
                                }
                            }
                            targets.push_back(std::move(row));
                        }
                        objectives.push_back(JsonObject{ { "index", objective->index }, { "state", static_cast<int>(objective->state.get()) },
                            { "text", objective->displayText.c_str() }, { "targets", std::move(targets) } });
                    }
                    return JsonObject{ { "quest", id }, { "running", quest->IsRunning() }, { "stage", quest->GetCurrentStageID() },
                        { "objectives", std::move(objectives) } };
                });
        }

        // ---- Keys through Skyrim's own input (the wait key, docs/DESIGN.md) ----

        // A key event as the keyboard sends it, through Skyrim's input device manager: Skyrim's handlers (the menu open
        // one with its user event, Wait for T) and AhShitRim's input sink see it as they see a real key.
        // a_held: the seconds a repeat (a_down) or a release reports the key held, as Skyrim's keyboard sends them; a press is 0.
        void SendKey(std::uint32_t a_dik, bool a_down, float a_held = -1.0f)
        {
            auto* devices = RE::BSInputDeviceManager::GetSingleton();
            auto* map = RE::ControlMap::GetSingleton();
            if (!devices) {
                throw Error("no input device manager");
            }
            // The user event of the context on top (a menu's while one has the input: Escape is Cancel there, not Journal).
            // While a menu has the input, of the first context from the top that maps the key: a crafting menu's cursor
            // context on top maps nothing for Tab, its menu context below does. Not in play: a context below the top one
            // gave Space an event that kept CJ from jumping (wait-key.json).
            std::string_view name;
            if (map) {
                const auto& stack = map->GetRuntimeData().contextPriorityStack;
                auto*       ui = RE::UI::GetSingleton();
                const bool  menu = ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::CursorMenu::MENU_NAME));
                for (std::uint32_t i = stack.size(); name.empty() && i-- > 0;) {
                    name = map->GetUserEventName(a_dik, RE::INPUT_DEVICE::kKeyboard, stack[i]);
                    if (!menu) {
                        break;
                    }
                }
                if (stack.empty()) {
                    name = map->GetUserEventName(a_dik, RE::INPUT_DEVICE::kKeyboard, RE::ControlMap::InputContextID::kGameplay);
                }
            }
            const RE::BSFixedString user(name);
            const float held = a_held >= 0.0f ? a_held : a_down ? 0.0f : 0.1f;
            auto* event = RE::ButtonEvent::Create(RE::INPUT_DEVICE::kKeyboard, user, a_dik, a_down ? 1.0f : 0.0f, held);
            if (!event) {
                throw Error("no button event");
            }
            RE::InputEvent* chain = event;
            devices->SendEvent(&chain);
            RE::free(event);
        }

        // "T", "WANRLTW", "/", " " (Space), "dik:0x35": the scan codes, a US keyboard's places for letters and digits.
        std::vector<std::uint32_t> ParseKeys(const std::string& a_keys)
        {
            std::vector<std::uint32_t> out;
            if (a_keys.starts_with("dik:")) {
                out.push_back(static_cast<std::uint32_t>(std::stoul(a_keys.substr(4), nullptr, 0)));
                return out;
            }
            for (const char raw : a_keys) {
                const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
                if (c == '/') {
                    out.push_back(Input::kDikWait);
                    continue;
                }
                if (c == ' ') {
                    out.push_back(Input::kDikSpace);  // jump (the modern layout)
                    continue;
                }
                std::uint32_t found = 0;
                for (std::uint32_t dik = 1; dik < 0x100 && !found; dik++) {
                    if (Cheats::LetterOf(dik) == c) {
                        found = dik;
                    }
                }
                if (!found) {
                    throw Error(std::format("'{}' isn't a key asr.key knows (letters, digits, /, or dik:<code>)", raw));
                }
                out.push_back(found);
            }
            if (out.empty()) {
                throw Error("no keys");
            }
            return out;
        }

        void AddKeyChecks()
        {
            SkseTestKit::AddCommand("asr.standing", "", "Whether CJ stands (San Andreas's ground under him, not rising or dropping faster than a walk): "
                "the hidden player is made to stand with him for fast travel and the wait menu",
                [](Call&) -> Json { return JsonObject{ { "standing", PlayerSync::DebugStanding() }, { "cj", PlayerSync::DebugOwned() } }; });

            SkseTestKit::AddCommand("asr.jetpack", "",
                "The jetpack on CJ (San Andreas's gear slot): whether he has it on, his feet's height over the handover spot (units), whether "
                "San Andreas has him standing, and each jet's way down (degrees below level, 90 straight down, 0 level, as its flames go)",
                [](Call&) -> Json {
                    RequireCj();
                    const auto pose = CjPose();
                    if (!pose) {
                        throw Error("San Andreas hasn't answered this handover yet");
                    }
                    Protocol::BodyState gear{};
                    const bool on = LinkService::Get().ReadGear(gear) && gear.handover == PlayerSync::DebugHandover() && (gear.flags & Protocol::kBodyJetpack) != 0;
                    JsonArray jets;
                    double    lowest = 90.0;
                    for (const auto& along : gear.fx.along) {
                        if (!on || (along[0] == 0.0f && along[1] == 0.0f && along[2] == 0.0f)) {
                            continue;
                        }
                        const double down = std::asin(std::clamp(-static_cast<double>(along[2]), -1.0, 1.0)) * 180.0 / 3.14159265358979;
                        lowest = (std::min)(lowest, down);
                        jets.emplace_back(Round(down, 0.1));
                    }
                    const bool any = !jets.empty();
                    return JsonObject{ { "on", on }, { "height", Round(pose->offset[2], 0.1) }, { "grounded", (pose->flags & Protocol::kPlayerGrounded) != 0 },
                        { "jets", std::move(jets) }, { "jetsDown", any ? Json(Round(lowest, 0.1)) : Json() }, { "level", on ? gear.fx.level : 0 } };
                });

            SkseTestKit::AddTask("asr.keyhold", "<key> [seconds=<s>]",
                "Holds one key down through Skyrim's own input for seconds (2), as the keyboard sends it (a press, a repeat every frame, the "
                "release), then lets go: asr.key's keys, shift (Left Shift) or dik:<code>. Answers once it's let go, with CJ's feet's height "
                "over the handover spot (units) as it went down, at its highest and at the release, and whether he stood as it went down. A hold "
                "cut short is let go by the next asr.keyhold, asr.key or asr.cj",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const auto          text = a_call.Text("key");
                    const auto          keys = text == "shift" ? std::vector<std::uint32_t>{ Input::kDikLeftShift } : ParseKeys(text);
                    const double        seconds = a_call.Number("seconds", 2.0);
                    if (keys.size() != 1 || seconds <= 0.0) {
                        throw Error("one key, held a positive number of seconds");
                    }
                    a_call.DefaultTimeout(seconds + 10.0);
                    LetGoOfHeldKey();
                    struct Hold
                    {
                        bool   down = false;
                        double from = 0.0;
                        float  start = 0.0f, top = 0.0f, last = 0.0f;
                        bool   grounded = false;
                    };
                    auto hold = std::make_shared<Hold>();
                    return [dik = keys[0], seconds, hold, text](Call& a_call) -> std::optional<Json> {
                        const auto pose = CjPose();
                        if (!hold->down) {
                            if (!pose) {
                                return std::nullopt;  // his height from the first frame San Andreas has posed him
                            }
                            SendKey(dik, true, 0.0f);
                            PlayerSync::DebugKey(dik, true);
                            g_keyHeld = dik;
                            hold->down = true;
                            hold->from = a_call.Seconds();
                            hold->start = hold->top = hold->last = pose->offset[2];
                            hold->grounded = (pose->flags & Protocol::kPlayerGrounded) != 0;
                            return std::nullopt;
                        }
                        if (pose) {
                            hold->last = pose->offset[2];
                            hold->top = (std::max)(hold->top, hold->last);
                        }
                        const double held = a_call.Seconds() - hold->from;
                        if (held < seconds) {
                            SendKey(dik, true, static_cast<float>(held));
                            return std::nullopt;
                        }
                        SendKey(dik, false, static_cast<float>(held));
                        LetGoOfHeldKey();
                        return JsonObject{ { "key", text }, { "held", Round(held, 0.01) }, { "startHeight", Round(hold->start, 0.1) }, { "topHeight", Round(hold->top, 0.1) },
                            { "endHeight", Round(hold->last, 0.1) }, { "rise", Round(hold->top - hold->start, 0.1) }, { "groundedAtStart", hold->grounded } };
                    };
                });

            SkseTestKit::AddTask("asr.key", "<keys> [frames=<n>] [close=<bool>]",
                "Presses keys through Skyrim's own input, as the keyboard sends them (letters, digits, /, a space for Space, or dik:<code>), a press and a release "
                "every two frames. Answers frames (20) later: whether Skyrim's wait menu opened meanwhile and what San Andreas's help box says "
                "then; close=true (the default) closes the wait menu again",
                [](Call& a_call) -> Step {
                    LetGoOfHeldKey();
                    const auto keys = ParseKeys(a_call.Text("keys"));
                    const int  frames = static_cast<int>(a_call.Number("frames", 20.0));
                    const bool close = a_call.Flag("close", true);
                    struct Progress
                    {
                        std::size_t next = 0;
                        bool        down = false;
                        int         after = 0;
                        bool        opened = false;
                    };
                    auto progress = std::make_shared<Progress>();
                    return [keys, frames, close, progress, text = a_call.Text("keys")](Call&) -> std::optional<Json> {
                        auto*      ui = RE::UI::GetSingleton();
                        const bool open = ui && ui->IsMenuOpen(RE::SleepWaitMenu::MENU_NAME);
                        progress->opened = progress->opened || open;
                        if (progress->next < keys.size()) {
                            SendKey(keys[progress->next], !progress->down);
                            if (progress->down) {
                                progress->next++;
                            }
                            progress->down = !progress->down;
                            return std::nullopt;
                        }
                        if (progress->after++ < frames) {
                            return std::nullopt;
                        }
                        const auto help = SaHud::DebugHelp();
                        if (close && open) {
                            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                                queue->AddMessage(RE::SleepWaitMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                            }
                        }
                        const auto press = PlayerSync::DebugLastWait();
                        return JsonObject{ { "keys", text }, { "pressed", keys.size() }, { "waitMenu", progress->opened }, { "open", open && !close }, { "help", help },
                            { "cj", PlayerSync::DebugOwned() },
                            { "wait", JsonObject{ { "pressed", press.pressed }, { "standing", press.standing }, { "controller", press.controller },
                                          { "midairBefore", press.midairBefore }, { "midairAfter", press.midairAfter } } } };
                    };
                });
        }

        // ---- Getting in and out, riding, and the gun on CJ's hand (scenarios/car-exit.json) ----

        constexpr std::uint32_t kBoneRightHand = 24;  // San Andreas's node ids, as CJ's model carries them
        constexpr std::uint32_t kBonePelvis = 2;

        // A point in vehicle slot a_slot's frame (x right, y forward, z up), turned as it's drawn this frame, its slope and lean
        // too; by its heading alone when the vehicle hook didn't see it.
        RE::NiPoint3 InVehicle(std::uint32_t a_slot, const RE::NiPoint3& a_point, const RE::NiPoint3& a_vehicle, float a_heading, bool a_level = false)
        {
            if (!a_level && a_slot < g_seen.size() && g_seen[a_slot].on) {
                const auto local = VehicleHits::ToLocal(g_seen[a_slot].frame, { a_point.x, a_point.y, a_point.z });
                return { local.x, local.y, local.z };
            }
            const auto  d = a_point - a_vehicle;
            const float s = std::sin(a_heading), c = std::cos(a_heading);
            return { d.x * c - d.y * s, d.x * s + d.y * c, d.z };
        }

        // CJ as drawn this frame: a bone's place in the world, false when he wasn't drawn or has no such bone.
        bool CjBone(std::uint32_t a_bone, RE::NiPoint3& a_out)
        {
            Protocol::BodyState pose{};
            RE::NiPoint3        feet, camera;
            if (!PlayerSync::DebugDrawn(pose, feet, camera)) {
                return false;
            }
            const int i = ModelView::DebugBoneIndex(pose.model, a_bone);
            if (i < 0 || static_cast<std::uint32_t>(i) >= pose.boneCount) {
                return false;
            }
            const auto& t = pose.bones[i].translation;
            a_out = feet + RE::NiPoint3(t[0], t[1], t[2]);
            return true;
        }

        // The right hand's gun as drawn against CJ's right hand as drawn: units between the gun's root (where San Andreas
        // puts it, on the hand's matrix) and the hand's joint. Empty when either isn't drawn.
        std::optional<float> Grip()
        {
            Protocol::BodyState gun{};
            RE::NiPoint3        gunFeet, hand;
            if (!Arms::DebugWeapon(0, gun, gunFeet) || gun.boneCount == 0 || !CjBone(kBoneRightHand, hand)) {
                return std::nullopt;
            }
            const auto& t = gun.bones[0].translation;
            return (gunFeet + RE::NiPoint3(t[0], t[1], t[2])).GetDistance(hand);
        }

        // The vehicle CJ drives, else the one he drove last (or asr.spawn made): its slot.
        std::optional<std::uint32_t> g_rideSlot;

        // asr.gunwatch: a sample a frame, from the frame hook (after the frame's drawing).
        struct WatchSample
        {
            std::uint64_t frame = 0;
            double        t = 0.0;  // game seconds since the start
            bool          in = false, getting = false;
            std::uint16_t model = 0;
            std::uint8_t  weapon = 0;
            bool          inHand = false, gunDrawn = false, aiming = false;
            bool          switching = false;  // his weapon changed in the last 4 frames: the drawn gun blends from the old one
            float         grip = -1.0f;
            float         speed = 0.0f;  // the vehicle's, m/s
            bool          haveSeat = false;
            RE::NiPoint3  pelvis;  // CJ's drawn pelvis in the vehicle's frame
            RE::NiPoint3  level;   // and by its heading alone: a bike rights itself or drops on its stand as he leaves it
            std::vector<std::pair<RE::FormID, RE::NiPoint3>> riders;  // each follower in the vehicle's frame
            std::vector<RE::FormID>                          sitting;
        };

        struct Watch
        {
            bool                     on = false;
            std::uint64_t            frames = 0;
            double                   t = 0.0;
            std::vector<WatchSample> samples;
            std::vector<RE::FormID>  followers;  // everyone who rode, for their tracks after they got out
            RE::NiPoint3             lastVehicle;
            bool                     haveLast = false;
            std::uint8_t             lastWeapon = 0;
            std::uint64_t            weaponSince = 0;
            bool                     lastIn = false, lastGetting = false, gettingIn = false;
        } g_watch;

        void SampleFrame()
        {
            // Every frame the world moved, stepped ones too (a paused world's frames have none).
            const float dt = RE::GetSecondsSinceLastFrame();
            if (!g_watch.on || dt <= 0.0f) {
                return;
            }
            const auto pose = CjPose();
            if (!pose) {
                return;
            }
            g_watch.t += dt;
            WatchSample w;
            w.frame = g_watch.frames++;
            w.t = g_watch.t;
            w.in = (pose->flags & Protocol::kPlayerInVehicle) != 0;
            w.getting = (pose->flags & Protocol::kPlayerGettingInOut) != 0;
            w.model = w.in ? pose->vehicleModel : 0;
            w.weapon = pose->weaponType;
            if (w.weapon != g_watch.lastWeapon) {
                g_watch.lastWeapon = w.weapon;
                g_watch.weaponSince = w.frame;
            }
            w.switching = w.frame - g_watch.weaponSince < 4 && w.frame >= 4;
            w.inHand = (pose->weaponFlags & Protocol::kWeaponInHand) != 0;
            w.aiming = (pose->weaponFlags & Protocol::kWeaponAiming) != 0;
            const auto grip = Grip();
            w.gunDrawn = grip.has_value();
            w.grip = grip.value_or(-1.0f);
            // Getting in: from a frame on foot, not the end of a get-out (San Andreas's leave-car task outlasts his seat).
            if (!w.getting || w.in) {
                g_watch.gettingIn = false;
            } else if (!g_watch.lastGetting && !g_watch.lastIn) {
                g_watch.gettingIn = true;
            }
            g_watch.lastIn = w.in;
            g_watch.lastGetting = w.getting;
            const auto before = g_rideSlot;
            if (const auto driven = DrivenSlot()) {
                g_rideSlot = driven;
            } else if (g_watch.gettingIn && g_spawned) {
                g_rideSlot = g_spawned;  // the one asr.spawn put there: his get-in in its frame
            } else if (!g_rideSlot) {
                g_rideSlot = g_spawned;
            }
            if (g_rideSlot != before) {
                g_watch.haveLast = false;  // another vehicle: no speed from one to the other
            }
            RE::NiPoint3 at;
            float        heading = 0.0f;
            if (g_rideSlot && PlayerSync::DebugVehicle(*g_rideSlot, at, heading)) {
                if (g_watch.haveLast && dt > 0.0f) {
                    w.speed = at.GetDistance(g_watch.lastVehicle) / dt * Pose::kMetersPerUnit;
                }
                g_watch.lastVehicle = at;
                g_watch.haveLast = true;
                RE::NiPoint3 pelvis;
                if (CjBone(kBonePelvis, pelvis)) {
                    w.haveSeat = true;
                    w.pelvis = InVehicle(*g_rideSlot, pelvis, at, heading);
                    w.level = InVehicle(*g_rideSlot, pelvis, at, heading, true);
                }
                for (const auto id : Riders::Riding()) {
                    if (std::find(g_watch.followers.begin(), g_watch.followers.end(), id) == g_watch.followers.end()) {
                        g_watch.followers.push_back(id);
                    }
                    if (Riders::Sits(id)) {
                        w.sitting.push_back(id);
                    }
                }
                for (const auto id : g_watch.followers) {
                    if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                        w.riders.emplace_back(id, InVehicle(*g_rideSlot, actor->GetPosition(), at, heading));
                    }
                }
            }
            if (g_watch.samples.size() < 36000) {
                g_watch.samples.push_back(std::move(w));
            }
        }

        constexpr std::size_t kSettleFrames = 8;  // a seat's first frames, judged apart

        // What a watch says: the gun (missing: frames San Andreas has a gun in his hand and none is drawn; its grip, the
        // gun from his hand's joint), CJ in his seat while he rides (his pelvis from where it sits most, frame to frame),
        // each get-out (CJ's pelvis across the vehicle, frame to frame, back towards the seat) and each rider's.
        Json Summarize()
        {
            const auto& s = g_watch.samples;
            int         inHand = 0, missing = 0, longestMissing = 0, run = 0, missingStill = 0, onStill = 0;
            float       gripMax = 0.0f, gripMaxMoving = 0.0f, gripMaxGetting = 0.0f, gripMaxSwitching = 0.0f;
            double      gripSum = 0.0, fastest = 0.0;
            int                gripN = 0;
            // A weapon switch's frames, three either side of San Andreas's change: the drawn gun blends from the old model to
            // the new one, and the new one can be in his hand a frame before the pose names it.
            std::vector<bool> switching(s.size(), false);
            for (std::size_t i = 1; i < s.size(); i++) {
                if (s[i].weapon != s[i - 1].weapon) {
                    for (std::size_t k = i >= 3 ? i - 3 : 0; k < (std::min)(s.size(), i + 4); k++) {
                        switching[k] = true;
                    }
                }
            }
            std::vector<float> grips;
            for (std::size_t i = 0; i < s.size(); i++) {
                if (s[i].gunDrawn && !switching[i]) {
                    grips.push_back(s[i].grip);
                }
            }
            float gripMedian = 0.0f;
            if (!grips.empty()) {
                std::nth_element(grips.begin(), grips.begin() + grips.size() / 2, grips.end());
                gripMedian = grips[grips.size() / 2];
            }
            for (std::size_t i = 0; i < s.size(); i++) {
                const auto& w = s[i];
                const bool  miss = w.inHand && !w.gunDrawn;
                inHand += w.inHand ? 1 : 0;
                if (miss) {
                    missing++;
                    longestMissing = (std::max)(longestMissing, ++run);
                    if (w.in && w.speed < 0.5f && !w.getting) {
                        missingStill++;
                    }
                } else {
                    run = 0;
                }
                if (w.in && w.speed < 0.5f && !w.getting && w.inHand) {
                    onStill++;
                }
                if (w.gunDrawn && switching[i]) {
                    gripMaxSwitching = (std::max)(gripMaxSwitching, w.grip);
                } else if (w.gunDrawn) {
                    gripMax = (std::max)(gripMax, w.grip);
                    gripSum += w.grip;
                    gripN++;
                    if (w.speed >= 5.0f) {
                        gripMaxMoving = (std::max)(gripMaxMoving, w.grip);
                    }
                    if (w.getting) {
                        gripMaxGetting = (std::max)(gripMaxGetting, w.grip);
                    }
                }
                fastest = (std::max)(fastest, static_cast<double>(w.speed));
            }
            // Seated: in, not getting in or out, per vehicle (a stretch a model). His pelvis against where it sits most (the
            // median) and frame to frame.
            JsonArray seats;
            for (std::size_t i = 0; i < s.size();) {
                if (!(s[i].in && !s[i].getting && s[i].haveSeat)) {
                    i++;
                    continue;
                }
                const auto  model = s[i].model;
                std::size_t end = i;
                std::vector<float> xs, ys, zs;
                while (end < s.size() && s[end].in && s[end].model == model) {
                    if (!s[end].getting && s[end].haveSeat) {
                        xs.push_back(s[end].pelvis.x);
                        ys.push_back(s[end].pelvis.y);
                        zs.push_back(s[end].pelvis.z);
                    }
                    end++;
                }
                auto median = [](std::vector<float> a_v) {
                    std::nth_element(a_v.begin(), a_v.begin() + a_v.size() / 2, a_v.end());
                    return a_v[a_v.size() / 2];
                };
                const RE::NiPoint3 mid{ median(xs), median(ys), median(zs) };
                float              dev = 0.0f, step = 0.0f, fast = 0.0f, settle = 0.0f;
                int                frames = 0;
                const WatchSample* last = nullptr;
                for (std::size_t k = i; k < end; k++) {
                    const auto& w = s[k];
                    if (w.getting || !w.haveSeat) {
                        last = nullptr;
                        continue;
                    }
                    // His first frames in it, apart: San Andreas puts him from the door onto the seat, and his body can be
                    // off it for a few frames then (getInHop, from where he sits most).
                    if (k < i + kSettleFrames) {
                        settle = (std::max)(settle, w.pelvis.GetDistance(mid));
                        last = nullptr;
                        continue;
                    }
                    frames++;
                    dev = (std::max)(dev, w.pelvis.GetDistance(mid));
                    fast = (std::max)(fast, w.speed);
                    if (last) {
                        step = (std::max)(step, w.pelvis.GetDistance(last->pelvis));
                    }
                    last = &w;
                }
                seats.emplace_back(JsonObject{ { "model", model }, { "frames", frames }, { "fastest", Round(fast, 0.1) }, { "seat", Point(mid) },
                    { "maxDeviation", Round(dev, 0.1) }, { "maxStep", Round(step, 0.1) }, { "getInHop", Round(settle, 0.1) } });
                i = end;
            }
            // Get-outs: from the first frame he's in and getting out (after one in and settled) until 1.5 s after he's out.
            JsonArray exits;
            for (std::size_t i = 1; i < s.size(); i++) {
                if (!(s[i].in && s[i].getting) || !(s[i - 1].in && !s[i - 1].getting)) {
                    continue;
                }
                std::size_t end = i;
                double      outAt = -1.0;
                while (end + 1 < s.size()) {
                    if (!s[end].in && outAt < 0.0) {
                        outAt = s[end].t;
                    }
                    if (outAt >= 0.0 && s[end].t - outAt > 1.5) {
                        break;
                    }
                    end++;
                }
                float              back = 0.0f, step = 0.0f, startAcross = 0.0f;
                bool               haveStart = false;
                const WatchSample* prev = nullptr;
                for (std::size_t k = i; k <= end; k++) {
                    if (!s[k].haveSeat) {
                        continue;
                    }
                    const float across = std::abs(s[k].level.x);
                    if (!haveStart) {
                        startAcross = across;
                        haveStart = true;
                    }
                    if (prev) {
                        back = (std::max)(back, std::abs(prev->level.x) - across);
                        step = (std::max)(step, s[k].level.GetDistance(prev->level));
                    }
                    prev = &s[k];
                }
                JsonObject exit{ { "at", Round(s[i].t) }, { "model", s[i - 1].model }, { "frames", end - i + 1 }, { "out", outAt >= 0.0 },
                    { "startAcross", Round(startAcross, 0.1) }, { "endAcross", prev ? Json(Round(std::abs(prev->level.x), 0.1)) : Json() },
                    { "endAhead", prev ? Json(Round(prev->level.y, 0.1)) : Json() }, { "maxBack", Round(back, 0.1) }, { "maxStep", Round(step, 0.1) } };
                // Each rider who sat as it began: frames still seated after, his biggest step and where he ended, across.
                JsonArray riders;
                for (const auto id : g_watch.followers) {
                    if (std::find(s[i - 1].sitting.begin(), s[i - 1].sitting.end(), id) == s[i - 1].sitting.end()) {
                        continue;
                    }
                    int                 seated = 0;
                    float               endAcross = 0.0f, maxAcross = 0.0f, riderStep = 0.0f;
                    const RE::NiPoint3* prevAt = nullptr;
                    for (std::size_t k = i; k <= end; k++) {
                        if (std::find(s[k].sitting.begin(), s[k].sitting.end(), id) != s[k].sitting.end()) {
                            seated++;
                        }
                        for (const auto& [rid, at] : s[k].riders) {
                            if (rid == id) {
                                endAcross = std::abs(at.x);
                                maxAcross = (std::max)(maxAcross, endAcross);
                                if (prevAt) {
                                    riderStep = (std::max)(riderStep, at.GetDistance(*prevAt));
                                }
                                prevAt = &at;
                            }
                        }
                    }
                    riders.emplace_back(JsonObject{ { "id", std::format("{:08X}", id) }, { "seatedFrames", seated }, { "endAcross", Round(endAcross, 0.1) }, { "maxAcross", Round(maxAcross, 0.1) },
                        { "maxStep", Round(riderStep, 0.1) } });
                }
                exit.Set("riders", std::move(riders));
                exits.emplace_back(std::move(exit));
                i = end;
            }
            // Get-ins: from the first frame he's getting in (on foot the frame before) until his first kSettleFrames in the seat,
            // which his drawn body reaches a few frames after San Andreas's flags (it's drawn 50 ms behind). His pelvis in the
            // vehicle's frame, frame to frame (maxStep), and off its own path: from the line between where it was 3 frames
            // before and 3 after (maxOffPath; a frame San Andreas drew him away from the door-to-seat path and back is off it
            // by all of its size, his own swing onto a bike by under 10).
            JsonArray getIns;
            for (std::size_t i = 1; i < s.size(); i++) {
                if (!(s[i].getting && !s[i].in) || s[i - 1].getting || s[i - 1].in) {
                    continue;
                }
                std::size_t seated = i;
                while (seated < s.size() && !(s[seated].in && !s[seated].getting)) {
                    seated++;
                }
                if (seated == s.size()) {
                    continue;  // never got in
                }
                const std::size_t  end = (std::min)(s.size() - 1, seated + kSettleFrames);
                float              step = 0.0f, offPath = 0.0f;
                const WatchSample* prev = nullptr;
                for (std::size_t k = i; k <= end; k++) {
                    if (!s[k].haveSeat) {
                        prev = nullptr;
                        continue;
                    }
                    if (prev) {
                        step = (std::max)(step, s[k].pelvis.GetDistance(prev->pelvis));
                    }
                    prev = &s[k];
                    constexpr std::size_t kAround = 3;
                    if (k >= i + kAround && k + kAround <= end && s[k - kAround].haveSeat && s[k + kAround].haveSeat) {
                        const auto& a = s[k - kAround].pelvis;
                        const auto  ab = s[k + kAround].pelvis - a;
                        const float length = ab.SqrLength();
                        const float along = length > 0.0f ? std::clamp((s[k].pelvis - a).Dot(ab) / length, 0.0f, 1.0f) : 0.0f;
                        offPath = (std::max)(offPath, s[k].pelvis.GetDistance(a + ab * along));
                    }
                }
                getIns.emplace_back(JsonObject{ { "at", Round(s[i].t) }, { "model", s[seated].model }, { "frames", end - i + 1 },
                    { "maxStep", Round(step, 0.1) }, { "maxOffPath", Round(offPath, 0.1) } });
                i = end;
            }
            return JsonObject{ { "frames", s.size() }, { "seconds", Round(g_watch.t) }, { "fastest", Round(fastest, 0.1) },
                { "gun", JsonObject{ { "inHand", inHand }, { "missing", missing }, { "longestMissing", longestMissing }, { "missingStill", missingStill },
                             { "onStillVehicle", onStill }, { "gripMax", Round(gripMax, 0.1) }, { "gripMedian", Round(gripMedian, 0.1) },
                             { "gripSpread", Round(gripMax - gripMedian, 0.1) }, { "gripMean", gripN ? Json(Round(gripSum / gripN, 0.1)) : Json() },
                             { "gripMaxMoving", Round(gripMaxMoving, 0.1) }, { "gripMaxGetting", Round(gripMaxGetting, 0.1) },
                             { "gripMaxSwitching", Round(gripMaxSwitching, 0.1) } } },
                { "seats", std::move(seats) },
                { "getIns", std::move(getIns) },
                { "exits", std::move(exits) } };
        }

        void AddCarExitChecks()
        {
            SkseTestKit::AddScenario("asr.gunwatch", "<what>",
                "Watches every frame (after it's drawn) from asr.gunwatch start to asr.gunwatch stop: CJ in or out and getting in or out, his gun (San Andreas's in "
                "his hand; the drawn one's grip, units from his drawn right hand's joint), his pelvis in his vehicle's frame, his riders. "
                "stop answers with a row a frame and a summary: gun.missing (frames a gun in his hand wasn't drawn), gun.gripMax, "
                "seats (each vehicle he sat in: his pelvis from where it sits most, maxDeviation, and frame to frame, maxStep; getInHop, his first frames in it), "
                "getIns (each get-in: his pelvis frame to frame, maxStep, and off its own path, maxOffPath), exits (each get-out: maxBack towards the seat, maxStep, "
                "endAcross; each rider's seatedFrames and endAcross)",
                [](Call& a_call) -> Step {
                    const auto what = a_call.Text("what");
                    if (what == "start") {
                        RequireCj();
                        g_watch = {};
                        g_rideSlot.reset();
                        g_watch.on = true;
                        PlayerSync::SetDebugFrameHook(&SampleFrame);
                        return [](Call&) -> std::optional<Json> { return JsonObject{ { "watching", true } }; };
                    }
                    if (what != "stop") {
                        throw Error("asr.gunwatch start or stop");
                    }
                    if (!g_watch.on) {
                        throw Error("asr.gunwatch start first");
                    }
                    g_watch.on = false;
                    PlayerSync::SetDebugFrameHook({});
                    return [](Call& a_call) -> std::optional<Json> {
                        for (const auto& w : g_watch.samples) {
                            JsonObject row{ { "frame", w.frame }, { "t", Round(w.t, 0.001) }, { "in", w.in }, { "getting", w.getting }, { "model", w.model },
                                { "weapon", w.weapon }, { "switching", w.switching }, { "inHand", w.inHand }, { "gunDrawn", w.gunDrawn }, { "aiming", w.aiming },
                                { "grip", w.gunDrawn ? Json(Round(w.grip, 0.01)) : Json() }, { "speed", Round(w.speed, 0.01) } };
                            // Flat and on every row: the CSV takes its columns from the first.
                            row.Set("pelvisX", w.haveSeat ? Json(Round(w.pelvis.x, 0.01)) : Json());
                            row.Set("pelvisY", w.haveSeat ? Json(Round(w.pelvis.y, 0.01)) : Json());
                            row.Set("pelvisZ", w.haveSeat ? Json(Round(w.pelvis.z, 0.01)) : Json());
                            const bool rider = !w.riders.empty();
                            row.Set("riderX", rider ? Json(Round(w.riders[0].second.x, 0.01)) : Json());
                            row.Set("riderY", rider ? Json(Round(w.riders[0].second.y, 0.01)) : Json());
                            row.Set("riderZ", rider ? Json(Round(w.riders[0].second.z, 0.01)) : Json());
                            row.Set("riderSits", rider && std::find(w.sitting.begin(), w.sitting.end(), w.riders[0].first) != w.sitting.end());
                            a_call.Row(std::move(row));
                        }
                        return Summarize();
                    };
                });

            SkseTestKit::AddCommand("asr.cjpose", "", "CJ now: in a vehicle, getting in or out, its model, his weapon, in his hand, the drawn gun's grip (units from his hand)",
                [](Call&) -> Json {
                    RequireCj();
                    const auto pose = CjPose();
                    if (!pose) {
                        throw Error("San Andreas hasn't answered this handover yet");
                    }
                    const auto grip = Grip();
                    return JsonObject{ { "in", (pose->flags & Protocol::kPlayerInVehicle) != 0 }, { "getting", (pose->flags & Protocol::kPlayerGettingInOut) != 0 },
                        { "model", pose->vehicleModel }, { "weapon", pose->weaponType }, { "inHand", (pose->weaponFlags & Protocol::kWeaponInHand) != 0 },
                        { "gunDrawn", grip.has_value() }, { "grip", grip ? Json(Round(*grip, 0.01)) : Json() } };
                });

            SkseTestKit::AddTask("asr.hold", "<weapon>", "CJ takes a weapon he carries (asr.give first) into his hands; answers once San Andreas has it there",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const double number = a_call.Number("weapon");
                    const auto   weapon = static_cast<std::uint8_t>(number);
                    if (number < 1 || number > 46 || !Arms::DebugHoldWeapon(weapon)) {
                        throw Error(std::format("CJ doesn't carry weapon {} (asr.give first)", number));
                    }
                    a_call.DefaultTimeout(10.0);
                    return [weapon](Call&) -> std::optional<Json> {
                        const auto pose = CjPose();
                        if (!pose || pose->weaponType != weapon || !(pose->weaponFlags & Protocol::kWeaponInHand)) {
                            return std::nullopt;
                        }
                        return JsonObject{ { "weapon", weapon } };
                    };
                });

            SkseTestKit::AddTask("asr.enter", "[until=<in|start>]",
                "CJ gets into the vehicle San Andreas picks near him (the enter/exit key); answers once he sits in it, or with until=start "
                "in the frame his get-in begins (to pause on it)",
                [](Call& a_call) -> Step {
                    RequireCj();
                    a_call.DefaultTimeout(20.0);
                    const bool start = a_call.Text("until", "in") == "start";
                    auto       began = std::make_shared<bool>(false);
                    return [start, began](Call& a_call) -> std::optional<Json> {
                        const auto pose = CjPose();
                        if (!pose) {
                            return std::nullopt;
                        }
                        const bool in = (pose->flags & Protocol::kPlayerInVehicle) != 0;
                        const bool getting = (pose->flags & Protocol::kPlayerGettingInOut) != 0;
                        *began = *began || getting;
                        if (start && getting) {
                            PlayerSync::DebugHold(std::nullopt);
                            return JsonObject{ { "gettingIn", true }, { "seconds", Round(a_call.Seconds()) } };
                        }
                        if (in && !getting) {
                            PlayerSync::DebugHold(std::nullopt);
                            return JsonObject{ { "in", true }, { "model", pose->vehicleModel }, { "seconds", Round(a_call.Seconds()) } };
                        }
                        // Pressed 0.2 s, again every 5 s until his get-in begins (a press while he gets in would stop it).
                        const bool press = !*began && std::fmod(a_call.Seconds(), 5.0) < 0.2;
                        PlayerSync::DebugHold(press ? std::optional(PlayerSync::DebugInput{ .buttons = Protocol::kButtonEnterExit }) : std::nullopt);
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddTask("asr.cruise", "[seconds] [points=<x,y; x,y...>] [circle=<units>] [speed=<m/s>] [stop=<bool>]",
                "CJ drives for seconds (5), or through waypoints (points, as asr.walk takes them) until he's within 400 units of the last, "
                "else round a circle of radius circle (2500 units, to his right) from where he starts; the accelerator held while he's "
                "under speed (15 m/s), the stick steering him on. Then he brakes to a stop (stop=true, the default: the brake, then the "
                "handbrake once slow, so nothing reverses); answers with the fastest speed (m/s), the way driven (m) and the farthest from "
                "the circle's middle",
                [](Call& a_call) -> Step {
                    RequireCj();
                    const double seconds = a_call.Number("seconds", 5.0);
                    const float  radius = static_cast<float>(a_call.Number("circle", 2500.0));
                    const double cap = a_call.Number("speed", 15.0);
                    const bool   stop = a_call.Flag("stop", true);
                    const auto   points = a_call.Has("points") ? ParseWaypoints(a_call.Text("points")) : std::vector<Waypoint>{};
                    a_call.DefaultTimeout(seconds + 30.0);
                    struct Drive
                    {
                        std::optional<std::uint32_t> slot;
                        RE::NiPoint3                 last, centre;
                        bool                         have = false, haveCentre = false;
                        double                       fastest = 0.0, path = 0.0, still = 0.0, stopping = 0.0, missing = 0.0, farthest = 0.0;
                        std::size_t                  next = 0;
                        bool                         arrived = false;
                    };
                    auto drive = std::make_shared<Drive>();
                    return [=](Call& a_call) -> std::optional<Json> {
                        if (SkseTestKit::Paused()) {
                            return std::nullopt;
                        }
                        const float dt = RE::GetSecondsSinceLastFrame();
                        const auto  pose = CjPose();
                        if (const auto slot = DrivenSlot()) {
                            drive->slot = slot;
                        }
                        RE::NiPoint3 at;
                        float        heading = 0.0f;
                        const bool   in = pose && (pose->flags & Protocol::kPlayerInVehicle);
                        if (!in || !drive->slot || !PlayerSync::DebugVehicle(*drive->slot, at, heading)) {
                            // A read torn by San Andreas's writing (a frame) isn't him getting out; half a second is.
                            drive->missing += dt;
                            if (drive->missing > 0.5) {
                                PlayerSync::DebugHold(std::nullopt);
                                throw Error(std::format("CJ isn't driving (asr.enter first, or he came off after {:.1f} s)", a_call.Seconds()));
                            }
                            return std::nullopt;
                        }
                        drive->missing = 0.0;
                        double speed = 0.0;
                        if (drive->have && dt > 0.0f) {
                            const double moved = at.GetDistance(drive->last);
                            drive->path += moved;
                            speed = moved / dt * Pose::kMetersPerUnit;
                            drive->fastest = (std::max)(drive->fastest, speed);
                        }
                        drive->last = at;
                        drive->have = true;
                        if (!drive->haveCentre) {
                            drive->centre = at + RE::NiPoint3(std::cos(heading) * radius, -std::sin(heading) * radius, 0.0f);
                            drive->haveCentre = true;
                        }
                        const float fromCentre = std::hypot(at.x - drive->centre.x, at.y - drive->centre.y);
                        drive->farthest = (std::max)(drive->farthest, static_cast<double>(fromCentre));
                        const double t = a_call.Seconds();
                        if (!points.empty() && !drive->arrived) {
                            while (drive->next < points.size() &&
                                   std::hypot(points[drive->next].x - at.x, points[drive->next].y - at.y) < (drive->next + 1 == points.size() ? 400.0f : 600.0f)) {
                                drive->next++;
                            }
                            drive->arrived = drive->next == points.size();
                        }
                        const bool driving = points.empty() ? t < seconds : !drive->arrived && t < seconds;
                        if (driving) {
                            float want = 0.0f;
                            if (!points.empty()) {
                                const auto& p = points[drive->next];
                                want = std::atan2(p.x - at.x, p.y - at.y);
                            } else {
                                // Clockwise round the middle: the tangent, turned in towards it as he drifts out (and out as he cuts in).
                                const float toCentre = std::atan2(drive->centre.x - at.x, drive->centre.y - at.y);
                                const float drift = std::clamp((fromCentre - radius) / radius, -0.5f, 0.5f);
                                want = toCentre - static_cast<float>(std::numbers::pi / 2.0) + drift * 1.2f;
                            }
                            const float error = std::remainder(want - heading, static_cast<float>(2.0 * std::numbers::pi));
                            const float turn = std::clamp(error * 1.2f, -1.0f, 1.0f);
                            PlayerSync::DebugHold(PlayerSync::DebugInput{ .moveX = turn, .buttons = speed < cap ? Protocol::kButtonAccelerate : 0u });
                            return std::nullopt;
                        }
                        drive->stopping += dt;
                        drive->still = speed < 0.3 ? drive->still + dt : 0.0;
                        if (!stop || drive->still > 0.5 || drive->stopping > 8.0) {
                            PlayerSync::DebugHold(std::nullopt);
                            return JsonObject{ { "seconds", Round(t) }, { "fastest", Round(drive->fastest, 0.1) },
                                { "path", Round(drive->path * Pose::kMetersPerUnit, 0.1) }, { "farthest", Round(drive->farthest, 1.0) },
                                { "stopped", drive->still > 0.5 }, { "arrived", drive->arrived }, { "at", Point(at) } };
                        }
                        PlayerSync::DebugHold(PlayerSync::DebugInput{ .buttons = speed > 2.0 ? Protocol::kButtonBrake : Protocol::kButtonHandbrake });
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddTask("asr.ahead", "[distance]",
                "CJ runs straight on (the stick forward, from San Andreas's camera) until he's distance (1000) units from where he started; "
                "fails when he gets no farther for 5 s",
                [](Call& a_call) -> Step {
                    RequireCj();
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!player) {
                        throw Error("there's no player in the world yet");
                    }
                    const float distance = static_cast<float>(a_call.Number("distance", 1000.0));
                    const auto  from = player->GetPosition();
                    a_call.DefaultTimeout(distance / 100.0 + 20.0);
                    auto best = std::make_shared<std::pair<float, double>>(0.0f, 0.0);
                    return [=](Call& a_call) -> std::optional<Json> {
                        const auto  pose = CjPose();
                        auto*       p = RE::PlayerCharacter::GetSingleton();
                        if (!pose || !p || SkseTestKit::Paused()) {
                            best->second = a_call.Seconds();
                            return std::nullopt;
                        }
                        if (pose->flags & Protocol::kPlayerInVehicle) {
                            PlayerSync::DebugHold(std::nullopt);
                            throw Error("CJ is in a vehicle (asr.exit first)");
                        }
                        const float d = std::hypot(p->GetPosition().x - from.x, p->GetPosition().y - from.y);
                        if (d >= distance) {
                            PlayerSync::DebugHold(std::nullopt);
                            return JsonObject{ { "moved", Round(d, 0.1) }, { "seconds", Round(a_call.Seconds()) } };
                        }
                        if (d > best->first + 10.0f) {
                            *best = { d, a_call.Seconds() };
                        } else if (a_call.Seconds() - best->second > 5.0) {
                            PlayerSync::DebugHold(std::nullopt);
                            throw Error(std::format("CJ got no farther than {:.0f} units for 5 s", d));
                        }
                        PlayerSync::DebugHold(PlayerSync::DebugInput{ .moveY = 1.0f });
                        return std::nullopt;
                    };
                });

            SkseTestKit::AddTask("asr.follower", "[base] [right=<units>]",
                "Places an actor (an NPC base form, or a new one of an actor's: Lydia, A2C94, by default) right (150) units to the player's right as a teammate, who "
                "boards with CJ; answers with its reference (for record and the probes) once it's loaded",
                [](Call& a_call) -> Step {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!player || !player->GetParentCell()) {
                        throw Error("there's no player in the world yet");
                    }
                    const auto base = a_call.Has("base") ? a_call.Text("base") : std::string("A2C94");
                    RE::FormID id = 0;
                    const auto [end, error] = std::from_chars(base.data(), base.data() + base.size(), id, 16);
                    auto*      any = error == std::errc{} ? RE::TESForm::LookupByID(id) : nullptr;
                    auto*      form = any ? any->As<RE::TESNPC>() : nullptr;
                    if (auto* ref = any ? any->As<RE::Actor>() : nullptr; !form && ref) {
                        form = ref->GetActorBase();  // a reference (Lydia's own, A2C94): a new one of its base
                    }
                    if (!form) {
                        throw Error(std::format("{} is neither an NPC base form nor an actor", base));
                    }
                    const auto placed = player->PlaceObjectAtMe(form, false);
                    auto*      actor = placed ? placed->As<RE::Actor>() : nullptr;
                    if (!actor) {
                        throw Error("couldn't place it");
                    }
                    const float h = player->GetAngleZ();
                    const float right = static_cast<float>(a_call.Number("right", 150.0));
                    actor->SetPosition(player->GetPosition() + RE::NiPoint3(std::cos(h) * right, -std::sin(h) * right, 0.0f), true);
                    RunConsole(std::format("{:08X}.setplayerteammate 1", actor->GetFormID()));
                    const auto handle = actor->CreateRefHandle();
                    a_call.DefaultTimeout(15.0);
                    return [handle](Call&) -> std::optional<Json> {
                        auto  ref = handle.get();
                        auto* a = ref ? ref->As<RE::Actor>() : nullptr;
                        if (!a) {
                            throw Error("it's gone");
                        }
                        if (!a->Is3DLoaded() || !a->IsPlayerTeammate()) {
                            return std::nullopt;
                        }
                        return JsonObject{ { "ref", std::format("0x{:08X}", a->GetFormID()) }, { "name", a->GetName() } };
                    };
                });
        }

        // ---- Skyrim's look sensitivity and CJ's camera (scenarios/look-sensitivity.json) ----

        struct LookMark
        {
            float                                 view = 0.0f;
            std::uint32_t                         handover = 0;
            std::chrono::steady_clock::time_point at{};
        };
        std::optional<LookMark>     g_lookMark;
        std::map<std::string, Json> g_lookKept;

        // CJ's camera heading from a_from to a_to, -180 to 180 degrees.
        double ViewTurned(float a_from, float a_to)
        {
            double d = (a_to - a_from) * 180.0 / std::numbers::pi;
            while (d > 180.0) {
                d -= 360.0;
            }
            while (d < -180.0) {
                d += 360.0;
            }
            return d;
        }

        void AddLookChecks()
        {
            SkseTestKit::AddCommand("asr.look", "[mouse=<value>] [pad=<value>] [reset=<bool>] [mark=<bool>] [keep=<name>] [vs=<name>]",
                "Skyrim's look sensitivity sliders (mouse, pad: their live values; their ends) and the scales CJ's look counts get from them, "
                "with [Input] LookReset. mouse= and pad= set a slider's live value first (as its menu does); reset=true moves both to their "
                "middle again as a first start does ([Input] LookReset forgotten first), its SkyrimPrefs.ini write going to a copy in the "
                "temp folder instead, read back as prefsCopy (written, path, mouse, pad). mark=true marks CJ's camera heading; without it, "
                "turned is how far it turned since (degrees), keep=<name> keeps that and vs=<name> adds turned over the kept one's",
                [](Call& a_call) -> Json {
                    if (a_call.Has("mouse") || a_call.Has("pad")) {
                        PlayerSync::DebugSetLook(static_cast<float>(a_call.Number("mouse", -1.0)), static_cast<float>(a_call.Number("pad", -1.0)));
                    }
                    std::optional<Json> copy;
                    if (a_call.Flag("reset", false)) {
                        const auto path = std::filesystem::temp_directory_path() / "AhShitRim-look-prefs.ini";
                        const bool written = PlayerSync::DebugResetLook(path);
                        std::string text;
                        if (std::ifstream in(path, std::ios::binary); in) {
                            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                        }
                        copy = JsonObject{ { "written", written }, { "path", path.string() },
                            { "mouse", IniText::ValueIn(text, "Controls", "fMouseHeadingSensitivity") },
                            { "pad", IniText::ValueIn(text, "Controls", "fGamepadHeadingSensitivity") } };
                    }
                    const auto look = PlayerSync::DebugLook();
                    JsonObject out{ { "mouse", Round(look.mouse, 0.0001) }, { "pad", Round(look.pad, 0.0001) }, { "mouseMin", Round(look.mouseMin, 0.0001) },
                        { "mouseMax", Round(look.mouseMax, 0.0001) }, { "padMin", Round(look.padMin, 0.0001) }, { "padMax", Round(look.padMax, 0.0001) },
                        { "mouseScale", Round(look.mouseScale, 0.001) }, { "padScale", Round(look.padScale, 0.001) },
                        { "lookReset", Ini::Value("Input", "LookReset") } };
                    if (copy) {
                        out["prefsCopy"] = std::move(*copy);
                    }
                    const auto pose = CjPose();
                    if (a_call.Flag("mark", false)) {
                        if (!pose) {
                            throw Error("San Andreas has no pose of CJ for this handover (asr.cj first, or wait for it)");
                        }
                        g_lookMark = LookMark{ .view = pose->viewHeading, .handover = PlayerSync::DebugHandover(), .at = std::chrono::steady_clock::now() };
                        return out;
                    }
                    if (!g_lookMark) {
                        return out;
                    }
                    if (!pose || g_lookMark->handover != PlayerSync::DebugHandover()) {
                        throw Error("the handover changed since asr.look mark=true (or San Andreas has no pose of CJ): mark again");
                    }
                    out["turned"] = Round(ViewTurned(g_lookMark->view, pose->viewHeading), 0.1);
                    out["seconds"] = Round(std::chrono::duration<double>(std::chrono::steady_clock::now() - g_lookMark->at).count());
                    if (const auto keep = a_call.Text("keep"); !keep.empty()) {
                        g_lookKept[keep] = out["turned"];
                    }
                    if (const auto vs = a_call.Text("vs"); !vs.empty()) {
                        const auto kept = g_lookKept.find(vs);
                        if (kept == g_lookKept.end()) {
                            throw Error(std::format("nothing kept as {} (an earlier asr.look keep={})", vs, vs));
                        }
                        const double base = kept->second.AsNumber();
                        out["vs"] = base != 0.0 ? Json(Round(out["turned"].AsNumber() / base, 0.001)) : Json();
                    }
                    return out;
                });
        }
    }

    void Load()
    {
        // Shots without the HUD hide San Andreas's too (Overlay draws it in Present, before the kit's capture).
        const SkseTestKit::Hooks hooks{ .arrived = &Arrived, .ready = &CjReady, .hud = [](bool a_visible) { Overlay::SetHidden(!a_visible); } };
        if (SkseTestKit::Load({ .name = "AhShitRim", .ini = Ini::kPath, .hooks = hooks })) {
            AddCommands();
            AddLookChecks();
            AddTests();
            AddFeatureChecks();
            AddStealthKills();
            AddRespawnChecks();
            AddKeyChecks();
            AddCarExitChecks();
            AddPadChecks();
        }
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        SkseTestKit::OnMessage(a_message);
    }
}
