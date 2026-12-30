#include "cj_body.h"

#include "aim.h"
#include "camera.h"
#include "characters.h"
#include "cj_gear.h"
#include "crew_puppets.h"
#include "get_in.h"
#include "log.h"
#include "model_sender.h"
#include "rw_texture.h"
#include "seat_puppet.h"
#include "skin_build.h"
#include "skin_model.h"
#include "texture_decode.h"

#include <plugin.h>

#include <CCamera.h>
#include <CModelInfo.h>
#include <CPedIntelligence.h>
#include <CPlayerPed.h>
#include <CTaskSimpleUseGun.h>
#include <CTimer.h>
#include <CWeaponInfo.h>
#include <common.h>

#include <safetyhook.hpp>

#include <Windows.h>

#include <bitset>
#include <chrono>
#include <format>
#include <map>
#include <string>
#include <vector>

namespace AhShitRim::CjBody
{
    namespace
    {
        // ---- San Andreas 1.0 US addresses (gta-reversed names) ----

        constexpr std::uintptr_t kUpdateAnim = 0x535F00;  // CEntity::UpdateAnim (thiscall)
        // CPed::ShoulderBoneRotation: a static cdecl function (gta-reversed), which plugin-sdk calls as a
        // thiscall member: the argument was never popped and a register CjBody's caller kept came back
        // wrong (San Andreas crashed in the runner's stats).
        const auto ShoulderBoneRotation = reinterpret_cast<void(__cdecl*)(RpClump*)>(0x5DF560);

        SafetyHookInline g_updateAnim;

        struct State
        {
            RpGeometry*   geometry = nullptr;  // what the model was built from; a new one (clothes changed) rebuilds it
            std::uint64_t signature = 0;       // and its shape, since a rebuilt geometry can come back at the same address
            bool          failed = false;      // the last build failed; tried again when the geometry changes
            std::uint32_t model = 0;
            std::uint32_t boneCount = 0;
            int           character = -1;             // who he looks like (LookLike), -1 himself
            std::map<int, std::uint32_t> characters;  // each one's model id, the same every time CJ is them: Skyrim keeps what it was sent
            bool          poseLogged = false;
            bool          havePelvis = false;
            CVector       pelvis;     // his pelvis joint from his position, last posed frame (metres)
            std::bitset<512> aimLogged;  // (weapon type x3 + skill) x2 (+1 aiming): its aim pose already logged
            std::size_t      aimHeld = SIZE_MAX;  // which of those he holds now, and for how many frames
            unsigned         aimFrames = 0;
            bool             wasInVehicle = false;  // last posed frame (GetIn::Pending)
            bool             getInLogged = false;
        } state;

        constexpr int kBonePelvis = 2;  // BONE_PELVIS
        constexpr int kBoneHead = 5;    // BONE_HEAD
        constexpr int kBoneRightUpperArm = 22, kBoneRightForeArm = 23, kBoneRightHand = 24, kBoneLeftUpperArm = 32, kBoneLeftForeArm = 33, kBoneLeftHand = 34;
        constexpr int kModeAimWeapon = 0x35;  // MODE_AIMWEAPON: free aim in the third person

        int IndexOf(RpHAnimHierarchy* a_hierarchy, int a_bone)
        {
            for (int i = 0; i < a_hierarchy->numNodes; i++) {
                if (a_hierarchy->pNodeInfo[i].nodeID == a_bone) {
                    return i;
                }
            }
            return -1;
        }

        // Each node's parent, from the hierarchy's push and pop flags (RenderWare walks the nodes depth first: a
        // node without the pop flag is its next node's parent; one with the push flag has a sibling after its
        // subtree).
        std::vector<int> ParentsOf(RpHAnimHierarchy* a_hierarchy)
        {
            std::vector<int> parents(a_hierarchy->numNodes, -1), stack;
            int              current = -1;
            for (int i = 0; i < a_hierarchy->numNodes; i++) {
                parents[i] = current;
                const auto flags = a_hierarchy->pNodeInfo[i].flags;
                if (flags & rpHANIMPUSHPARENTMATRIX) {
                    stack.push_back(current);
                }
                if (flags & rpHANIMPOPPARENTMATRIX) {
                    current = stack.empty() ? -1 : stack.back();
                    if (!stack.empty()) {
                        stack.pop_back();
                    }
                } else {
                    current = i;
                }
            }
            return parents;
        }

        bool Under(const std::vector<int>& a_parents, int a_node, int a_root)
        {
            for (int n = a_node; n >= 0; n = a_parents[n]) {
                if (n == a_root) {
                    return true;
                }
            }
            return false;
        }

        CVector Rotate(const CVector& a_axis, float a_cos, float a_sin, const CVector& a_v)
        {
            // Rodrigues: v cos + (k x v) sin + k (k . v)(1 - cos)
            const CVector cross(a_axis.y * a_v.z - a_axis.z * a_v.y, a_axis.z * a_v.x - a_axis.x * a_v.z, a_axis.x * a_v.y - a_axis.y * a_v.x);
            const float   dot = a_axis.x * a_v.x + a_axis.y * a_v.y + a_axis.z * a_v.z;
            return a_v * a_cos + cross * a_sin + a_axis * (dot * (1.0f - a_cos));
        }

        CVector Pos(const RwMatrix& a_m) { return CVector(a_m.pos.x, a_m.pos.y, a_m.pos.z); }

