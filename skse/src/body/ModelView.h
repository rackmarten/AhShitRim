#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "pose.h"
#include "vehicle_lights.h"

// Draws San Andreas's models in Skyrim: CJ (protocol v5) and the vehicles (v6). Their meshes and
// textures arrive once as ModelChunk messages and are built in memory (nothing converted or written
// to disk), as PerkeleRim's ModelView builds MSC's models: hand-built BSTriShapes cloned from a
// vanilla shape. Skyrim's own skinning isn't used: Show poses each vertex by the model's bones on the
// CPU (protocol/cpp/body.h; a vehicle's bones are its parts) and writes the result into the shapes'
// dynamic vertex buffers. Main thread only.
namespace AhShitRim::ModelView
{
    void OnChunk(const std::uint8_t* a_payload, std::uint32_t a_size);

    // Builds a model made here rather than received (the muzzle flash); a_id must not be one San Andreas
    // sends (those are odd). False when it is built already or doesn't build.
    bool AddModel(std::uint32_t a_id, const std::vector<std::uint8_t>& a_blob);

    // The test kit: the models built (copies too), and the textures made for them with their pixels' bytes.
    struct Counts
    {
        std::size_t models = 0, textures = 0, textureBytes = 0;
    };
    Counts DebugCounts();

    // Builds model a_of again under a_id (even, so never one San Andreas sends), to show it in two places in
    // one frame (two satchels). False while a_of isn't built.
    bool AddCopy(std::uint32_t a_of, std::uint32_t a_id);

    // Whether model a_model is built and ready to draw.
    bool Has(std::uint32_t a_model);

    // The node model a_model is drawn under while it's shown (the test kit's probes look inside it), else nullptr.
    RE::NiNode* Node(std::uint32_t a_model);

    // Draws model a_pose.model posed by a_pose with its origin (CJ's feet, a vehicle's position) at
    // a_origin (Skyrim world units), this frame, a_scale times its size (v23: a pickup's twice). False when that model
    // isn't built.
    bool Show(const Protocol::BodyState& a_pose, const RE::NiPoint3& a_origin, float a_scale = 1.0f);

    // How strongly a vehicle's burning lamps glow (their meshes' emissive strength; AhShitRim.ini's [Headlights] LampGlow
    // and BrakeGlow). Show draws a vehicle's lamp meshes (Protocol::kSkinMeshLamp) lit while a_pose.lights says they burn.
    void SetLampTuning(const VehicleLights::Tuning& a_tuning);

    // Model a_model's name for the logs ("a model" when it isn't built).
    std::string NameOf(std::uint32_t a_model);
    // The test kit (debug): model a_model's vertices as its last Show posed them, relative to the origin it was shown at
    // (unscaled). False while it isn't shown.
    bool DebugPosed(std::uint32_t a_model, std::vector<RE::NiPoint3>& a_out);

    // The test kit (debug): where bone a_boneId (San Andreas's node id: 24 CJ's right hand, 2 his pelvis) sits in model
    // a_model's poses (BodyState.bones' index), -1 when the model isn't built or has no such bone.
    int DebugBoneIndex(std::uint32_t a_model, std::uint32_t a_boneId);
    // The test kit (debug): in the world, as model a_model's last Show posed it, the middle of its lamp meshes for lamp
    // a_lamp (a kLight bit; a vehicle's), and where its bone a_bone is (false while hidden). False while it isn't shown
    // or has no such lamp or bone.
    bool DebugLampCentre(std::uint32_t a_model, std::uint8_t a_lamp, RE::NiPoint3& a_out);
    bool DebugBoneAt(std::uint32_t a_model, std::uint32_t a_bone, RE::NiPoint3& a_out);

    // Once a frame after the Shows: hides every model not shown this frame.
    void EndFrame();
    // The hit test (debug): where model a_model's node is in the world after Skyrim's scene update, and its parent's
    // world position (its cell's node); false while it isn't shown.
    bool DebugWorld(std::uint32_t a_model, RE::NiPoint3& a_at, RE::NiPoint3& a_parent);
    void HideAll();
}
