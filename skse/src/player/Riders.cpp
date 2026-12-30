#include "player/Riders.h"

#include "Ini.h"
#include "link/LinkService.h"
#include "player/Homies.h"
#include "passengers.h"
#include "seat_pose.h"

namespace AhShitRim::Riders
{
    namespace
    {
        using SeatPose::kSkyrimBoneCount;

        // A rider's skeleton in its bind pose, from its skins (each bone's skin-to-bone transform undone), in its
        // 3D root's space: what San Andreas's pose turns (protocol/cpp/seat_pose.h).
        struct Bind
        {
            RE::NiPointer<RE::NiAVObject>                  root;  // the 3D these were read for, held so its nodes outlive a Reset3D
            std::array<RE::NiAVObject*, kSkyrimBoneCount>  nodes{};
            std::array<SeatPose::Mat3, kSkyrimBoneCount>   rotate{};
            std::array<SeatPose::Vec3, kSkyrimBoneCount>   at{};
            std::array<bool, kSkyrimBoneCount>             have{};
            std::array<int, kSkyrimBoneCount>              aimChild{};  // the index its aim bone has here, -1 for none
            SeatPose::Mat3                                 frame;  // its body's frame in the root's space (SeatPose::BodyFrame)
            bool                                           ready = false;  // the bones the pose needs are all there
            int                                            tries = 0;      // reads of this 3D so far (its skins may attach late)
            int                                            wait = 0;       // frames since the last read, while not ready
        };

        constexpr int kBindTries = 5;        // reads of a rider's 3D before it keeps Skyrim's sit for good
        constexpr int kBindRetryFrames = 30;  // frames between them

        // How near the last pose put a rider's hips, hands and feet to San Andreas's (the test kit's check).
        struct Contact
        {
            bool  posed = false;
            float pelvis = 0.0f;
            float hands[2]{};
            float feet[2]{};
            float torso = 0.0f;  // degrees: the spine (pelvis to chest) or the shoulders' line off San Andreas's, the worse
        };

        struct Rider
        {
            RE::ActorHandle handle;
            RE::FormID      id = 0;
            int             seat = 0;
            float           out = -1.0f;  // seconds since it began to step out with CJ (Passengers::ExitPath), -1 while it sits
            RE::NiMatrix3   turn;           // his seat's frame in the world as last held: columns right, forward, up
            bool            turned = false; // while he sits (not stepping out)
            SeatPose::Vec3  seatAt{};       // v43: his seat's point in the world as last held
            Bind            bind;
            Contact         contact;
        };

        struct State
        {
            std::vector<Rider>  riders;
            bool                boarded = false;  // CJ got in and the followers were seated (or there were none)
            Protocol::BodyBone  seats[Protocol::kSeatMax]{};  // the vehicle's seats last frame, for getting out
            RE::NiPoint3        feet;
            Protocol::BodyBone  frame{};  // how the vehicle is turned, last frame
            float               floor = std::numeric_limits<float>::quiet_NaN();  // its ground from its feet (Passengers::FloorOf)
            bool                settled = false;  // a frame in the vehicle with no enter or leave task: a leave task after it is CJ getting out
            std::string         sitEvent = "IdleSitCrossLeggedEnter";
            std::string         standEvent = "IdleForceDefaultState";
            float               drop = Passengers::kSeatDrop;
            Protocol::RiderPose pose{};       // v43: San Andreas's passengers' pose, this frame's
            bool                havePose = false;
            bool                loggedPose = false;
        } state;

        RE::Actor* ActorOf(const Rider& a_rider)
        {
            auto ptr = a_rider.handle.get();
            return ptr.get();
        }

        void Hold(RE::Actor* a_actor, const RE::NiPoint3& a_at, float a_heading)
        {
            a_actor->SetPosition(a_at, true);
            a_actor->SetHeading(a_heading);
            if (auto* controller = a_actor->GetCharController()) {
                controller->SetLinearVelocityImpl(RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f));
                controller->fallStartHeight = a_at.z;
                controller->fallTime = 0.0f;
            }
        }