        // Turns node a_root and everything under it about a_pivot so that a_from points along a_to.
        void Turn(RpHAnimHierarchy* a_hierarchy, const std::vector<int>& a_parents, RwMatrix* a_matrices, int a_root, const CVector& a_pivot, CVector a_from, CVector a_to)
        {
            if (a_from.Magnitude() < 1e-4f || a_to.Magnitude() < 1e-4f) {
                return;
            }
            a_from.Normalize();
            a_to.Normalize();
            CVector     axis(a_from.y * a_to.z - a_from.z * a_to.y, a_from.z * a_to.x - a_from.x * a_to.z, a_from.x * a_to.y - a_from.y * a_to.x);
            const float sin = axis.Magnitude();
            const float cos = a_from.x * a_to.x + a_from.y * a_to.y + a_from.z * a_to.z;
            if (sin < 1e-4f) {
                return;
            }
            axis /= sin;
            for (int i = 0; i < a_hierarchy->numNodes; i++) {
                if (!Under(a_parents, i, a_root)) {
                    continue;
                }
                RwMatrix&     m = a_matrices[i];
                const CVector right = Rotate(axis, cos, sin, CVector(m.right.x, m.right.y, m.right.z));
                const CVector up = Rotate(axis, cos, sin, CVector(m.up.x, m.up.y, m.up.z));
                const CVector at = Rotate(axis, cos, sin, CVector(m.at.x, m.at.y, m.at.z));
                const CVector pos = a_pivot + Rotate(axis, cos, sin, Pos(m) - a_pivot);
                m.right = { right.x, right.y, right.z };
                m.up = { up.x, up.y, up.z };
                m.at = { at.x, at.y, at.z };
                m.pos = { pos.x, pos.y, pos.z };
            }
        }

        CVector Vector(const Pose::Vec3& a_v) { return CVector(a_v.x, a_v.y, a_v.z); }
        Pose::Vec3 Vec(const CVector& a_v) { return { a_v.x, a_v.y, a_v.z }; }

        float Degrees(const CVector& a_a, const CVector& a_b)
        {
            const float lengths = a_a.Magnitude() * a_b.Magnitude();
            const float dot = a_a.x * a_b.x + a_a.y * a_b.y + a_a.z * a_b.z;
            return lengths < 1e-6f ? 0.0f : std::acos(std::clamp(dot / lengths, -1.0f, 1.0f)) * 180.0f / Pose::kPi;
        }

        float PitchOf(const CVector& a_v) { return std::atan2(a_v.z, std::hypot(a_v.x, a_v.y)) * 180.0f / Pose::kPi; }

        // The top of the gun in a hand: the weapon's Z axis (the models' flash parts sit 0.08 to 0.12 m up it, over the
        // grip), the left hand's weapon turned over about X (RenderWeaponPedsForPC).
        CVector GunTop(const RwMatrix& a_hand, bool a_left)
        {
            const CVector z(a_hand.at.x, a_hand.at.y, a_hand.at.z);
            return a_left ? z * -1.0f : z;
        }

        // Once per weapon and way of holding it, held a second (the animation blended in): how the pose came
        // out, so a run of fake_weapons shows it.
        bool FirstAimPose(int a_type, int a_skill, bool a_aiming)
        {
            const std::size_t bit = ((static_cast<std::size_t>(a_type) * 3 + static_cast<std::size_t>(a_skill % 3)) * 2 + (a_aiming ? 1 : 0)) % state.aimLogged.size();
            if (bit != state.aimHeld) {
                state.aimHeld = bit;
                state.aimFrames = 0;
            }
            if (++state.aimFrames != 30 || state.aimLogged.test(bit)) {
                return false;
            }
            state.aimLogged.set(bit);
            return true;
        }

