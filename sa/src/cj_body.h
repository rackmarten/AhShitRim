#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../ahshitrim_protocol.h"
#include "body.h"

class CPlayerPed;
class CVector;
struct RpClump;
struct RwMatrixTag;

// CJ's body for Skyrim to draw (protocol v5).
// - His model: the skinned geometry of his clump (as CClothes built it), its textures read from
//   their Direct3D 9 textures and its skin, sent once over the ring to Skyrim (ModelChunk) every
//   time the link comes up, and again whenever his clump changes.
// - His skeleton: San Andreas only poses a ped's bones when it is on screen and drawn, and nothing
//   is drawn while hidden, so CJ's animations are always updated in full (CEntity::UpdateAnim
//   hook) and his bones posed by hand after each frame; with San Andreas's active camera they go
//   to Skyrim every frame as a BodyState.
// Game thread only.
namespace AhShitRim::CjBody
{
    void Install();  // at ASI load

    // Once a frame after the simulation (and after ChunkWorld::Update moved the origin): a_spawn is
    // where this handover put CJ (his position, not his feet), a_lift how far above the ground he
    // was put there.
    void Update(CPlayerPed* a_ped, const CVector& a_spawn, float a_lift, unsigned a_handover, unsigned a_frame);

    // His model built and sent again at the next Update even if its geometry looks the same (v42: new clothes can change only
    // a texture).
    void Rebuild();

    // The same once his ped has another character's model (v45: a_character is his index in protocol/cpp/characters.h's list,
    // -1 CJ himself).
    void LookLike(int a_character);

    // Where his shots from the hip go and his arms point: straight ahead of his chest, level (Aim::ChestFacing),
    // from his bones as last posed (his heading before they are).
    CVector HipFacing(CPlayerPed* a_ped);

    // CJ's pelvis joint relative to his position as of the last Update (metres); false before one.
    bool Pelvis(CVector& a_offset);

    // The world matrix of the bone with this id (San Andreas's ePedBones: 24 is the right hand, 34 the
    // left) as last posed; false when he has no such bone.
    bool BoneWorld(CPlayerPed* a_ped, int a_boneId, RwMatrixTag& a_out);

    // San Andreas's real-time clock the body slots are stamped with (milliseconds since the first call), read once a
    // frame (BeginFrame, after San Andreas's own frame): CJ, his vehicles, his gear and his weapons carry the same stamp
    // for the same frame, so Skyrim draws them at the same moment.
    void          BeginFrame();
    std::uint32_t NowMs();

    // Another skinned clump read the way CJ's is (v19: the parachute's canopy): its model as a SkinModel of kind
    // a_kind, empty (logged) when it can't be read, and its bone count. a_keepWinding: San Andreas's own winding kept
    // (SkinBuild::Geometry::keepWinding: the canopy's back-to-back faces).
    std::vector<std::uint8_t> ReadSkinnedModel(RpClump* a_clump, const std::string& a_name, std::uint32_t a_kind, std::uint32_t& a_boneCount, bool a_keepWinding = false);

    // That clump's bones as its skeleton has them now, relative to a_feet (San Andreas metres) as CJ's are, into
    // a_out.bones; false when it has no skeleton or skin.
    bool PoseSkinned(RpClump* a_clump, std::uint32_t a_boneCount, const CVector& a_feet, Protocol::BodyState& a_out);

    // v39, a homie's puppet: his right arm turned onto the line from his shoulder to a_target and his hand so the gun's
    // barrel points at it, as CJ's one-handed aim is posed (Aim::ReachAlong). a_forward is the way he faces. After his
    // bones are posed for the frame.
    void AimRightArm(RpClump* a_clump, const CVector& a_forward, const CVector& a_target);

    // That clump's bone a_boneId and everything under it turned about the bone's joint so a_from points along a_to
    // (world space), after its bones are posed for the frame: a pillion homie's spine leaning as CJ's does.
    void TurnBone(RpClump* a_clump, int a_boneId, const CVector& a_from, const CVector& a_to);

    // A RenderWare matrix as the rows Body::ToBone takes.
    Body::RwRows Rows(const RwMatrixTag& a_m);
}
