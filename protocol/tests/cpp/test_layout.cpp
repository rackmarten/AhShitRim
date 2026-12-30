#include <cstring>
#include <ostream>  // before doctest, so it can print string_view
#include <string_view>

#include <doctest/doctest.h>

#include "../../ahshitrim_protocol.h"

using namespace AhShitRim::Protocol;

// The static_asserts in the header pin the layout at compile time (in the 64-bit tests and the
// 32-bit ASI build alike). These spell out the values a peer of any version relies on.

TEST_CASE("the magic reads ASRM in memory")
{
    char bytes[4];
    std::memcpy(bytes, &kMagic, sizeof(bytes));
    CHECK(std::string_view(bytes, 4) == "ASRM");
}

TEST_CASE("the frozen header layout")
{
    CHECK(sizeof(PeerInfo) == 32);
    CHECK(sizeof(LinkHeader) == 128);
    CHECK(offsetof(LinkHeader, magic) == 0);
    CHECK(offsetof(LinkHeader, creatorVersion) == 12);
    CHECK(offsetof(LinkHeader, peers) == 16);
    CHECK(offsetof(LinkHeader, peers) + static_cast<std::size_t>(Side::SanAndreas) * sizeof(PeerInfo) == 48);
}

TEST_CASE("protocol v36: vehicle lights")
{
    CHECK(offsetof(InputState, sky) == 115);  // the reserved byte before
    CHECK(offsetof(InputState, minuteOfDay) == 124);
    CHECK(sizeof(InputState) == 136);  // v40
    CHECK(sizeof(InputSlot) == 144);  // the pad shrank: the slots after it stay where they were
    CHECK(kSkyClock == 0x1);
    CHECK(kSkyWet == 0x2);
    CHECK(kSkyDark == 0x4);
    CHECK(sizeof(BodyLights) == 16);
    CHECK(offsetof(BodyState, lights) == 2088);
    CHECK(sizeof(BodyState) == 2104);
    CHECK(sizeof(BodySlot) == 2112);  // in the slot's padding
    CHECK(kLightFrontRight == 0x1);
    CHECK(kLightFrontLeft == 0x2);
    CHECK(kLightRearRight == 0x4);
    CHECK(kLightRearLeft == 0x8);
}

TEST_CASE("protocol v35: passengers, busts and vehicle proofs")
{
    CHECK(static_cast<std::uint8_t>(EffectKind::HitVehicle) == 6);
    CHECK(kPlayerGettingInOut == 0x40);
    CHECK(kBodyBulletProof == 0x80);
    CHECK(kBodyFireProof == 0x100);
    CHECK(kBodyExplosionProof == 0x200);
    CHECK(kBodyMeleeProof == 0x400);
}

TEST_CASE("protocol v34: the land in a collision chunk")
{
    CHECK(kCollisionChunkCells == 32);
    CHECK(offsetof(CollisionChunkHeader, landVertexCount) == 36);
    CHECK(sizeof(CollisionChunkHeader) == 40);
}

TEST_CASE("protocol v33: fist fights and lock-on")
{
    CHECK(kProxyTarget == 0x4);
    CHECK((kProxyTarget & (kProxyHeavy | kProxyPerson)) == 0);
    CHECK(kProxyStealthKill == 0x8);
    CHECK((kProxyStealthKill & (kProxyHeavy | kProxyPerson | kProxyTarget)) == 0);
}

TEST_CASE("protocol v32: the burnout")
{
    CHECK(kButtonAccelerate == 0x400000);
    CHECK(kButtonBrake == 0x800000);
}

TEST_CASE("protocol v31: Skyrim's hits on CJ's vehicle")
{
    CHECK(static_cast<std::uint8_t>(EffectKind::HitVehicle) == 6);
    CHECK(offsetof(BodyState, vehicleFrame) == 2036);
    CHECK(offsetof(BodyState, boxMin) == 2064);
    CHECK(offsetof(BodyState, boxMax) == 2076);
    CHECK(sizeof(BodySlot) == 2112);  // 64 bytes larger: every slot after the body slot and both rings move
}