        // San Andreas points a one-handed gun with its arm IK (IKChainManager_c), which hidden leaves the arm
        // half raised and the gun pointing at the sky. So while he uses the gun (aiming or firing) the arm is
        // posed here as San Andreas's IK leaves it (Aim::ReachAlong): straight out on the line from the shoulder
        // to the aim point, then the hand turned so the barrel (its X axis, the weapon's model sits on the hand as
        // it is) points from the muzzle at the aim point. Aiming, that is where San Andreas's crosshair aims, and
        // his head turns to it as San Andreas's look IK turns it (Aim::HeadLook); from the hip, a point straight
        // ahead of his chest (Aim::HipAimPoint), which both arms of a twin gun meet at, mirrored, along the line
        // his shots go (Aim::LineOf). His sides are his chest's too (Aim::ChestFacing): the stance can turn it off
        // his heading.
        void AimArms(CPlayerPed* a_ped, RpHAnimHierarchy* a_hierarchy, RwMatrix* a_matrices)
        {
            const auto& cam = TheCamera.m_aCams[TheCamera.m_nActiveCam];
            const bool  aiming = cam.m_nMode == kModeAimWeapon;
            auto*       task = a_ped->m_pIntelligence ? a_ped->m_pIntelligence->GetTaskUseGun() : nullptr;
            if (a_ped->bIsDucking || (!aiming && !task)) {
                state.aimHeld = SIZE_MAX;
                return;  // he isn't using the gun: his arms are the animation's
            }
            const auto  type = a_ped->m_aWeapons[a_ped->m_nSelectedWepSlot].m_eWeaponType;
            const auto* info = CWeaponInfo::GetWeaponInfo(type, a_ped->GetWeaponSkill(type));
            if (!info) {
                return;
            }
            CVector source, crosshair;
            if (aiming) {
                TheCamera.Find3rdPersonCamTargetVector(20.0f, a_ped->GetPosition() + CVector(0.0f, 0.0f, 0.7f), &source, &crosshair);
            }
            if (!info->m_nFlags.bAimWithArm) {
                // A two-handed gun: San Andreas turns his torso (CPedIK::PointGunInDirection), not posed here.
                // Logged once, how far its barrel (the right hand's X axis) points off the crosshair.
                const int hand = IndexOf(a_hierarchy, kBoneRightHand);
                if (aiming && hand >= 0 && FirstAimPose(type, a_ped->GetWeaponSkill(type), aiming)) {
                    const RwMatrix& h = a_matrices[hand];
                    const CVector   barrel(h.right.x, h.right.y, h.right.z), wanted = crosshair - Pos(h);
                    Log(std::format("aim: CJ's two-handed weapon {} aimed: its barrel {:.0f} degrees off the crosshair ({:.0f} degrees above level "
                                    "for an aim {:.0f} degrees above level)",
                        static_cast<int>(type), Degrees(barrel, wanted), PitchOf(barrel), PitchOf(wanted)));
                }
                return;
            }
            const int        rightUpper = IndexOf(a_hierarchy, kBoneRightUpperArm), leftUpper = IndexOf(a_hierarchy, kBoneLeftUpperArm);
            if (rightUpper < 0 || leftUpper < 0) {
                return;
            }
            const Pose::Vec3 rightShoulder = Vec(Pos(a_matrices[rightUpper])), leftShoulder = Vec(Pos(a_matrices[leftUpper]));
            const Pose::Vec3 forward = Aim::ChestFacing(rightShoulder, leftShoulder, Vec(a_ped->GetForward()));
            const Pose::Vec3 right{ forward.y, -forward.x, 0.0f };
            const CVector    hip = Vector(Aim::HipAimPoint(rightShoulder, leftShoulder, forward));
            const CVector    offset(info->m_vecFireOffset.x, info->m_vecFireOffset.y, info->m_vecFireOffset.z);
            const auto       parents = ParentsOf(a_hierarchy);
            const bool       logPose = FirstAimPose(type, a_ped->GetWeaponSkill(type), aiming);
            std::string      poseLog;
            int              hands[2] = { -1, -1 };
            CVector          barrels[2];
            for (int arm = 0; arm < (info->m_nFlags.bTwinPistol ? 2 : 1); ++arm) {
                const int upper = arm == 0 ? rightUpper : leftUpper;
                const int fore = IndexOf(a_hierarchy, arm == 0 ? kBoneRightForeArm : kBoneLeftForeArm);
                const int hand = IndexOf(a_hierarchy, arm == 0 ? kBoneRightHand : kBoneLeftHand);
                if (fore < 0 || hand < 0) {
                    continue;
                }
                const CVector shoulder = Pos(a_matrices[upper]);
                const CVector target = aiming ? crosshair : hip;
                const auto    line = Aim::ArmLine(forward, right, Vec(target - shoulder), arm == 1);
                const auto    reach = Aim::ReachAlong(Vec(shoulder), line, (Pos(a_matrices[fore]) - shoulder).Magnitude(),
                       (Pos(a_matrices[hand]) - Pos(a_matrices[fore])).Magnitude(), arm == 1 ? Body::Scale(right, -1.0f) : right);
                // The upper arm to the elbow, the forearm to the hand, then the barrel at the target itself.
                Turn(a_hierarchy, parents, a_matrices, upper, shoulder, Pos(a_matrices[fore]) - shoulder, Vector(reach.elbow) - shoulder);
                const CVector elbow = Pos(a_matrices[fore]);
                Turn(a_hierarchy, parents, a_matrices, fore, elbow, Pos(a_matrices[hand]) - elbow, Vector(reach.hand) - elbow);
                // The left hand's weapon is turned over about its X axis (RenderWeaponPedsForPC), which leaves the barrel along X.
                const CVector   fire = arm == 0 ? offset : CVector(offset.x, -offset.y, -offset.z);
                const RwMatrix& h = a_matrices[hand];
                const CVector   axis(h.right.x, h.right.y, h.right.z);
                const CVector   muzzle = Pos(h) + axis * fire.x + CVector(h.up.x, h.up.y, h.up.z) * fire.y + CVector(h.at.x, h.at.y, h.at.z) * fire.z;
                const CVector   barrel = Vector(Aim::BarrelLine(Vec(muzzle), Vec(target)));
                if (logPose) {
                    const CVector reached = Pos(a_matrices[hand]) - shoulder;
                    poseLog += std::format("{} arm {:.0f} degrees above level for an aim {:.0f}, elbow bent {:.0f}, wrist turned {:.0f} to put "
                                           "the barrel on the aim; ",
                        arm == 0 ? "right" : "left", PitchOf(reached), PitchOf(target - shoulder),
                        180.0f - Degrees(shoulder - elbow, Pos(a_matrices[hand]) - elbow), Degrees(axis, barrel));
                }
                Turn(a_hierarchy, parents, a_matrices, hand, Pos(h), axis, barrel);
                hands[arm] = hand;
                barrels[arm] = barrel;
            }
            // The right gun leans in toward his middle, turned about its barrel (Aim::RightGunRoll): a pair's right gun
            // mirrors the left one, a gun on its own leans in as the right one of a pair.
            if (hands[0] >= 0) {
                const bool    pair = hands[1] >= 0;
                const float   leftRoll = pair ? Aim::RollOf(Vec(barrels[1]), Vec(GunTop(a_matrices[hands[1]], true))) : 0.0f;
                const CVector top = GunTop(a_matrices[hands[0]], false);
                const float   rightRoll = Aim::RollOf(Vec(barrels[0]), Vec(top));
                const CVector across = top - barrels[0] * (top.x * barrels[0].x + top.y * barrels[0].y + top.z * barrels[0].z);
                Turn(a_hierarchy, parents, a_matrices, hands[0], Pos(a_matrices[hands[0]]), across,
                    Vector(Aim::RolledTop(Vec(barrels[0]), Aim::RightGunRoll(rightRoll, pair, leftRoll))));
            }
            if (logPose) {
                for (int arm = 0; arm < 2; ++arm) {
                    if (hands[arm] >= 0) {
                        poseLog += std::format("{} gun's top rolled {:.0f} degrees right; ", arm == 0 ? "right" : "left",
                            Aim::RollOf(Vec(barrels[arm]), Vec(GunTop(a_matrices[hands[arm]], arm == 1))) * 180.0f / Pose::kPi);
                    }
                }
            }
            // His head to the crosshair, as San Andreas's look IK turns it (only aiming: from the hip it looks
            // where the animation has it).
            const int head = IndexOf(a_hierarchy, kBoneHead);
            Aim::Look look;
            if (aiming && head >= 0) {
                const CVector neck = Pos(a_matrices[head]);
                look = Aim::HeadLook(forward, Vec(crosshair - neck));
                Turn(a_hierarchy, parents, a_matrices, head, neck, Vector(forward), Vector(Aim::LookLine(forward, look)));
            }
            if (logPose) {
                Log(std::format("aim: CJ's weapon {} (skill {}) {}: {}head turned {:.0f} degrees right and {:.0f} up", static_cast<int>(type), static_cast<int>(a_ped->GetWeaponSkill(type)),
                    aiming ? "aimed" : "from the hip", poseLog, look.turn * 180.0f / Pose::kPi, look.nod * 180.0f / Pose::kPi));
            }
        }

