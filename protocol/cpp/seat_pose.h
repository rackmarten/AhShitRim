// Followers seated in San Andreas's own passenger pose (protocol v41). San Andreas plays the in-car animation its own
// passengers sit in (CCarEnterExit::AddInCarAnim's choice: a bike's ride group, a low car's or any other car's seat) on a
// hidden ped and sends its bones relative to the seat (RiderPose); Skyrim turns each seated follower's bones to match,
// keeping the follower's own bone lengths, then puts its hips on the seat and its feet and hands where San Andreas's are
// with a two-bone reach. Header-only and free of game types, so the protocol tests cover it.
//
// Bones are matched by what they are (pelvis, spine, each arm's and leg's bones), not by their axes: the two skeletons'
// bones point their own ways. San Andreas's skin matrix S of a bone takes its bind pose to the pose now; Skyrim's bone in
// its own bind pose is B (its rotation there in its model space, from its skin's skin-to-bone transform). The two bind
// poses don't stand in their spaces the same way (San Andreas's skin space is turned from the ped's), so Q, measured from
// both bind poses (pelvis to chest, shoulder to shoulder: BodyFrame), takes Skyrim's model space into San Andreas's skin
// space, and S * Q * B turns Skyrim's bone the way San Andreas's turned. Their limbs don't point quite alike in the bind
// poses either (the arms' angle, the legs' spread), so a limb bone first swings from Skyrim's bind direction to San
// Andreas's (AimFix): then it points down San Andreas's limb.
//
// Matrices here are rows m[row][col] taking a column vector, v' = M v (as Skyrim's NiMatrix3). Units are Skyrim's.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "../ahshitrim_protocol.h"
#include "body.h"
#include "pose.h"

namespace AhShitRim::SeatPose
{
    using Body::Quat;
    using Pose::Vec3;

    // ---- Which animation San Andreas's passengers sit in ----

    inline constexpr int kGroupDefault = 0;          // ANIM_GROUP_DEFAULT
    inline constexpr int kAnimCarSitPassenger = 64;  // ANIM_ID_CAR_SITP
    inline constexpr int kAnimCarSitPassengerLow = 65;  // ANIM_ID_CAR_SITPLO, a low car's (bLowVehicle)
    inline constexpr int kAnimBikeRide = 194;        // ANIM_ID_BIKE_RIDE in a bike's ride group, what AddInCarAnim gives its passenger
    inline constexpr int kAnimBikePassenger = 205;   // ANIM_ID_BIKE_PASSENGER, the pillion's own sit, where the group has one

    struct Anim
    {
        int group = kGroupDefault;
        int id = -1;
    };

    // The animations to try for a passenger, best first, into a_out; how many. A bike (a_rideGroup its ride animation
    // group, CVehicle::GetRideAnimData) sits its pillion in the group's passenger sit, else in its riding one as
    // AddInCarAnim does; a car its seat's, a low one's (bLowVehicle) lower. A bike with no ride group gets none.
    inline int Candidates(bool a_bike, int a_rideGroup, bool a_low, Anim (&a_out)[2])
    {
        if (a_bike) {
            if (a_rideGroup <= kGroupDefault) {
                return 0;
            }
            a_out[0] = { a_rideGroup, kAnimBikePassenger };
            a_out[1] = { a_rideGroup, kAnimBikeRide };
            return 2;
        }
        a_out[0] = { kGroupDefault, a_low ? kAnimCarSitPassengerLow : kAnimCarSitPassenger };
        return 1;
    }

    // ---- The joints RiderPose carries ----

    enum Joint : std::uint32_t
    {
        kPelvis,
        kSpine,
        kChest,
        kNeck,
        kHead,
        kLeftClavicle,
        kLeftUpperArm,
        kLeftForearm,
        kLeftHand,
        kRightClavicle,
        kRightUpperArm,
        kRightForearm,
        kRightHand,
        kLeftThigh,
        kLeftCalf,
        kLeftFoot,
        kLeftToe,
        kRightThigh,
        kRightCalf,
        kRightFoot,
        kRightToe,
        kJointCount
    };
    static_assert(kJointCount <= Protocol::kRiderJointMax);

    inline constexpr int kNone = -1;

    // San Andreas's bone (ePedBones) for each joint, and the joint its bone points at (kNone for an end).
    struct JointInfo
    {
        int saBone;
        int child;
    };