TEST_CASE("protocol v30: HUD sounds")
{
    CHECK(static_cast<std::uint16_t>(MessageType::FrontendSound) == 11);
}

TEST_CASE("protocol v44: the CLEO switch")
{
    CHECK(kProtocolVersion == 45);
    CHECK(kInputCleoScripts == 0x200);
    CHECK((kInputCleoScripts & (kInputOwnsPlayer | kInputPaused | kInputFace | kInputScripted | kInputSeated | kInputWasted | kInputWastedCamera | kInputBusted | kInputHostileNear)) == 0);
    CHECK(sizeof(InputSlot) == 144);
}

TEST_CASE("protocol v29: CJ talking on his own")
{
    CHECK(offsetof(InputState, stealthKillCount) == 116);
    CHECK(offsetof(InputState, cashCount) == 118);
    CHECK(offsetof(InputState, shopBuyCount) == 120);
    CHECK(offsetof(InputState, shopLeaveCount) == 122);
    CHECK(sizeof(InputSlot) == 144);  // the pad shrank: the slots after it stay where they were
    CHECK(kInputHostileNear == 0x100);
    CHECK((kInputHostileNear & (kInputOwnsPlayer | kInputPaused | kInputFace | kInputScripted | kInputSeated | kInputWasted | kInputWastedCamera | kInputBusted)) == 0);
}

TEST_CASE("protocol v28: running people over and passengers")
{
    CHECK(kProxyMax == 16);
    CHECK(kSeatMax == 3);
    CHECK(static_cast<std::uint16_t>(MessageType::Impact) == 10);
    CHECK(kProxyHeavy == 0x1);
    CHECK(kProxyPerson == 0x2);
    CHECK(kImpactHeavy == 0x1);
    CHECK(kImpactBike == 0x2);
    CHECK(sizeof(ActorProxy) == 64);
    CHECK(offsetof(ActorProxy, flags) == 4);
    CHECK(offsetof(ActorProxy, a) == 8);
    CHECK(offsetof(ActorProxy, b) == 20);
    CHECK(offsetof(ActorProxy, radius) == 32);
    CHECK(offsetof(ActorProxy, mass) == 36);
    CHECK(offsetof(ActorProxy, velocity) == 40);
    CHECK(sizeof(ProxyState) == 1040);
    CHECK(offsetof(ProxyState, proxies) == 16);
    CHECK(sizeof(ProxySlot) == 1088);
    CHECK(sizeof(ImpactEvent) == 48);
    CHECK(offsetof(ImpactEvent, speed) == 8);
    CHECK(offsetof(ImpactEvent, flags) == 12);
    CHECK(offsetof(ImpactEvent, vehicleModel) == 14);
    CHECK(offsetof(ImpactEvent, at) == 16);
    CHECK(offsetof(ImpactEvent, push) == 28);
    CHECK(offsetof(ImpactEvent, damage) == 40);
}

TEST_CASE("protocol v27: pickups")
{
    CHECK(static_cast<std::uint16_t>(MessageType::PickupCommand) == 8);  // the payloads are checked with the v19 constants
    CHECK(static_cast<std::uint16_t>(MessageType::PickupEvent) == 9);
}

TEST_CASE("protocol v26: particles")
{
    CHECK(sizeof(BodyFx) == 56);
    CHECK(offsetof(BodyFx, at) == 0);
    CHECK(offsetof(BodyFx, along) == 24);
    CHECK(offsetof(BodyFx, ground) == 48);
    CHECK(offsetof(BodyFx, gas) == 52);
    CHECK(offsetof(BodyFx, level) == 53);
    CHECK(offsetof(BodyFx, dust) == 54);
    CHECK(offsetof(BodyFx, flags) == 55);
    CHECK(offsetof(BodyState, fx) == 1892);
    CHECK(kFxLowGear == 0x1);
    CHECK(kShotVehicleGun == 0x4);
    CHECK((kShotVehicleGun & (kShotSpread | kShotFirstPerson)) == 0);
    CHECK(kProjectileCannon == 0x2);
    CHECK((kProjectileCannon & kProjectileBurst) == 0);
}

