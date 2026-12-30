#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

#include "../../cpp/seat_pose.h"

using namespace AhShitRim;
using namespace AhShitRim::SeatPose;

namespace
{
    constexpr float kPi = 3.14159265f;

    bool Near(const Pose::Vec3& a, const Pose::Vec3& b, float eps = 1e-3f)
    {
        return std::abs(a.x - b.x) < eps && std::abs(a.y - b.y) < eps && std::abs(a.z - b.z) < eps;
    }

    float Length(const Pose::Vec3& a) { return std::sqrt(Body::Dot(a, a)); }

    Protocol::BodyBone BoneOf(const Mat3& a_rotation, const Pose::Vec3& a_translation)
    {
        const Quat         q = ToQuat(a_rotation);
        Protocol::BodyBone out{};
        out.rotation[0] = q.x, out.rotation[1] = q.y, out.rotation[2] = q.z, out.rotation[3] = q.w;
        out.translation[0] = a_translation.x, out.translation[1] = a_translation.y, out.translation[2] = a_translation.z;
        return out;
    }

    // A joint posed from its bind position by a turn about a pivot: skin matrix S = (turn about pivot), joint where S
    // puts its bind position.
    Protocol::RiderJoint Posed(const Pose::Vec3& a_bind, const Mat3& a_turn, const Pose::Vec3& a_pivot)
    {
        const Pose::Vec3     t = Body::Sub(a_pivot, Apply(a_turn, a_pivot));
        Protocol::RiderJoint out{};
        out.skin = BoneOf(a_turn, t);
        const Pose::Vec3 at = Body::Add(Apply(a_turn, a_bind), t);
        out.joint[0] = at.x, out.joint[1] = at.y, out.joint[2] = at.z;
        return out;
    }
}

TEST_CASE("seat pose: a bike's pillion tries its group's passenger sit, then its riding one; a car its seat's")
{
    Anim anims[2];
    REQUIRE(Candidates(true, 9, false, anims) == 2);
    CHECK(anims[0].group == 9);
    CHECK(anims[0].id == kAnimBikePassenger);
    CHECK(anims[1].group == 9);
    CHECK(anims[1].id == kAnimBikeRide);
    REQUIRE(Candidates(false, 0, false, anims) == 1);
    CHECK(anims[0].group == kGroupDefault);
    CHECK(anims[0].id == kAnimCarSitPassenger);
    REQUIRE(Candidates(false, 0, true, anims) == 1);
    CHECK(anims[0].id == kAnimCarSitPassengerLow);
    CHECK(Candidates(true, 0, false, anims) == 0);
}

TEST_CASE("seat pose: Skyrim's bones come parents first, each limb bone before the bone it points at")
{
    for (std::uint32_t i = 0; i < kSkyrimBoneCount; i++) {
        if (!kSkyrimBones[i].aimChild) {
            continue;
        }
        bool after = false;
        for (std::uint32_t j = i + 1; j < kSkyrimBoneCount; j++) {
            after = after || std::strcmp(kSkyrimBones[j].name, kSkyrimBones[i].aimChild) == 0;
        }
        CHECK_MESSAGE(after, kSkyrimBones[i].name);
    }
    for (const Limb& limb : kLimbs) {
        CHECK(kJoints[limb.root].child == static_cast<int>(limb.middle));
        CHECK(kJoints[limb.middle].child == static_cast<int>(limb.end));
    }
}

TEST_CASE("seat pose: rotations round trip and swing one direction onto another")
{
    const Mat3 a = Mul(AxisAngle({ 0.0f, 0.0f, 1.0f }, 0.7f), AxisAngle({ 1.0f, 0.0f, 0.0f }, -0.4f));
    CHECK(AngleBetween(a, FromQuat(ToQuat(a))) < 1e-3f);
    CHECK(Near(Apply(Swing({ 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -2.0f }), { 1.0f, 0.0f, 0.0f }), { 0.0f, 0.0f, -1.0f }));
    CHECK(Near(Apply(Swing({ 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }), { 0.0f, 1.0f, 0.0f }), { 0.0f, -1.0f, 0.0f }));
    CHECK(AngleBetween(Swing({ 0.0f, 1.0f, 0.0f }, { 0.0f, 3.0f, 0.0f }), {}) < 1e-4f);
}