        // Full animation updates for CJ, as if he were on screen: hidden, San Andreas draws nothing,
        // never sees him on screen and only moves his root (RpAnimBlendClumpUpdateAnimations with
        // onScreen false skips the bones). Everyone else as before.
        void __fastcall UpdateAnimHook(CEntity* a_entity)
        {
            const bool cj = a_entity && a_entity == FindPlayerPed(0);
            const bool seat = !cj && SeatPuppet::IsPuppet(a_entity);
            if (cj || seat || CrewPuppets::IsPuppet(a_entity)) {  // v39: the crew's puppets are hidden too, v43 the passengers' one
                a_entity->bOffscreen = false;
                a_entity->bDontUpdateHierarchy = false;
                auto* clump = a_entity->m_pRwClump;
                if (clump && a_entity->m_pRwObject->type == rpCLUMP && RpAnimBlendClumpGetFirstAssociation(clump)) {
                    const float step = CTimer::ms_fTimeStep / 50.0f;
                    if (cj) {
                        CjGear::HoldCjAnim(static_cast<CPlayerPed*>(a_entity));  // a skydive's pose, if he is in one
                    } else if (seat) {
                        SeatPuppet::KeepAnimated(a_entity, step);
                    } else {
                        CrewPuppets::KeepAnimated(a_entity, step);  // never a clump left with no node
                    }
                    RpAnimBlendClumpUpdateAnimations(clump, step, true);
                }
                return;
            }
            g_updateAnim.thiscall(a_entity);
        }

        RpAtomic* SkinnedAtomic(RpClump* a_clump, int* a_atomics = nullptr)
        {
            struct Found
            {
                RpAtomic* atomic = nullptr;
                int       count = 0;
            } found;
            RpClumpForAllAtomics(
                a_clump,
                [](RpAtomic* a_atomic, void* a_data) -> RpAtomic* {
                    auto* f = static_cast<Found*>(a_data);
                    f->count++;
                    if (!f->atomic && a_atomic->geometry && RpSkinGeometryGetSkin(a_atomic->geometry)) {
                        f->atomic = a_atomic;
                    }
                    return a_atomic;
                },
                &found);
            if (a_atomics) {
                *a_atomics = found.count;
            }
            return found.atomic;
        }

        std::uint64_t Signature(RpGeometry* a_geometry)
        {
            if (!a_geometry) {
                return 0;
            }
            const auto* skin = RpSkinGeometryGetSkin(a_geometry);
            return (static_cast<std::uint64_t>(a_geometry->numVertices) << 40) ^ (static_cast<std::uint64_t>(a_geometry->numTriangles) << 16) ^
                   (static_cast<std::uint64_t>(a_geometry->matList.numMaterials) << 8) ^ (skin ? RpSkinGetNumBones(const_cast<RpSkin*>(skin)) : 0) ^
                   reinterpret_cast<std::uintptr_t>(a_geometry->morphTarget ? a_geometry->morphTarget[0].verts : nullptr);
        }

        Body::RwRows ToFrame(const RwMatrix& a_m)
        {
            return { { a_m.right.x, a_m.right.y, a_m.right.z }, { a_m.up.x, a_m.up.y, a_m.up.z }, { a_m.at.x, a_m.at.y, a_m.at.z },
                { a_m.pos.x, a_m.pos.y, a_m.pos.z } };
        }

        RwFrame* FrameOf(RpAtomic* a_atomic) { return static_cast<RwFrame*>(a_atomic->object.object.parent); }

