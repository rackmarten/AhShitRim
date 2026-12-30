#include "vehicles.h"

#include "air_spawn.h"
#include "car_exit.h"
#include "cj_body.h"
#include "cj_cheats.h"
#include "fx_model.h"
#include "log.h"
#include "position_guard.h"
#include "model_sender.h"
#include "parked.h"
#include "rw_texture.h"
#include "skin_build.h"
#include "skin_model.h"
#include "texture_decode.h"
#include "vehicle.h"
#include "vehicle_damage.h"
#include "tracks.h"
#include "vehicle_kinds.h"
#include "vehicle_lights.h"

#include <plugin.h>

#include <CAutomobile.h>
#include <CBike.h>
#include <CBmx.h>
#include <CCamera.h>
#include <CClock.h>
#include <CColPoint.h>
#include <CHeli.h>
#include <CModelInfo.h>
#include <CMonsterTruck.h>
#include <CPedIntelligence.h>
#include <CPlane.h>
#include <CPlayerPed.h>
#include <CPools.h>
#include <SurfaceInfos_c.h>
#include <CPad.h>
#include <CQuadBike.h>
#include <CStats.h>
#include <CStreaming.h>
#include <CTxdStore.h>
#include <CTaskSimpleCarSetPedInAsDriver.h>
#include <CTaskSimplePlayerOnFoot.h>
#include <CTimer.h>
#include <CVehicleModelInfo.h>
#include <CWeather.h>
#include <CWorld.h>
#include <NodeName.h>
#include <common.h>

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace AhShitRim::Vehicles
{
    namespace
    {
        // The paint job's texture. San Andreas swaps it into the '#' materials only while it draws the car (SetupRender, then
        // SetEditableMaterialsCB), and Build reads the model between draws, so Build does the same: the remap TXD is the one
        // SetRemap asked for or the one the last draw took, kept in memory like the game does.
        RwTexture* RemapTexture(const CVehicle* a_vehicle)
        {
            const int txd = a_vehicle->m_nRemapTxd >= 0 ? a_vehicle->m_nRemapTxd : a_vehicle->m_nPreviousRemapTxd;
            if (txd < 0) {
                return nullptr;
            }
            const int model = txd + 20000;  // a TXD's streaming id (TXDToModelId)
            if (CStreaming::ms_aInfoForModel[model].m_nLoadState != 1) {
                CStreaming::RequestModel(model, 0x2 | 0x8);
                CStreaming::LoadAllRequestedModels(false);
                if (CStreaming::ms_aInfoForModel[model].m_nLoadState != 1) {
                    Log(std::format("vehicle: the paint job's texture dictionary {} did not load, Skyrim's copy keeps its stock paint", txd));
                    return nullptr;
                }
            }
            const auto* def = CTxdStore::ms_pTxdPool->GetAt(txd);
            return def && def->m_pRwDictionary ? GetFirstTexture(def->m_pRwDictionary) : nullptr;
        }

        constexpr float kGroundAbove = Vehicle::kMaxStep + 2.0f;  // ground samples start this far above CJ's feet...
        constexpr float kGroundBelow = Vehicle::kMaxStep + 1.0f;  // ... and look this far below them
        constexpr float kClearHeight = 0.8f;                       // the in-the-way lines run this far above the ground
        constexpr float kDropHeight = 0.3f;                        // a new vehicle is put this far above the ground first
        constexpr float kFloatRise = 0.02f;                        // BSXSGGC: a car hit rises at least this fast (San Andreas's speed a step, 1 m/s)
        constexpr float kDustReach = 40.0f;                        // metres down to look for the ground under a rotor's dust (San Andreas's reaches 30)

        struct Slot
        {
            int                   ref = -1;  // CPools vehicle handle, -1 = empty
            std::uint64_t         spawned = 0;  // spawn order: the oldest goes first
            std::uint32_t         model = 0;    // the model's id once built
            bool                  failed = false;
            bool                  scorched = false;  // a wreck: its model was built again, scorched
            std::vector<RwFrame*> parts;  // each part's frame, in bone order
            std::vector<RpAtomic*> atomics;  // and its atomic: whether San Andreas draws it (a damaged or whole version) is read every frame
            std::vector<VehicleKinds::Spinner> spinners;  // a rotor's or a propeller's standing or spinning version
            std::vector<VehicleKinds::ExtraWheel> extras;  // the Rhino's road wheels between its front and back ones
            std::string           name;
            int                   parked = -1;       // a parked spot's id while its vehicle stands there untouched (protocol/cpp/parked.h)
            bool                  dropFar = false;  // a parked one, or its wreck: goes once CJ is far and nobody uses it
            int                   from = -1;        // with dropFar, the spot it was parked at: no other is put out there while it stands
        };

        struct State
        {
            Slot          slots[Protocol::kVehicleMax];
            std::uint64_t spawns = 0;
            std::uint64_t drivenLogMs = 0;
            int           planeGear = -1;  // the driven plane's landing gear, logged as it goes: 1 up, 0 down, -1 none
            std::uint8_t  sky = 0;          // v36: Skyrim's sky (InputState.sky) and time of day, for the lights
            std::uint16_t minuteOfDay = 0;
            Parked::Board parked;          // the parked vehicles' spots, this session
            tHandlingData* lockHandling = nullptr;  // the Rhino's handling while TurnAboutMiddle has its steering lock
            float          lockOriginal = 0.0f;     // and the lock it had
            CVehicle*      heavyFor = nullptr;      // the vehicle Heavy last saw, and its speed up and turn rates then
            float          heavyUp = 0.0f, heavyPitch = 0.0f, heavyRoll = 0.0f;
            int            heavySteps = 0;          // steps Heavy cut a hull hit's push in since the last driving line
            int            heavyModel = 0;          // of which vehicle, and how much of each push it kept
            float          heavyKeep = 1.0f;
            float          heavyTaken = 0.0f;       // and the speed up it took off, m/s summed
            int            trackSteps = 0;          // corner-steps the Rhino's tracks gripped for (TrackGrip) since the last driving line
            float          trackTaken = 0.0f;       // and the sliding they took off, m/s summed
            bool          weatherForced = false;  // San Andreas's weather is kept dry for Skyrim's sky (SetSky)
            int           brakeLogs = 0;          // the driven vehicle's brake lights' inputs, logged as they change (a few dozen times)
            std::uint32_t brakeSeen = 0;
        } state;

        Pose::Vec3 Vec(const CVector& a_v) { return { a_v.x, a_v.y, a_v.z }; }

        Body::RwRows ToFrame(const RwMatrix& a_m)
        {
            return { { a_m.right.x, a_m.right.y, a_m.right.z }, { a_m.up.x, a_m.up.y, a_m.up.z }, { a_m.at.x, a_m.at.y, a_m.at.z },
                { a_m.pos.x, a_m.pos.y, a_m.pos.z } };
        }

        CVehicleModelInfo* InfoOf(int a_model)
        {
            auto* info = a_model >= 0 && a_model < 20000 ? CModelInfo::GetModelInfo(a_model) : nullptr;
            return info && info->GetModelType() == MODEL_INFO_VEHICLE ? static_cast<CVehicleModelInfo*>(info) : nullptr;
        }

        std::string NameOf(CVehicleModelInfo* a_info, int a_model)
        {
            const std::string_view name(a_info->m_szGameName, strnlen(a_info->m_szGameName, sizeof(a_info->m_szGameName)));
            return name.empty() ? std::format("model {}", a_model) : std::format("{} ({})", name, a_model);
        }

        // The slot's vehicle, or nullptr once San Andreas has deleted it (the slot is emptied then).
        CVehicle* Live(int a_index)
        {
            Slot& slot = state.slots[a_index];
            if (slot.ref < 0) {
                return nullptr;
            }
            if (auto* vehicle = CPools::GetVehicle(slot.ref)) {
                return vehicle;
            }
            Log(std::format("vehicle: the {} in slot {} is gone", slot.name, a_index));
            ModelSender::Remove(ModelSender::kVehicleKey + a_index);
            GetLink().WriteVehicle(static_cast<std::uint32_t>(a_index), Protocol::BodyState{});
            slot = Slot{};
            return nullptr;
        }

        void Remove(int a_index)
        {
            if (auto* vehicle = Live(a_index)) {
                CWorld::Remove(vehicle);
                delete vehicle;
                Log(std::format("vehicle: the {} in slot {} removed", state.slots[a_index].name, a_index));
            }
            ModelSender::Remove(ModelSender::kVehicleKey + a_index);
            GetLink().WriteVehicle(static_cast<std::uint32_t>(a_index), Protocol::BodyState{});  // flags 0: Skyrim hides it
            state.slots[a_index] = Slot{};
        }

        // ---- Spawning ----

        Vehicle::Footprint FootprintOf(CVehicleModelInfo* a_info)
        {
            const auto& box = a_info->m_pColModel->m_boundBox;
            return { (std::max)(std::abs(box.m_vecMin.x), std::abs(box.m_vecMax.x)), (std::max)(std::abs(box.m_vecMin.y), std::abs(box.m_vecMax.y)) };
        }

        bool GroundAt(const Pose::Vec3& a_point, float a_feetZ, float& a_z)
        {
            CColPoint point;
            CEntity*  entity = nullptr;
            if (!CWorld::ProcessVerticalLine(CVector(a_point.x, a_point.y, a_feetZ + kGroundAbove), a_feetZ - kGroundBelow, point, entity, true, false,
                    false, true, false, false, nullptr)) {
                return false;
            }
            a_z = point.m_vecPoint.z;
            return true;
        }

        bool Clear(const CVector& a_from, const CVector& a_to)
        {
            return CWorld::GetIsLineOfSightClear(a_from, a_to, true, true, false, true, false, false, false);
        }

        // The first of a_spots that will do, and the ground's height there: its ground within reach of a_feet's height
        // (CJ's feet, or a parked spot's ground), and nothing between a_from and it.
        bool FirstSpot(const std::vector<Vehicle::Spot>& a_spots, const CVector& a_feet, const CVector& a_from, const Vehicle::Footprint& a_size,
            float a_maxUneven, Vehicle::Spot& a_spot, float& a_groundZ, int& a_tried)
        {
            a_tried = 0;
            for (const auto& spot : a_spots) {
                a_tried++;
                const auto      points = Vehicle::SamplePoints(spot, a_size);
                Vehicle::Ground ground;
                for (int i = 0; i < Vehicle::kSamples; i++) {
                    ground.hit[i] = GroundAt(points[i], a_feet.z, ground.z[i]);
                }
                const auto z = Vehicle::GroundHeight(ground, a_feet.z, a_maxUneven);
                if (!z) {
                    continue;
                }
                const auto edges = Vehicle::EdgePoints(spot, a_size);
                std::array<bool, Vehicle::kEdgeSamples>  edgeHit{};
                std::array<float, Vehicle::kEdgeSamples> edgeZ{};
                for (int i = 0; i < Vehicle::kEdgeSamples; i++) {
                    edgeHit[i] = GroundAt(edges[i], a_feet.z, edgeZ[i]);
                }
                if (!Vehicle::EdgesHold(edgeHit, edgeZ, *z, a_maxUneven)) {
                    continue;  // a drop-off just past it: it would roll off and hang
                }
                const float h = *z + kClearHeight;
                const auto  at = [&](int i) { return CVector(points[i].x, points[i].y, h); };
                if (!Clear(a_from, CVector(spot.center.x, spot.center.y, h)) || !Clear(at(0), at(3)) || !Clear(at(1), at(2))) {
                    continue;
                }
                a_spot = spot;
                a_groundZ = *z;
                return true;
            }
            return false;
        }

        // The first spot in front of CJ that will do, and the ground's height there.
        bool FindSpot(CPlayerPed* a_ped, const Vehicle::Footprint& a_size, float a_maxUneven, Vehicle::Spot& a_spot, float& a_groundZ, int& a_tried)
        {
            const CVector feet = a_ped->GetPosition() - CVector(0.0f, 0.0f, a_ped->GetDistanceFromCentreOfMassToBaseOfModel());
            const CVector chest = feet + CVector(0.0f, 0.0f, 1.0f);
            return FirstSpot(Vehicle::Candidates(Vec(feet), Vec(a_ped->GetForward()), a_size), feet, chest, a_size, a_maxUneven, a_spot, a_groundZ, a_tried);
        }

        VehicleKinds::Kind KindOf(CVehicleModelInfo* a_info, int a_model)
        {
            return VehicleKinds::FromSaType(a_info->m_nVehicleType, static_cast<std::uint16_t>(a_model));
        }

        // What CCheat::VehicleCheat makes for a model, by its type; nullptr for a kind that can't spawn
        // (VehicleKinds::Traits: boats, trains, trailers, the radio-controlled ones).
        CVehicle* Create(CVehicleModelInfo* a_info, int a_model)
        {
            if (!VehicleKinds::TraitsOf(KindOf(a_info, a_model)).spawnable) {
                return nullptr;
            }
            switch (a_info->m_nVehicleType) {
            case VEHICLE_AUTOMOBILE: return new CAutomobile(a_model, MISSION_VEHICLE, true);
            case VEHICLE_MTRUCK: return new CMonsterTruck(a_model, MISSION_VEHICLE);
            case VEHICLE_QUAD: return new CQuadBike(a_model, MISSION_VEHICLE);
            case VEHICLE_HELI: return new CHeli(a_model, MISSION_VEHICLE);
            case VEHICLE_PLANE: return new CPlane(a_model, MISSION_VEHICLE);
            case VEHICLE_BIKE: return new CBike(a_model, MISSION_VEHICLE);
            case VEHICLE_BMX: return new CBmx(a_model, MISSION_VEHICLE);
            default: return nullptr;
            }
        }

        // A new vehicle into the world on a spot, its ground at a_groundZ: dropped onto its wheels, a bike on its side stand.
        void Park(CVehicle* a_vehicle, CVehicleModelInfo* a_info, const Vehicle::Spot& a_spot, float a_groundZ)
        {
            a_vehicle->SetPosn(CVector(a_spot.center.x, a_spot.center.y, a_groundZ - a_info->m_pColModel->m_boundBox.m_vecMin.z + kDropHeight));
            a_vehicle->SetHeading(a_spot.heading);
            a_vehicle->m_nStatus = STATUS_ABANDONED;
            a_vehicle->m_eDoorLock = DOORLOCK_UNLOCKED;
            CWorld::Add(a_vehicle);
            if (a_vehicle->m_nVehicleClass == VEHICLE_BIKE) {
                static_cast<CBike*>(a_vehicle)->bOnSideStand = true;  // parked leaning on it, as San Andreas parks bikes, rather than falling over
                static_cast<CBike*>(a_vehicle)->PlaceOnRoadProperly();
            } else {
                static_cast<CAutomobile*>(a_vehicle)->PlaceOnRoadProperly();
            }
        }

        int FreeSlot()
        {
            for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
                if (!Live(i)) {
                    return i;
                }
            }
            // All taken: the oldest one CJ isn't in goes, a parked one (or its wreck) before any of his.
            auto*      ped = FindPlayerPed(0);
            int        oldest = -1;
            const auto before = [](const Slot& a, const Slot& b) { return a.dropFar != b.dropFar ? a.dropFar : a.spawned < b.spawned; };
            for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
                if (ped && (Live(i) == Driven(ped) || Live(i) == ped->m_pVehicle)) {
                    continue;  // in it, or getting in or out of it
                }
                if (oldest < 0 || before(state.slots[i], state.slots[oldest])) {
                    oldest = i;
                }
            }
            if (oldest >= 0) {
                Remove(oldest);
            }
            return oldest;
        }

        // ---- The model ----

        std::string_view FrameName(RpAtomic* a_atomic)
        {
            const char* raw = GetFrameNodeName(RpAtomicGetFrame(a_atomic));
            return raw ? raw : "";
        }

        // A part Skyrim gets: any atomic with a geometry but the low detail chassis, which isn't drawn up
        // close. A part's damaged and whole versions both go, and whether San Andreas draws one now
        // (rpATOMICRENDER, CVehicle::SetComponentVisibility) is read every frame (hiddenParts, v19).
        bool Usable(RpAtomic* a_atomic) { return a_atomic->geometry && FrameName(a_atomic).find("_vlo") == std::string_view::npos; }  // also the Stuntplane's chassis_vlo2

        bool Drawn(RpAtomic* a_atomic) { return (RpAtomicGetFlags(a_atomic) & rpATOMICRENDER) != 0; }

        // The vehicle's drawn parts and their frames; its model blob in a_out.
        bool Build(int a_index, CVehicle* a_vehicle)
        {
            Slot&      slot = state.slots[a_index];
            const auto start = std::chrono::steady_clock::now();
            slot.failed = true;
            auto* info = InfoOf(a_vehicle->m_nModelIndex);
            auto* clump = a_vehicle->m_pRwClump;
            if (!info || !clump || a_vehicle->m_pRwObject->type != rpCLUMP) {
                Log(std::format("vehicle: the {} has no clump, nothing to draw in Skyrim", slot.name));
                return false;
            }
            RwTexture*             remap = RemapTexture(a_vehicle);
            std::vector<RpAtomic*> atomics;
            RpClumpForAllAtomics(
                clump,
                [](RpAtomic* a_atomic, void* a_data) -> RpAtomic* {
                    static_cast<std::vector<RpAtomic*>*>(a_data)->push_back(a_atomic);
                    return a_atomic;
                },
                &atomics);
            // The ones drawn now first, so a model with more parts than bones keeps those.
            std::stable_partition(atomics.begin(), atomics.end(), [](RpAtomic* a_atomic) { return Drawn(a_atomic); });

            const CRGBA*                    table = CVehicleModelInfo::ms_vehicleColourTable;
            const auto                      colour = [&](unsigned char a_i) { return Vehicle::Rgb{ table[a_i].r, table[a_i].g, table[a_i].b }; };
            const std::array<Vehicle::Rgb, 4> colours = { colour(a_vehicle->m_nPrimaryColor), colour(a_vehicle->m_nSecondaryColor),
                colour(a_vehicle->m_nTertiaryColor), colour(a_vehicle->m_nQuaternaryColor) };

            SkinModel::ModelIn               model;
            model.name = slot.name.substr(0, 31);
            model.kind = Protocol::kSkinModelVehicle;
            std::map<RwRaster*, std::int32_t> byRaster;
            std::vector<SkinModel::MeshIn>    meshes;
            std::string                       textureLog;
            int                               skipped = 0, hidden = 0, baked = 0;
            std::uint32_t                     flipped = 0;
            std::vector<SkinModel::MeshIn>    wheelMeshes[2];  // the left and right front wheels', for the Rhino's road wheels
            int                               wheelParts[4] = { -1, -1, -1, -1 };  // its lf, lb, rf, rb wheels' parts
            slot.parts.clear();
            slot.extras.clear();
            slot.atomics.clear();
            slot.spinners.clear();
            // A texture's index in the model, read once; -1 (white) when it can't be read.
            const auto textureOf = [&](RwTexture* a_texture) -> std::int32_t {
                const auto found = byRaster.find(a_texture->raster);
                if (found != byRaster.end()) {
                    return found->second;
                }
                std::string  why;
                auto         read = RwTextures::Read(a_texture, why);
                std::int32_t index = -1;
                if (read.rgba.empty()) {
                    Log(std::format("vehicle: texture {} of the {} left white: {}", static_cast<const char*>(a_texture->name), slot.name, why));
                } else {
                    textureLog += std::format(" {} {}x{}", static_cast<const char*>(a_texture->name), read.width, read.height);
                    index = static_cast<std::int32_t>(model.textures.size());
                    model.textures.push_back(std::move(read));
                }
                byRaster[a_texture->raster] = index;
                return index;
            };
            for (RpAtomic* atomic : atomics) {
                RpGeometry* geometry = atomic->geometry;
                if (!Usable(atomic)) {
                    hidden++;
                    continue;
                }
                if ((geometry->flags & rpGEOMETRYNATIVE) != 0 || !geometry->morphTarget || !geometry->morphTarget[0].verts || !geometry->triangles ||
                    slot.parts.size() >= Protocol::kBodyBoneMax) {
                    skipped++;
                    continue;
                }
                const auto part = static_cast<std::uint32_t>(slot.parts.size());
                RwFrame*   frame = RpAtomicGetFrame(atomic);

                std::vector<SkinBuild::Material> materials;
                for (int m = 0; m < geometry->matList.numMaterials; m++) {
                    const RpMaterial*   material = geometry->matList.materials[m];
                    RwTexture*          texture = material->texture;
                    if (remap && texture && texture->name[0] == '#') {
                        texture = remap;  // as SetEditableMaterialsCB does while the game draws the car
                    }
                    SkinBuild::Material out;
                    auto                rgb = Vehicle::MaterialColour({ material->color.red, material->color.green, material->color.blue },
                                 texture && texture == CVehicleModelInfo::ms_pLightsTexture, colours);
                    if (slot.scorched) {
                        rgb = VehicleDamage::Scorch(rgb);
                    }
                    out.color[0] = rgb.r;
                    out.color[1] = rgb.g;
                    out.color[2] = rgb.b;
                    out.color[3] = material->color.alpha;
                    // A lamp (the lights texture in a lamp's placeholder colour): Skyrim draws it lit while that lamp burns.
                    if (texture && texture == CVehicleModelInfo::ms_pLightsTexture) {
                        out.flags |= VehicleLights::MeshFlagsOf(VehicleLights::LampOfMaterial(material->color.red, material->color.green, material->color.blue));
                    }
                    if (texture && texture->raster) {
                        out.texture = textureOf(texture);
                    }
                    // A lamp shows San Andreas's lights-on texture while it burns, as SetEditableMaterialsCB swaps it in.
                    if (VehicleLights::LampOfMesh(out.flags) != 0 && CVehicleModelInfo::ms_pLightsOnTexture && CVehicleModelInfo::ms_pLightsOnTexture->raster) {
                        out.litTexture = textureOf(CVehicleModelInfo::ms_pLightsOnTexture);
                    }
                    // A spinning rotor's or propeller's disc: San Andreas fades it in by the material's alpha when it draws it
                    // (SetComponentAtomicAlpha), so it is see-through, never solid.
                    if (VehicleKinds::SpinnerOf(FrameName(atomic)) == VehicleKinds::Spinner::Moving) {
                        out.color[3] = (std::min)(out.color[3], VehicleKinds::kSpinnerAlpha);
                    }
                    if (out.color[3] < 255) {
                        out.flags |= Protocol::kSkinMeshBlend;  // glass, a spinning disc
                    } else if (out.texture >= 0 && TextureDecode::HasAlpha(model.textures[out.texture].rgba)) {
                        out.flags |= Protocol::kSkinMeshCutout;
                    }
                    materials.push_back(out);
                }

                // Every vertex on this part's bone alone.
                const auto                 vertexCount = static_cast<std::uint32_t>(geometry->numVertices);
                std::vector<std::uint32_t> bones(vertexCount, part);
                std::vector<float>         weights(static_cast<std::size_t>(vertexCount) * 4, 0.0f);
                for (std::uint32_t v = 0; v < vertexCount; v++) {
                    weights[v * 4] = 1.0f;
                }
                SkinBuild::Geometry in;
                in.vertexCount = vertexCount;
                in.positions = reinterpret_cast<const float*>(geometry->morphTarget[0].verts);
                in.normals = reinterpret_cast<const float*>(geometry->morphTarget[0].normals);
                in.uvs = geometry->numTexCoordSets > 0 ? reinterpret_cast<const float*>(geometry->texCoords[0]) : nullptr;
                in.boneIndices = bones.data();
                in.weights = weights.data();
                in.boneCount = Protocol::kBodyBoneMax;
                in.triangleCount = static_cast<std::uint32_t>(geometry->numTriangles);
                in.triangles = reinterpret_cast<const std::uint16_t*>(geometry->triangles);
                SkinBuild::Stats stats;
                auto             partMeshes = SkinBuild::Meshes(in, materials, &stats);
                flipped += stats.flipped;
                const auto bake = Vehicle::Bake(ToFrame(*RwFrameGetLTM(frame)));
                baked += !Vehicle::IsIdentity(bake);
                Vehicle::BakeMeshes(partMeshes, bake);
                if (const int wheel = VehicleKinds::RoadWheelOf(FrameName(atomic)); wheel >= 0 && VehicleKinds::HasRoadWheels(a_vehicle->m_nModelIndex)) {
                    wheelParts[wheel] = static_cast<int>(part);
                    if (wheel == 0 || wheel == 2) {
                        wheelMeshes[wheel / 2] = partMeshes;
                    }
                }
                for (auto& mesh : partMeshes) {
                    meshes.push_back(std::move(mesh));
                }
                slot.parts.push_back(frame);
                slot.atomics.push_back(atomic);
                slot.spinners.push_back(VehicleKinds::SpinnerOf(FrameName(atomic)));
                model.boneIds.push_back(part);
            }
            if (slot.parts.empty()) {
                Log(std::format("vehicle: the {} has no part to draw ({} atomics, {} hidden, {} skipped)", slot.name, atomics.size(), hidden, skipped));
                return false;
            }
            // The Rhino's road wheels: San Andreas hides the middle wheel parts and draws its front wheel again along each
            // side when it renders the tank (CAutomobile::Render), which never runs hidden. Each is a copy of that side's
            // front wheel, a part of its own, put between the front and back wheels every frame.
            for (const auto& extra : VehicleKinds::RoadWheels(wheelParts, static_cast<int>(slot.parts.size()))) {
                if (extra.part >= static_cast<int>(Protocol::kBodyBoneMax)) {
                    break;
                }
                for (auto mesh : wheelMeshes[extra.front == wheelParts[0] ? 0 : 1]) {
                    for (auto& v : mesh.vertices) {
                        v.bones[0] = static_cast<std::uint8_t>(extra.part);
                    }
                    meshes.push_back(std::move(mesh));
                }
                slot.parts.push_back(slot.parts[extra.front]);
                slot.atomics.push_back(slot.atomics[extra.front]);
                slot.spinners.push_back(VehicleKinds::Spinner::None);
                model.boneIds.push_back(static_cast<std::uint32_t>(extra.part));
                slot.extras.push_back(extra);
            }
            model.meshes = Vehicle::Merge(std::move(meshes));
            std::uint32_t vertices = 0, triangles = 0;
            for (const auto& mesh : model.meshes) {
                vertices += static_cast<std::uint32_t>(mesh.vertices.size());
                triangles += static_cast<std::uint32_t>(mesh.indices.size() / 3);
            }
            const auto blob = SkinModel::Serialize(model);
            if (blob.size() > Protocol::kModelSizeMax || !SkinModel::Parse(blob.data(), blob.size())) {
                Log(std::format("vehicle: the {}'s model ({} bytes, {} meshes) would not load in Skyrim, not sent", slot.name, blob.size(), model.meshes.size()));
                return false;
            }
            slot.model = ModelSender::NewId();  // new for every build
            auto       chunks = SkinModel::Chunks(slot.model, blob);
            const auto chunkCount = chunks.size();
            ModelSender::Set(ModelSender::kVehicleKey + a_index, slot.model, std::move(chunks), std::format("vehicle: the {}'s model", slot.name));
            slot.failed = false;
            const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            Log(std::format("vehicle: the {}'s {}model {:08X} read in {:.1f} ms: {} parts ({} with a scale or mirror baked in; {} atomics left out, {} skipped), "
                            "{} meshes, {} vertices, {} triangles ({} turned round), {} textures:{}; {} bytes in {} chunks",
                slot.name, slot.scorched ? "scorched " : "", slot.model, ms, slot.parts.size(), baked, hidden, skipped, model.meshes.size(), vertices, triangles, flipped,
                model.textures.size(), textureLog.empty() ? " none" : textureLog, blob.size(), chunkCount));
            return true;
        }

        // What WARP_CHAR_INTO_CAR does: CJ in the driver's seat at once.
        void WarpIn(CPlayerPed* a_ped, CVehicle* a_vehicle)
        {
            auto* task = new CTaskSimpleCarSetPedInAsDriver(a_vehicle, nullptr);
            task->m_bWarpingInToCar = true;
            task->ProcessPed(a_ped);
            delete task;
            a_vehicle->bEngineOn = true;
        }

        // ---- The pose ----

        // What drawing the vehicle would have done to its frames: its matrix into the clump's frame,
        // then PreRender (wheels turned, steered and on their suspension; a bike's forks and
        // handlebars, and its lean, which PreRender puts into the parts under the upright root: the
        // lean also put on the root leaned the bike twice as far as CJ, 96 degrees to his 48).
        // A bike's lean matrix is worked out fresh too, for seating CJ (SetPedPositionInCar).
        void Pose(CVehicle* a_vehicle)
        {
            a_vehicle->bOffscreen = false;
            a_vehicle->UpdateRwMatrix();
            a_vehicle->UpdateRwFrame();
            a_vehicle->PreRender();
            if (a_vehicle->m_nVehicleClass == VEHICLE_BIKE) {
                auto* bike = static_cast<CBike*>(a_vehicle);
                bike->m_bLeanMatrixCalculated = false;
                bike->CalculateLeanMatrix();
            }
        }

        bool Wrecked(CVehicle* a_vehicle) { return a_vehicle->m_nStatus == STATUS_WRECKED; }


        // Where the engine smokes and burns from, in the world: San Andreas's engine dummy, where it puts its
        // overheat_car and fire_car, or the bonnet for a model without one.
        CVector EngineAt(CVehicle* a_vehicle)
        {
            auto* info = InfoOf(a_vehicle->m_nModelIndex);
            if (!info || !info->m_pVehicleStruct || !info->m_pColModel) {
                return a_vehicle->GetPosition();
            }
            const CVector& dummy = info->m_pVehicleStruct->m_avDummyPos[7];  // DUMMY_ENGINE
            const auto&    box = info->m_pColModel->m_boundBox;
            const auto     p = VehicleDamage::EnginePoint(Vec(dummy), Vec(box.m_vecMin), Vec(box.m_vecMax));
            return a_vehicle->GetPosition() + a_vehicle->GetRight() * p.x + a_vehicle->GetForward() * p.y + a_vehicle->GetUp() * p.z;
        }

        // How fast its rotor or propeller turns (San Andreas's radians a step): a helicopter's m_fHeliRotorSpeed (the
        // second wheel speed in the union), a plane's m_fPropSpeed (0x9C4, which plugin-sdk leaves unnamed); 0 for the rest.
        float SpinOf(CVehicle* a_vehicle)
        {
            switch (a_vehicle->m_nVehicleSubClass) {
            case VEHICLE_HELI: return static_cast<CAutomobile*>(a_vehicle)->m_fWheelSpeed[1];
            case VEHICLE_PLANE: return *reinterpret_cast<const float*>(reinterpret_cast<const std::uint8_t*>(a_vehicle) + 0x9C4);
            default: return 0.0f;
            }
        }

        // What San Andreas's particles on it come from (v26, protocol/cpp/fx_model.h). San Andreas runs its
        // exhaust smoke (AddExhaustParticles), nitro (NitrousControl) and rotor dust (DoHeliDustEffect) hidden
        // too, but draws none of it, so Skyrim lets the sprites out itself from these.
        void Fx(CVehicle* a_vehicle, const CVector& a_at, Protocol::BodyFx& a_fx)
        {
            const float gas = std::isfinite(a_vehicle->m_fGasPedal) ? a_vehicle->m_fGasPedal : 0.0f;
            a_fx.gas = FxModel::GasToByte(gas);
            if (a_vehicle->m_nCurrentGear < 3) {
                a_fx.flags |= Protocol::kFxLowGear;
            }
            // Its exhausts: the exhaust dummy (m_avDummyPos[6], DUMMY_EXHAUST), mirrored for a double exhaust, in
            // the vehicle's frame (a bike's leaned one), letting out backwards.
            auto*      info = InfoOf(a_vehicle->m_nModelIndex);
            const bool bike = a_vehicle->m_nVehicleClass == VEHICLE_BIKE;
            const auto& m = bike ? static_cast<CMatrix&>(static_cast<CBike*>(a_vehicle)->m_mLeanMatrix) : static_cast<CMatrix&>(*a_vehicle->m_matrix);
            if (info && info->m_pVehicleStruct && a_vehicle->m_pHandlingData && !a_vehicle->m_pHandlingData->m_bNoExhaust && a_vehicle->bEngineOn &&
                !Wrecked(a_vehicle)) {
                const CVector& dummy = info->m_pVehicleStruct->m_avDummyPos[6];
                if (dummy.x != 0.0f || dummy.y != 0.0f || dummy.z != 0.0f) {
                    const int  count = a_vehicle->m_pHandlingData->m_bDoubleExhaust ? 2 : 1;
                    const CVector back = m.up * -1.0f;
                    for (int i = 0; i < count; i++) {
                        const float   x = i == 0 ? dummy.x : -dummy.x;
                        const CVector at = (m.pos + m.right * x + m.up * dummy.y + m.at * dummy.z - a_at) * Pose::kUnitsPerMeter;
                        a_fx.at[i][0] = at.x;
                        a_fx.at[i][1] = at.y;
                        a_fx.at[i][2] = at.z;
                        a_fx.along[i][0] = back.x;
                        a_fx.along[i][1] = back.y;
                        a_fx.along[i][2] = back.z;
                    }
                }
            }
            if (a_vehicle->m_nVehicleClass != VEHICLE_AUTOMOBILE) {
                return;  // the nitro and the dust are CAutomobile's (a helicopter and a plane are too)
            }
            auto* car = static_cast<CAutomobile*>(a_vehicle);
            if (car->m_pNitroParticle[0]) {
                a_fx.level = FxModel::ToByte(FxModel::NitroLevel(car->m_fNitroValue, gas));
            }
            // The rotor dust's strength as DoHeliDustEffect last stepped it, on the ground under it.
            if (a_vehicle->m_pDustParticle && car->m_heliDustFxTimeConst > 0.0f) {
                CColPoint point;
                CEntity*  entity = nullptr;
                if (CWorld::ProcessVerticalLine(a_at, a_at.z - kDustReach, point, entity, true, false, false, false, false, false, nullptr)) {
                    a_fx.dust = FxModel::ToByte(car->m_heliDustFxTimeConst);
                    a_fx.ground = (point.m_vecPoint.z - a_at.z) * Pose::kUnitsPerMeter;
                }
            }
        }

        // A passenger seat in the vehicle's own frame, as CPed::GetSeatPositionInVehicle places San Andreas's passengers:
        // the first on the front seat dummy (a bike's or a quad's on the back one), the second on the back one
        // mirrored to the left, the third on the back one.
        CVector SeatOf(CVehicleModelInfo* a_info, CVehicle* a_vehicle, int a_seat)
        {
            const CVector& front = a_info->m_pVehicleStruct->m_avDummyPos[4];  // DUMMY_SEAT_FRONT
            const CVector& back = a_info->m_pVehicleStruct->m_avDummyPos[5];   // DUMMY_SEAT_REAR
            switch (a_seat) {
            case 0: return a_vehicle->m_nVehicleClass == VEHICLE_BIKE || a_vehicle->m_nVehicleSubClass == VEHICLE_QUAD ? back : front;
            case 1: return CVector(-back.x, back.y, back.z);
            default: return back;
            }
        }

        // Its passenger seats (v28) for Skyrim to seat CJ's followers in: as many as San Andreas lets ride
        // (m_nMaxPassengers) and its model has a dummy for, each where SetPedPositionInCar puts a passenger (on a
        // bike's lean matrix, so a pillion leans with it), turned as the vehicle.
        void PublishSeats(CVehicle* a_vehicle, Protocol::BodyState& a_out)
        {
            auto* info = InfoOf(a_vehicle->m_nModelIndex);
            if (!info || !info->m_pVehicleStruct || Wrecked(a_vehicle)) {
                return;
            }
            const CMatrix& m = a_vehicle->m_nVehicleClass == VEHICLE_BIKE ? static_cast<CBike*>(a_vehicle)->m_mLeanMatrix : static_cast<const CMatrix&>(a_vehicle->GetMatrix());
            const auto     count = (std::min)(static_cast<std::uint32_t>(a_vehicle->m_nMaxPassengers), Protocol::kSeatMax);
            for (std::uint32_t i = 0; i < count; i++) {
                const CVector local = SeatOf(info, a_vehicle, static_cast<int>(i));
                if (local.x == 0.0f && local.y == 0.0f && local.z == 0.0f) {
                    break;  // no dummy for it: no seat
                }
                Body::RwRows rows{ Vec(m.right), Vec(m.up), Vec(m.at), Vec(m.pos + m.right * local.x + m.up * local.y + m.at * local.z) };
                a_out.seats[i] = Body::ToBone(rows, Vec(a_vehicle->GetPosition()));
                a_out.seatCount = i + 1;
            }
        }

        // ---- The lights (v36, protocol/cpp/vehicle_lights.h) ----

        constexpr short kDryWeather = 14;  // WEATHER_SUNNY_COUNTRYSIDE: no rain, so no thunder (SetSky)

        constexpr unsigned char kNoLightOverride = 0;  // m_nOverrideLights: NO_CAR_LIGHT_OVERRIDE
        constexpr unsigned char kForceLightsOff = 1;   // FORCE_CAR_LIGHTS_OFF
        constexpr unsigned char kForceLightsOn = 2;    // FORCE_CAR_LIGHTS_ON

        bool IsZero(const CVector& a_v) { return a_v.x == 0.0f && a_v.y == 0.0f && a_v.z == 0.0f; }

        void Pack(const CVector& a_dummy, std::int16_t (&a_out)[3])
        {
            a_out[0] = VehicleLights::Pack(a_dummy.x * Pose::kUnitsPerMeter);
            a_out[1] = VehicleLights::Pack(a_dummy.y * Pose::kUnitsPerMeter);
            a_out[2] = VehicleLights::Pack(a_dummy.z * Pose::kUnitsPerMeter);
        }

        // Its headlights and tail lights: the model's main light dummies (m_avDummyPos[0] and [1], DUMMY_LIGHT_FRONT_MAIN and
        // DUMMY_LIGHT_REAR_MAIN, x right, y forward, z up) and which lamps burn, by San Andreas's own GetVehicleLightsStatus on
        // the clock and weather Update set, the way DoVehicleLights switches them.
        void PublishLights(CVehicle* a_vehicle, Protocol::BodyState& a_out)
        {
            auto* info = InfoOf(a_vehicle->m_nModelIndex);
            if (!info || !info->m_pVehicleStruct) {
                return;
            }
            const CVector& front = info->m_pVehicleStruct->m_avDummyPos[0];
            const CVector& rear = info->m_pVehicleStruct->m_avDummyPos[1];
            if (a_vehicle->m_nVehicleClass == VEHICLE_BIKE) {
                // The lamps where the leaning bike has them (its lean matrix, worked out in Pose), in its upright frame.
                const auto rows = [](const CMatrix& a_m) {
                    return VehicleLights::Rows{ Vec(a_m.right), Vec(a_m.up), Vec(a_m.at), Vec(a_m.pos) };
                };
                const auto upright = rows(a_vehicle->GetMatrix());
                const auto lean = rows(static_cast<CBike*>(a_vehicle)->m_mLeanMatrix);
                const auto leaned = [&](const CVector& a_dummy) {
                    if (IsZero(a_dummy)) {
                        return a_dummy;  // none: stays none
                    }
                    const auto v = VehicleLights::Leaned(upright, lean, Vec(a_dummy));
                    return CVector(v.x, v.y, v.z);
                };
                Pack(leaned(front), a_out.lights.front);
                Pack(leaned(rear), a_out.lights.rear);
            } else {
                Pack(front, a_out.lights.front);
                Pack(rear, a_out.lights.rear);
            }
            VehicleLights::Lamps lamps;
            lamps.engineOn = a_vehicle->bEngineOn;
            lamps.wrecked = Wrecked(a_vehicle);
            lamps.bicycle = a_vehicle->m_nVehicleSubClass == VEHICLE_BMX;
            lamps.wanted = a_vehicle->GetVehicleLightsStatus();
            lamps.forceOn = a_vehicle->m_nOverrideLights == kForceLightsOn;
            lamps.forceOff = a_vehicle->m_nOverrideLights == kForceLightsOff || CVehicle::ms_forceVehicleLightsOff;
            lamps.braking = a_vehicle->m_pDriver && a_vehicle->m_fBreakPedal > 0.0f && !a_vehicle->bIsHandbrakeOn;
            if (a_vehicle->m_pDriver && a_vehicle->m_pDriver->IsPlayer()) {
                // What the brake lights go by, logged as it changes: the brake pedal, the handbrake, the gas.
                const std::uint32_t seen = (a_vehicle->m_fBreakPedal > 0.0f ? 1u : 0u) | (a_vehicle->bIsHandbrakeOn ? 2u : 0u) | (a_vehicle->m_fGasPedal > 0.0f ? 4u : 0u) |
                                           (a_vehicle->m_fGasPedal < 0.0f ? 8u : 0u);
                if (seen != state.brakeSeen && state.brakeLogs < 40) {
                    state.brakeLogs++;
                    Log(std::format("vehicle: brake lights' inputs: brake pedal {:.2f}, gas {:.2f}{}", a_vehicle->m_fBreakPedal, a_vehicle->m_fGasPedal,
                        a_vehicle->bIsHandbrakeOn ? ", handbrake on" : ""));
                }
                state.brakeSeen = seen;
            }
            lamps.twin = a_vehicle->m_nVehicleClass == VEHICLE_AUTOMOBILE;  // a bike has one lamp of each
            lamps.hasFront = !IsZero(front);
            lamps.hasRear = !IsZero(rear);
            if (lamps.twin) {
                auto&         damage = static_cast<CAutomobile*>(a_vehicle)->m_damageManager;
                const eLights order[4] = { LIGHT_FRONT_RIGHT, LIGHT_FRONT_LEFT, LIGHT_REAR_RIGHT, LIGHT_REAR_LEFT };
                for (int i = 0; i < 4; i++) {
                    lamps.smashed[i] = damage.GetLightStatus(order[i]) != 0;  // VEHICLE_LIGHT_SMASHED
                }
            }
            a_out.lights.lit = VehicleLights::Lit(lamps);
            a_out.lights.state = VehicleLights::StateOf(lamps);
        }

        // Its shape (v31), for Skyrim's arrows and blows to hit: how it is turned and its col model's box in that
        // frame (what CarHits sweeps against Skyrim's actors), in Skyrim units.
        void PublishShape(CVehicle* a_vehicle, Protocol::BodyState& a_out)
        {
            const CMatrix& m = a_vehicle->GetMatrix();
            a_out.vehicleFrame = Body::ToBone(Body::RwRows{ Vec(m.right), Vec(m.up), Vec(m.at), Vec(m.pos) }, Vec(m.pos));
            auto* info = CModelInfo::GetModelInfo(a_vehicle->m_nModelIndex);
            if (!info || !info->m_pColModel) {
                return;
            }
            const auto& box = info->m_pColModel->m_boundBox;
            const CVector lo = box.m_vecMin * Pose::kUnitsPerMeter, hi = box.m_vecMax * Pose::kUnitsPerMeter;
            a_out.boxMin[0] = lo.x;
            a_out.boxMin[1] = lo.y;
            a_out.boxMin[2] = lo.z;
            a_out.boxMax[0] = hi.x;
            a_out.boxMax[1] = hi.y;
            a_out.boxMax[2] = hi.z;
        }

        void Publish(int a_index, CVehicle* a_vehicle, bool a_driven, const CVector& a_spawnFeet, unsigned a_handover, unsigned a_frame)
        {
            const Slot&         slot = state.slots[a_index];
            const CVector&      at = a_vehicle->GetPosition();
            Protocol::BodyState s{};
            s.frame = a_frame;
            s.flags = Protocol::kBodyValid | (a_driven ? Protocol::kBodyDriven : 0);
            // Its damage stage (v18): the engine on fire, as ProcessCarOnFireAndExplode tells, or San
            // Andreas's own fire on the wreck.
            const bool wrecked = Wrecked(a_vehicle);
            if (wrecked) {
                s.flags |= Protocol::kBodyWrecked;
            }
            if (VehicleDamage::EngineBurns(a_vehicle->m_fHealth, wrecked, a_vehicle->bIsDrowning) || (wrecked && a_vehicle->m_pFire)) {
                s.flags |= Protocol::kBodyBurning;
            }
            // Its proofs (v35): what Skyrim's attacks can't do to it, nor to anyone in it (the Rhino's bullets and blasts).
            const bool spared = !a_vehicle->bCanBeDamaged;
            s.flags |= (spared || a_vehicle->bBulletProof ? Protocol::kBodyBulletProof : 0) | (spared || a_vehicle->bFireProof ? Protocol::kBodyFireProof : 0) |
                       (spared || a_vehicle->bExplosionProof ? Protocol::kBodyExplosionProof : 0) | (spared || a_vehicle->bMeleeProof ? Protocol::kBodyMeleeProof : 0);
            if (a_vehicle->m_nHandlingFlags.bHydraulicInst) {
                s.flags |= Protocol::kBodyHydraulics;  // v20: LOWRIDER takes them off again
            }
            s.health = a_vehicle->m_fHealth;
            const CVector engine = (EngineAt(a_vehicle) - at) * Pose::kUnitsPerMeter;
            s.engine[0] = engine.x;
            s.engine[1] = engine.y;
            s.engine[2] = engine.z;
            Fx(a_vehicle, at, s.fx);
            s.handover = a_handover;
            s.model = slot.model;
            s.boneCount = static_cast<std::uint32_t>(slot.parts.size());
            s.timeMs = CjBody::NowMs();  // CJ's clock and this frame's stamp: Skyrim draws the vehicle at his moment
            const CVector d = at - a_spawnFeet;
            s.feet[0] = d.x * Pose::kUnitsPerMeter;
            s.feet[1] = d.y * Pose::kUnitsPerMeter;
            s.feet[2] = d.z * Pose::kUnitsPerMeter;
            s.cameraForward[1] = 1.0f;  // unused, but a unit vector like everywhere else
            const float spin = SpinOf(a_vehicle);
            for (std::uint32_t i = 0; i < s.boneCount; i++) {
                s.bones[i] = Body::ToBone(ToFrame(*RwFrameGetLTM(slot.parts[i])), Vec(at));
                if (!Drawn(slot.atomics[i]) || !VehicleKinds::SpinnerShows(slot.spinners[i], spin)) {
                    s.hiddenParts |= 1ull << i;
                }
            }
            PublishSeats(a_vehicle, s);
            PublishShape(a_vehicle, s);
            PublishLights(a_vehicle, s);
            for (const auto& extra : slot.extras) {
                auto       rows = ToFrame(*RwFrameGetLTM(slot.parts[extra.front]));
                const auto back = ToFrame(*RwFrameGetLTM(slot.parts[extra.back]));
                rows.pos = VehicleKinds::Between(rows.pos, back.pos, extra.along);
                s.bones[extra.part] = Body::ToBone(rows, Vec(at));
            }
            if (Body::Finite(s)) {
                GetLink().WriteVehicle(static_cast<std::uint32_t>(a_index), s);
            }
        }

        // Steering in the air, stronger than San Andreas's (protocol/cpp/vehicle.h), for the vehicle CJ
        // drives with no wheel down, once a frame after San Andreas's own physics step: a car gets
        // San Andreas's own pushes again, as many more as ExtraAirPushes says, under its conditions (not
        // a helicopter or a plane); a motorbike yaws with left/right (BikeAirYaw), which San Andreas
        // leaves out (a bicycle yaws by its rules already). Not a hook on ProcessAI: hooked, San Andreas
        // stopped taking the keys in that vehicle altogether.
        void AirControl(CVehicle* a_vehicle, CPlayerPed* a_ped)
        {
            if (CTimer::m_UserPause || CTimer::m_CodePause || a_vehicle->m_nStatus != STATUS_PLAYER || a_vehicle->m_pDriver != a_ped ||
                a_ped->m_ePedState != PEDSTATE_DRIVING) {
                return;
            }
            auto* pad = a_ped->GetPadFromPlayer();
            if (!pad) {
                return;
            }
            const auto    type = a_vehicle->m_nVehicleSubClass;
            const CVector spin = a_vehicle->m_vecTurnSpeed;
            const CVector right = a_vehicle->GetRight(), forward = a_vehicle->GetForward(), up = a_vehicle->GetUp();
            const float   skill = 0.0007f * CStats::GetFatAndMuscleModifier(STAT_MOD_14);  // 14: driving skill
            if (a_vehicle->m_nVehicleClass == VEHICLE_BIKE) {
                if (type == VEHICLE_BMX || static_cast<CBike*>(a_vehicle)->m_nNumContactWheels != 0) {
                    return;
                }
                const float steer = pad->GetSteeringLeftRight() / 128.0f;
                if (const float push = Vehicle::BikeAirYaw(spin.Dot(up), steer); push != 0.0f) {
                    const float force = Vehicle::AirPushForce(skill, a_vehicle->m_fTurnMass) * CTimer::ms_fTimeStep;
                    a_vehicle->ApplyTurnForce(right * (steer * force * push), a_vehicle->m_vecCentreOfMass + forward);
                }
                return;
            }
            if (a_vehicle->m_nVehicleClass != VEHICLE_AUTOMOBILE || type == VEHICLE_HELI || type == VEHICLE_PLANE ||
                static_cast<CAutomobile*>(a_vehicle)->m_nNumContactWheels != 0 || CjCheats::Active(Cheats::SaCheat::CarsFly)) {
                return;  // flying cars (v20) take San Andreas's own flight controls in the air
            }
            const auto& mouse = CPad::NewMouseControllerState;
            const auto  steer = Vehicle::AirSteering(pad->GetSteeringLeftRight(), pad->GetSteeringUpDown(), CCamera::m_bUseMouse3rdPerson, mouse.x, mouse.y);
            const auto  push = Vehicle::ExtraAirPushes(spin.Dot(up), spin.Dot(forward), spin.Dot(right), steer, pad->GetHandBrake() != 0, pad->GetAccelerate() != 0);
            const float force = Vehicle::AirPushForce(type == VEHICLE_MTRUCK ? 0.0025f : skill, a_vehicle->m_fTurnMass) * CTimer::ms_fTimeStep;
            if (push.yaw != 0.0f) {
                a_vehicle->ApplyTurnForce(right * (steer.leftRight * force * push.yaw), a_vehicle->m_vecCentreOfMass + forward);
            }
            if (push.roll != 0.0f) {
                a_vehicle->ApplyTurnForce(right * (steer.leftRight * force * push.roll), a_vehicle->m_vecCentreOfMass + up);
            }
            if (push.pitch != 0.0f) {
                a_vehicle->ApplyTurnForce(up * (steer.upDown * force * push.pitch), a_vehicle->m_vecCentreOfMass + forward);
            }
        }

        // The Rhino's tracks on rough ground (protocol/cpp/tracks.h): each corner wheel in the air past San Andreas's grace
        // grips through the track line on its side nearest it that touches, by San Andreas's own wheel rule
        // (ProcessCarWheelPair's adhesion, ProcessWheel's sideways grip and its pushes), once a frame after San Andreas's
        // physics step, for the player's Rhino. Counted for the log.
        void TrackGrip(CVehicle* a_vehicle)
        {
            if (a_vehicle->m_nModelIndex != Tracks::kModelRhino || a_vehicle->m_nVehicleClass != VEHICLE_AUTOMOBILE || a_vehicle->m_nStatus != STATUS_PLAYER ||
                CTimer::m_UserPause || CTimer::m_CodePause || !a_vehicle->m_pHandlingData) {
                return;
            }
            auto*       car = static_cast<CAutomobile*>(a_vehicle);
            auto*       col = CModelInfo::GetModelInfo(car->m_nModelIndex)->m_pColModel;
            const auto* data = col ? col->m_pColData : nullptr;
            if (!data || data->m_nNumLines < 4 + Tracks::kLines) {
                return;
            }
            const auto& d = car->m_doors;  // San Andreas keeps the track lines' compressions in the rear doors
            const std::array<float, Tracks::kLines> lines = { d[4].m_fOpenAngle, d[4].m_fClosedAngle, d[4].m_fAngle, d[4].m_fPrevAngle,
                d[5].m_fOpenAngle, d[5].m_fClosedAngle, d[5].m_fAngle, d[5].m_fPrevAngle };
            int grip[Tracks::kWheels];
            int ground = car->m_nNumContactWheels, gripping = 0;
            for (int w = 0; w < Tracks::kWheels; w++) {
                grip[w] = Tracks::GripLine(w, car->m_fWheelsSuspensionCompression[w], car->m_fWheelCounts[w], lines);
                gripping += grip[w] >= 0;
            }
            if (!gripping) {
                return;
            }
            ground += gripping;
            const auto& handling = *a_vehicle->m_pHandlingData;
            CColPoint   surface{};
            surface.m_nSurfaceTypeA = 60;  // SURFACE_WHEELBASE
            surface.m_nSurfaceTypeB = 1;   // SURFACE_TARMAC, all of Skyrim's ground (chunk_world.cpp)
            const float  limit = reinterpret_cast<SurfaceInfos_c*>(0xB79538)->GetAdhesiveLimit(&surface);  // g_surfaceInfos
            const CMatrix& m = *a_vehicle->m_matrix;
            for (int w = 0; w < Tracks::kWheels; w++) {
                if (grip[w] < 0) {
                    continue;
                }
                const bool front = w == 0 || w == 2;
                // Where the line touches, relative to the vehicle's position, as ProcessSuspension works it out.
                const CColLine& line = data->m_pLines[4 + grip[w]];
                CVector         local = line.m_vecStart;
                local.z -= car->m_aSuspensionLineLength[w] * lines[grip[w]];
                const CVector point = Multiply3x3(m, local);
                // The wheel's right on the ground, turned as San Andreas turns that wheel.
                const CVector up = a_vehicle->GetUp();
                CVector       fwd = a_vehicle->GetForward() - up * a_vehicle->GetForward().Dot(up);
                fwd.Normalize();
                CVector right = fwd.Cross(up);
                right.Normalize();
                const float steer = front ? a_vehicle->m_fSteerAngle : handling.m_bHbRearwheelSteer ? a_vehicle->m_f2ndSteerAngle : 0.0f;
                if (steer != 0.0f) {
                    right = fwd * std::sin(steer) + right * std::cos(steer);
                }
                const float adhesion = Tracks::Adhesion(limit, handling.m_fTractionMultiplier, handling.m_fTractionBias,
                    handling.m_fSuspensionBiasBetweenFrontAndRear, handling.m_fSuspensionForceLevel, front, lines[grip[w]], CTimer::ms_fTimeStep);
                const float slide = a_vehicle->GetSpeed(point).Dot(right);
                const float change = Tracks::SideChange(slide, ground, adhesion);
                if (change == 0.0f) {
                    continue;
                }
                a_vehicle->ApplyMoveForce(right * (a_vehicle->m_fMass * change));
                const float turnMass = 1.0f / (point.Cross(right).MagnitudeSqr() / a_vehicle->m_fTurnMass + 1.0f / a_vehicle->m_fMass);
                a_vehicle->ApplyTurnForce(right * (turnMass * change), point);
                state.trackSteps++;
                state.trackTaken += std::abs(change) * 50.0f;  // m/s of sliding taken off (San Andreas speeds are metres a 1/50 s step), summed
            }
        }

        // The Rhino turns about its middle (protocol/cpp/tracks.h): without the handbrake its rear wheels counter-steer as
        // its front ones do, both to half San Andreas's turn, so it goes round San Andreas's own circle without its middle
        // swinging out. The handling's steering lock is the Rhino's (all Rhinos share it), put back once CJ gets out.
        void TurnAboutMiddle(CVehicle* a_driven, CPlayerPed* a_ped)
        {
            const bool rhino = a_driven && a_driven->m_nModelIndex == Tracks::kModelRhino && a_driven->m_pHandlingData &&
                               a_driven->m_pHandlingData->m_bHbRearwheelSteer && a_driven->m_nStatus == STATUS_PLAYER;
            if (!rhino) {
                if (state.lockHandling) {
                    state.lockHandling->m_fSteeringLock = state.lockOriginal;
                    Log(std::format("vehicle: the Rhino's steering lock back to {:.1f} degrees", state.lockOriginal));
                    state.lockHandling = nullptr;
                }
                return;
            }
            auto* handling = a_driven->m_pHandlingData;
            if (state.lockHandling != handling) {
                state.lockHandling = handling;
                state.lockOriginal = handling->m_fSteeringLock;
                Log(std::format("vehicle: the Rhino turns about its middle: {:.1f} degrees of lock front and rear without the handbrake, "
                                "San Andreas's {:.1f} at the front with it",
                    Tracks::SteeringLock(state.lockOriginal, false), state.lockOriginal));
            }
            if (CTimer::m_UserPause || CTimer::m_CodePause) {
                return;
            }
            auto*      pad = a_ped->GetPadFromPlayer();
            const bool handbrake = pad && pad->GetHandBrake() != 0;
            handling->m_fSteeringLock = Tracks::SteeringLock(state.lockOriginal, handbrake);
            a_driven->m_f2ndSteerAngle = Tracks::RearSteer(a_driven->m_fSteerAngle, handbrake, a_driven->m_f2ndSteerAngle);
        }

        // Heavy over rocks (protocol/cpp/tracks.h): a step in which the hull of the player's vehicle heavier than 8 t hit
        // Skyrim's ground (San Andreas's damage record for the step names a building) keeps only 8 t / its mass of what
        // that step added to its speed up and to its pitching and rolling.
        void Heavy(CVehicle* a_driven)
        {
            if (!a_driven || a_driven->m_nVehicleClass != VEHICLE_AUTOMOBILE || a_driven->m_nVehicleSubClass == VEHICLE_HELI ||
                a_driven->m_nVehicleSubClass == VEHICLE_PLANE || CTimer::m_UserPause || CTimer::m_CodePause) {
                state.heavyFor = nullptr;
                return;
            }
            CVector&      move = a_driven->m_vecMoveSpeed;
            CVector&      turn = a_driven->m_vecTurnSpeed;
            const CVector right = a_driven->GetRight(), forward = a_driven->GetForward();
            const float   keep = Tracks::HeavyKeep(a_driven->m_fMass);
            const bool    hullHit = a_driven->m_fDamageIntensity > 0.0f && a_driven->m_pDamageEntity &&
                                 a_driven->m_pDamageEntity->m_nType == ENTITY_TYPE_BUILDING;
            if (keep < 1.0f && hullHit && state.heavyFor == a_driven) {
                const float pitch = turn.Dot(right), roll = turn.Dot(forward);
                const float up = Tracks::SettleUp(state.heavyUp, move.z, keep);
                const float newPitch = Tracks::Settle(state.heavyPitch, pitch, keep), newRoll = Tracks::Settle(state.heavyRoll, roll, keep);
                if (up != move.z || newPitch != pitch || newRoll != roll) {
                    state.heavySteps++;
                    state.heavyModel = a_driven->m_nModelIndex;
                    state.heavyKeep = keep;
                    state.heavyTaken += (move.z - up) * 50.0f;
                    move.z = up;
                    turn += right * (newPitch - pitch) + forward * (newRoll - roll);
                }
            }
            state.heavyFor = a_driven;
            state.heavyUp = move.z;
            state.heavyPitch = turn.Dot(right);
            state.heavyRoll = turn.Dot(forward);
        }

        // BSXSGGC (CHEAT_CARS_FLOAT_AWAY_WHEN_HIT, v20 table): a vehicle the player's vehicle hits loses its gravity and
        // floats up. San Andreas does it in CPhysical::ApplyCollision for every vehicle but a mission vehicle, and every
        // vehicle here is one (Create), so it never happens to them: done here instead, for the vehicles in the slots
        // the player's vehicle touched this step (its collision records, cleared at the start of each). A parked
        // vehicle hit gently gets a little lift too, so it floats rather than hangs.
        void FloatAway(CVehicle* a_driven)
        {
            if (!CjCheats::Active(Cheats::SaCheat::CarsFloatAway) || CTimer::m_UserPause || CTimer::m_CodePause) {
                return;
            }
            const int count = (std::min)(static_cast<int>(a_driven->m_nNumEntitiesCollided), static_cast<int>(std::size(a_driven->m_apCollidedEntities)));
            for (int c = 0; c < count; c++) {
                CEntity* hit = a_driven->m_apCollidedEntities[c];
                for (int i = 0; hit && hit != a_driven && i < static_cast<int>(Protocol::kVehicleMax); i++) {
                    auto* vehicle = Live(i);
                    if (vehicle != hit || !vehicle->bApplyGravity) {
                        continue;
                    }
                    vehicle->bApplyGravity = false;
                    vehicle->SetIsStatic(false);
                    if (vehicle->m_vecMoveSpeed.z < kFloatRise) {
                        vehicle->m_vecMoveSpeed.z = kFloatRise;
                    }
                    Log(std::format("vehicle: the {} in slot {} was hit by CJ's and floats away (BSXSGGC)", state.slots[i].name, i));
                }
            }
        }
    }


    CVehicle* Driven(CPlayerPed* a_ped)
    {
        return a_ped && a_ped->bInVehicle ? a_ped->m_pVehicle : nullptr;
    }

    namespace
    {
        bool HasTask(CPlayerPed* a_ped, int a_type)
        {
            return a_ped->m_pIntelligence && a_ped->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(a_type);
        }

        // San Andreas's leave-car task (its get-out animation), and the bust's drag out of the driver's door.
        bool Leaving(CPlayerPed* a_ped) { return HasTask(a_ped, TASK_COMPLEX_LEAVE_CAR); }
        bool DraggedOut(CPlayerPed* a_ped) { return HasTask(a_ped, TASK_COMPLEX_CAR_SLOW_BE_DRAGGED_OUT); }
    }

    namespace
    {
        // AIR + a plane's name: the plane high above CJ, already flying, CJ its pilot. Nothing is in the way up there, and
        // the ground below is in reach of the ground's rays and the fall rescue.
        CVehicle* SpawnFlying(CPlayerPed* a_ped, CVehicleModelInfo* a_info, int a_model, const std::string& a_name)
        {
            const int index = FreeSlot();
            CVehicle* vehicle = index >= 0 ? Create(a_info, a_model) : nullptr;
            if (!vehicle) {
                Log(std::format("vehicle: no slot or no way to make the {}, nothing spawned flying", a_name));
                return nullptr;
            }
            const CVector feet = a_ped->GetPosition() - CVector(0.0f, 0.0f, a_ped->GetDistanceFromCentreOfMassToBaseOfModel());
            const auto&   look = TheCamera.m_aCams[TheCamera.m_nActiveCam].m_vecFront;
            vehicle->SetPosn(feet + CVector(0.0f, 0.0f, AirSpawn::kHeight));
            vehicle->SetHeading(AirSpawn::HeadingOf(look.x, look.y, a_ped->GetHeading()));
            vehicle->m_nStatus = STATUS_ABANDONED;
            vehicle->m_eDoorLock = DOORLOCK_UNLOCKED;
            CWorld::Add(vehicle);
            auto* plane = static_cast<CPlane*>(vehicle);
            plane->SetGearUp();
            *reinterpret_cast<float*>(reinterpret_cast<std::uint8_t*>(vehicle) + 0x9C4) = CPlane::PLANE_MAX_PROP_SPEED;  // m_fPropSpeed (SpinOf)
            const float speed = AirSpawn::LaunchSpeed(vehicle->m_pFlyingHandlingData ? vehicle->m_pFlyingHandlingData->m_fFormLift : 0.0f);
            vehicle->m_vecMoveSpeed = vehicle->GetForward() * (speed / AirSpawn::kStepsPerSecond);
            vehicle->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
            Slot& slot = state.slots[index];
            slot = Slot{};
            slot.ref = CPools::GetVehicleRef(vehicle);
            slot.spawned = ++state.spawns;
            slot.name = a_name;
            WarpIn(a_ped, vehicle);
            vehicle->m_fGasPedal = 1.0f;  // full throttle until the player's keys take over, on San Andreas's next step
            const CVector& at = vehicle->GetPosition();
            Log(std::format("vehicle: {} spawned flying in slot {} at ({:.1f},{:.1f},{:.1f}), {:.0f} m above CJ, heading {:.2f}, {:.1f} m/s (form lift {:.4f}), "
                            "gear up, CJ {}",
                a_name, index, at.x, at.y, at.z, AirSpawn::kHeight, vehicle->GetHeading(), speed,
                vehicle->m_pFlyingHandlingData ? vehicle->m_pFlyingHandlingData->m_fFormLift : 0.0f, Driven(a_ped) ? "at the controls" : "could not be seated"));
            return vehicle;
        }
    }

    CVehicle* Spawn(CPlayerPed* a_ped, int a_model, bool a_airborne)
    {
        auto* info = InfoOf(a_model);
        if (!info) {
            Log(std::format("vehicle: {} is not a vehicle model, nothing spawned", a_model));
            return nullptr;
        }
        const auto name = NameOf(info, a_model);
        const auto kind = KindOf(info, a_model);
        const auto traits = VehicleKinds::TraitsOf(kind);
        if (const auto listed = VehicleKinds::KindOf(static_cast<std::uint16_t>(a_model)); listed != kind) {
            Log(std::format("vehicle: the {} is a {} to San Andreas but a {} in AhShitRim's table", name, VehicleKinds::NameOf(kind), VehicleKinds::NameOf(listed)));
        }
        if (!traits.spawnable) {
            Log(std::format("vehicle: the {} is a {}, nothing spawned: {}", name, VehicleKinds::NameOf(kind), traits.refusal));
            return nullptr;
        }
        if (Driven(a_ped)) {
            Log(std::format("vehicle: CJ is in a vehicle, no {} spawned", name));
            return nullptr;
        }
        if (a_airborne && (!AirSpawn::Flies(static_cast<std::uint16_t>(a_model)) || info->m_nVehicleType != VEHICLE_PLANE)) {
            Log(std::format("vehicle: the {} doesn't come flying, spawned on the ground", name));
            a_airborne = false;
        }
        CStreaming::RequestModel(a_model, 0x2 | 0x8);  // game required, keep in memory
        CStreaming::LoadAllRequestedModels(false);
        if (CStreaming::ms_aInfoForModel[a_model].m_nLoadState != 1 || !info->m_pColModel) {  // LOADSTATE_LOADED
            Log(std::format("vehicle: the {} did not load, nothing spawned", name));
            return nullptr;
        }
        if (a_airborne) {
            return SpawnFlying(a_ped, info, a_model, name);
        }
        const auto     size = FootprintOf(info);
        Vehicle::Spot  spot;
        float          groundZ = 0.0f;
        int            tried = 0;
        if (!FindSpot(a_ped, size, traits.maxUneven, spot, groundZ, tried)) {
            Log(std::format("vehicle: no flat, clear spot for the {} in front of CJ ({} tried), nothing spawned", name, tried));
            return nullptr;
        }
        const int index = FreeSlot();
        if (index < 0) {
            Log(std::format("vehicle: no slot for the {}, nothing spawned", name));
            return nullptr;
        }
        CVehicle* vehicle = Create(info, a_model);
        if (!vehicle) {
            Log(std::format("vehicle: no way to make the {} (type {}), nothing spawned", name, static_cast<int>(info->m_nVehicleType)));
            return nullptr;
        }
        Park(vehicle, info, spot, groundZ);
        Slot& slot = state.slots[index];
        slot = Slot{};
        slot.ref = CPools::GetVehicleRef(vehicle);
        slot.spawned = ++state.spawns;
        slot.name = name;
        const CVector& at = vehicle->GetPosition();
        Log(std::format("vehicle: {} ({}) spawned in slot {} at ({:.1f},{:.1f},{:.1f}), spot {} of {} tried, colours {}/{}", name, VehicleKinds::NameOf(kind),
            index, at.x, at.y, at.z, tried, Vehicle::kRings * std::size(Vehicle::kTurns), vehicle->m_nPrimaryColor, vehicle->m_nSecondaryColor));
        return vehicle;
    }

    bool Restore(CPlayerPed* a_ped, const CVector& a_cj, const Restoration& a_car)
    {
        auto* info = InfoOf(a_car.model);
        if (!info) {
            Log(std::format("vehicle: {} from the save is not a vehicle model, nothing restored", a_car.model));
            return true;
        }
        const auto name = NameOf(info, a_car.model);
        if (Driven(a_ped)) {
            return true;
        }
        CStreaming::RequestModel(a_car.model, 0x2 | 0x8);  // game required, keep in memory
        CStreaming::LoadAllRequestedModels(false);
        if (CStreaming::ms_aInfoForModel[a_car.model].m_nLoadState != 1 || !info->m_pColModel) {  // LOADSTATE_LOADED
            Log(std::format("vehicle: the {} from the save did not load, nothing restored", name));
            return true;
        }
        const int index = FreeSlot();
        CVehicle* vehicle = index >= 0 ? Create(info, a_car.model) : nullptr;
        if (!vehicle) {
            Log(std::format("vehicle: no slot or no way to make the {} from the save, nothing restored", name));
            return true;
        }
        const CVector feet = a_cj - CVector(0.0f, 0.0f, a_ped->GetDistanceFromCentreOfMassToBaseOfModel());
        const CVector at = feet + CVector(a_car.offset[0], a_car.offset[1], a_car.offset[2]);
        float         groundZ = at.z;
        if (!GroundAt({ at.x, at.y, at.z }, feet.z, groundZ)) {
            groundZ = at.z;  // the middle of it isn't on the ground: where it was, then put on its wheels
        }
        vehicle->SetPosn(CVector(at.x, at.y, groundZ - info->m_pColModel->m_boundBox.m_vecMin.z + kDropHeight));
        vehicle->SetHeading(a_car.heading);
        vehicle->m_nPrimaryColor = a_car.colours[0];
        vehicle->m_nSecondaryColor = a_car.colours[1];
        vehicle->m_nTertiaryColor = a_car.colours[2];
        vehicle->m_nQuaternaryColor = a_car.colours[3];
        vehicle->m_nStatus = STATUS_ABANDONED;
        vehicle->m_eDoorLock = DOORLOCK_UNLOCKED;
        CWorld::Add(vehicle);
        if (vehicle->m_nVehicleClass == VEHICLE_BIKE) {
            static_cast<CBike*>(vehicle)->PlaceOnRoadProperly();
        } else {
            static_cast<CAutomobile*>(vehicle)->PlaceOnRoadProperly();
        }
        Slot& slot = state.slots[index];
        slot = Slot{};
        slot.ref = CPools::GetVehicleRef(vehicle);
        slot.spawned = ++state.spawns;
        slot.name = name;
        WarpIn(a_ped, vehicle);
        const CVector& now = vehicle->GetPosition();
        Log(std::format("vehicle: the {} from the save restored in slot {} at ({:.1f},{:.1f},{:.1f}), colours {}/{}/{}/{}, CJ {}", name, index, now.x, now.y, now.z,
            a_car.colours[0], a_car.colours[1], a_car.colours[2], a_car.colours[3], Driven(a_ped) ? "at the wheel" : "could not be seated"));
        return true;
    }

    void Respray(CPlayerPed* a_ped)
    {
        CVehicle* vehicle = Driven(a_ped);
        if (!vehicle || Wrecked(vehicle)) {
            Log(vehicle ? "vehicle: PAINT, but CJ's vehicle is a wreck" : "vehicle: PAINT, but CJ is on foot");
            return;
        }
        auto* info = InfoOf(vehicle->m_nModelIndex);
        unsigned char colours[4] = { vehicle->m_nPrimaryColor, vehicle->m_nSecondaryColor, vehicle->m_nTertiaryColor, vehicle->m_nQuaternaryColor };
        if (info) {
            info->ChooseVehicleColour(colours[0], colours[1], colours[2], colours[3], 1);  // the model's next colour set
        }
        if (colours[0] == vehicle->m_nPrimaryColor && colours[1] == vehicle->m_nSecondaryColor) {
            colours[0] = static_cast<unsigned char>((colours[0] + 1 + std::rand() % 125) % 126);  // one set only: any colour of carcols' 126
            colours[1] = static_cast<unsigned char>(std::rand() % 126);
        }
        vehicle->m_nPrimaryColor = colours[0];
        vehicle->m_nSecondaryColor = colours[1];
        vehicle->m_nTertiaryColor = colours[2];
        vehicle->m_nQuaternaryColor = colours[3];
        vehicle->Fix();
        vehicle->m_fHealth = 1000.0f;
        vehicle->ExtinguishCarFire();
        for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
            if (Live(i) == vehicle) {
                state.slots[i].model = 0;  // built again in its new colours
                state.slots[i].failed = false;
                Log(std::format("vehicle: the {} in slot {} resprayed {}/{}/{}/{} and mended", state.slots[i].name, i, colours[0], colours[1], colours[2], colours[3]));
            }
        }
    }

    void Rebuild(CVehicle* a_vehicle)
    {
        for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
            if (Live(i) == a_vehicle) {
                state.slots[i].model = 0;  // built again as it is now
                state.slots[i].failed = false;
            }
        }
    }

    void SetHydraulics(CPlayerPed* a_ped, bool a_on)
    {
        constexpr int kHydraulicsUpgrade = 1087;
        CVehicle*     vehicle = Driven(a_ped);
        if (!vehicle || vehicle->m_nVehicleClass != VEHICLE_AUTOMOBILE || vehicle->m_nVehicleSubClass == VEHICLE_HELI ||
            vehicle->m_nVehicleSubClass == VEHICLE_PLANE || Wrecked(vehicle)) {
            Log("vehicle: LOWRIDER, but CJ isn't in a car");
            return;
        }
        if (!a_on) {
            if (vehicle->m_nHandlingFlags.bHydraulicInst) {
                vehicle->RemoveVehicleUpgrade(kHydraulicsUpgrade);
            }
            Log(std::format("vehicle: hydraulics off model {}{}", vehicle->m_nModelIndex, vehicle->m_nHandlingFlags.bHydraulicInst ? " (they stayed)" : ""));
            return;
        }
        if (vehicle->m_nHandlingFlags.bHydraulicNone) {
            Log(std::format("vehicle: LOWRIDER, but model {} can't take hydraulics (its handling says so)", vehicle->m_nModelIndex));
            return;
        }
        if (!vehicle->m_nHandlingFlags.bHydraulicInst) {
            CStreaming::RequestModel(kHydraulicsUpgrade, 0x2 | 0x8);  // game required, keep in memory
            CStreaming::LoadAllRequestedModels(false);
            if (CStreaming::ms_aInfoForModel[kHydraulicsUpgrade].m_nLoadState == 1) {  // LOADSTATE_LOADED
                vehicle->AddVehicleUpgrade(kHydraulicsUpgrade);
            }
        }
        Log(vehicle->m_nHandlingFlags.bHydraulicInst ? std::format("vehicle: hydraulics on model {}", vehicle->m_nModelIndex) :
                                                       "vehicle: LOWRIDER: the hydraulics didn't take");
    }

    void GetOut(CPlayerPed* a_ped)
    {
        if (Driven(a_ped) || a_ped->m_pVehicle) {
            // What WARP_CHAR_FROM_CAR_TO_COORD does (also while he gets in or out); the caller puts CJ
            // where he goes.
            a_ped->m_pIntelligence->FlushImmediately(true);
            a_ped->m_pIntelligence->m_TaskMgr.SetTask(new CTaskSimplePlayerOnFoot(), 4, false);  // TASK_PRIMARY_DEFAULT, as at his creation
            Log(Driven(a_ped) ? "vehicle: could not get CJ out of his vehicle" : "vehicle: CJ taken out of his vehicle");
        }
    }

    void Recover(CPlayerPed* a_ped, const CVector& a_at)
    {
        GetOut(a_ped);
        for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
            auto* vehicle = Live(i);
            if (!vehicle) {
                continue;
            }
            const auto& at = vehicle->GetPosition();
            if (PositionGuard::Sound({ at.x, at.y, at.z })) {
                continue;
            }
            if (vehicle == Driven(a_ped)) {
                vehicle->Teleport(a_at, true);  // also resets its rotation and suspension
                vehicle->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
                vehicle->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
                vehicle->m_vecFrictionMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
                vehicle->m_vecFrictionTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
                vehicle->m_vecForce = CVector(0.0f, 0.0f, 0.0f);
                vehicle->m_vecTorque = CVector(0.0f, 0.0f, 0.0f);
                Log(std::format("vehicle: CJ's {} was at a broken position, put back with him", state.slots[i].name));
            } else {
                Remove(i);
            }
        }
    }

    void Clear(CPlayerPed* a_ped)
    {
        GetOut(a_ped);
        state.parked.Handover();  // the untouched parked ones go with the rest, and wait for CJ again
        int removed = 0;
        for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
            if (Live(i) && Live(i) != Driven(a_ped)) {
                Remove(i);
                removed++;
            }
        }
        if (removed) {
            Log(std::format("vehicle: {} vehicles removed for the new handover or re-anchor", removed));
        }
    }

    void Shift(const CVector& a_shift)
    {
        for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
            if (auto* vehicle = Live(i)) {
                const CVector speed = vehicle->m_vecMoveSpeed;
                CWorld::Remove(vehicle);
                vehicle->SetPosn(vehicle->GetPosition() - a_shift);
                CWorld::Add(vehicle);
                vehicle->m_vecMoveSpeed = speed;
                // Where the wheels touched in the last collision pass, in world space: the next
                // physics step takes the tyres' speed at those points, and left a kilometre behind
                // they stopped a car at 49 m/s dead and rolled it.
                if (vehicle->m_nVehicleClass == VEHICLE_BIKE) {
                    for (auto& point : static_cast<CBike*>(vehicle)->m_anWheelColPoint) {
                        point.m_vecPoint -= a_shift;
                    }
                } else {
                    for (auto& point : static_cast<CAutomobile*>(vehicle)->m_wheelColPoint) {
                        point.m_vecPoint -= a_shift;
                    }
                }
                vehicle->m_vecLastCollisionPosn -= a_shift;
            }
        }
    }

    void SetSky(std::uint8_t a_sky, std::uint16_t a_minuteOfDay)
    {
        if (a_sky != state.sky) {
            Log(std::format("vehicle: Skyrim's sky for the lights: {}{}{}", (a_sky & Protocol::kSkyClock) ? "its clock" : "San Andreas's own clock",
                (a_sky & Protocol::kSkyWet) ? ", wet" : "", (a_sky & Protocol::kSkyDark) ? ", an interior (lights on)" : ""));
        }
        state.sky = a_sky;
        state.minuteOfDay = a_minuteOfDay;
        // San Andreas's weather stays dry while Skyrim sends its sky. Its rainy weathers always thunder (CWeather::Update
        // plays AE_THUNDER through the weather audio entity, which Audio leaves on) whatever Skyrim's sky is, and Skyrim's
        // own weather already plays its rain and its storms' thunder. (Its rain loops are off: Audio hooks the entity's Service.)
        if ((a_sky & Protocol::kSkyClock) != 0) {
            if (CWeather::ForcedWeatherType != kDryWeather || CWeather::NewWeatherType != kDryWeather || CWeather::OldWeatherType != kDryWeather) {
                CWeather::ForceWeatherNow(kDryWeather);
                CWeather::WhenToPlayLightningSound = 0;
                CWeather::LightningBurst = false;
                CWeather::LightningFlash = false;
                if (!state.weatherForced) {
                    Log("vehicle: San Andreas's weather kept dry (no thunder of its own), Skyrim's sky plays its rain and storms");
                }
                state.weatherForced = true;
            }
        } else if (state.weatherForced) {
            state.weatherForced = false;
            CWeather::ReleaseWeather();
        }
    }

    void Update(CPlayerPed* a_ped, const CVector& a_spawn, float a_lift, unsigned a_handover, unsigned a_frame)
    {
        CVehicle*     driven = Driven(a_ped);
        const CVector spawnFeet = a_spawn - CVector(0.0f, 0.0f, a_ped->GetDistanceFromCentreOfMassToBaseOfModel() + a_lift);
        // The lights (v36) go by Skyrim's time of day and sky: San Andreas's clock follows Skyrim's, and its fog and wet
        // roads are Skyrim's while the vehicles are posed (PreRender switches the lights, the ZR-350's pop-ups too) and
        // published, its own put back after for the handling. An interior is San Andreas's tunnel: lights forced on.
        const bool  sky = (state.sky & Protocol::kSkyClock) != 0;
        const float foggyness = CWeather::Foggyness, wetRoads = CWeather::WetRoads;
        if (sky) {
            const auto clock = VehicleLights::ClockOf(state.minuteOfDay);
            CClock::ms_nGameClockHours = clock.hours;
            CClock::ms_nGameClockMinutes = clock.minutes;
            CWeather::Foggyness = 0.0f;
            CWeather::WetRoads = VehicleLights::WetRoadsOf(state.sky);
        }
        for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
            auto* vehicle = Live(i);
            if (!vehicle) {
                continue;
            }
            // Skyrim's ground carries no lighting (its triangles' m_nLight is 0), which GetVehicleLightsStatus reads as a dark
            // tunnel under the wheels: lit as day while the lights are worked out, the interior flag standing in for the tunnel.
            const float brightness = vehicle->m_fContactSurfaceBrightness;
            if (sky) {
                vehicle->m_nOverrideLights = (state.sky & Protocol::kSkyDark) != 0 ? kForceLightsOn : kNoLightOverride;
                vehicle->m_fContactSurfaceBrightness = 1.0f;
            }
            Pose(vehicle);
            Slot& slot = state.slots[i];
            if (Wrecked(vehicle) && !slot.scorched) {
                // Blown up: San Andreas draws the wreck scorched, and has taken off what flew away (a wheel).
                Log(std::format("vehicle: the {} in slot {} blew up, its model built again scorched", slot.name, i));
                slot.scorched = true;
                slot.model = 0;
                slot.failed = false;
            }
            if (!slot.model && !slot.failed) {
                Build(i, vehicle);  // after its first PreRender, so the wheels sit where they belong
            }
            if (slot.model) {
                Publish(i, vehicle, vehicle == driven, spawnFeet, a_handover, a_frame);
            }
            vehicle->m_fContactSurfaceBrightness = brightness;
        }
        CWeather::Foggyness = foggyness;
        CWeather::WetRoads = wetRoads;
        TurnAboutMiddle(driven, a_ped);
        if (!driven) {
            state.heavyFor = nullptr;
        }
        if (driven) {
            AirControl(driven, a_ped);
            TrackGrip(driven);
            Heavy(driven);
            FloatAway(driven);
            // Seated where the (leaning) vehicle is now, except while San Andreas takes him out: its get-out task lines
            // him up with the door along the animation (protocol/cpp/car_exit.h), and seating him again held him in the seat.
            if (CarExit::Reseat(Leaving(a_ped), DraggedOut(a_ped))) {
                a_ped->SetPedPositionInCar();
            }
            // A plane's landing gear (R3, v23), as it finishes going up or down.
            if (driven->m_nVehicleSubClass == VEHICLE_PLANE) {
                const float angle = static_cast<CPlane*>(driven)->m_fLandingGearStatus;
                const int   gear = angle >= 1.0f ? 1 : angle <= 0.0f ? 0 : state.planeGear;
                if (gear != state.planeGear) {
                    if (state.planeGear >= 0) {
                        Log(std::format("vehicle: landing gear {} (model {})", gear ? "up" : "down", driven->m_nModelIndex));
                    }
                    state.planeGear = gear;
                }
            } else {
                state.planeGear = -1;
            }
            // What the vehicle makes of the input and the ground, every 5 s while CJ drives.
            if (const std::uint64_t now = ::GetTickCount64(); now - state.drivenLogMs >= 5000) {
                state.drivenLogMs = now;
                const int wheels = driven->m_nVehicleClass == VEHICLE_BIKE ? static_cast<CBike*>(driven)->m_nNumContactWheels :
                                                                             static_cast<CAutomobile*>(driven)->m_nNumContactWheels;
                const CVector& speed = driven->m_vecMoveSpeed;
                Log(std::format("vehicle: driving at {:.1f} m/s, {} wheels on the ground, gas {:.2f}, brake {:.2f}{}, gear {}, engine {}, status {}",
                    std::hypot(speed.x, speed.y) * 50.0f, wheels, driven->m_fGasPedal, driven->m_fBreakPedal, driven->bIsHandbrakeOn ? ", handbrake" : "",
                    driven->m_nCurrentGear, driven->bEngineOn ? "on" : "off", static_cast<int>(driven->m_nStatus)));
                if (state.trackSteps) {
                    Log(std::format("vehicle: the Rhino's tracks gripped for its corners in the air {} times in 5 s, {:.1f} m/s of sliding taken off",
                        state.trackSteps, state.trackTaken));
                }
                state.trackSteps = 0;
                state.trackTaken = 0.0f;
                if (state.heavySteps) {
                    Log(std::format("vehicle: model {}'s hull hit the ground {} times in 5 s, kept {:.2f} of each push, {:.1f} m/s of speed up taken off",
                        state.heavyModel, state.heavySteps, state.heavyKeep, state.heavyTaken));
                }
                state.heavySteps = 0;
                state.heavyTaken = 0.0f;
            }
        }
    }

    // ---- Parked vehicles (v37) ----

    namespace
    {
        // Why a spot's vehicle isn't out yet, logged when it changes.
        void ParkedWhy(const Parked::Spot& a_spot, const std::string& a_why)
        {
            static std::map<std::uint16_t, std::string> last;
            if (last[a_spot.id] != a_why) {
                last[a_spot.id] = a_why;
                if (!a_why.empty()) {
                    Log(std::format("vehicle: parked spot {} ({}): {}", a_spot.id, a_spot.name, a_why));
                }
            }
        }

        // Puts a spot's vehicle out: in a free slot (a parked one never pushes another out), once its model is in and
        // the ground under the spot is, on the first place round it that will do (the spawn rule's checks).
        bool PutOut(const Parked::Spot& a_spot, const Pose::Vec3& a_anchor, const CVector& a_spawnFeet, const CVector& a_feet)
        {
            auto* info = InfoOf(a_spot.model);
            if (!info) {
                ParkedWhy(a_spot, std::format("{} is not a vehicle model", a_spot.model));
                return false;
            }
            int index = -1;
            for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax) && index < 0; i++) {
                index = Live(i) ? -1 : i;
            }
            if (index < 0) {
                ParkedWhy(a_spot, "every vehicle slot is taken");
                return false;
            }
            if (CStreaming::ms_aInfoForModel[a_spot.model].m_nLoadState != 1 || !info->m_pColModel) {  // LOADSTATE_LOADED
                CStreaming::RequestModel(a_spot.model, 0x2 | 0x8);  // game required, keep in memory: streamed in, no hitch
                return false;
            }
            const auto at = Parked::ToSanAndreas(a_spot.at, a_anchor, Vec(a_spawnFeet));
            CColPoint  point;
            CEntity*   entity = nullptr;
            if (!CWorld::ProcessVerticalLine(CVector(at.x, at.y, at.z + Parked::kGroundAbove), at.z - Parked::kGroundBelow, point, entity, true, false, false, true,
                    false, false, nullptr)) {
                ParkedWhy(a_spot, "no ground there yet");
                return false;
            }
            const CVector ground(at.x, at.y, point.m_vecPoint.z);
            const auto    name = NameOf(info, a_spot.model);
            const auto    traits = VehicleKinds::TraitsOf(KindOf(info, a_spot.model));
            const auto    size = FootprintOf(info);
            auto          places = Parked::Candidates(Vec(ground), Pose::SanAndreasHeading(a_spot.heading));
            std::erase_if(places, [&](const Vehicle::Spot& a_place) { return !Parked::ClearOfCj(a_place, size, Vec(a_feet)); });  // never on top of him
            Vehicle::Spot spot;
            float         groundZ = 0.0f;
            int           tried = 0;
            if (places.empty() || !FirstSpot(places, ground, ground + CVector(0.0f, 0.0f, 1.0f), size, (std::min)(traits.maxUneven, Parked::kMaxUneven), spot, groundZ, tried)) {
                ParkedWhy(a_spot, std::format("no flat, clear place for the {} ({} tried)", name, tried));
                return false;
            }
            CVehicle* vehicle = Create(info, a_spot.model);
            if (!vehicle) {
                ParkedWhy(a_spot, std::format("no way to make the {}", name));
                return false;
            }
            Park(vehicle, info, spot, groundZ);
            Slot& slot = state.slots[index];
            slot = Slot{};
            slot.ref = CPools::GetVehicleRef(vehicle);
            slot.spawned = ++state.spawns;
            slot.name = name;
            slot.parked = a_spot.id;
            slot.dropFar = true;
            slot.from = a_spot.id;
            ParkedWhy(a_spot, "");
            const CVector& now = vehicle->GetPosition();
            Log(std::format("vehicle: {} parked at spot {} ({}) in slot {} at ({:.1f},{:.1f},{:.1f}), place {} of {}", name, a_spot.id, a_spot.name, index, now.x,
                now.y, now.z, tried, places.size()));
            return true;
        }
    }

    void UpdateParked(CPlayerPed* a_ped, const CVector& a_spawn, float a_lift, const float (&a_anchor)[3], std::uint8_t a_world, bool a_active)
    {
        if (!a_active || CTimer::m_UserPause || CTimer::m_CodePause) {
            return;
        }
        const double     now = CTimer::m_snTimeInMilliseconds / 1000.0;  // game time: a pause doesn't count
        const float      base = a_ped->GetDistanceFromCentreOfMassToBaseOfModel();
        const CVector    spawnFeet = a_spawn - CVector(0.0f, 0.0f, base + a_lift);
        const CVector    feet = a_ped->GetPosition() - CVector(0.0f, 0.0f, base);
        const Pose::Vec3 anchor{ a_anchor[0], a_anchor[1], a_anchor[2] };
        const auto       cj = Parked::ToSkyrim(Vec(feet), anchor, Vec(spawnFeet));

        // The ones out: CJ getting in takes one, a wreck stays a wreck, and one nobody uses goes once he is far.
        for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax); i++) {
            Slot& slot = state.slots[i];
            auto* vehicle = slot.dropFar ? Live(i) : nullptr;
            if (!vehicle) {
                continue;
            }
            if (vehicle == Driven(a_ped) || vehicle == a_ped->m_pVehicle) {  // in it, or getting in
                if (slot.parked >= 0) {
                    state.parked.Taken(static_cast<std::uint16_t>(slot.parked), now);
                    Log(std::format("vehicle: CJ took the {} parked at spot {}; back {:.0f} s on, once he has been {:.0f} m away", slot.name, slot.parked,
                        Parked::kBackSeconds, Parked::kFarRadius));
                }
                slot.parked = -1;
                slot.dropFar = false;  // his now
                continue;
            }
            if (slot.parked >= 0 && Wrecked(vehicle)) {
                state.parked.Taken(static_cast<std::uint16_t>(slot.parked), now);
                Log(std::format("vehicle: the {} parked at spot {} was wrecked", slot.name, slot.parked));
                slot.parked = -1;  // the wreck stays until CJ is far
            }
            const CVector& at = vehicle->GetPosition();
            if (const float across = std::hypot(at.x - feet.x, at.y - feet.y); Parked::Drops(across, false)) {
                Log(std::format("vehicle: the {} {} dropped, CJ {:.0f} m off", slot.parked >= 0 ? "parked" : "wrecked", slot.name, across));
                if (slot.parked >= 0) {
                    state.parked.Dropped(static_cast<std::uint16_t>(slot.parked));
                }
                Remove(i);
            }
        }

        // A spot that is out but has no vehicle any more lost it some other way (another vehicle took its slot, a broken
        // position): taken. Then the spots near CJ, one tried a frame.
        bool tried = false;
        for (const auto& spot : Parked::kSpots) {
            if (state.parked.StatusOf(spot.id) == Parked::Status::Out) {
                bool there = false;
                for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax) && !there; i++) {
                    there = state.slots[i].parked == spot.id && Live(i);
                }
                if (!there) {
                    state.parked.Taken(spot.id, now);
                    Log(std::format("vehicle: the vehicle parked at spot {} ({}) is gone", spot.id, spot.name));
                }
                continue;
            }
            if (!state.parked.Tick(spot, now, Parked::DistanceTo(spot, a_world, cj)) || tried) {
                continue;
            }
            bool wreck = false;  // the last one's wreck still stands there
            for (int i = 0; i < static_cast<int>(Protocol::kVehicleMax) && !wreck; i++) {
                wreck = state.slots[i].dropFar && state.slots[i].from == spot.id && Live(i);
            }
            if (wreck) {
                state.parked.Tried(spot.id, now);
                continue;
            }
            tried = true;
            if (PutOut(spot, anchor, spawnFeet, feet)) {
                state.parked.Out(spot.id);
            } else {
                state.parked.Tried(spot.id, now);
            }
        }
    }
}
