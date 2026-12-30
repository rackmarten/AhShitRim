#include "seat_puppet.h"

#include "cj_body.h"
#include "crew.h"
#include "log.h"
#include "pose.h"
#include "seat_pose.h"
#include "vehicles.h"

#include <plugin.h>

#include <CAnimBlendAssocGroup.h>
#include <CAnimBlendAssociation.h>
#include <CAnimBlendHierarchy.h>
#include <CAnimBlendStaticAssociation.h>
#include <CAnimManager.h>
#include <CPedIntelligence.h>
#include <CPlayerPed.h>
#include <CPools.h>
#include <CPopulation.h>
#include <CRideAnimData.h>
#include <CStreaming.h>
#include <CTimer.h>
#include <CVehicle.h>
#include <common.h>

#include <Windows.h>

#include <array>
#include <format>

namespace AhShitRim::SeatPuppet
{
    namespace
    {
        constexpr int   kModel = 105;          // fam1, always there to load
        constexpr int   kTaskPrimary = 3;      // TASK_PRIMARY_PRIMARY
        constexpr float kInstant = 1000.0f;    // a blend delta that switches in one update
        constexpr float kBlended = 0.99f;      // the sit's blend from which its pose is San Andreas's own
        constexpr float kAbove = 3.0f;         // metres over CJ the puppet floats, clear of his vehicle
        constexpr unsigned short kLooped = 0x2;  // ANIMATION_LOOPED

        struct State
        {
            CPed*              ped = nullptr;
            SeatPose::Anim     anim{};          // the sit playing, id -1 before one
            int                vehicleModel = -1;
            unsigned           kept = 0;
            unsigned           restarts = 0;    // times the sit was put back (logged the first few)
            unsigned           steady = 0;      // frames in a row the sit was there in full
            bool               sent = false;    // a valid pose was sent since the last invalid one
            const char*        why = nullptr;   // why the last pose wasn't valid, logged when it changes
            Protocol::BodyState skins{};        // scratch for PoseSkinned
        } state;

        bool LoadModel(int a_model)
        {
            if (CStreaming::ms_aInfoForModel[a_model].m_nLoadState != 1) {  // LOADSTATE_LOADED
                CStreaming::RequestModel(a_model, 0x2 | 0x8);               // game required, keep in memory
                CStreaming::LoadAllRequestedModels(false);
            }
            return CStreaming::ms_aInfoForModel[a_model].m_nLoadState == 1;
        }

        // Whether a_anim is an animation San Andreas has in memory. GetAnimAssociation looks at nothing, so the
        // group and the id are checked here. (plugin-sdk's ms_aAnimAssocGroups is the address of San Andreas's
        // pointer to the groups, not the groups.)
        bool Loaded(const SeatPose::Anim& a_anim)
        {
            auto* groups = *reinterpret_cast<CAnimBlendAssocGroup**>(CAnimManager::ms_aAnimAssocGroups);
            if (!groups || a_anim.group < 0 || a_anim.group >= CAnimManager::ms_numAnimAssocDefinitions) {
                return false;
            }
            const auto& group = groups[a_anim.group];
            const int   index = a_anim.id - group.m_nIdOffset;
            if (!group.m_pAssociations || index < 0 || index >= static_cast<int>(group.m_nNumAnimations)) {
                return false;
            }
            const auto* hierarchy = group.m_pAssociations[index].m_pHeirarchy;
            return hierarchy && hierarchy->m_pSequences;
        }

        // The sit a passenger of a_vehicle plays, as CCarEnterExit::AddInCarAnim picks it; id -1 for none.
        SeatPose::Anim SitFor(CVehicle* a_vehicle)
        {
            const bool         bike = a_vehicle->m_nVehicleClass == VEHICLE_BIKE;
            const CRideAnimData* ride = bike ? a_vehicle->GetRideAnimData() : nullptr;
            SeatPose::Anim     candidates[2];
            const int          count = SeatPose::Candidates(bike, ride ? static_cast<int>(ride->m_nAnimGroup) : -1, a_vehicle->bLowVehicle, candidates);
            for (int i = 0; i < count; i++) {
                if (Loaded(candidates[i])) {
                    return candidates[i];
                }
            }
            return {};
        }