TEST_CASE("protocol v25: the shout's voice")
{
    CHECK(offsetof(InputState, lineKind) == 110);  // a shout goes as a lineKind (Thuum::kLineShout), no new field
}

TEST_CASE("protocol v24: sound cues")
{
    CHECK(kCueMissionPassed == 1);
    CHECK(kCueIntroLine == 2);
}

TEST_CASE("protocol v23: the vehicle keymap")
{
    CHECK(kButtonVehicleFire == 0x40000);
    CHECK(kButtonVehicleFireAlt == 0x80000);
    CHECK(kButtonLookBehind == 0x100000);
    CHECK(kButtonCameraView == 0x200000);
    CHECK(kButtonAccelerate == 0x400000);
    CHECK(kButtonBrake == 0x800000);
    const std::uint32_t before = 0x3FFFF;  // every button up to v22's kButtonHydraulics
    CHECK((before & kButtonHydraulics) != 0);
    CHECK(((kButtonVehicleFire | kButtonVehicleFireAlt | kButtonLookBehind | kButtonCameraView | kButtonAccelerate | kButtonBrake) & before) == 0);
}

TEST_CASE("protocol v22: busted")
{
    CHECK(kInputBusted == 0x80);
    CHECK(static_cast<std::uint8_t>(EffectKind::KnockCj) == 5);
    CHECK((kInputBusted & (kInputOwnsPlayer | kInputPaused | kInputFace | kInputScripted | kInputSeated | kInputWasted | kInputWastedCamera)) == 0);
}

TEST_CASE("protocol v20: cheats")
{
    CHECK(static_cast<std::uint16_t>(MessageType::Cheat) == 7);
    CHECK(sizeof(CheatCommand) == 8);
    CHECK(offsetof(CheatCommand, key) == 0);
    CHECK(offsetof(CheatCommand, cheat) == 4);
    CHECK(offsetof(CheatCommand, flags) == 5);
    CHECK(kCheatOn == 0x1);
}

TEST_CASE("protocol v30: HUD sounds")
{
    CHECK(static_cast<std::uint16_t>(MessageType::FrontendSound) == 11);
    CHECK(sizeof(FrontendSoundCommand) == 4);
    CHECK(offsetof(FrontendSoundCommand, event) == 0);
}