        // A skinned clump's model as a SkinModel of kind a_kind, its bones the skin's; empty (logged, a_what names it) when
        // it can't be read.
        std::vector<std::uint8_t> ReadSkinned(RpClump* a_clump, const std::string& a_what, const std::string& a_name, std::uint32_t a_kind,
            std::uint32_t& a_boneCount, RpGeometry** a_geometry = nullptr, bool a_keepWinding = false)
        {
            const auto        start = std::chrono::steady_clock::now();
            int               atomics = 0;
            RpAtomic*         atomic = a_clump ? SkinnedAtomic(a_clump, &atomics) : nullptr;
            RpGeometry*       geometry = atomic ? atomic->geometry : nullptr;
            RpHAnimHierarchy* hierarchy = a_clump ? GetAnimHierarchyFromSkinClump(a_clump) : nullptr;
            if (a_geometry) {
                *a_geometry = geometry;
            }
            if (!geometry || !hierarchy) {
                Log(std::format("body: {} has no skinned geometry ({} atomics) or no skeleton, nothing to draw in Skyrim", a_what, atomics));
                return {};
            }
            RpSkin* skin = RpSkinGeometryGetSkin(geometry);
            if ((geometry->flags & rpGEOMETRYNATIVE) != 0 || !geometry->morphTarget || !geometry->morphTarget[0].verts || !geometry->triangles) {
                Log(std::format("body: {}'s geometry has no vertex data in memory (flags 0x{:X})", a_what, geometry->flags));
                return {};
            }
            const std::uint32_t bones = (std::min)(RpSkinGetNumBones(skin), static_cast<RwUInt32>(hierarchy->numNodes));
            if (bones == 0 || bones > Protocol::kBodyBoneMax) {
                Log(std::format("body: {}'s skin has {} bones and its skeleton {}; at most {} are supported", a_what, RpSkinGetNumBones(skin),
                    hierarchy->numNodes, Protocol::kBodyBoneMax));
                return {};
            }

            SkinModel::ModelIn model;
            model.name = a_name.substr(0, 31);
            model.kind = a_kind;
            for (std::uint32_t i = 0; i < bones; i++) {
                model.boneIds.push_back(static_cast<std::uint32_t>(hierarchy->pNodeInfo[i].nodeID));
            }

            // Textures, one per raster, and the materials that use them.
            std::map<RwRaster*, std::int32_t>  byRaster;
            std::vector<SkinBuild::Material> materials;
            std::string                        textureLog;
            for (int m = 0; m < geometry->matList.numMaterials; m++) {
                const RpMaterial*   material = geometry->matList.materials[m];
                SkinBuild::Material out;
                out.color[0] = material->color.red;
                out.color[1] = material->color.green;
                out.color[2] = material->color.blue;
                out.color[3] = material->color.alpha;
                if (RwTexture* texture = material->texture; texture && texture->raster) {
                    const auto found = byRaster.find(texture->raster);
                    if (found != byRaster.end()) {
                        out.texture = found->second;
                    } else {
                        std::string why;
                        auto        read = RwTextures::Read(texture, why);
                        if (read.rgba.empty()) {
                            Log(std::format("body: texture {} of {} left white: {}", static_cast<const char*>(texture->name), a_what, why));
                            out.texture = -1;
                        } else {
                            textureLog += std::format(" {} {}x{}", static_cast<const char*>(texture->name), read.width, read.height);
                            out.texture = static_cast<std::int32_t>(model.textures.size());
                            model.textures.push_back(std::move(read));
                        }
                        byRaster[texture->raster] = out.texture;
                    }
                    if (out.texture >= 0 && TextureDecode::HasAlpha(model.textures[out.texture].rgba)) {
                        out.flags |= Protocol::kSkinMeshCutout;
                    }
                }
                materials.push_back(out);
            }

            SkinBuild::Geometry in;
            in.vertexCount = static_cast<std::uint32_t>(geometry->numVertices);
            in.positions = reinterpret_cast<const float*>(geometry->morphTarget[0].verts);
            in.normals = reinterpret_cast<const float*>(geometry->morphTarget[0].normals);
            in.uvs = geometry->numTexCoordSets > 0 ? reinterpret_cast<const float*>(geometry->texCoords[0]) : nullptr;
            in.boneIndices = RpSkinGetVertexBoneIndices(skin);
            in.weights = reinterpret_cast<const float*>(RpSkinGetVertexBoneWeights(skin));
            in.boneCount = bones;
            in.triangleCount = static_cast<std::uint32_t>(geometry->numTriangles);
            in.triangles = reinterpret_cast<const std::uint16_t*>(geometry->triangles);
            in.keepWinding = a_keepWinding;
            SkinBuild::Stats stats;
            model.meshes = SkinBuild::Meshes(in, materials, &stats);

            std::uint32_t vertices = 0, triangles = 0;
            for (const auto& mesh : model.meshes) {
                vertices += static_cast<std::uint32_t>(mesh.vertices.size());
                triangles += static_cast<std::uint32_t>(mesh.indices.size() / 3);
            }
            auto blob = SkinModel::Serialize(model);
            int  halved = 0;
            while (blob.size() > Protocol::kModelSizeMax && SkinModel::HalveBiggestTexture(model)) {
                halved++;
                blob = SkinModel::Serialize(model);
            }
            if (halved) {
                Log(std::format("body: {}'s textures are too big to send, halved {} time(s)", a_what, halved));
            }
            if (blob.size() > Protocol::kModelSizeMax || !SkinModel::Parse(blob.data(), blob.size())) {
                Log(std::format("body: {}'s model ({} bytes, {} meshes) would not load in Skyrim, not sent", a_what, blob.size(), model.meshes.size()));
                return {};
            }
            a_boneCount = bones;
            const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            Log(std::format("body: {}'s model read in {:.1f} ms: {} meshes, {} vertices, {} triangles ({} turned round, {} dropped, "
                            "{} vertices without weight, {} weights on bones past the skeleton), {} bones ({} space), {} textures:{}; {} bytes",
                a_what, ms, model.meshes.size(), vertices, triangles, stats.flipped, stats.dropped, stats.unweighted, stats.foreignBones, bones,
                (hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) ? "local" : "world", model.textures.size(),
                textureLog.empty() ? " none" : textureLog, blob.size()));
            return blob;
        }

        // Reads CJ's model from his clump; false (logged) when it can't.
        bool Build(CPlayerPed* a_ped)
        {
            RpGeometry*   geometry = nullptr;
            std::uint32_t bones = 0;
            state.failed = true;
            const auto blob = ReadSkinned(a_ped->m_pRwClump, "CJ", "CJ", Protocol::kSkinModelBody, bones, &geometry);
            state.geometry = geometry;
            state.signature = Signature(geometry);
            if (blob.empty()) {
                return false;
            }
            // New for every build of CJ himself (his clothes), also across restarts.
            state.model = state.character < 0 ? ModelSender::NewId() : 0;
            if (!state.model) {
                auto& id = state.characters[state.character];
                id = id ? id : ModelSender::NewId();
                state.model = id;
            }
            state.boneCount = bones;
            auto       chunks = SkinModel::Chunks(state.model, blob);
            const auto chunkCount = chunks.size();
            ModelSender::Set(ModelSender::kBodyKey, state.model, std::move(chunks), "body: CJ's model");
            state.failed = false;
            Log(std::format("body: CJ's model is {:08X}, {} chunks", state.model, chunkCount));
            return true;
        }