    inline constexpr JointInfo kJoints[kJointCount]{
        { 2, kSpine },  // BONE_PELVIS
        { 3, kChest },  // BONE_SPINE1
        { 4, kNeck },   // BONE_UPPERTORSO
        { 5, kHead },   // BONE_NECK
        { 8, kNone },   // BONE_HEAD
        { 31, kLeftUpperArm },
        { 32, kLeftForearm },
        { 33, kLeftHand },
        { 34, kNone },
        { 21, kRightUpperArm },
        { 22, kRightForearm },
        { 23, kRightHand },
        { 24, kNone },
        { 41, kLeftCalf },
        { 42, kLeftFoot },
        { 43, kLeftToe },
        { 44, kNone },
        { 51, kRightCalf },
        { 52, kRightFoot },
        { 53, kRightToe },
        { 54, kNone },
    };

    // Skyrim's bones turned, parents before children, each after a joint (or a blend of two, the middle spine bone
    // between San Andreas's two), and the bone it points at for the limb fix (nullptr: turned as the bind pose has it).
    struct SkyrimBone
    {
        const char* name;
        Joint       joint;
        Joint       blendWith;
        float       blend;      // 0: joint's turn, 1: blendWith's
        const char* aimChild;   // Skyrim's bone this one points at
    };

    inline constexpr SkyrimBone kSkyrimBones[]{
        { "NPC COM [COM ]", kPelvis, kPelvis, 0.0f, nullptr },
        { "NPC Pelvis [Pelv]", kPelvis, kPelvis, 0.0f, nullptr },
        { "NPC Spine [Spn0]", kSpine, kSpine, 0.0f, nullptr },
        { "NPC Spine1 [Spn1]", kSpine, kChest, 0.5f, nullptr },
        { "NPC Spine2 [Spn2]", kChest, kChest, 0.0f, nullptr },
        { "NPC Neck [Neck]", kNeck, kNeck, 0.0f, nullptr },
        { "NPC Head [Head]", kHead, kHead, 0.0f, nullptr },
        { "NPC L Clavicle [LClv]", kLeftClavicle, kLeftClavicle, 0.0f, "NPC L UpperArm [LUar]" },
        { "NPC L UpperArm [LUar]", kLeftUpperArm, kLeftUpperArm, 0.0f, "NPC L Forearm [LLar]" },
        { "NPC L Forearm [LLar]", kLeftForearm, kLeftForearm, 0.0f, "NPC L Hand [LHnd]" },
        { "NPC L Hand [LHnd]", kLeftHand, kLeftHand, 0.0f, nullptr },
        { "NPC R Clavicle [RClv]", kRightClavicle, kRightClavicle, 0.0f, "NPC R UpperArm [RUar]" },
        { "NPC R UpperArm [RUar]", kRightUpperArm, kRightUpperArm, 0.0f, "NPC R Forearm [RLar]" },
        { "NPC R Forearm [RLar]", kRightForearm, kRightForearm, 0.0f, "NPC R Hand [RHnd]" },
        { "NPC R Hand [RHnd]", kRightHand, kRightHand, 0.0f, nullptr },
        { "NPC L Thigh [LThg]", kLeftThigh, kLeftThigh, 0.0f, "NPC L Calf [LClf]" },
        { "NPC L Calf [LClf]", kLeftCalf, kLeftCalf, 0.0f, "NPC L Foot [Lft ]" },
        { "NPC L Foot [Lft ]", kLeftFoot, kLeftFoot, 0.0f, "NPC L Toe0 [LToe]" },
        { "NPC L Toe0 [LToe]", kLeftToe, kLeftToe, 0.0f, nullptr },
        { "NPC R Thigh [RThg]", kRightThigh, kRightThigh, 0.0f, "NPC R Calf [RClf]" },
        { "NPC R Calf [RClf]", kRightCalf, kRightCalf, 0.0f, "NPC R Foot [Rft ]" },
        { "NPC R Foot [Rft ]", kRightFoot, kRightFoot, 0.0f, "NPC R Toe0 [RToe]" },
        { "NPC R Toe0 [RToe]", kRightToe, kRightToe, 0.0f, nullptr },
    };
    inline constexpr std::uint32_t kSkyrimBoneCount = sizeof(kSkyrimBones) / sizeof(kSkyrimBones[0]);