TEST_CASE("seat pose: a bone's skin matrix goes into the seat's frame, as the ped sits on it")
{
    const Mat3       seat = AxisAngle({ 0.0f, 0.0f, 1.0f }, 0.9f);          // the vehicle turned
    const Mat3       inSeat = AxisAngle({ 1.0f, 0.0f, 0.0f }, -1.2f);       // the thigh's turn on the seat
    const Pose::Vec3 local{ 8.0f, 2.0f, -10.0f };
    const auto       world = BoneOf(Mul(seat, inSeat), Apply(seat, local));
    const auto       out = InFrame(world, seat);
    CHECK(AngleBetween(RotationOf(out), inSeat) < 1e-3f);
    CHECK(Near(TranslationOf(out), local));
}

TEST_CASE("seat pose: San Andreas's bind joints come back out of the pose, and its bones' bind aims with them")
{
    Protocol::RiderPose pose{};
    const Mat3          bend = AxisAngle({ 1.0f, 0.0f, 0.0f }, 1.3f);
    const Pose::Vec3    hip{ 10.0f, 0.0f, 90.0f };
    pose.joints[kLeftThigh] = Posed(hip, bend, hip);
    pose.joints[kLeftCalf] = Posed({ 10.0f, 0.0f, 48.0f }, bend, hip);
    CHECK(Near(BindJoint(pose.joints[kLeftThigh]), hip));
    CHECK(Near(BindJoint(pose.joints[kLeftCalf]), { 10.0f, 0.0f, 48.0f }));
    CHECK(Near(BindAim(pose, kLeftThigh), { 0.0f, 0.0f, -42.0f }));
    CHECK(Near(BindAim(pose, kLeftToe), {}));
}

TEST_CASE("seat pose: a Skyrim limb points down San Andreas's limb, whatever its bind pose's angle")
{
    // San Andreas's bind arm straight out to the left; Skyrim's 30 degrees down (its own bone's axes its own).
    const Pose::Vec3 saAim{ -1.0f, 0.0f, 0.0f };
    const Pose::Vec3 skyrimAim = Body::Normalize({ -0.866f, 0.0f, -0.5f });
    const Mat3       skyrimBind = Mul(Swing({ 1.0f, 0.0f, 0.0f }, skyrimAim), AxisAngle({ 1.0f, 0.0f, 0.0f }, 0.3f));
    const Pose::Vec3 alongBone = Apply(Transpose(skyrimBind), skyrimAim);  // the bone's own axis toward its child
    // San Andreas lowers the arm 70 degrees and brings it forward 20 (its skin turn), in a seat turned about Z.
    const Mat3 skin = Mul(AxisAngle({ 0.0f, 0.0f, 1.0f }, -20.0f * kPi / 180.0f), AxisAngle({ 0.0f, 1.0f, 0.0f }, -70.0f * kPi / 180.0f));
    const Mat3 seat = AxisAngle({ 0.0f, 0.0f, 1.0f }, 1.1f);
    const Mat3 world = Target(seat, skin, AimFix(skyrimAim, saAim), skyrimBind);
    CHECK(Near(Apply(world, alongBone), Apply(Mul(seat, skin), saAim)));
    // An end bone (no aim) only takes the turn on its bind pose.
    CHECK(AngleBetween(Target(seat, skin, AimFix({}, saAim), skyrimBind), Mul(seat, Mul(skin, skyrimBind))) < 1e-3f);
}

TEST_CASE("seat pose: a body's frame comes from its shoulders and its spine, square however they lean")
{
    const Mat3 frame = BodyFrame({ -20.0f, 1.0f, 120.0f }, { 20.0f, -1.0f, 122.0f }, { 0.0f, 0.0f, 90.0f }, { 0.0f, 3.0f, 130.0f });
    CHECK(Near(Apply(frame, { 0.0f, 0.0f, 1.0f }), Body::Normalize({ 0.0f, 3.0f, 40.0f })));
    CHECK(AngleBetween(Mul(Transpose(frame), frame), Mat3{}) < 1e-3f);
    CHECK(Apply(frame, { 1.0f, 0.0f, 0.0f }).x > 0.99f);
    CHECK(Apply(frame, { 0.0f, 1.0f, 0.0f }).y > 0.99f);
}