        // Milliseconds since the first frame on the high-resolution clock (GetTickCount ticks in 16 ms steps, too coarse to
        // interpolate 30 frames a second by).
        std::uint32_t Clock()
        {
            static LARGE_INTEGER frequency{}, start{};
            if (!frequency.QuadPart) {
                ::QueryPerformanceFrequency(&frequency);
                ::QueryPerformanceCounter(&start);
            }
            LARGE_INTEGER now;
            ::QueryPerformanceCounter(&now);
            return static_cast<std::uint32_t>((now.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart);
        }
    }

    namespace
    {
        std::uint32_t g_frameMs = 0;
        bool          g_frameLatched = false;
    }

    void BeginFrame()
    {
        g_frameMs = Clock();
        g_frameLatched = true;
    }

    std::uint32_t NowMs() { return g_frameLatched ? g_frameMs : Clock(); }

    bool BoneWorld(CPlayerPed* a_ped, int a_boneId, RwMatrixTag& a_out)
    {
        auto*             clump = a_ped->m_pRwClump;
        auto*             atomic = clump ? SkinnedAtomic(clump) : nullptr;
        RpHAnimHierarchy* hierarchy = clump ? GetAnimHierarchyFromSkinClump(clump) : nullptr;
        if (!atomic || !hierarchy) {
            return false;
        }
        const int index = RpHAnimIDGetIndex(hierarchy, a_boneId);
        const RwMatrix* matrices = RpHAnimHierarchyGetMatrixArray(hierarchy);
        if (index < 0 || !matrices) {
            return false;
        }
        a_out = matrices[index];
        if (hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) {
            const RwMatrix* atomicLtm = RwFrameGetLTM(FrameOf(atomic));
            if (!atomicLtm) {
                return false;
            }
            RwMatrix world;
            RwMatrixMultiply(&world, &a_out, atomicLtm);
            a_out = world;
        }
        return true;
    }

    std::vector<std::uint8_t> ReadSkinnedModel(RpClump* a_clump, const std::string& a_name, std::uint32_t a_kind, std::uint32_t& a_boneCount, bool a_keepWinding)
    {
        return ReadSkinned(a_clump, "the " + a_name, a_name, a_kind, a_boneCount, nullptr, a_keepWinding);
    }

    bool PoseSkinned(RpClump* a_clump, std::uint32_t a_boneCount, const CVector& a_feet, Protocol::BodyState& a_out)
    {
        auto*             atomic = a_clump ? SkinnedAtomic(a_clump) : nullptr;
        RpHAnimHierarchy* hierarchy = a_clump ? GetAnimHierarchyFromSkinClump(a_clump) : nullptr;
        RpSkin*           skin = atomic ? RpSkinGeometryGetSkin(atomic->geometry) : nullptr;
        if (!hierarchy || !skin || a_boneCount > Protocol::kBodyBoneMax) {
            return false;
        }
        const RwMatrix* matrices = RpHAnimHierarchyGetMatrixArray(hierarchy);
        const RwMatrix* skinToBone = RpSkinGetSkinToBoneMatrices(skin);
        const RwMatrix* atomicLtm = RwFrameGetLTM(FrameOf(atomic));
        if (!matrices || !skinToBone || !atomicLtm) {
            return false;
        }
        const bool local = (hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) != 0;
        const auto atomicFrame = ToFrame(*atomicLtm);
        a_out.boneCount = a_boneCount;
        for (std::uint32_t i = 0; i < a_boneCount; i++) {
            a_out.bones[i] = Body::ToBone(Body::SkinToWorld(ToFrame(skinToBone[i]), ToFrame(matrices[i]), atomicFrame, local), Vec(a_feet));
        }
        return true;
    }

    Body::RwRows Rows(const RwMatrixTag& a_m) { return ToFrame(a_m); }

    void TurnBone(RpClump* a_clump, int a_boneId, const CVector& a_from, const CVector& a_to)
    {
        RpHAnimHierarchy* hierarchy = a_clump ? GetAnimHierarchyFromSkinClump(a_clump) : nullptr;
        RwMatrix*         matrices = hierarchy ? RpHAnimHierarchyGetMatrixArray(hierarchy) : nullptr;
        if (!matrices || (hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) != 0) {
            return;
        }
        const int index = IndexOf(hierarchy, a_boneId);
        if (index >= 0) {
            Turn(hierarchy, ParentsOf(hierarchy), matrices, index, Pos(matrices[index]), a_from, a_to);
        }
    }