TEST_CASE("protocol v19 constants")
{
    CHECK(kWeaponSkillCount == 11);
    CHECK(static_cast<std::uint16_t>(MessageType::Shot) == 4);
    CHECK(static_cast<std::uint32_t>(WeaponCommandKind::Hit) == 4);
    CHECK(kShotBullet == 0);
    CHECK(kShotMelee == 1);
    CHECK(kShotSpread == 0x1);
    CHECK(kShotFirstPerson == 0x2);
    CHECK(sizeof(ShotEvent) == 64);
    CHECK(offsetof(ShotEvent, strike) == 8);
    CHECK(offsetof(ShotEvent, damage) == 12);
    CHECK(offsetof(ShotEvent, origin) == 16);
    CHECK(offsetof(ShotEvent, direction) == 28);
    CHECK(offsetof(ShotEvent, range) == 40);
    CHECK(offsetof(ShotEvent, target) == 44);
    CHECK(kShotFlame == 2);
    CHECK(kShotStealthGrab == 3);
    CHECK(kShotStealthStab == 4);
    CHECK(static_cast<std::uint16_t>(MessageType::Projectile) == 5);
    CHECK(kProjectileBurst == 0x1);
    CHECK(kProjectilePartMax == 2);
    CHECK(sizeof(ProjectileEvent) == 128);
    CHECK(offsetof(ProjectileEvent, flags) == 5);
    CHECK(offsetof(ProjectileEvent, model) == 8);
    CHECK(offsetof(ProjectileEvent, fuseMs) == 12);
    CHECK(offsetof(ProjectileEvent, origin) == 16);
    CHECK(offsetof(ProjectileEvent, velocity) == 28);
    CHECK(offsetof(ProjectileEvent, rotation) == 40);
    CHECK(offsetof(ProjectileEvent, parts) == 56);
    CHECK(offsetof(ProjectileEvent, id) == 112);
    CHECK(static_cast<std::uint16_t>(MessageType::Effect) == 6);
    CHECK(static_cast<std::uint8_t>(EffectKind::ProjectileGone) == 1);
    CHECK(static_cast<std::uint8_t>(EffectKind::BurnCj) == 4);
    CHECK(sizeof(EffectEvent) == 32);
    CHECK(offsetof(EffectEvent, projectile) == 8);
    CHECK(offsetof(EffectEvent, at) == 12);
    CHECK(offsetof(EffectEvent, seconds) == 24);
    CHECK(static_cast<std::uint16_t>(MessageType::PickupCommand) == 8);
    CHECK(static_cast<std::uint16_t>(MessageType::PickupEvent) == 9);
    CHECK(static_cast<std::uint8_t>(PickupKind::Health) == 1);
    CHECK(static_cast<std::uint8_t>(PickupKind::Jetpack) == 6);
    CHECK(static_cast<std::uint8_t>(PickupCommandKind::Collected) == 2);
    CHECK(static_cast<std::uint8_t>(PickupEventKind::Dropped) == 2);
    CHECK(sizeof(PickupCommand) == 16);
    CHECK(sizeof(PickupEvent) == 144);
    CHECK(kPickupPartMax == 4);
    CHECK(offsetof(PickupEvent, kind) == 4);
    CHECK(offsetof(PickupEvent, partCount) == 7);
    CHECK(offsetof(PickupEvent, model) == 8);
    CHECK(offsetof(PickupEvent, amount) == 12);
    CHECK(offsetof(PickupEvent, at) == 16);
    CHECK(offsetof(PickupEvent, parts) == 28);
    CHECK(kPlayerOnFire == 0x20);
    CHECK(kButtonFire == 0x200);
    CHECK(kButtonAim == 0x400);
    CHECK(kButtonLookLeft == 0x800);
    CHECK(kButtonLookRight == 0x1000);
    CHECK(kButtonTurretLeft == 0x2000);
    CHECK(kButtonTurretRight == 0x4000);
    CHECK(kButtonTurretUp == 0x8000);
    CHECK(kButtonTurretDown == 0x10000);
    CHECK(kBodyJetpack == 0x10);
    CHECK(kBodyParachute == 0x20);
    CHECK(kSkinModelWeapon == 2);
    CHECK(kWeaponHandMax == 2);
    CHECK(kWeaponSlotCount == 13);
    CHECK(static_cast<std::uint16_t>(MessageType::WeaponCommand) == 3);
    CHECK(static_cast<std::uint32_t>(WeaponCommandKind::SetLoadout) == 1);
    CHECK(static_cast<std::uint32_t>(WeaponCommandKind::GiveSet) == 2);
    CHECK(static_cast<std::uint32_t>(WeaponCommandKind::GiveWeapon) == 3);
    CHECK(kInputFace == 0x4);
    CHECK(kInputScripted == 0x8);
    CHECK(kInputSeated == 0x10);
    CHECK(kInputWasted == 0x20);
    CHECK(kInputWastedCamera == 0x40);
    CHECK(kButtonHandbrake == 0x100);
    CHECK(kPlayerRadioRetuning == 0x10);
    CHECK(kRadioNone == -1);
    CHECK(kPlayerCrouching == 0x4);
    CHECK(kPlayerInVehicle == 0x8);
    CHECK(kButtonEnterExit == 0x10);
    CHECK(kButtonHorn == 0x20);
    CHECK(kBodyDriven == 0x2);
    CHECK(kVehicleMax == 4);
    CHECK(kSkinModelVehicle == 1);
    CHECK(kOffsetCrewInput == 8407360);  // v39: the old mapping's end, where the crew's slots start
    CHECK(kCollisionChunkUnits == 2048);
    CHECK(static_cast<std::uint16_t>(MessageType::CollisionChunk) == 1);
    CHECK(static_cast<std::uint16_t>(MessageType::ModelChunk) == 2);
    CHECK(kBodyBoneMax == 64);
    CHECK(kModelChunkMax == 256u * 1024);
    CHECK(kPeerTimeoutMs == 2000);
    CHECK((std::wstring_view(kMappingName) == L"Local\\AhShitRim.Link"));  // doctest cannot print wide strings
    CHECK(static_cast<std::uint32_t>(Side::Skyrim) == 0);
    CHECK(static_cast<std::uint32_t>(Side::SanAndreas) == 1);
}