TEST_CASE("seat pose: a Skyrim bone turns as San Andreas's, though San Andreas's skin space lies turned from its ped")
{
    // San Andreas's skin space: its body lies with its up along +X and its right along -Y (turned from the ped's frame).
    const Mat3 lying = FromColumns({ 0.0f, -1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f });
    // The bind joints there: pelvis, chest, shoulders; the ped's bind pose stands it up again (skin turn T = lying^T),
    // then it sits, its hips tipped back 20 degrees on the seat.
    const Mat3 sit = AxisAngle({ 1.0f, 0.0f, 0.0f }, -20.0f * kPi / 180.0f);
    const Mat3 skin = Mul(sit, Transpose(lying));
    const auto at = [&](const Pose::Vec3& a_upright) { return Apply(lying, a_upright); };
    Protocol::RiderPose pose{};
    pose.joints[kPelvis] = Posed(at({ 0.0f, 0.0f, 0.0f }), skin, {});
    pose.joints[kChest] = Posed(at({ 0.0f, 0.0f, 40.0f }), skin, {});
    pose.joints[kLeftUpperArm] = Posed(at({ -18.0f, 0.0f, 35.0f }), skin, {});
    pose.joints[kRightUpperArm] = Posed(at({ 18.0f, 0.0f, 35.0f }), skin, {});
    // Skyrim's model space stands upright; its pelvis bone's own axes are its own (a turn about Y).
    const Mat3 skyrimFrame = BodyFrame({ -15.0f, 0.0f, 100.0f }, { 15.0f, 0.0f, 100.0f }, { 0.0f, 0.0f, 70.0f }, { 0.0f, 0.0f, 110.0f });
    const Mat3 pelvisBind = AxisAngle({ 0.0f, 1.0f, 0.0f }, 1.2f);
    const Mat3 space = SkinSpace(BindFrame(pose), skyrimFrame);
    const Mat3 seat = AxisAngle({ 0.0f, 0.0f, 1.0f }, 0.7f);
    const Mat3 world = Target(seat, RotationOf(pose.joints[kPelvis].skin), {}, Mul(space, pelvisBind));
    // Seated, the pelvis is its bind turn tipped back by the sit, in the seat's frame.
    CHECK(AngleBetween(world, Mul(seat, Mul(sit, pelvisBind))) < 1e-3f);
}

TEST_CASE("seat pose: the reach puts a leg's foot on its target, its lengths kept, the knee toward the pole")
{
    const Pose::Vec3 hip{ 0.0f, 0.0f, 60.0f };
    const Pose::Vec3 knee{ 0.0f, 0.0f, 30.0f };
    const Pose::Vec3 foot{ 0.0f, 0.0f, 0.0f };
    const Pose::Vec3 peg{ 0.0f, 25.0f, 20.0f };
    const Pose::Vec3 pole{ 0.0f, 60.0f, 50.0f };  // knee up and forward
    const Reach      r = TwoBone(hip, knee, foot, peg, pole);
    CHECK(r.reached);
    const Pose::Vec3 newKnee = Body::Add(hip, Apply(r.rootTurn, Body::Sub(knee, hip)));
    const Pose::Vec3 newFoot = Body::Add(newKnee, Apply(r.middleTurn, Apply(r.rootTurn, Body::Sub(foot, knee))));
    CHECK(Near(newFoot, peg, 0.05f));
    CHECK(std::abs(Length(Body::Sub(newKnee, hip)) - 30.0f) < 0.01f);
    CHECK(std::abs(Length(Body::Sub(newFoot, newKnee)) - 30.0f) < 0.01f);
    CHECK(newKnee.y > 10.0f);  // bent forward, the pole's way

    // Out of reach: stretched straight at it, as far as the leg goes.
    const Pose::Vec3 far{ 0.0f, 80.0f, 0.0f };
    const Reach      s = TwoBone(hip, knee, foot, far, pole);
    CHECK_FALSE(s.reached);
    const Pose::Vec3 k2 = Body::Add(hip, Apply(s.rootTurn, Body::Sub(knee, hip)));
    const Pose::Vec3 f2 = Body::Add(k2, Apply(s.middleTurn, Apply(s.rootTurn, Body::Sub(foot, knee))));
    CHECK(std::abs(Length(Body::Sub(f2, hip)) - 60.0f) < 0.05f);
    CHECK(Body::Dot(Body::Normalize(Body::Sub(f2, hip)), Body::Normalize(Body::Sub(far, hip))) > 0.999f);
}

TEST_CASE("seat pose: a point of the pose goes to the world from the seat's point and frame")
{
    const Mat3 seat = AxisAngle({ 0.0f, 0.0f, 1.0f }, kPi / 2.0f);  // facing -X... the seat's forward (Y) turned to -X
    CHECK(Near(SeatToWorld(seat, { 100.0f, 200.0f, 30.0f }, { 0.0f, 10.0f, 5.0f }), { 90.0f, 200.0f, 35.0f }));
}