        // A mission ped empty of decisions, no collision, no gravity, nothing hurts it (the crew's puppets' way).
        CPed* Create(const CVector& a_at)
        {
            if (!LoadModel(kModel)) {
                Log(std::format("seat: ped model {} didn't load", kModel));
                return nullptr;
            }
            CPed* ped = CPopulation::AddPed(PED_TYPE_GANG2, kModel, a_at, false);
            if (!ped) {
                Log("seat: San Andreas made no ped for the passengers' pose");
                return nullptr;
            }
            ped->SetCharCreatedBy(2);  // PED_MISSION
            if (ped->m_pIntelligence) {
                ped->m_pIntelligence->SetPedDecisionMakerType(eDecisionMakerType::PED_EMPTY);
                ped->m_pIntelligence->ClearTasks(true, true);
            }
            ped->bApplyGravity = false;
            ped->bBulletProof = true;
            ped->bFireProof = true;
            ped->bCollisionProof = true;
            ped->bMeleeProof = true;
            ped->bExplosionProof = true;
            ped->bInvulnerable = true;
            ped->bUsesCollision = false;
            ped->bDontAcceptIKLookAts = true;
            return ped;
        }

        // Logs why the passengers' pose isn't valid, once each time the reason changes (nullptr: it's valid again).
        void Why(const char* a_why)
        {
            if (a_why != state.why && (a_why || state.why)) {
                Log(a_why ? std::format("seat: no passengers' pose ({})", a_why) : std::string("seat: the passengers' pose is valid"));
            }
            state.why = a_why;
        }

        void SendNone(const char* a_why = nullptr)
        {
            if (a_why) {
                Why(a_why);
            }
            if (state.sent) {
                state.sent = false;
                GetLink().WriteRiderPose(Protocol::RiderPose{});
            }
        }

        void Remove(const char* a_why)
        {
            if (state.ped) {
                if (CPools::ms_pPedPool->IsObjectValid(state.ped)) {
                    CPopulation::RemovePed(state.ped);
                }
                Log(std::format("seat: the passengers' puppet removed ({})", a_why));
            }
            state.ped = nullptr;
            state.anim = {};
            state.vehicleModel = -1;
            state.steady = 0;
            state.why = nullptr;
            SendNone();
        }

        SeatPose::Mat3 FrameOf(const CMatrix& a_m)
        {
            // CMatrix's columns: right (x), up (forward, y), at (up, z).
            return SeatPose::FromColumns({ a_m.right.x, a_m.right.y, a_m.right.z }, { a_m.up.x, a_m.up.y, a_m.up.z }, { a_m.at.x, a_m.at.y, a_m.at.z });
        }

        CAnimBlendAssociation* Playing(RpClump* a_clump, const SeatPose::Anim& a_anim)
        {
            for (auto* assoc = RpAnimBlendClumpGetFirstAssociation(a_clump); assoc; assoc = RpAnimBlendGetNextAssociation(assoc)) {
                if (assoc->m_nAnimGroup == a_anim.group && assoc->m_nAnimId == a_anim.id) {
                    return assoc;
                }
            }
            return nullptr;
        }