    // The two-bone limbs the reach puts on San Andreas's: root, middle, end joint.
    struct Limb
    {
        Joint root, middle, end;
    };
    inline constexpr Limb kLimbs[4]{
        { kLeftThigh, kLeftCalf, kLeftFoot },
        { kRightThigh, kRightCalf, kRightFoot },
        { kLeftUpperArm, kLeftForearm, kLeftHand },
        { kRightUpperArm, kRightForearm, kRightHand },
    };

    // ---- 3x3 rotations ----

    struct Mat3
    {
        float m[3][3]{ { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    };

    inline Vec3 Apply(const Mat3& a, const Vec3& v)
    {
        return { a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z, a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z,
            a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z };
    }

    inline Mat3 Mul(const Mat3& a, const Mat3& b)
    {
        Mat3 out;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) {
                out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
            }
        }
        return out;
    }

    inline Mat3 Transpose(const Mat3& a)
    {
        Mat3 out;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) {
                out.m[r][c] = a.m[c][r];
            }
        }
        return out;
    }

    inline Mat3 FromColumns(const Vec3& x, const Vec3& y, const Vec3& z)
    {
        Mat3 out;
        out.m[0][0] = x.x, out.m[0][1] = y.x, out.m[0][2] = z.x;
        out.m[1][0] = x.y, out.m[1][1] = y.y, out.m[1][2] = z.y;
        out.m[2][0] = x.z, out.m[2][1] = y.z, out.m[2][2] = z.z;
        return out;
    }

    inline Mat3 FromQuat(const Quat& q)
    {
        const float x = q.x, y = q.y, z = q.z, w = q.w;
        Mat3        out;
        out.m[0][0] = 1.0f - 2.0f * (y * y + z * z);
        out.m[0][1] = 2.0f * (x * y - z * w);
        out.m[0][2] = 2.0f * (x * z + y * w);
        out.m[1][0] = 2.0f * (x * y + z * w);
        out.m[1][1] = 1.0f - 2.0f * (x * x + z * z);
        out.m[1][2] = 2.0f * (y * z - x * w);
        out.m[2][0] = 2.0f * (x * z - y * w);
        out.m[2][1] = 2.0f * (y * z + x * w);
        out.m[2][2] = 1.0f - 2.0f * (x * x + y * y);
        return out;
    }

    inline Quat ToQuat(const Mat3& a) { return Body::FromAxes({ a.m[0][0], a.m[1][0], a.m[2][0] }, { a.m[0][1], a.m[1][1], a.m[2][1] }); }

    // About a unit axis by an angle (radians), right-handed.
    inline Mat3 AxisAngle(const Vec3& a_axis, float a_angle)
    {
        const Vec3  n = Body::Normalize(a_axis);
        const float s = std::sin(a_angle * 0.5f);
        return FromQuat({ n.x * s, n.y * s, n.z * s, std::cos(a_angle * 0.5f) });
    }

    // The smallest turn taking direction a_from to a_to.
    inline Mat3 Swing(const Vec3& a_from, const Vec3& a_to)
    {
        const Vec3  f = Body::Normalize(a_from);
        const Vec3  t = Body::Normalize(a_to);
        const float d = std::clamp(Body::Dot(f, t), -1.0f, 1.0f);
        Vec3        axis = Body::Cross(f, t);
        if (Body::Dot(axis, axis) < 1e-12f) {
            if (d > 0.0f) {
                return {};
            }
            // Opposite: any axis square to it.
            axis = Body::Cross(f, std::abs(f.x) < 0.9f ? Vec3{ 1.0f, 0.0f, 0.0f } : Vec3{ 0.0f, 1.0f, 0.0f });
        }
        return AxisAngle(axis, std::acos(d));
    }

    // The angle between two rotations, radians.
    inline float AngleBetween(const Mat3& a, const Mat3& b)
    {
        const Mat3  d = Mul(Transpose(a), b);
        const float c = std::clamp((d.m[0][0] + d.m[1][1] + d.m[2][2] - 1.0f) * 0.5f, -1.0f, 1.0f);
        return std::acos(c);
    }

    inline Quat Nlerp(const Quat& a, const Quat& b, float t) { return Body::Nlerp(a, b, t); }

    // ---- San Andreas side ----

    // A bone's skin matrix (relative to the ped's position, Skyrim units, world axes) put in the ped's own frame, which
    // San Andreas keeps on its seat for a seated passenger (CPed::SetPedPositionInCar): a_frame its matrix's turn.
    inline Protocol::BodyBone InFrame(const Protocol::BodyBone& a_skin, const Mat3& a_frame)
    {
        const Mat3         back = Transpose(a_frame);
        const Mat3         rotation = Mul(back, FromQuat({ a_skin.rotation[0], a_skin.rotation[1], a_skin.rotation[2], a_skin.rotation[3] }));
        const Vec3         t = Apply(back, { a_skin.translation[0], a_skin.translation[1], a_skin.translation[2] });
        const Quat         q = ToQuat(rotation);
        Protocol::BodyBone out{};
        out.rotation[0] = q.x, out.rotation[1] = q.y, out.rotation[2] = q.z, out.rotation[3] = q.w;
        out.translation[0] = t.x, out.translation[1] = t.y, out.translation[2] = t.z;
        return out;
    }

    // ---- Skyrim side ----

    inline Mat3 RotationOf(const Protocol::BodyBone& a_bone) { return FromQuat({ a_bone.rotation[0], a_bone.rotation[1], a_bone.rotation[2], a_bone.rotation[3] }); }
    inline Vec3 TranslationOf(const Protocol::BodyBone& a_bone) { return { a_bone.translation[0], a_bone.translation[1], a_bone.translation[2] }; }
    inline Vec3 JointOf(const Protocol::RiderJoint& a_joint) { return { a_joint.joint[0], a_joint.joint[1], a_joint.joint[2] }; }

    // Where a joint was in San Andreas's bind pose: its skin matrix undone at the joint (S takes the bind pose to now).
    inline Vec3 BindJoint(const Protocol::RiderJoint& a_joint)
    {
        return Apply(Transpose(RotationOf(a_joint.skin)), Body::Sub(JointOf(a_joint), TranslationOf(a_joint.skin)));
    }

    // The way a joint's bone pointed in San Andreas's bind pose (to its child joint); zero for an end.
    inline Vec3 BindAim(const Protocol::RiderPose& a_pose, Joint a_joint)
    {
        const int child = kJoints[a_joint].child;
        if (child == kNone) {
            return {};
        }
        return Body::Sub(BindJoint(a_pose.joints[child]), BindJoint(a_pose.joints[a_joint]));
    }

    // A body's frame in its bind pose's space: columns its right (from the left shoulder to the right), forward, and up
    // (from the pelvis to the chest), square to each other.
    inline Mat3 BodyFrame(const Vec3& a_leftShoulder, const Vec3& a_rightShoulder, const Vec3& a_pelvis, const Vec3& a_chest)
    {
        const Vec3 up = Body::Normalize(Body::Sub(a_chest, a_pelvis));
        const Vec3 across = Body::Sub(a_rightShoulder, a_leftShoulder);
        const Vec3 right = Body::Normalize(Body::Sub(across, Body::Scale(up, Body::Dot(across, up))), { 1.0f, 0.0f, 0.0f });
        return FromColumns(right, Body::Cross(up, right), up);
    }

    // San Andreas's body frame in its skin space, from the pose's bind joints.
    inline Mat3 BindFrame(const Protocol::RiderPose& a_pose)
    {
        return BodyFrame(BindJoint(a_pose.joints[kLeftUpperArm]), BindJoint(a_pose.joints[kRightUpperArm]), BindJoint(a_pose.joints[kPelvis]),
            BindJoint(a_pose.joints[kChest]));
    }

    // Q: Skyrim's model space into San Andreas's skin space, the one body frame onto the other.
    inline Mat3 SkinSpace(const Mat3& a_saFrame, const Mat3& a_skyrimFrame) { return Mul(a_saFrame, Transpose(a_skyrimFrame)); }

    // The limb fix for a Skyrim bone whose bind pose points a_skyrimAim where San Andreas's pointed a_saAim (both in
    // San Andreas's skin space, Skyrim's taken there by Q); none for a bone with no aim.
    inline Mat3 AimFix(const Vec3& a_skyrimAim, const Vec3& a_saAim)
    {
        if (Body::Dot(a_skyrimAim, a_skyrimAim) < 1e-8f || Body::Dot(a_saAim, a_saAim) < 1e-8f) {
            return {};
        }
        return Swing(a_skyrimAim, a_saAim);
    }

    // San Andreas's turn of a Skyrim bone's joint (its skin rotation in the seat's frame), blended for the middle spine bone.
    inline Mat3 SkinTurn(const Protocol::RiderPose& a_pose, const SkyrimBone& a_bone)
    {
        const auto& a = a_pose.joints[a_bone.joint].skin;
        if (a_bone.blend <= 0.0f) {
            return RotationOf(a);
        }
        const auto& b = a_pose.joints[a_bone.blendWith].skin;
        return FromQuat(Nlerp({ a.rotation[0], a.rotation[1], a.rotation[2], a.rotation[3] }, { b.rotation[0], b.rotation[1], b.rotation[2], b.rotation[3] }, a_bone.blend));
    }

    // A Skyrim bone's world rotation seated: the seat's frame (a_seat, world), San Andreas's turn in it, the limb fix,
    // the bone's bind rotation (a_bind: Q * B, in San Andreas's skin space).
    inline Mat3 Target(const Mat3& a_seat, const Mat3& a_skinTurn, const Mat3& a_aimFix, const Mat3& a_bind)
    {
        return Mul(a_seat, Mul(a_skinTurn, Mul(a_aimFix, a_bind)));
    }

    // A point of RiderPose (the seat's frame) in the world: a_seatAt the seat's point, a_seat its frame.
    inline Vec3 SeatToWorld(const Mat3& a_seat, const Vec3& a_seatAt, const Vec3& a_local) { return Body::Add(a_seatAt, Apply(a_seat, a_local)); }

    // The local rotation that gives a child a_world under a parent turned a_parentWorld.
    inline Mat3 LocalFor(const Mat3& a_parentWorld, const Mat3& a_world) { return Mul(Transpose(a_parentWorld), a_world); }

    // ---- The reach: a two-bone limb's end onto a target ----

    struct Reach
    {
        Mat3 rootTurn;    // world turn for the root bone (about the root joint)
        Mat3 middleTurn;  // then for the middle bone (about the middle joint, after rootTurn moved it)
        bool reached = false;  // the target was within the limb's length
    };

    // Turns a limb (root joint a_root, middle a_middle, end a_end, world) so its end lands on a_target, or as near as its
    // length goes, bending in the plane toward a_pole (where the knee or the elbow should point). Lengths are kept.
    inline Reach TwoBone(const Vec3& a_root, const Vec3& a_middle, const Vec3& a_end, const Vec3& a_target, const Vec3& a_pole)
    {
        using namespace Body;
        Reach       out;
        const float upper = std::sqrt(Dot(Sub(a_middle, a_root), Sub(a_middle, a_root)));
        const float lower = std::sqrt(Dot(Sub(a_end, a_middle), Sub(a_end, a_middle)));
        const Vec3  toTarget = Sub(a_target, a_root);
        const float want = std::sqrt(Dot(toTarget, toTarget));
        if (upper < 1e-4f || lower < 1e-4f || want < 1e-4f) {
            return out;
        }
        const float longest = (upper + lower) * 0.9999f;
        const float shortest = std::abs(upper - lower) * 1.0001f + 1e-4f;
        const float reach = std::clamp(want, shortest, longest);
        out.reached = want <= upper + lower && want >= std::abs(upper - lower);
        const Vec3 along = Scale(toTarget, 1.0f / want);
        // The bend's side: the pole, else the middle joint as it is now, square to the line to the target.
        Vec3 side = Sub(Sub(a_pole, a_root), Scale(along, Dot(Sub(a_pole, a_root), along)));
        if (Dot(side, side) < 1e-6f) {
            side = Sub(Sub(a_middle, a_root), Scale(along, Dot(Sub(a_middle, a_root), along)));
        }
        if (Dot(side, side) < 1e-6f) {
            side = Cross(along, std::abs(along.z) < 0.9f ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 1.0f, 0.0f, 0.0f });
        }
        side = Normalize(side);
        // The cosine law: the root's angle off the line to the target.
        const float cosRoot = std::clamp((upper * upper + reach * reach - lower * lower) / (2.0f * upper * reach), -1.0f, 1.0f);
        const float sinRoot = std::sqrt((std::max)(0.0f, 1.0f - cosRoot * cosRoot));
        const Vec3  middle = Add(a_root, Scale(Add(Scale(along, cosRoot), Scale(side, sinRoot)), upper));
        const Vec3  end = Add(a_root, Scale(along, reach));
        out.rootTurn = Swing(Sub(a_middle, a_root), Sub(middle, a_root));
        const Vec3 lowerNow = Apply(out.rootTurn, Sub(a_end, a_middle));
        out.middleTurn = Swing(lowerNow, Sub(end, middle));
        return out;
    }
}