        // The followers near the player sit down in the vehicle's free seats.
        void Board(RE::PlayerCharacter* a_player, const Protocol::BodyState& a_vehicle)
        {
            state.boarded = true;
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists || a_vehicle.seatCount == 0) {
                return;
            }
            std::vector<RE::Actor*>             actors;
            std::vector<Passengers::Follower>   followers;
            const auto                          centre = a_player->GetPosition();
            for (auto& handle : lists->highActorHandles) {
                auto  ptr = handle.get();
                auto* actor = ptr.get();
                if (!actor || actor == a_player || !actor->IsPlayerTeammate() || actor->IsDead() || !actor->Is3DLoaded() || actor->IsOnMount() ||
                    actor->IsAMount() || actor->IsInKillMove() || Homies::IsBackup(actor)) {
                    continue;
                }
                actors.push_back(actor);
                followers.push_back({ actor->GetFormID(), actor->GetPosition().GetDistance(centre) });
            }
            const auto seats = Passengers::Assign(followers, a_vehicle.seatCount);
            for (std::size_t i = 0; i < actors.size(); i++) {
                if (seats[i] < 0) {
                    continue;
                }
                auto* actor = actors[i];
                state.riders.push_back({ actor->CreateRefHandle(), actor->GetFormID(), seats[i] });
                actor->NotifyAnimationGraph(state.sitEvent);
                SKSE::log::info("riders: {} ({:08X}) gets in, seat {} of {}", actor->GetName(), actor->GetFormID(), seats[i], a_vehicle.seatCount);
            }
        }

        // A seat's frame in the world: its rotation's axes as the columns of a matrix (X right, Y forward, Z up, as a
        // Skyrim model's are).
        RE::NiMatrix3 FrameOf(const Protocol::BodyBone& a_seat)
        {
            const auto    q = Passengers::QuatOf(a_seat);
            const Passengers::Vec3 axes[3] = { Passengers::Rotate(q, { 1.0f, 0.0f, 0.0f }), Passengers::Rotate(q, { 0.0f, 1.0f, 0.0f }),
                Passengers::Rotate(q, { 0.0f, 0.0f, 1.0f }) };
            RE::NiMatrix3 out;
            for (int c = 0; c < 3; c++) {
                out.entry[0][c] = axes[c].x;
                out.entry[1][c] = axes[c].y;
                out.entry[2][c] = axes[c].z;
            }
            return out;
        }

        SeatPose::Mat3 ToMat(const RE::NiMatrix3& a_m)
        {
            SeatPose::Mat3 out;
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) {
                    out.m[r][c] = a_m.entry[r][c];
                }
            }
            return out;
        }

        RE::NiMatrix3 ToNi(const SeatPose::Mat3& a_m)
        {
            RE::NiMatrix3 out;
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) {
                    out.entry[r][c] = a_m.m[r][c];
                }
            }
            return out;
        }

        SeatPose::Vec3 ToVec(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y, a_p.z }; }

        float Distance(const SeatPose::Vec3& a_a, const RE::NiPoint3& a_b) { return a_b.GetDistance({ a_a.x, a_a.y, a_a.z }); }

        int IndexOf(const char* a_name)
        {
            for (std::uint32_t i = 0; i < kSkyrimBoneCount; i++) {
                if (std::string_view(SeatPose::kSkyrimBones[i].name) == a_name) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        int IndexOf(SeatPose::Joint a_joint)
        {
            for (std::uint32_t i = 1; i < kSkyrimBoneCount; i++) {  // past the COM, which shares the pelvis's joint
                if (SeatPose::kSkyrimBones[i].joint == a_joint && SeatPose::kSkyrimBones[i].blend <= 0.0f) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        // The rider's bind pose read from his skins: a bone's world transform in the bind pose is its skin's root
        // parent's now, out of the skin (rootParentToSkin undone), out of the bone (skinToBone undone); then in the 3D
        // root's space, which moves with the root parent. The first skin naming a bone gives it.
        void ReadBind(RE::Actor* a_actor, RE::NiAVObject* a_root, Bind& a_bind)
        {
            const int tries = a_bind.root.get() == a_root ? a_bind.tries + 1 : 1;
            a_bind = {};
            a_bind.root.reset(a_root);
            a_bind.tries = tries;
            for (std::uint32_t i = 0; i < kSkyrimBoneCount; i++) {
                a_bind.nodes[i] = a_root->GetObjectByName(SeatPose::kSkyrimBones[i].name);
                a_bind.aimChild[i] = SeatPose::kSkyrimBones[i].aimChild ? IndexOf(SeatPose::kSkyrimBones[i].aimChild) : -1;
            }
            const RE::NiTransform toRoot = a_root->world.Invert();
            std::string           parents;
            RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
                auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
                auto* data = skin ? skin->skinData.get() : nullptr;
                if (!data || !skin->bones || !skin->rootParent) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (parents.size() < 64) {
                    parents += std::format("{}{}", parents.empty() ? "" : ", ", skin->rootParent->name.c_str());
                }
                const RE::NiTransform skinToWorld = skin->rootParent->world * data->rootParentToSkin.Invert();
                for (std::uint32_t b = 0; b < data->GetBoneCount(); b++) {
                    auto* bone = skin->bones[b];
                    for (std::uint32_t i = 0; bone && i < kSkyrimBoneCount; i++) {
                        if (!a_bind.have[i] && a_bind.nodes[i] == bone) {
                            const RE::NiTransform bind = toRoot * (skinToWorld * data->GetBoneDataSkinToBone(b).Invert());
                            a_bind.rotate[i] = ToMat(bind.rotate);
                            a_bind.at[i] = ToVec(bind.translate);
                            a_bind.have[i] = true;
                        }
                    }
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            // The COM only moves the hips onto the seat (nothing is skinned to it). The pelvis, the chest and the limbs
            // need their binds; a bone no skin names (a clavicle or a toe on some bodies) keeps the sit's turn.
            a_bind.ready = a_bind.nodes[0] != nullptr && a_bind.nodes[0]->parent;
            std::uint32_t found = 0;
            std::string   missing;
            for (std::uint32_t i = 1; i < kSkyrimBoneCount; i++) {
                found += a_bind.have[i] ? 1 : 0;
                if (!a_bind.have[i] || !a_bind.nodes[i] || !a_bind.nodes[i]->parent) {
                    a_bind.have[i] = false;
                    missing += std::format("{}{}", missing.empty() ? "" : ", ", SeatPose::kSkyrimBones[i].name);
                }
            }
            for (const auto joint : { SeatPose::kPelvis, SeatPose::kChest }) {
                a_bind.ready = a_bind.ready && a_bind.have[IndexOf(joint)];
            }
            for (const auto& limb : SeatPose::kLimbs) {
                for (const auto joint : { limb.root, limb.middle, limb.end }) {
                    a_bind.ready = a_bind.ready && a_bind.have[IndexOf(joint)];
                }
            }
            if (a_bind.ready) {
                a_bind.frame = SeatPose::BodyFrame(a_bind.at[IndexOf(SeatPose::kLeftUpperArm)], a_bind.at[IndexOf(SeatPose::kRightUpperArm)],
                    a_bind.at[IndexOf(SeatPose::kPelvis)], a_bind.at[IndexOf(SeatPose::kChest)]);
            }
            const int  thigh = IndexOf(SeatPose::kLeftThigh), calf = IndexOf(SeatPose::kLeftCalf);
            const auto down = a_bind.have[thigh] && a_bind.have[calf] ? Body::Sub(a_bind.at[calf], a_bind.at[thigh]) : SeatPose::Vec3{};
            SKSE::log::info("riders: {} ({:08X}) in its bind pose: {} of {} bones (skins under {}{}{}), left thigh to knee ({:.1f}, {:.1f}, {:.1f}){}",
                a_actor->GetName(), a_actor->GetFormID(), found, kSkyrimBoneCount - 1, parents.empty() ? "nothing" : parents, missing.empty() ? "" : "; none for ",
                missing, down.x, down.y, down.z, a_bind.ready ? "" : "; it keeps Skyrim's sit");
        }

        // A node's parents brought up to date down from a_root (set above it this frame), then the node.
        void Refresh(RE::NiAVObject* a_node, RE::NiAVObject* a_root, RE::NiUpdateData& a_update)
        {
            std::array<RE::NiAVObject*, 32> chain{};
            std::size_t                     count = 0;
            for (auto* node = a_node; node && node != a_root && count < chain.size(); node = node->parent) {
                chain[count++] = node;
            }
            while (count > 0) {
                chain[--count]->UpdateWorldData(&a_update);
            }
        }

        void SetWorld(RE::NiAVObject* a_node, const SeatPose::Mat3& a_world, RE::NiAVObject* a_root, RE::NiUpdateData& a_update)
        {
            Refresh(a_node->parent, a_root, a_update);
            a_node->local.rotate = ToNi(SeatPose::LocalFor(ToMat(a_node->parent->world.rotate), a_world));
            a_node->UpdateWorldData(&a_update);
        }

        // San Andreas's passenger pose on a seated rider (v43): each bone turned as San Andreas's, his hips moved onto the
        // seat, then each leg and arm reached to San Andreas's foot and hand. False when there's no pose or bind for him.
        bool Retarget(RE::Actor* a_actor, RE::NiAVObject* a_root, Rider& a_rider, RE::NiUpdateData& a_update)
        {
            if (!state.havePose) {
                return false;
            }
            auto& bind = a_rider.bind;
            if (bind.root.get() != a_root || (!bind.ready && bind.tries < kBindTries && ++bind.wait >= kBindRetryFrames)) {
                ReadBind(a_actor, a_root, bind);  // a new 3D, or one whose skins weren't all there yet
            }
            if (!bind.ready) {
                return false;
            }
            const auto&                                   pose = state.pose;
            const SeatPose::Mat3                          seat = ToMat(a_rider.turn);
            const SeatPose::Mat3                          space = SeatPose::SkinSpace(SeatPose::BindFrame(pose), bind.frame);
            std::array<SeatPose::Mat3, kSkyrimBoneCount> target{};
            for (std::uint32_t i = 0; i < kSkyrimBoneCount; i++) {
                if (!bind.have[i]) {
                    continue;  // the COM: as Skyrim's sit has it
                }
                const auto&    bone = SeatPose::kSkyrimBones[i];
                SeatPose::Mat3 fix;
                if (const int child = bind.aimChild[i]; child >= 0 && bind.have[child]) {
                    fix = SeatPose::AimFix(SeatPose::Apply(space, Body::Sub(bind.at[child], bind.at[i])), SeatPose::BindAim(pose, bone.joint));
                }
                target[i] = SeatPose::Target(seat, SeatPose::SkinTurn(pose, bone), fix, SeatPose::Mul(space, bind.rotate[i]));
                SetWorld(bind.nodes[i], target[i], a_root, a_update);
            }
            // The hips onto the seat: the COM moved by what the pelvis is off San Andreas's.
            auto* com = bind.nodes[0];
            auto* pelvis = bind.nodes[IndexOf(SeatPose::kPelvis)];
            Refresh(pelvis, a_root, a_update);
            const auto hips = SeatPose::SeatToWorld(seat, a_rider.seatAt, SeatPose::JointOf(pose.joints[SeatPose::kPelvis]));
            const auto off = RE::NiPoint3(hips.x, hips.y, hips.z) - pelvis->world.translate;
            if (com->parent) {
                const float scale = com->parent->world.scale > 1e-3f ? com->parent->world.scale : 1.0f;
                com->local.translate += (com->parent->world.rotate.Transpose() * off) / scale;
            }
            // Each limb's end on San Andreas's, its middle joint bending toward San Andreas's, the end turned as it was.
            for (const auto& limb : SeatPose::kLimbs) {
                const int root = IndexOf(limb.root), middle = IndexOf(limb.middle), end = IndexOf(limb.end);
                auto*     rootNode = bind.nodes[root];
                auto*     middleNode = bind.nodes[middle];
                auto*     endNode = bind.nodes[end];
                Refresh(endNode, a_root, a_update);
                const auto goal = SeatPose::SeatToWorld(seat, a_rider.seatAt, SeatPose::JointOf(pose.joints[limb.end]));
                const auto pole = SeatPose::SeatToWorld(seat, a_rider.seatAt, SeatPose::JointOf(pose.joints[limb.middle]));
                const auto reach = SeatPose::TwoBone(ToVec(rootNode->world.translate), ToVec(middleNode->world.translate), ToVec(endNode->world.translate), goal, pole);
                SetWorld(rootNode, SeatPose::Mul(reach.rootTurn, ToMat(rootNode->world.rotate)), a_root, a_update);
                Refresh(middleNode, a_root, a_update);
                SetWorld(middleNode, SeatPose::Mul(reach.middleTurn, ToMat(middleNode->world.rotate)), a_root, a_update);
                SetWorld(endNode, target[end], a_root, a_update);
            }
            if (!state.loggedPose) {
                state.loggedPose = true;
                const auto sa = SeatPose::BindFrame(pose);
                SKSE::log::info("riders: {} ({:08X}) sits in San Andreas's passenger pose (animation {}/{}, vehicle {}); its bind pose's up "
                                "({:.2f}, {:.2f}, {:.2f}) and right ({:.2f}, {:.2f}, {:.2f}), San Andreas's ({:.2f}, {:.2f}, {:.2f}) and ({:.2f}, {:.2f}, {:.2f})",
                    a_actor->GetName(), a_actor->GetFormID(), pose.animGroup, pose.animId, pose.vehicle, bind.frame.m[0][2], bind.frame.m[1][2],
                    bind.frame.m[2][2], bind.frame.m[0][0], bind.frame.m[1][0], bind.frame.m[2][0], sa.m[0][2], sa.m[1][2], sa.m[2][2], sa.m[0][0], sa.m[1][0],
                    sa.m[2][0]);
            }
            return true;
        }

        // How near the hips, hands and feet are to San Andreas's, once the rider's 3D is updated.
        void Measure(Rider& a_rider)
        {
            const auto& bind = a_rider.bind;
            const auto& pose = state.pose;
            const auto  seat = ToMat(a_rider.turn);
            auto        error = [&](SeatPose::Joint a_joint) {
                const auto* node = bind.nodes[IndexOf(a_joint)];
                return Distance(SeatPose::SeatToWorld(seat, a_rider.seatAt, SeatPose::JointOf(pose.joints[a_joint])), node->world.translate);
            };
            a_rider.contact.posed = true;
            a_rider.contact.pelvis = error(SeatPose::kPelvis);
            a_rider.contact.hands[0] = error(SeatPose::kLeftHand);
            a_rider.contact.hands[1] = error(SeatPose::kRightHand);
            a_rider.contact.feet[0] = error(SeatPose::kLeftFoot);
            a_rider.contact.feet[1] = error(SeatPose::kRightFoot);
            auto angle = [&](SeatPose::Joint a_from, SeatPose::Joint a_to) {
                const auto mine = Body::Sub(ToVec(bind.nodes[IndexOf(a_to)]->world.translate), ToVec(bind.nodes[IndexOf(a_from)]->world.translate));
                const auto sa = SeatPose::Apply(seat, Body::Sub(SeatPose::JointOf(pose.joints[a_to]), SeatPose::JointOf(pose.joints[a_from])));
                const float cosine = Body::Dot(Body::Normalize(mine), Body::Normalize(sa));
                return std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 57.29578f;
            };
            a_rider.contact.torso = (std::max)(angle(SeatPose::kPelvis, SeatPose::kChest), angle(SeatPose::kLeftUpperArm, SeatPose::kRightUpperArm));
        }

        // A passenger turned as his seat is, every frame after Skyrim updated him: Skyrim stands an actor upright at his
        // heading, so on a leaning bike he sat bolt upright beside the seat (his feet are under it along the seat's own
        // down, Passengers::SeatedFeet, but his hips straight up from them). His 3D root turns to the seat's frame about
        // his feet, which puts his hips back on the seat and rolls all of him with the bike, as San Andreas carries its
        // riders in a bike's lean matrix. With San Andreas's passenger pose (v43) his bones then sit as its passengers do.
        void Turn(RE::Actor* a_actor, Rider& a_rider)
        {
            auto* root = a_actor->Get3D();
            if (!root || !a_rider.turned) {
                return;
            }
            root->local.rotate = root->parent ? root->parent->world.rotate.Transpose() * a_rider.turn : a_rider.turn;
            RE::NiUpdateData update{};
            root->Update(update);
            if (Retarget(a_actor, root, a_rider, update)) {
                root->Update(update);
                Measure(a_rider);
            } else {
                a_rider.contact = {};
            }
        }

        struct UpdateHook
        {
            static void thunk(RE::Character* a_actor, float a_delta)
            {
                original(a_actor, a_delta);
                if (state.riders.empty() || !a_actor) {
                    return;
                }
                const auto id = a_actor->GetFormID();
                for (auto& rider : state.riders) {
                    if (rider.id == id) {
                        Turn(a_actor, rider);
                        break;
                    }
                }
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        // Every passenger stands up: beside its door when a_out (CJ got out), else where it is, upright again.
        void GetOut(bool a_out)
        {
            for (const auto& rider : state.riders) {
                auto* actor = ActorOf(rider);
                if (!actor || actor->IsDisabled() || !actor->Is3DLoaded()) {
                    // Gone, or unloading (a load that began with them seated): nothing of theirs is touched, they're just let go.
                    SKSE::log::info("riders: {:08X} is let go without standing up (not loaded)", rider.id);
                    continue;
                }
                if (a_out && !actor->IsDead()) {
                    // Where its step out ends (on the ground beside its door), done or not.
                    const auto exit = Passengers::ExitPath(state.seats[rider.seat], Passengers::kExitSeconds, state.floor, state.drop);
                    Hold(actor, state.feet + RE::NiPoint3(exit.x, exit.y, exit.z), actor->GetAngleZ());
                }
                actor->Update3DPosition(true);  // his 3D upright at his heading, not on the seat's lean
                if (rider.out < 0.0f) {
                    actor->NotifyAnimationGraph(state.standEvent);
                }
                SKSE::log::info("riders: {} ({:08X}) gets out{}", actor->GetName(), actor->GetFormID(), a_out ? "" : " where it is");
            }
            state.riders.clear();
        }
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_Character[0] };
        UpdateHook::original = vtable.write_vfunc(0xAD, UpdateHook::thunk);
    }

    void OnDataLoaded()
    {
        if (auto sit = Ini::Value("Passengers", "SitEvent"); !sit.empty()) {
            state.sitEvent = sit;
        }
        if (auto stand = Ini::Value("Passengers", "StandEvent"); !stand.empty()) {
            state.standEvent = stand;
        }
        if (const auto drop = Ini::Value("Passengers", "SeatDrop"); !drop.empty()) {
            try {
                state.drop = std::stof(drop);
            } catch (...) {
                SKSE::log::warn("riders: [Passengers] SeatDrop={} isn't a number, kept {:.0f}", drop, state.drop);
            }
        }
        SKSE::log::info("riders: passengers sit with {} and stand with {}, feet {:.0f} units under the seat", state.sitEvent, state.standEvent, state.drop);
    }

    void Update(RE::PlayerCharacter* a_player, const Protocol::BodyState* a_vehicle, const RE::NiPoint3& a_feet, bool a_gettingInOut, float a_delta)
    {
        if (!a_vehicle) {
            if (state.boarded) {
                GetOut(true);
                state.boarded = false;
            }
            state.settled = false;
            return;
        }
        if (!state.boarded) {
            Board(a_player, *a_vehicle);
        }
        // San Andreas's leave task began after CJ sat (getting in has an enter task too): he gets out, so do they.
        state.settled = state.settled || !a_gettingInOut;
        const bool leaving = state.settled && a_gettingInOut;
        const auto seats = (std::min)(a_vehicle->seatCount, Protocol::kSeatMax);
        std::erase_if(state.riders, [&](Rider& a_rider) {
            auto* actor = ActorOf(a_rider);
            if (!actor || actor->IsDead() || !actor->Is3DLoaded() || static_cast<std::uint32_t>(a_rider.seat) >= seats) {
                // Its seat went (the vehicle blew up): out beside it, as when CJ gets out. Dead or alive, its 3D stands
                // upright again, off the seat's lean.
                if (actor && !actor->IsDead() && actor->Is3DLoaded()) {
                    const auto exit = Passengers::ExitAt(state.seats[a_rider.seat]);
                    Hold(actor, state.feet + RE::NiPoint3(exit.x, exit.y, exit.z), actor->GetAngleZ());
                    actor->NotifyAnimationGraph(state.standEvent);
                }
                if (actor && actor->Is3DLoaded()) {
                    actor->Update3DPosition(true);
                }
                SKSE::log::info("riders: {:08X} doesn't ride any more", a_rider.id);
                return true;
            }
            return false;
        });
        const float floor = Passengers::FloorOf(*a_vehicle);
        // San Andreas's passengers' pose (v43), when it's of this vehicle's handover and its sit has blended in.
        state.havePose = !state.riders.empty() && LinkService::Get().ReadRiderPose(state.pose) && (state.pose.flags & Protocol::kRiderPoseValid) &&
                         state.pose.handover == a_vehicle->handover && state.pose.jointCount >= SeatPose::kJointCount;
        for (auto& rider : state.riders) {
            auto*       actor = ActorOf(rider);
            const auto& seat = a_vehicle->seats[rider.seat];
            if (leaving && rider.out < 0.0f) {
                rider.out = 0.0f;
                rider.turned = false;
                actor->Update3DPosition(true);  // his 3D upright at his heading as he steps out, off the seat's lean
                actor->NotifyAnimationGraph(state.standEvent);
                SKSE::log::info("riders: {} ({:08X}) steps out with CJ", actor->GetName(), actor->GetFormID());
            } else if (!leaving && rider.out >= 0.0f) {
                rider.out = -1.0f;  // he stayed in after all
                actor->NotifyAnimationGraph(state.sitEvent);
            }
            // Sat on its seat, or on its way out beside its door (Passengers::ExitPath).
            if (rider.out >= 0.0f) {
                rider.out += a_delta;
            }
            const auto at = rider.out >= 0.0f ? Passengers::ExitPath(seat, rider.out, floor, state.drop) : Passengers::SeatedFeet(seat, state.drop);
            Hold(actor, a_feet + RE::NiPoint3(at.x, at.y, at.z), Passengers::HeadingOf(seat));
            if (rider.out < 0.0f) {
                rider.seatAt = { a_feet.x + seat.translation[0], a_feet.y + seat.translation[1], a_feet.z + seat.translation[2] };
                rider.turn = FrameOf(seat);
                rider.turned = true;
                Turn(actor, rider);  // now too: the kit and the render see him turned even on a frame Skyrim doesn't update him
            }
        }
        std::copy_n(a_vehicle->seats, seats, state.seats);
        state.feet = a_feet;
        state.frame = a_vehicle->vehicleFrame;
        state.floor = floor;
    }

    void Clear()
    {
        state.havePose = false;
        GetOut(false);
        state.boarded = false;
        state.settled = false;
    }

    bool DebugVehicle(RE::NiPoint3& a_feet, Protocol::BodyBone& a_frame)
    {
        a_feet = state.feet;
        a_frame = state.frame;
        return state.frame.rotation[3] != 0.0f || state.frame.rotation[0] != 0.0f || state.frame.rotation[1] != 0.0f || state.frame.rotation[2] != 0.0f;
    }

    bool Rides(RE::FormID a_id)
    {
        return std::any_of(state.riders.begin(), state.riders.end(), [&](const Rider& a_rider) { return a_rider.id == a_id; });
    }

    bool Sits(RE::FormID a_id)
    {
        return std::any_of(state.riders.begin(), state.riders.end(), [&](const Rider& a_rider) { return a_rider.id == a_id && a_rider.out < 0.0f; });
    }

    std::vector<RE::FormID> Riding()
    {
        std::vector<RE::FormID> out;
        for (const auto& rider : state.riders) {
            out.push_back(rider.id);
        }
        return out;
    }

    bool DebugSeatOf(RE::FormID a_id, Protocol::BodyBone& a_seat, RE::NiPoint3& a_vehicleFeet)
    {
        const auto found = std::find_if(state.riders.begin(), state.riders.end(), [&](const Rider& a_rider) { return a_rider.id == a_id; });
        if (found == state.riders.end() || found->seat < 0 || found->seat >= static_cast<int>(Protocol::kSeatMax)) {
            return false;
        }
        a_seat = state.seats[found->seat];
        a_vehicleFeet = state.feet;
        return true;
    }

    bool DebugContactOf(RE::FormID a_id, float& a_pelvis, float (&a_hands)[2], float (&a_feet)[2], float& a_torso)
    {
        const auto found = std::find_if(state.riders.begin(), state.riders.end(), [&](const Rider& a_rider) { return a_rider.id == a_id; });
        if (found == state.riders.end() || !found->contact.posed) {
            return false;
        }
        a_pelvis = found->contact.pelvis;
        std::copy_n(found->contact.hands, 2, a_hands);
        std::copy_n(found->contact.feet, 2, a_feet);
        a_torso = found->contact.torso;
        return true;
    }
}