TEST_CASE("the v31 slot and ring layout")
{
    CHECK(kOffsetInputSlot == 128);
    CHECK(kOffsetPlayerSlot == 272);
    CHECK(sizeof(InputState) == 136);  // v40  // v36
    CHECK(offsetof(InputState, anchor) == 44);
    CHECK(offsetof(InputState, spawnModel) == 56);
    CHECK(offsetof(InputState, spawnCount) == 58);
    CHECK(offsetof(InputState, radioNext) == 60);
    CHECK(offsetof(InputState, radioPrev) == 62);
    CHECK(offsetof(InputState, sceneOffset) == 64);
    CHECK(offsetof(InputState, sceneHeading) == 76);
    CHECK(offsetof(InputState, shoutCount) == 80);
    CHECK(offsetof(InputState, carModel) == 82);
    CHECK(offsetof(InputState, insultCount) == 84);
    CHECK(offsetof(InputState, swearCount) == 90);
    CHECK(offsetof(InputState, carColours) == 86);
    CHECK(offsetof(InputState, carOffset) == 92);
    CHECK(offsetof(InputState, carHeading) == 104);
    CHECK(offsetof(InputState, lineCount) == 108);
    CHECK(offsetof(InputState, lineKind) == 110);
    CHECK(offsetof(InputState, cueCount) == 112);  // v22: in the slot's padding, the slot stays 144 bytes
    CHECK(offsetof(InputState, cue) == 114);
    CHECK(sizeof(InputSlot) == 144);
    CHECK(sizeof(PlayerState) == 280);  // v41: the vehicle's tuning after aimRadius, out of the slot's padding
    CHECK(offsetof(PlayerState, skills) == 224);
    CHECK(offsetof(PlayerState, aimRadius) == 246);
    CHECK(sizeof(WeaponEntry) == 8);
    CHECK(sizeof(WeaponCommand) == 136);
    CHECK(offsetof(WeaponCommand, skills) == 112);
    CHECK(offsetof(PlayerState, character) == 76);
    CHECK(offsetof(PlayerState, characterRefused) == 78);
    CHECK(offsetof(PlayerState, weaponType) == 80);
    CHECK(offsetof(PlayerState, weaponSlot) == 81);
    CHECK(offsetof(PlayerState, weaponFlags) == 82);
    CHECK(offsetof(PlayerState, shots) == 84);
    CHECK(offsetof(PlayerState, cameraMode) == 86);
    CHECK(offsetof(PlayerState, ammoStyle) == 87);
    CHECK(kAmmoTotal == 0);
    CHECK(kAmmoClip == 1);
    CHECK(kAmmoFlame == 2);
    CHECK(offsetof(PlayerState, muzzle) == 88);
    CHECK(offsetof(PlayerState, crosshair) == 112);
    CHECK(offsetof(PlayerState, loadout) == 120);
    CHECK(offsetof(PlayerState, radioStation) == 48);
    CHECK(offsetof(PlayerState, vehicleModel) == 50);
    CHECK(offsetof(PlayerState, vehicleColours) == 52);
    CHECK(offsetof(PlayerState, vehicleOffset) == 56);
    CHECK(offsetof(PlayerState, vehicleHeading) == 68);
    CHECK(offsetof(PlayerState, damage) == 72);
    CHECK(sizeof(PlayerSlot) == 304);
    CHECK(offsetof(InputSlot, value) == 8);
    CHECK(offsetof(PlayerSlot, value) == 8);
    CHECK(kOffsetAudioSlot == 576);
    CHECK(sizeof(AudioSlot) == 64);
    CHECK(offsetof(AudioSlot, value) == 8);
    CHECK(kOffsetAudioSlot + sizeof(AudioSlot) == kOffsetBodySlot);
    CHECK(kOffsetBodySlot == 640);
    CHECK(sizeof(BodySlot) == 2112);
    CHECK(offsetof(BodySlot, value) == 8);
    CHECK(sizeof(BodyState) == 2104);  // v31: the vehicle frame and box after the seats; v36: the lights
    CHECK(offsetof(BodyState, seatCount) == 1948);
    CHECK(offsetof(BodyState, seats) == 1952);
    CHECK(offsetof(BodyState, cameraUp) == 1856);
    CHECK(offsetof(BodyState, health) == 1868);
    CHECK(offsetof(BodyState, engine) == 1872);
    CHECK(offsetof(BodyState, hiddenParts) == 1884);
    CHECK(kOffsetVehicleSlots == 2752);
    CHECK(kOffsetVehicleSlots % 64 == 0);
    CHECK(kOffsetWeaponSlots == 2752 + 4 * 2112);
    CHECK(kOffsetWeaponSlots % 64 == 0);
    CHECK(kOffsetGearSlot == 11200 + 2 * 2112);
    CHECK(kOffsetGearSlot % 64 == 0);
    CHECK(kOffsetProxySlot == kOffsetGearSlot + 2112);
    CHECK(kOffsetProxySlot % 64 == 0);
    CHECK(kOffsetRingToSanAndreas == kOffsetProxySlot + 1088);
    CHECK(kRingToSanAndreasCapacity == 4u * 1024 * 1024);
    CHECK(kOffsetRingToSkyrim == 4212992);
    CHECK(kRingToSkyrimCapacity == 4u * 1024 * 1024);
    CHECK(sizeof(ModelChunkHeader) == 16);
    CHECK(sizeof(SkinVertex) == 52);
    CHECK(sizeof(CollisionChunkHeader) == 40);
}