    void AimRightArm(RpClump* a_clump, const CVector& a_forward, const CVector& a_target)
    {
        RpHAnimHierarchy* hierarchy = a_clump ? GetAnimHierarchyFromSkinClump(a_clump) : nullptr;
        RwMatrix*         matrices = hierarchy ? RpHAnimHierarchyGetMatrixArray(hierarchy) : nullptr;
        if (!matrices || (hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) != 0) {
            return;
        }
        const int upper = IndexOf(hierarchy, kBoneRightUpperArm), fore = IndexOf(hierarchy, kBoneRightForeArm), hand = IndexOf(hierarchy, kBoneRightHand);
        const int leftUpper = IndexOf(hierarchy, kBoneLeftUpperArm);
        if (upper < 0 || fore < 0 || hand < 0 || leftUpper < 0) {
            return;
        }
        const auto       parents = ParentsOf(hierarchy);
        const Pose::Vec3 rightShoulder = Vec(Pos(matrices[upper])), leftShoulder = Vec(Pos(matrices[leftUpper]));
        const Pose::Vec3 forward = Aim::ChestFacing(rightShoulder, leftShoulder, Vec(a_forward));
        const Pose::Vec3 right{ forward.y, -forward.x, 0.0f };
        const CVector    shoulder = Pos(matrices[upper]);
        const auto       line = Aim::ArmLine(forward, right, Vec(a_target - shoulder), false);
        const auto       reach = Aim::ReachAlong(Vec(shoulder), line, (Pos(matrices[fore]) - shoulder).Magnitude(),
                  (Pos(matrices[hand]) - Pos(matrices[fore])).Magnitude(), right);
        Turn(hierarchy, parents, matrices, upper, shoulder, Pos(matrices[fore]) - shoulder, Vector(reach.elbow) - shoulder);
        const CVector elbow = Pos(matrices[fore]);
        Turn(hierarchy, parents, matrices, fore, elbow, Pos(matrices[hand]) - elbow, Vector(reach.hand) - elbow);
        const RwMatrix& h = matrices[hand];
        const CVector   axis(h.right.x, h.right.y, h.right.z);
        Turn(hierarchy, parents, matrices, hand, Pos(h), axis, a_target - Pos(h));
    }

    CVector HipFacing(CPlayerPed* a_ped)
    {
        RwMatrix right, left;
        if (!BoneWorld(a_ped, kBoneRightUpperArm, right) || !BoneWorld(a_ped, kBoneLeftUpperArm, left)) {
            return Vector(Aim::Ahead(Vec(a_ped->GetForward())));
        }
        return Vector(Aim::ChestFacing(Vec(Pos(right)), Vec(Pos(left)), Vec(a_ped->GetForward())));
    }

    bool Pelvis(CVector& a_offset)
    {
        a_offset = state.pelvis;
        return state.havePelvis;
    }

    void Rebuild()
    {
        state.geometry = nullptr;  // Update sees a geometry it hasn't built
    }

    void LookLike(int a_character)
    {
        state.character = a_character;
        Rebuild();
    }

    void Install()
    {
        g_updateAnim = safetyhook::create_inline(reinterpret_cast<void*>(kUpdateAnim), reinterpret_cast<void*>(&UpdateAnimHook));
        Log(g_updateAnim ? "body: CEntity::UpdateAnim hooked, CJ animates in full while hidden" : "body: could not hook CEntity::UpdateAnim");
    }