        // The sit kept on the puppet, every frame: no task of its own (San Andreas gives an idle ped one, whose anim
        // replaced the sit within a few frames), the sit put back when it went and looped at its full blend, anything
        // else fading out. What it does now shows in the next frame's bones: true when the sit was already there in full.
        bool Hold(CPed* a_ped)
        {
            if (a_ped->m_pIntelligence) {
                a_ped->m_pIntelligence->m_TaskMgr.SetTask(nullptr, kTaskPrimary, false);
            }
            auto* clump = a_ped->m_pRwClump;
            if (!clump) {
                return false;
            }
            auto*      sit = Playing(clump, state.anim);
            const bool full = sit && sit->m_fBlendAmount >= kBlended;
            if (!sit) {
                std::string list;
                for (auto* assoc = RpAnimBlendClumpGetFirstAssociation(clump); assoc; assoc = RpAnimBlendGetNextAssociation(assoc)) {
                    list += std::format(" {}/{} {:.2f}", assoc->m_nAnimGroup, assoc->m_nAnimId, assoc->m_fBlendAmount);
                }
                if (state.restarts++ < 3) {
                    Log(std::format("seat: the passengers' sit {}/{} put on the puppet (it had{})", state.anim.group, state.anim.id, list.empty() ? " nothing" : list));
                }
                sit = CAnimManager::BlendAnimation(clump, state.anim.group, state.anim.id, kInstant);
                if (!sit) {
                    return false;
                }
            }
            sit->m_nFlags |= kLooped;
            sit->m_fBlendDelta = 0.0f;
            sit->m_fBlendAmount = 1.0f;
            for (auto* assoc = RpAnimBlendClumpGetFirstAssociation(clump); assoc; assoc = RpAnimBlendGetNextAssociation(assoc)) {
                if (assoc != sit && assoc->m_fBlendDelta >= 0.0f) {
                    assoc->m_fBlendDelta = -kInstant;
                }
            }
            return full;
        }
    }

    bool IsPuppet(const void* a_entity) { return a_entity && a_entity == state.ped; }

    void KeepAnimated(void* a_ped, float a_step)
    {
        auto*                       ped = static_cast<CPed*>(a_ped);
        std::array<Crew::Blend, 16> blends{};
        std::size_t                 count = 0;
        for (auto* assoc = RpAnimBlendClumpGetFirstAssociation(ped->m_pRwClump); assoc && count < blends.size();
             assoc = RpAnimBlendGetNextAssociation(assoc)) {
            blends[count++] = { assoc->m_fBlendAmount, assoc->m_fBlendDelta, (assoc->m_nFlags & Crew::kBlendDeleteFaded) != 0,
                assoc->m_pHierarchy && assoc->m_pHierarchy->m_pSequences };
        }
        if (count == blends.size() || Crew::LeavesANode(blends.data(), count, a_step)) {
            return;
        }
        if (state.anim.id >= 0 && Loaded(state.anim)) {
            CAnimManager::AddAnimation(ped->m_pRwClump, state.anim.group, state.anim.id);
        } else {
            CAnimManager::AddAnimation(ped->m_pRwClump, ped->m_nAnimGroup, 3);  // ANIM_ID_IDLE
        }
        if (state.kept++ == 0) {
            Log(std::format("seat: the passengers' puppet had no animation to outlive its update ({} fading out); one put on", count));
        }
    }

    void Clear() { Remove("cleared"); }