TEST_CASE("protocol v37: the worldspace the player is in, for the parked vehicles")
{
    CHECK(offsetof(InputState, world) == 126);  // a byte reserved since v36, clear of sky (115)
    CHECK(offsetof(InputState, sky) == 115);
    CHECK(sizeof(InputState) == 136);  // v40
    CHECK(kWorldNone == 0);
    CHECK(kWorldTamriel == 1);
    CHECK(kWorldWhiterun == 2);
}

TEST_CASE("protocol v38: the knife stealth kill, and every layout change since v35 side by side")
{
    CHECK(kProtocolVersion >= 38);
    CHECK(kProxyStealthKill == 0x8);
    CHECK(offsetof(ShotEvent, target) == 44);
    CHECK(sizeof(ShotEvent) == 64);
    // v36's sky (115) and minuteOfDay (124), v37's world (126): no two share a byte
    CHECK(offsetof(InputState, sky) == 115);
    CHECK(offsetof(InputState, minuteOfDay) == 124);
    CHECK(offsetof(InputState, world) == 126);
    CHECK(sizeof(InputState) == 136);  // v40
}

TEST_CASE("protocol v40: the pad's analog driving in the input")
{
    CHECK(kProtocolVersion >= 40);
    CHECK(offsetof(InputState, world) == 126);
    CHECK(offsetof(InputState, throttle) == 128);
    CHECK(offsetof(InputState, brake) == 129);
    CHECK(offsetof(InputState, lean) == 130);
    CHECK(sizeof(InputState) == 136);
    CHECK(sizeof(InputSlot) == 144);  // still inside the slot: the slots after it stay where they were
}

TEST_CASE("protocol v39: the Grove Street crew's slots after the rings, and the shooter of a shot")
{
    CHECK(kProtocolVersion >= 39);  // v40 sits beside it, in the input
    CHECK(kCrewMax == 24);
    CHECK(kOffsetCrewInput == kOffsetRingToSkyrim + sizeof(RingHeader) + kRingToSkyrimCapacity);  // nothing before it moved
    CHECK(kOffsetCrewSlots == 8408576);
    CHECK(kOffsetCrewSlots + kCrewMax * sizeof(CrewSlot) == 8509952);  // v43's rider pose starts there
    CHECK(sizeof(CrewMember) == 48);
    CHECK(sizeof(CrewSlot) == 4224);
    CHECK(offsetof(ShotEvent, shooter) == 48);  // out of v38's reserved bytes, after target
    CHECK(offsetof(ShotEvent, target) == 44);
    CHECK(sizeof(ShotEvent) == 64);
    CHECK((kCrewPresent | kCrewAiming | kCrewFiring | kCrewDead | kCrewSeated | kCrewFollower) == 0x3F);
}