    void Update(CPlayerPed* a_ped, const CVector& a_spawn, float a_lift, unsigned a_handover, unsigned a_frame)
    {
        auto* clump = a_ped->m_pRwClump;
        auto* atomic = clump ? SkinnedAtomic(clump) : nullptr;
        if (atomic && (atomic->geometry != state.geometry || Signature(atomic->geometry) != state.signature)) {
            Build(a_ped);  // ModelSender sends it
        }
        if (!atomic || state.failed) {
            return;
        }
        RpHAnimHierarchy* hierarchy = GetAnimHierarchyFromSkinClump(clump);
        RpSkin*           skin = RpSkinGeometryGetSkin(atomic->geometry);
        if (!hierarchy || !skin) {
            return;
        }

        // Just put in a vehicle: his sitting animation was added after this frame's animation update, so his bones still
        // hold the get-in's last keyframe, offset from the seat now (protocol/cpp/get_in.h). It blends in at once, so one
        // more update a millisecond long has him sitting, as San Andreas's next frame would.
        if (const bool in = a_ped->bInVehicle; in != state.wasInVehicle) {
            std::vector<GetIn::Blend> blends;
            for (auto* assoc = RpAnimBlendClumpGetFirstAssociation(clump); assoc; assoc = RpAnimBlendGetNextAssociation(assoc)) {
                blends.push_back({ assoc->m_fBlendAmount, assoc->m_fBlendDelta });
            }
            if (GetIn::Pending(state.wasInVehicle, in, blends)) {
                RpAnimBlendClumpUpdateAnimations(clump, GetIn::kStep, true);
                if (!state.getInLogged) {
                    state.getInLogged = true;
                    Log("body: put in a vehicle, his sitting animation blended in before posing him (logged once)");
                }
            }
            state.wasInVehicle = in;
        }
        // Nothing drew CJ, so nothing posed his bones from this frame's animation.
        a_ped->bDontUpdateHierarchy = false;
        a_ped->UpdateRwMatrix();  // the clump's frame where CJ is now (also after the origin moved)
        a_ped->UpdateRwFrame();
        a_ped->UpdateRpHAnim();
        // CPed::PreRender then sets the breast bones from the posed upper arms, for CJ's own model only: its shoulders hang
        // on them; hidden it never runs, and the shoulders stretched back to wherever those bones were left. On everyone
        // else they are the chest: turned with the arms, they pressed a dent into the women's.
        // His arm aimed first, so the shoulder follows it.
        if ((hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) == 0 && RpHAnimHierarchyGetMatrixArray(hierarchy)) {
            AimArms(a_ped, hierarchy, RpHAnimHierarchyGetMatrixArray(hierarchy));
        }
        if (CharacterModels::Himself(a_ped)) {
            ShoulderBoneRotation(clump);
        }
        const RwMatrix* matrices = RpHAnimHierarchyGetMatrixArray(hierarchy);
        const RwMatrix* skinToBone = RpSkinGetSkinToBoneMatrices(skin);
        const bool      local = (hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) != 0;
        const RwMatrix* atomicLtm = RwFrameGetLTM(FrameOf(atomic));
        if (!matrices || !skinToBone || !atomicLtm) {
            return;
        }
        if (!state.poseLogged) {
            state.poseLogged = true;
            Log(std::format("body: posing CJ's {} bones every frame (hierarchy flags 0x{:X})", state.boneCount, hierarchy->flags));
        }

        const float     ground = a_ped->GetDistanceFromCentreOfMassToBaseOfModel();
        const CVector   feet = a_ped->GetPosition() - CVector(0.0f, 0.0f, ground);
        const CVector   spawnFeet = a_spawn - CVector(0.0f, 0.0f, ground + a_lift);
        const auto      atomicFrame = ToFrame(*atomicLtm);
        Protocol::BodyState body{};
        body.frame = a_frame;
        body.flags = Protocol::kBodyValid;
        body.handover = a_handover;
        body.model = state.model;
        body.boneCount = state.boneCount;
        body.timeMs = NowMs();
        for (std::uint32_t i = 0; i < state.boneCount; i++) {
            const auto world = Body::SkinToWorld(ToFrame(skinToBone[i]), ToFrame(matrices[i]), atomicFrame, local);
            body.bones[i] = Body::ToBone(world, Vec(feet));
        }
        // His pelvis joint, for seating him where Skyrim's player sits (Scenes).
        state.havePelvis = false;
        for (int i = 0; i < hierarchy->numNodes; i++) {
            if (hierarchy->pNodeInfo[i].nodeID == kBonePelvis) {
                const Body::Vec3 at{ matrices[i].pos.x, matrices[i].pos.y, matrices[i].pos.z };
                const auto       joint = local ? Body::Apply(atomicFrame, at) : at;
                const auto&      position = a_ped->GetPosition();
                state.pelvis = CVector(joint.x - position.x, joint.y - position.y, joint.z - position.z);
                state.havePelvis = true;
                break;
            }
        }
        const auto toSkyrim = [&](const CVector& a_point, float (&a_out)[3]) {
            const CVector d = a_point - spawnFeet;
            a_out[0] = d.x * Pose::kUnitsPerMeter;
            a_out[1] = d.y * Pose::kUnitsPerMeter;
            a_out[2] = d.z * Pose::kUnitsPerMeter;
        };
        toSkyrim(feet, body.feet);
        const auto& cam = TheCamera.m_aCams[TheCamera.m_nActiveCam];
        // San Andreas shakes its camera (CamShake: an explosion close by) on its final matrix, after the active
        // camera is done: that shake goes on top while it lasts (CCamera::Process lets it fade 0.28 a second).
        CVector source = cam.m_vecSource;
        const float shake = TheCamera.m_fCamShakeForce - 0.28f * static_cast<float>(CTimer::m_snTimeInMilliseconds - TheCamera.m_nCamShakeStart) / 1000.0f;
        if (shake > 0.0f) {
            const CVector offset = TheCamera.GetPosition() - cam.m_vecSource;
            if (offset.Magnitude() < 1.0f) {
                source += offset;
            }
        }
        CVector front = cam.m_vecFront;
        CVector camUp = cam.m_vecUp;
        // A vehicle's look left, right or behind (v23): the active camera's front turns aside but its source stays at
        // the follow spot behind the vehicle; only the matrix CCamera::Process ends up with, which San Andreas draws
        // with, moves beside it (measured on an NRG-500: 7.5 m apart looking left, 11.3 m looking behind). Skyrim's
        // camera takes that one then: from the source it looked sideways from behind the vehicle.
        if (a_ped->bInVehicle && (cam.m_bLookingLeft || cam.m_bLookingRight || cam.m_bLookingBehind)) {
            const CMatrix& final = TheCamera.m_mCameraMatrix;  // forward on its y row, up on its z row
            source = final.GetPosition();
            front = final.GetForward();
            camUp = final.at;
        }
        // A vehicle's first-person view (MODE_1STPERSON) sits at its front seat, at head height, inside the
        // vehicle: San Andreas doesn't draw its player's vehicle then, Skyrim does. So it moves out of the col model's
        // box the way it looks: in front of the bonnet, a bike's handlebars or an aircraft's nose.
        if (a_ped->bInVehicle && a_ped->m_pVehicle && cam.m_nMode == MODE_1STPERSON) {
            CVehicle*      vehicle = a_ped->m_pVehicle;
            const auto*    info = CModelInfo::GetModelInfo(vehicle->m_nModelIndex);
            if (info && info->m_pColModel) {
                const CMatrix& m = vehicle->GetMatrix();  // right, up (forward) and at (up) rows
                const CVector  rel = source - m.pos;
                const float    seat[3] = { rel.Dot(m.right), rel.Dot(m.up), rel.Dot(m.at) };
                const float    look[3] = { front.Dot(m.right), front.Dot(m.up), front.Dot(m.at) };
                const auto&    box = info->m_pColModel->m_boundBox;
                const float    lo[3] = { box.m_vecMin.x, box.m_vecMin.y, box.m_vecMin.z };
                const float    hi[3] = { box.m_vecMax.x, box.m_vecMax.y, box.m_vecMax.z };
                float          out[3];
                Camera::OutOfBox(seat, look, lo, hi, Camera::kBumperMargin, out);
                source = m.pos + m.right * out[0] + m.up * out[1] + m.at * out[2];
            }
        }
        toSkyrim(source, body.cameraPosition);
        const auto forward = Body::Normalize(Vec(front), { 0.0f, 1.0f, 0.0f });
        body.cameraForward[0] = forward.x;
        body.cameraForward[1] = forward.y;
        body.cameraForward[2] = forward.z;
        // Its roll: the death camera looks straight down with a fixed up, sliding from side to side.
        const auto up = Body::Normalize(Vec(camUp), { 0.0f, 0.0f, 1.0f });
        body.cameraUp[0] = up.x;
        body.cameraUp[1] = up.y;
        body.cameraUp[2] = up.z;
        body.cameraFov = cam.m_fFOV;
        if (Body::Finite(body)) {
            GetLink().WriteBody(body);
        }
    }
}