    void Update(CPlayerPed* a_cj, unsigned a_handover, unsigned a_frame, bool a_owned)
    {
        CVehicle* vehicle = a_owned && a_cj ? Vehicles::Driven(a_cj) : nullptr;
        if (!vehicle || vehicle->m_nMaxPassengers == 0) {
            Remove(a_owned ? "CJ has no passenger seats" : "the link went");
            return;
        }
        const CVector at = a_cj->GetPosition() + CVector(0.0f, 0.0f, kAbove);
        if (state.ped && !CPools::ms_pPedPool->IsObjectValid(state.ped)) {
            state.ped = nullptr;  // San Andreas took it after all
            state.anim = {};
            state.vehicleModel = -1;
        }
        if (!state.ped) {
            state.ped = Create(at);
            if (!state.ped) {
                SendNone("no puppet");
                return;
            }
            Log("seat: the passengers' puppet made");
        }
        CPed* ped = state.ped;
        ped->SetPosn(at);
        ped->SetHeading(0.0f);
        ped->m_fHeadingCurrent = 0.0f;
        ped->m_fHeadingGoal = 0.0f;
        ped->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
        ped->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
        ped->m_fHealth = 100.0f;

        // The sit for this vehicle, once a vehicle (a bike's group is in memory while CJ rides it).
        if (vehicle->m_nModelIndex != state.vehicleModel || state.anim.id < 0) {
            const SeatPose::Anim sit = SitFor(vehicle);
            if (sit.id != state.anim.id || sit.group != state.anim.group || vehicle->m_nModelIndex != state.vehicleModel) {
                Log(std::format("seat: vehicle {} ({}): its passengers sit in animation {}/{}", vehicle->m_nModelIndex,
                    vehicle->m_nVehicleClass == VEHICLE_BIKE ? "a bike" : vehicle->bLowVehicle ? "a low car" : "a car", sit.group, sit.id));
            }
            state.vehicleModel = vehicle->m_nModelIndex;
            state.anim = sit;
        }
        if (state.anim.id < 0) {
            SendNone("no sit for this vehicle");
            return;
        }
        // Valid from the second frame in a row the sit was there in full (the bones read now are the last update's).
        state.steady = Hold(ped) ? state.steady + 1 : 0;

        // Its bones posed (hidden, San Andreas poses nobody), then each joint's skin matrix and point, in its own frame.
        ped->bDontUpdateHierarchy = false;
        ped->UpdateRwMatrix();
        ped->UpdateRwFrame();
        ped->UpdateRpHAnim();
        auto*                 clump = ped->m_pRwClump;
        CAnimBlendAssociation* sit = clump ? Playing(clump, state.anim) : nullptr;
        RpHAnimHierarchy*     hierarchy = clump ? GetAnimHierarchyFromSkinClump(clump) : nullptr;
        if (!sit || !hierarchy || hierarchy->numNodes <= 0 ||
            !CjBody::PoseSkinned(clump, static_cast<std::uint32_t>(hierarchy->numNodes), ped->GetPosition(), state.skins)) {
            SendNone(!sit ? "its sit isn't playing" : !hierarchy || hierarchy->numNodes <= 0 ? "no bones" : "no skin");
            return;
        }
        const CVector         origin = ped->GetPosition();
        const SeatPose::Mat3  frame = FrameOf(*ped->m_matrix);
        const SeatPose::Mat3  back = SeatPose::Transpose(frame);
        auto*                 asPlayer = static_cast<CPlayerPed*>(ped);
        Protocol::RiderPose   pose{};
        pose.frame = a_frame;
        pose.handover = a_handover;
        pose.vehicle = vehicle->m_nModelIndex;
        pose.animGroup = state.anim.group;
        pose.animId = state.anim.id;
        pose.jointCount = SeatPose::kJointCount;
        pose.timeMs = CTimer::m_snTimeInMilliseconds;
        for (std::uint32_t j = 0; j < SeatPose::kJointCount; j++) {
            const int index = RpHAnimIDGetIndex(hierarchy, SeatPose::kJoints[j].saBone);
            RwMatrix  world;
            if (index < 0 || index >= hierarchy->numNodes || !CjBody::BoneWorld(asPlayer, SeatPose::kJoints[j].saBone, world)) {
                SendNone("a joint missing");
                return;
            }
            pose.joints[j].skin = SeatPose::InFrame(state.skins.bones[index], frame);
            const SeatPose::Vec3 joint = SeatPose::Apply(back, { (world.pos.x - origin.x) * Pose::kUnitsPerMeter,
                                                                    (world.pos.y - origin.y) * Pose::kUnitsPerMeter,
                                                                    (world.pos.z - origin.z) * Pose::kUnitsPerMeter });
            pose.joints[j].joint[0] = joint.x;
            pose.joints[j].joint[1] = joint.y;
            pose.joints[j].joint[2] = joint.z;
        }
        pose.flags = (vehicle->m_nVehicleClass == VEHICLE_BIKE ? Protocol::kRiderPoseBike : 0) |
                     (state.steady >= 2 ? Protocol::kRiderPoseValid : 0);
        Why(pose.flags & Protocol::kRiderPoseValid ? nullptr : "its sit blending in");
        GetLink().WriteRiderPose(pose);
        state.sent = true;
    }
}