TEST_CASE("protocol v40 holds the crew's v39 layout and the pad's: neither moved the other's offsets")
{
    CHECK(kProtocolVersion >= 40);
    CHECK(sizeof(InputState) == 136);
    CHECK(offsetof(InputState, throttle) == 128);
    CHECK(sizeof(InputSlot) == 144);
    CHECK(kOffsetProxySlot + sizeof(ProxySlot) == kOffsetRingToSanAndreas);
    CHECK(kOffsetCrewInput == 8407360);
    CHECK(kOffsetCrewSlots == 8408576);
    CHECK(kOffsetRiderPose == 8509952);  // v43 added it after the crew, so this is where v40 ended
    CHECK(offsetof(ShotEvent, target) == 44);
    CHECK(offsetof(ShotEvent, shooter) == 48);
    CHECK(sizeof(ShotEvent) == 64);
}

TEST_CASE("protocol v41: the \\ menu's tuning requests and the vehicle's tuning in the pose, inside the old slots")
{
    CHECK(kProtocolVersion >= 41);
    CHECK(sizeof(InputState) == 136);  // the request is in the input's last five bytes
    CHECK(offsetof(InputState, tuneCount) == 131);
    CHECK(offsetof(InputState, tuneKind) == 132);
    CHECK(offsetof(InputState, tuneArg) == 133);
    CHECK(sizeof(InputSlot) == 144);
    CHECK(sizeof(PlayerState) == 280);
    CHECK(offsetof(PlayerState, vehicleUpgrades) == 248);
    CHECK(offsetof(PlayerState, paintJob) == 278);
    CHECK(offsetof(PlayerState, paintJobs) == 279);
    CHECK(sizeof(PlayerSlot) == 304);  // the player slot didn't grow: its padding gave 32 bytes
    CHECK(kOffsetAudioSlot == kOffsetPlayerSlot + sizeof(PlayerSlot));
    CHECK(kOffsetAudioSlot == 576);
    CHECK(kOffsetRiderPose == 8509952);  // where v41 ended
}

TEST_CASE("protocol v42: the \\ menu's wardrobe requests ride the tuning request's bytes, no layout change")
{
    CHECK(kProtocolVersion >= 42);
    CHECK(sizeof(InputState) == 136);
    CHECK(offsetof(InputState, tuneCount) == 131);
    CHECK(offsetof(InputState, tuneKind) == 132);
    CHECK(offsetof(InputState, tuneArg) == 133);
    CHECK(sizeof(InputSlot) == 144);
    CHECK(sizeof(PlayerState) == 280);
    CHECK(kOffsetRiderPose == 8509952);  // where v42 ended
    // the kinds follow the tuning's and never share a number with them
    CHECK(kWearItem == 5);
    CHECK(kWearOff == 6);
    CHECK(kWearItem > kTunePartOff);
}

TEST_CASE("protocol v43: the passengers' pose after the crew, nothing before it moved")
{
    CHECK(kProtocolVersion >= 43);
    CHECK(kOffsetCrewSlots == 8408576);
    CHECK(kOffsetRiderPose == kOffsetCrewSlots + kCrewMax * sizeof(CrewSlot));
    CHECK(kOffsetRiderPose == 8509952);
    CHECK(kMappingSize == 8510976);
    CHECK(kRiderJointMax == 24);
    CHECK(sizeof(RiderJoint) == 40);
    CHECK(offsetof(RiderJoint, joint) == 28);
    CHECK(offsetof(RiderPose, joints) == 32);
    CHECK(sizeof(RiderPose) == 992);
    CHECK(sizeof(RiderPoseSlot) == 1024);
    CHECK((kRiderPoseValid | kRiderPoseBike) == 0x3);
    CHECK(sizeof(InputState) == 136);  // v40's input untouched
}
