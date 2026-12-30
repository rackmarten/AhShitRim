// AhShitRim link protocol: the layout of the shared memory both halves map.
//
// Source of truth for the layout, shared by the SKSE plugin (64-bit) and the San Andreas ASI
// plugin (32-bit). Explained in docs/PROTOCOL.md.
//
// Rules:
// - Everything is packed (no implicit padding), little-endian, fixed size, and uses only
//   fixed-width types: no pointers, size_t or long, so x86 and x64 see the same bytes. The
//   static_asserts below run in both builds.
// - LinkHeader is frozen across versions, so a peer can always read the other side's version.
// - Any other change to a struct, offset or constant bumps kProtocolVersion.

#pragma once

#include <cstddef>
#include <cstdint>

namespace AhShitRim::Protocol
{
    inline constexpr std::uint32_t kMagic = 0x4D525341;  // "ASRM" in memory
    inline constexpr std::uint32_t kProtocolVersion = 45;

    // Shared memory section, per Windows session. Whichever game starts first creates it.
    inline constexpr const wchar_t* kMappingName = L"Local\\AhShitRim.Link";

    // A peer counts as gone when its heartbeat hasn't moved for this long.
    inline constexpr std::uint32_t kPeerTimeoutMs = 2000;

    // Collision chunks are squares of this many Skyrim units (about 29 m) on a grid anchored at
    // Skyrim's world (0, 0): chunk (x, y) starts at (x * size, y * size).
    inline constexpr std::uint32_t kCollisionChunkUnits = 2048;
    // A chunk's land is a heightfield of this many cells a side, so (cells + 1) squared samples, 64 units apart.
    inline constexpr std::uint32_t kCollisionChunkCells = 32;

    // CJ's skeleton has 32 bones; room for any San Andreas ped's. A vehicle's parts (chassis, wheels,
    // doors, ...) go in the same 64 (v6).
    inline constexpr std::uint32_t kBodyBoneMax = 64;

    // Vehicles San Andreas keeps at once (v6): spawning another removes the oldest one CJ isn't in.
    inline constexpr std::uint32_t kVehicleMax = 4;

    // The upgrade places on a San Andreas vehicle (CVehicle::m_anUpgrades, v41): the parts CJ's vehicle wears in the pose.
    inline constexpr std::uint32_t kUpgradeMax = 15;
    inline constexpr std::uint16_t kUpgradeFirst = 1000;  // the upgrade parts' model ids (veh_mods.ide)
    inline constexpr std::uint16_t kUpgradeLast = 1193;

    // Weapon models San Andreas has in CJ's hands at once (v12): one per hand, a twin pistol draws the
    // same model in both.
    inline constexpr std::uint32_t kWeaponHandMax = 2;

    // San Andreas's weapon slots (CPed::m_aWeapons): the loadout in the pose and the save has one entry
    // per slot (v12).
    inline constexpr std::uint32_t kWeaponSlotCount = 13;

    // San Andreas's weapon skills (v13): its stats STAT_PISTOL_SKILL (69) to STAT_SNIPERRIFLE_SKILL (79), in that
    // order, each 0 to 1000 (poor, gangster, hitman).
    inline constexpr std::uint32_t kWeaponSkillCount = 11;

    // Skyrim's actors near CJ's vehicle that San Andreas tests it against at once (v28): the nearest ones.
    inline constexpr std::uint32_t kProxyMax = 16;

    // A vehicle slot's passenger seats (v28): a car's front passenger seat and its two back seats, a bike's pillion.
    inline constexpr std::uint32_t kSeatMax = 3;

    // Grove Street homies San Andreas plays at once (v39): 7 following CJ, up to 15 standing at a hold's spots, 2 dying.
    inline constexpr std::uint32_t kCrewMax = 24;

    // The joints of San Andreas's passenger pose a rider slot carries (v43): protocol/cpp/seat_pose.h's 21, with room.
    inline constexpr std::uint32_t kRiderJointMax = 24;

    // Section layout (byte offsets from the start of the mapping): the header, the latest-value
    // slots, the ring from Skyrim to San Andreas, then the ring back.
    inline constexpr std::uint32_t kOffsetHeader = 0;
    inline constexpr std::uint32_t kOffsetInputSlot = 128;
    inline constexpr std::uint32_t kOffsetPlayerSlot = 272;              // v9: after the larger input slot
    inline constexpr std::uint32_t kOffsetAudioSlot = 576;               // v7; v12, v13: after the larger player slot
    inline constexpr std::uint32_t kOffsetBodySlot = 640;                // v5
    inline constexpr std::uint32_t kOffsetVehicleSlots = 2752;           // v6: kVehicleMax BodySlots (v26, v31: after the larger body slot)
    inline constexpr std::uint32_t kOffsetWeaponSlots = 11200;           // v12: kWeaponHandMax BodySlots
    inline constexpr std::uint32_t kOffsetGearSlot = 15424;              // v19: one BodySlot, the jetpack or the parachute on CJ
    inline constexpr std::uint32_t kOffsetProxySlot = 17536;             // v28: Skyrim's actors near CJ's vehicle
    inline constexpr std::uint32_t kOffsetRingToSanAndreas = 18624;      // RingHeader, data follows
    inline constexpr std::uint32_t kRingToSanAndreasCapacity = 4194304;  // 4 MiB: collision chunks
    inline constexpr std::uint32_t kOffsetRingToSkyrim = 4212992;        // v5
    inline constexpr std::uint32_t kRingToSkyrimCapacity = 4194304;      // 4 MiB: CJ's, the vehicles', the weapons' and the gear's models, the shots
    inline constexpr std::uint32_t kOffsetCrewInput = 8407360;           // v39: after the rings (4212992 + 64 + 4 MiB), so nothing before moves
    inline constexpr std::uint32_t kOffsetCrewSlots = 8408576;           // v39: kCrewMax CrewSlots
    inline constexpr std::uint32_t kOffsetRiderPose = 8509952;           // v43: after the crew slots (8408576 + 24 * 4224)
    inline constexpr std::uint32_t kMappingSize = 8510976;               // v43: 8509952 + 1024

    // A model goes over in ModelChunk messages of at most this many bytes, and is at most
    // kModelSizeMax whole (protocol/cpp/skin_model.h).
    inline constexpr std::uint32_t kModelChunkMax = 262144;
    inline constexpr std::uint32_t kModelSizeMax = 16777216;
    inline constexpr std::uint32_t kModelTextureSizeMax = 2048;
    inline constexpr std::uint32_t kModelMeshVertexMax = 65535;

    enum class Side : std::uint32_t
    {
        Skyrim = 0,
        SanAndreas = 1,
    };

#pragma pack(push, 1)

    // ---- Header (frozen) ----

    // One per side, written only by that side.
    struct PeerInfo
    {
        std::uint32_t version;    // kProtocolVersion of that side, 0 while not attached
        std::uint32_t pid;        // process id, 0 after a clean detach
        std::uint64_t heartbeat;  // bumped every tick while attached
        std::uint64_t reserved[2];
    };

    struct LinkHeader
    {
        std::uint32_t magic;           // written last by the creator: 0 means "still initializing"
        std::uint32_t headerSize;      // sizeof(LinkHeader)
        std::uint32_t mappingSize;     // kMappingSize of the creator
        std::uint32_t creatorVersion;  // kProtocolVersion of the creator
        PeerInfo      peers[2];        // indexed by Side
        std::uint8_t  reserved[48];
    };

    // ---- Latest-value slots (seqlock) ----
    //
    // Continuous state: the reader only wants the newest value, so there is no queue.
    // Writer: seq += 1 (odd = writing), write value, seq += 1. Reader: read seq, copy value,
    // read seq again; retry if the two differ or seq is odd. seq == 0 means never written.

    inline constexpr std::uint32_t kInputOwnsPlayer = 0x1;  // InputState.flags: San Andreas should apply this input
    inline constexpr std::uint32_t kInputPaused = 0x2;      // InputState.flags: a Skyrim menu pauses the game, San Andreas freezes its time
    inline constexpr std::uint32_t kInputFace = 0x4;        // InputState.flags (v9): CJ stands still and turns to sceneHeading (the one he talks to)
    inline constexpr std::uint32_t kInputScripted = 0x8;    // InputState.flags (v9): Skyrim moves the player in a scene; CJ follows sceneOffset and sceneHeading
    inline constexpr std::uint32_t kInputSeated = 0x10;     // InputState.flags (v9), with kInputScripted: the player sits
    inline constexpr std::uint32_t kInputWasted = 0x20;     // InputState.flags (v11): the player is dying (Wasted), San Andreas ignores damage; (v14) CJ falls dead on his front
    inline constexpr std::uint32_t kInputWastedCamera = 0x40;  // InputState.flags (v14), with kInputWasted: San Andreas's death camera rises over him
    inline constexpr std::uint32_t kInputBusted = 0x80;     // InputState.flags (v22): Busted, CJ is arrested: dragged out of the car he is in (the driver's door), knocked off a bike, or on foot his hands up
    inline constexpr std::uint32_t kInputHostileNear = 0x100;  // InputState.flags (v29): a hostile actor in combat with the player is within 20 m; CJ sprinting then is chased (protocol/cpp/situations.h)
    inline constexpr std::uint32_t kInputCleoScripts = 0x200;  // InputState.flags (v44): [Experimental] CleoScripts is on in Skyrim's ini, CJ has the player: San Andreas runs the player's CLEO scripts (protocol/cpp/cleo_scripts.h)

    inline constexpr std::uint32_t kButtonSprint = 0x1;  // InputState.buttons, held
    inline constexpr std::uint32_t kButtonJump = 0x2;
    inline constexpr std::uint32_t kButtonCrouch = 0x4;  // San Andreas toggles crouch on the press
    inline constexpr std::uint32_t kButtonWalk = 0x8;
    inline constexpr std::uint32_t kButtonEnterExit = 0x10;  // v6: get in or out of a vehicle
    inline constexpr std::uint32_t kButtonHorn = 0x20;       // v6
    inline constexpr std::uint32_t kButtonLeanForward = 0x40;  // v6: up arrow; on foot it walks forwards, on a bike it leans forward
    inline constexpr std::uint32_t kButtonLeanBack = 0x80;     // v6: down arrow; on foot back, on a bike it leans back (wheelies)
    inline constexpr std::uint32_t kButtonHandbrake = 0x100;   // v8: in a vehicle, the handbrake (Space in both key layouts, also Right Ctrl in the classic one)
    inline constexpr std::uint32_t kButtonFire = 0x200;        // v12: left mouse; on foot it fires the weapon in CJ's hands (a melee weapon attacks)
    inline constexpr std::uint32_t kButtonAim = 0x400;         // v12: right mouse; on foot it aims the weapon (San Andreas's lock-on, free aim and scopes); (v19) in a vehicle its second weapon
    inline constexpr std::uint32_t kButtonLookLeft = 0x800;    // v19: Q, in a vehicle: look left; an aircraft's rudder left
    inline constexpr std::uint32_t kButtonLookRight = 0x1000;  // v19: E, in a vehicle: look right; the rudder right
    inline constexpr std::uint32_t kButtonTurretLeft = 0x2000;   // v19: numpad 4, in a vehicle: San Andreas's turret keys (its right stick)
    inline constexpr std::uint32_t kButtonTurretRight = 0x4000;  // v19: numpad 6
    inline constexpr std::uint32_t kButtonTurretUp = 0x8000;     // v19: numpad 8 or Page Up: the Hydra's nozzles back towards forward flight
    inline constexpr std::uint32_t kButtonTurretDown = 0x10000;  // v19: numpad 2 or Page Down: the Hydra's nozzles down towards hovering
    inline constexpr std::uint32_t kButtonHydraulics = 0x20000;  // v20: numpad 5 (v23: also 2 and numpad +), in a vehicle: San Andreas's R3 (its sub-mission key): the hydraulics' jump with the turret keys, a plane's landing gear, the crop duster's smoke
    inline constexpr std::uint32_t kButtonVehicleFire = 0x40000;     // v23: Left Alt or Right Ctrl, in a vehicle: its weapon, as the left mouse button (San Andreas's circle)
    inline constexpr std::uint32_t kButtonVehicleFireAlt = 0x80000;  // v23: Left Ctrl or numpad 0, in a vehicle: its second weapon and a bicycle's bunny hop, as the right mouse button (L1)
    inline constexpr std::uint32_t kButtonLookBehind = 0x100000;     // v23: the middle mouse button, in a vehicle: look behind (L2 and R2 together)
    inline constexpr std::uint32_t kButtonCameraView = 0x200000;     // v23: V or Home, in a vehicle (and on foot): San Andreas's next camera distance (select)
    inline constexpr std::uint32_t kButtonAccelerate = 0x400000;     // v32: W held, whatever S does (moveY cancels the two): in a vehicle Cross
    inline constexpr std::uint32_t kButtonBrake = 0x800000;          // v32: S held: in a vehicle Square; with W, San Andreas's burnout

    // Skyrim -> San Andreas: what the player does with CJ, as actions rather than keys.
    struct InputState
    {
        std::uint32_t frame;       // Skyrim frame counter
        std::uint32_t flags;       // kInput*
        double        mouseX;      // accumulated raw mouse counts since Skyrim started; San Andreas applies the delta
        double        mouseY;      // likewise, positive down (DirectInput's direction)
        float         moveX;       // -1..1, positive to the right
        float         moveY;       // -1..1, positive forwards (W and S; the up and down arrows are kButtonLean*)
        std::uint32_t buttons;     // kButton*
        std::uint32_t handover;    // counts handovers and re-anchors (v8: a cell change, fast travel); a new value puts CJ at anchor and drops older collision chunks and every vehicle
        float         heading;     // the Skyrim player's heading at that handover, Skyrim radians; CJ spawns facing it
        float         anchor[3];   // the Skyrim player's feet at that handover, Skyrim world units (v4)
        std::uint16_t spawnModel;  // v6: San Andreas vehicle model id to spawn in front of CJ; (v19) 370 puts the jetpack on him, 371 gives him the parachute
        std::uint16_t spawnCount;  // v6: counts spawn requests; a new value spawns spawnModel
        std::uint16_t radioNext;   // v7: counts mouse wheel steps up; in a vehicle each one tunes the next station, on foot (v12) it switches to the next weapon
        std::uint16_t radioPrev;   // v7: counts wheel steps down, the previous station or (v12) the previous weapon
        float         sceneOffset[3];  // v9, kInputScripted: the Skyrim player's feet relative to anchor
        float         sceneHeading;    // v9, kInputScripted: the player's heading; kInputFace: the heading CJ turns to (Skyrim radians)
        std::uint16_t shoutCount;      // v9: counts shouts the player let out; a new value plays CJ's gesture
        std::uint16_t carModel;        // v11: San Andreas vehicle model id to put CJ in once the ground is in (a loaded save's car), 0 = none; only read with a new handover
        std::uint16_t insultCount;     // v16: counts presses of the insult key; a new value has CJ insult whoever's about, with the finger on foot
        std::uint8_t  carColours[4];   // v11: the car's four colour table indices
        std::uint16_t swearCount;      // v16: counts presses of the swear key; a new value has CJ swear to himself
        float         carOffset[3];    // v11: the car relative to the anchor, Skyrim units
        float         carHeading;      // v11: the car's heading, Skyrim radians
        std::uint16_t lineCount;       // v21: counts lines Skyrim asks CJ to say; a new value has him say one of lineKind
        std::uint8_t  lineKind;        // v21: Dialogue::Category (protocol/cpp/dialogue.h): greet, agree, refuse, ask, threaten, joke, goodbye; (v25) from Thuum::kLineShout up a shout (protocol/cpp/thuum.h)
        std::uint8_t  spawnFlags;      // v22 (a reserved byte before): kSpawn*, how the spawn request with spawnCount wants spawnModel
        std::uint16_t cueCount;        // v24: counts sound cues Skyrim asks for; a new value plays cue, also while Skyrim has the player
        std::uint8_t  cue;             // v24: kCue*
        std::uint8_t  sky;             // v36 (a reserved byte before): kSky*, Skyrim's sky for San Andreas's vehicle lights
        std::uint16_t stealthKillCount;  // v29: counts kills the player made sneaking, unseen; a new value may have CJ say a stealth kill line (protocol/cpp/situations.h)
        std::uint16_t cashCount;         // v29: counts gold the player gained outside a shop; looting gold
        std::uint16_t shopBuyCount;      // v29: counts gold spent in barter or Ammu-Nation; buying
        std::uint16_t shopLeaveCount;    // v29: counts shops closed after buying in them; leaving
        std::uint16_t minuteOfDay;       // v36, with kSkyClock: Skyrim's time of day in minutes (0..1439), San Andreas's clock
        std::uint8_t  world;             // v37 (a reserved byte before): kWorld*, the worldspace the player is in now (parked vehicles' spots, protocol/cpp/parked.h)
        std::uint8_t  reserved3;
        std::uint8_t  throttle;          // v40: the pad's RT in a vehicle, 0..255 (San Andreas's analog Cross); 0 = the buttons say
        std::uint8_t  brake;             // v40: its LT, 0..255 (the analog Square); 0 = the buttons say
        std::int8_t   lean;              // v40: the left stick's up and down in a vehicle, -127..127, up (lean forward, nose down) positive; 0 = the buttons say
        std::uint8_t  tuneCount;         // v41: counts tuning requests (the \ menu's); a new value has San Andreas do tuneKind to CJ's vehicle (v42: or, a kWear* kind, to CJ's clothes)
        std::uint8_t  tuneKind;          // v41: kTune*
        std::uint8_t  tuneArg[2];        // v41: its arguments (protocol/cpp/tuning.h packs them): a colour or part, as bytes, little end first
        std::uint8_t  reserved4;
    };

    inline constexpr std::uint8_t kTuneColour = 1;    // InputState.tuneKind (v41): tuneArg[0] colour table index (0..125), tuneArg[1] which: 0 primary, 1 secondary
    inline constexpr std::uint8_t kTunePaintJob = 2;  // tuneArg[0] the model's paint job (0 based), 0xFF none
    inline constexpr std::uint8_t kTunePartOn = 3;    // the upgrade part (a San Andreas model id, 1000 to 1193) tuneArg as a 16-bit number goes on, replacing what sits in its place
    inline constexpr std::uint8_t kTunePartOff = 4;   // that part comes off
    inline constexpr std::uint8_t kTunePaintJobNone = 0xFF;
    inline constexpr std::uint8_t kWearItem = 5;  // InputState.tuneKind (v42, the \ menu's wardrobe): CJ puts on the clothing item whose index (tuneArg as a 16-bit number) is in San Andreas's shopping.dat Clothes and Haircuts sections, read in file order (protocol/cpp/wardrobe.h)
    inline constexpr std::uint8_t kWearOff = 6;   // v42: CJ takes off what he wears in the clothes slot tuneArg[0] (San Andreas's eClothesTexturePart: 13 chains, 14 watches, 15 glasses, 16 hats)
    inline constexpr std::uint8_t kWearSkin = 7;  // v45 (the \ menu's characters): CJ looks like character tuneArg (a 16-bit index into protocol/cpp/characters.h's list), kSkinCj for himself
    inline constexpr std::uint16_t kSkinCj = 0xFFFF;
    inline constexpr std::uint8_t kPaintJobsHydraulics = 0x80;  // PlayerState.paintJobs: the vehicle's handling takes hydraulics (not bHydraulicNone)
    inline constexpr std::uint8_t kPaintJobsCount = 0x7F;       // and the rest of the byte is the paint job count

    inline constexpr std::uint8_t kSpawnAirborne = 0x1;  // InputState.spawnFlags: a plane comes flying, CJ at its controls (AIR + its name)
    inline constexpr std::uint8_t kCueMissionPassed = 1;  // InputState.cue (v24): San Andreas's mission passed tune (PLAY_MISSION_PASSED_TUNE 1)
    inline constexpr std::uint8_t kCueIntroLine = 2;      // CJ's "Ah shit, here we go again." (the intro's voice-over, mission audio)
    inline constexpr std::uint8_t kWorldNone = 0;      // InputState.world (v37): an interior, or a worldspace no spot table uses
    inline constexpr std::uint8_t kWorldTamriel = 1;   // Skyrim's own land (Tamriel, 0x3C)
    inline constexpr std::uint8_t kWorldWhiterun = 2;  // WhiterunWorld, the city behind its gate (0x1A26F)

    inline constexpr std::uint8_t kSkyClock = 0x1;  // InputState.sky (v36): minuteOfDay holds Skyrim's time of day
    inline constexpr std::uint8_t kSkyWet = 0x2;    // it rains or snows in Skyrim: San Andreas's wet roads, which turn its lights on
    inline constexpr std::uint8_t kSkyDark = 0x4;   // the player is in an interior: its lights come on as in San Andreas's tunnels

    struct InputSlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        InputState    value;
        // v9 to v38 a pad here kept the later slots on a 64-byte boundary; v40's larger input fills the 144 bytes itself
    };

    inline constexpr std::uint32_t kPlayerValid = 0x1;     // PlayerState.flags: San Andreas is simulating CJ for this handover
    inline constexpr std::uint32_t kPlayerGrounded = 0x2;   // PlayerState.flags: CJ stands on something
    inline constexpr std::uint32_t kPlayerCrouching = 0x4;  // PlayerState.flags: CJ crouches (v3); Skyrim sneaks
    inline constexpr std::uint32_t kPlayerInVehicle = 0x8;  // PlayerState.flags: CJ drives or rides a vehicle (v6)
    inline constexpr std::uint32_t kPlayerOnFire = 0x20;  // PlayerState.flags (v15): CJ burns in San Andreas; Skyrim shows flames on him
    inline constexpr std::uint32_t kPlayerGettingInOut = 0x40;  // PlayerState.flags (v35): CJ is getting into or out of a vehicle (San Andreas's enter or leave task); no bust then
    inline constexpr std::uint32_t kPlayerRadioRetuning = 0x10;  // PlayerState.flags (v7): the radio is between stations

    inline constexpr std::int8_t kRadioNone = -1;  // PlayerState.radioStation (v7): no station plays

    inline constexpr std::uint16_t kWeaponInHand = 0x1;      // PlayerState.weaponFlags (v12): a weapon model is in CJ's hand (weapon slot 0 draws it)
    inline constexpr std::uint16_t kWeaponTwin = 0x2;        // a twin pistol: the same model in the other hand too (weapon slot 1)
    inline constexpr std::uint16_t kWeaponAiming = 0x4;      // CJ aims it: right mouse held, San Andreas's aim camera is up
    inline constexpr std::uint16_t kWeaponFiring = 0x8;      // it fires right now (San Andreas's weapon state)
    inline constexpr std::uint16_t kWeaponReloading = 0x10;  // it reloads
    inline constexpr std::uint16_t kWeaponMelee = 0x20;      // a melee weapon or fists: there is no ammo to show

    inline constexpr std::uint8_t kAmmoTotal = 0;  // PlayerState.ammoStyle (v12): the rounds in all ("200"), for a weapon with no clip to speak of
    inline constexpr std::uint8_t kAmmoClip = 1;   // the rounds left, a dash, the clip ("83-17")
    inline constexpr std::uint8_t kAmmoFlame = 2;  // as a clip, in tenths: the flamethrower's fuel

    // One of San Andreas's weapon slots (v12). type 0 = the slot is empty.
    struct WeaponEntry
    {
        std::uint8_t  type;      // San Andreas's eWeaponType
        std::uint8_t  reserved;
        std::uint16_t clip;      // rounds in the clip (m_nAmmoInClip)
        std::uint32_t ammo;      // rounds in all, the clip included (m_nAmmoTotal), at most 99999
    };

    // San Andreas -> Skyrim, every San Andreas frame. Skyrim axes and units: game units, Z up,
    // heading 0 = north, clockwise; pitch positive looks down.
    struct PlayerState
    {
        std::uint32_t frame;        // San Andreas frame counter
        std::uint32_t flags;        // kPlayer*
        float         offset[3];    // CJ's feet relative to where the handover spawned him
        float         velocity[3];  // units per second
        float         heading;      // CJ's body, radians
        float         viewHeading;  // San Andreas's camera, radians; Skyrim's first-person camera follows it
        float         viewPitch;    // radians
        std::uint32_t handover;     // InputState.handover this pose belongs to
        std::int8_t   radioStation;  // v10: the radio dial's station in CJ's vehicle (Radio::StationName: 1..11 San Andreas's, 12 Radio Sovngarde, 13 Sweetroll FM, 14 off), kRadioNone if none
        std::uint8_t  reserved0;
        std::uint16_t vehicleModel;  // v11: San Andreas model id of the vehicle CJ is in, 0 on foot
        std::uint8_t  vehicleColours[4];  // v11: its colour table indices
        float         vehicleOffset[3];   // v11: the vehicle relative to CJ's feet, Skyrim units
        float         vehicleHeading;     // v11: its heading, Skyrim radians
        float         damage;             // v11: damage San Andreas has worked out for CJ since it started, in its health points (100 = a full health bar); only counted while Skyrim has the player
        std::uint16_t character;         // v45 (reserved before): who CJ looks like, an index into protocol/cpp/characters.h's list, kSkinCj for himself
        std::uint16_t characterRefused;  // v45 (reserved before): the last one asked for that couldn't be put on him (kWearSkin), kSkinCj for none
        std::uint8_t  weaponType;   // v12: the weapon in CJ's hands (San Andreas's eWeaponType), 0 = fists
        std::uint8_t  weaponSlot;   // v12: its slot, an index into loadout
        std::uint16_t weaponFlags;  // v12: kWeapon*
        std::uint16_t shots;        // v12: counts the shots fired (Skyrim flashes for each); wraps
        std::uint8_t  cameraMode;   // v12: San Andreas's camera mode (eCamMode), for the sniper and rocket scopes
        std::uint8_t  ammoStyle;    // v12: how the HUD writes the held weapon's rounds, kAmmo*
        float         muzzle[2][3];  // v12: where the shots leave, relative to CJ's feet, Skyrim units; [1] is the left hand's (kWeaponTwin)
        float         crosshair[2];  // v12: where San Andreas puts its crosshair on the screen, as fractions of its width and height
        WeaponEntry   loadout[kWeaponSlotCount];  // v12: San Andreas's weapons, one per slot
        std::uint16_t skills[kWeaponSkillCount];  // v13: San Andreas's weapon skill stats, 0..1000
        std::uint16_t aimRadius;  // v13: the free-aim crosshair's size in thousandths (CPlayerPed::GetWeaponRadiusOnScreen: 200 steady, growing as he fires)
        std::uint16_t vehicleUpgrades[kUpgradeMax];  // v41: the upgrade parts on CJ's vehicle (CVehicle::m_anUpgrades, San Andreas model ids 1000 to 1193), 0 for an empty place; zero on foot
        std::uint8_t  paintJob;   // v41: its paint job (0 based), kTunePaintJobNone for none
        std::uint8_t  paintJobs;  // v41: how many paint jobs its model has (low 7 bits); kPaintJobsHydraulics: its handling takes hydraulics
    };

    struct PlayerSlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        PlayerState   value;
        std::uint8_t  pad[16];  // v13: the audio slot follows on a 64-byte boundary (v41: the vehicle's tuning took 32 of its 48 bytes)
    };

    // Skyrim -> San Andreas, every Skyrim frame (v7): how loud San Andreas plays, from Skyrim's audio
    // sliders. 0 while Skyrim has the player; a pausing menu pauses San Andreas's sounds instead
    // (kInputPaused).
    struct AudioState
    {
        float         effects;  // 0..1: master x effects, for CJ, his vehicles and weapons
        float         music;    // 0..1: master x music, for the radio
        std::uint8_t  reserved[24];
    };

    struct AudioSlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        AudioState    value;
        std::uint8_t  pad[24];  // v11: keeps the body slot on a 64-byte boundary
    };

    inline constexpr std::uint32_t kBodyValid = 0x1;    // BodyState.flags: the bones and camera are set
    inline constexpr std::uint32_t kBodyDriven = 0x2;   // BodyState.flags, vehicle slots (v6): CJ is in this vehicle
    inline constexpr std::uint32_t kBodyWrecked = 0x4;  // BodyState.flags, vehicle slots (v18): it blew up (San Andreas's STATUS_WRECKED)
    inline constexpr std::uint32_t kBodyBurning = 0x8;  // BodyState.flags, vehicle slots (v18): it burns: its engine (health under 250, about to blow up) or the wreck
    inline constexpr std::uint32_t kBodyJetpack = 0x10;    // BodyState.flags, the gear slot (v19): the jetpack on CJ's back
    inline constexpr std::uint32_t kBodyParachute = 0x20;  // BodyState.flags, the gear slot (v19): the parachute, open
    inline constexpr std::uint32_t kBodyBulletProof = 0x80;      // BodyState.flags, vehicle slots (v35): San Andreas's bBulletProof (the Rhino), or it can't be damaged at all
    inline constexpr std::uint32_t kBodyFireProof = 0x100;       // (v35) bFireProof
    inline constexpr std::uint32_t kBodyExplosionProof = 0x200;  // (v35) bExplosionProof (the Rhino)
    inline constexpr std::uint32_t kBodyMeleeProof = 0x400;      // (v35) bMeleeProof
    inline constexpr std::uint32_t kBodyHydraulics = 0x40;  // BodyState.flags, vehicle slots (v20): it has San Andreas's hydraulics (LOWRIDER)

    inline constexpr std::uint8_t kFxLowGear = 0x1;  // BodyFx.flags, vehicle slots (v26): in first or second gear, where San Andreas puffs more exhaust smoke

    // One bone's skinning transform (v5): takes a vertex of the model (bind pose, Skyrim units) to
    // its place relative to CJ's feet (BodyState.feet), Skyrim axes and units:
    // v' = rotate(rotation, v) + translation.
    struct BodyBone
    {
        float rotation[4];  // unit quaternion x, y, z, w
        float translation[3];
    };

    // San Andreas -> Skyrim, every San Andreas frame (v5): CJ's skeleton and San Andreas's camera,
    // for drawing CJ and putting Skyrim's camera where San Andreas's is. feet and the camera are
    // relative to where the handover put CJ's feet (InputState.anchor in Skyrim), the bones to
    // feet; Skyrim axes and units. A vehicle slot (v6) holds one too: feet is the vehicle's
    // position, the bones its parts (one per drawn part, each part's vertices on its own bone) and
    // the camera is unused (zero). The gear slot (v19) holds the jetpack (its parts as a vehicle's) or the
    // open parachute (skinned like CJ), relative to CJ's feet like his bones.
    // v26: what San Andreas's own particles on a body come from (protocol/cpp/fx_model.h). San Andreas
    // doesn't draw them hidden; Skyrim lets them out and moves them itself, by San Andreas's numbers.
    struct BodyFx
    {
        float        at[2][3];     // vehicle slots: its exhausts (the second the first's mirror, for a double exhaust); the gear slot: the
                                   // jetpack's two jets. Relative to feet, Skyrim units
        float        along[2][3];  // the way each lets its particles out, a unit vector (an exhaust's backwards along the vehicle, a jet's
                                   // down its jet ball); all zero for none
        float        ground;       // vehicle slots: the ground under it (a helicopter's rotor dust), Skyrim units relative to feet's height
        std::int8_t  gas;          // vehicle slots: its gas pedal, -127 (reversing) to 127
        std::uint8_t level;        // vehicle slots: the nitro's strength (0 none); the gear slot: the jetpack's flames' (they grow with thrust); 0..255
        std::uint8_t dust;         // vehicle slots: a helicopter's or plane's rotor dust (its fx time), 0 none
        std::uint8_t flags;        // kFx*
    };

    inline constexpr std::uint8_t kLightFrontRight = 0x1;  // BodyLights.lit (v36): the headlight at front (the right one of a pair)
    inline constexpr std::uint8_t kLightFrontLeft = 0x2;   // its mirror, front's x negated (a car's left one)
    inline constexpr std::uint8_t kLightRearRight = 0x4;   // the tail light at rear (the right one of a pair)
    inline constexpr std::uint8_t kLightRearLeft = 0x8;    // its mirror
    inline constexpr std::uint8_t kLightBraking = 0x1;     // BodyLights.state: the driver brakes, the tail lights burn brighter (on by day too)

    // v36, vehicle slots: its headlights and tail lights, which San Andreas switches (protocol/cpp/vehicle_lights.h).
    // Where the model's light dummies are and which lamps burn now; Skyrim lights the scene from them.
    struct BodyLights
    {
        std::int16_t front[3];  // the main headlight dummy (m_avDummyPos[0]) in the vehicle's frame (vehicleFrame), Skyrim units; zero for none
        std::int16_t rear[3];   // the main tail light dummy (m_avDummyPos[1]), likewise
        std::uint8_t lit;       // kLight*: the lamps burning now (drawn lit, and lighting the scene)
        std::uint8_t state;     // kLightBraking (a reserved byte before; no layout change)
        std::uint8_t reserved[2];
    };

    struct BodyState
    {
        std::uint32_t frame;             // San Andreas frame counter, as PlayerState.frame
        std::uint32_t flags;             // kBody*
        std::uint32_t handover;          // InputState.handover this belongs to
        std::uint32_t model;             // ModelChunkHeader.model the bones belong to
        std::uint32_t boneCount;         // bones in use, the model's SkinModelHeader.boneCount
        std::uint32_t timeMs;            // San Andreas's real-time clock, for Skyrim's interpolation: one reading a frame, the same in every slot
        float         feet[3];           // CJ's feet
        float         cameraPosition[3];
        float         cameraForward[3];  // unit vector
        float         cameraFov;         // degrees, horizontal for a 4:3 screen: Skyrim's own fov convention
        BodyBone      bones[kBodyBoneMax];
        float         cameraUp[3];       // v14: the camera's up, a unit vector (its roll: the death camera's swing); zero for none
        float         health;            // v18, vehicle slots: San Andreas's vehicle health (1000 new, it smokes under 650 and burns under 250); 0 elsewhere
        float         engine[3];         // v18, vehicle slots: where its engine is (the engine dummy), relative to feet; zero elsewhere
        std::uint64_t hiddenParts;       // v19: bit i set: bone i isn't drawn (a vehicle's damaged or whole version of a part, a helicopter's rotor
                                         // standing or spinning); bones past 63 are always drawn
        BodyFx        fx;                // v26: its particles' sources; zero for none
        std::uint32_t seatCount;         // v28, vehicle slots: its passenger seats in seats (San Andreas's m_nMaxPassengers, at most kSeatMax); 0 elsewhere
        BodyBone      seats[kSeatMax];   // v28: each passenger seat (San Andreas's passenger order: the front one or a bike's pillion, back left,
                                         // back right) relative to feet, as the bones are: where a seated passenger's hips go, turned as the vehicle
        BodyBone      vehicleFrame;      // v31, vehicle slots: how the vehicle is turned (its matrix: X right, Y forward, Z up), translation zero; zero elsewhere
        float         boxMin[3];         // v31, vehicle slots: its collision box (its col model's bounds) in that frame from feet, Skyrim units; zero elsewhere
        float         boxMax[3];
        BodyLights    lights;            // v36, vehicle slots: its headlights and tail lights; zero elsewhere
    };

    // 2112 bytes, keeping the later slots on 64-byte boundaries (v26, v28, v31 padded it; v36's lights fill it).
    struct BodySlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        BodyState     value;
    };

    inline constexpr std::uint8_t kProxyHeavy = 0x1;   // ActorProxy.flags (v28): a giant, mammoth or dragon, which stops a vehicle lighter than it like a wall (0.1.1)
    inline constexpr std::uint8_t kProxyPerson = 0x2;  // a person (a humanoid race)
    inline constexpr std::uint8_t kProxyTarget = 0x4;  // v33, on foot: the one CJ locks on to with fists or a melee weapon (the right mouse button, or a swing's nearest hostile), whom San Andreas turns him to face
    inline constexpr std::uint8_t kProxyStealthKill = 0x8;  // v38, with kProxyTarget: CJ holds the knife behind an unaware person (protocol/cpp/stealth_kill.h), San Andreas may raise it for the stealth kill

    // One of Skyrim's actors near CJ (v28): a capsule San Andreas tests his vehicle against, or on foot CJ himself.
    // Its segment ends and velocity are Skyrim's, relative to InputState.anchor.
    struct ActorProxy
    {
        std::uint32_t id;           // the actor's form id, which an ImpactEvent names
        std::uint8_t  flags;        // kProxy*
        std::uint8_t  reserved0[3];
        float         a[3];         // the capsule's segment, Skyrim units relative to the anchor
        float         b[3];
        float         radius;       // Skyrim units
        float         mass;         // kilograms
        float         velocity[3];  // Skyrim units a second
        std::uint32_t reserved1[3];
    };

    // Skyrim -> San Andreas, every Skyrim frame while CJ has the player (v28): the nearest actors around his vehicle,
    // or on foot around him (fewer and closer, followers left out, his lock-on target flagged), count 0 otherwise.
    struct ProxyState
    {
        std::uint32_t frame;     // Skyrim frame counter
        std::uint32_t handover;  // InputState.handover the positions belong to
        std::uint32_t count;     // proxies in use
        std::uint32_t reserved;
        ActorProxy    proxies[kProxyMax];
    };

    struct ProxySlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        ProxyState    value;
        std::uint8_t  pad[40];  // the ring follows on a 64-byte boundary
    };

    // ---- The Grove Street crew (v39) ----
    //
    // Skyrim owns each homie (an actor with its 3D hidden: where he is, his health, his fights); San Andreas plays him as
    // a puppet (a Families ped placed every frame where Skyrim says) and sends his posed skeleton and the gun in his hand
    // back, as it does CJ's. Member i of CrewInput and CrewSlot i are the same homie.

    inline constexpr std::uint8_t kCrewPresent = 0x1;   // CrewMember.flags: the slot is in use
    inline constexpr std::uint8_t kCrewAiming = 0x2;    // he points his gun at aim
    inline constexpr std::uint8_t kCrewFiring = 0x4;    // and fires it (a burst while it's set)
    inline constexpr std::uint8_t kCrewDead = 0x8;      // Skyrim's actor died: San Andreas plays his fall and holds it
    inline constexpr std::uint8_t kCrewSeated = 0x10;   // he sits in CJ's vehicle, in seat
    inline constexpr std::uint8_t kCrewFollower = 0x20;  // he follows CJ (else he stands at a spot)

    struct CrewMember
    {
        std::uint32_t id;           // the Skyrim actor's form id; 0 for a free slot
        std::uint16_t model;        // San Andreas's ped model (fam1 to fam3: 105 to 107)
        std::uint8_t  weapon;       // San Andreas's eWeaponType in his hand
        std::uint8_t  flags;        // kCrew*
        float         feet[3];      // his feet, relative to InputState.anchor, Skyrim units
        float         heading;      // the way he faces, Skyrim radians
        float         aim[3];       // what he aims at, relative to the anchor, Skyrim units
        std::uint8_t  seat;         // with kCrewSeated: the passenger seat (BodyState.seats' order) of the vehicle CJ drives
        std::uint8_t  reserved0[3];
        std::uint32_t reserved1[2];
    };

    // Skyrim -> San Andreas, every Skyrim frame while CJ has the player.
    struct CrewInput
    {
        std::uint32_t frame;     // Skyrim frame counter
        std::uint32_t handover;  // InputState.handover the positions belong to
        std::uint32_t reserved[2];
        CrewMember    members[kCrewMax];
    };

    struct CrewInputSlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        CrewInput     value;
        std::uint8_t  pad[40];  // the crew slots follow on a 64-byte boundary
    };

    // San Andreas -> Skyrim, every San Andreas frame: homie i's skeleton (BodyState as CJ's: bones relative to feet,
    // feet relative to the anchor, kBodyValid set) and the gun in his right hand (a weapon slot's BodyState, flags 0 when
    // he holds none). id is the member's id it was posed for, so a slot handed to another homie draws nothing stale.
    struct CrewBody
    {
        std::uint32_t id;
        std::uint32_t reserved;
        BodyState     body;
        BodyState     weapon;
    };

    struct CrewSlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        CrewBody      value;
    };

    // ---- The passenger pose (v43) ----
    //
    // San Andreas plays the in-car animation its own passengers sit in for the vehicle CJ is in, on a hidden ped, and
    // sends its joints relative to the seat (protocol/cpp/seat_pose.h); Skyrim turns each follower riding with CJ to
    // match. SetPedPositionInCar keeps a seated passenger's matrix on its seat, turned as the vehicle (a bike's lean
    // matrix), so one pose in the ped's own frame serves every passenger seat of the vehicle.

    inline constexpr std::uint32_t kRiderPoseValid = 0x1;  // RiderPose.flags: the joints are posed
    inline constexpr std::uint32_t kRiderPoseBike = 0x2;   // it's a bike's pillion pose (else a car's seat)

    struct RiderJoint
    {
        BodyBone skin;      // the joint's bone's skin transform (bind pose to now) in the seat's frame, from the seat's point
        float    joint[3];  // where the joint is now, likewise: X right, Y forward, Z up of the seat, Skyrim units
    };

    // San Andreas -> Skyrim, every San Andreas frame while CJ sits in a vehicle with passenger seats (flags 0 otherwise).
    struct RiderPose
    {
        std::uint32_t frame;         // San Andreas frame counter
        std::uint32_t flags;         // kRiderPose*
        std::uint32_t handover;      // InputState.handover it belongs to
        std::uint32_t vehicle;       // San Andreas's model index of the vehicle CJ is in, for the logs
        std::int32_t  animGroup;     // the animation played (AssocGroupId, AnimationId)
        std::int32_t  animId;
        std::uint32_t jointCount;    // joints in use (seat_pose.h's kJointCount)
        std::uint32_t timeMs;        // as BodyState.timeMs
        RiderJoint    joints[kRiderJointMax];
    };

    struct RiderPoseSlot
    {
        std::uint32_t seq;
        std::uint32_t reserved;
        RiderPose     value;
        std::uint8_t  pad[24];  // 1024 bytes
    };

    // ---- Rings (single producer, single consumer) ----
    //
    // One each way: Skyrim to San Andreas (collision chunks), San Andreas to Skyrim (CJ's model,
    // v5). head and tail are monotonic byte counts; position = count % capacity. A record is a
    // MessageHeader plus payload and may wrap around the end. The consumer drops whatever is left in
    // its ring when it attaches, so stale messages from an earlier session never arrive.

    struct RingHeader
    {
        std::uint32_t capacity;
        std::uint32_t reserved0;
        std::uint64_t head;
        std::uint8_t  reserved1[16];
        std::uint64_t tail;  // own 32-byte half, away from head
        std::uint8_t  reserved2[24];
    };

    enum class MessageType : std::uint16_t
    {
        CollisionChunk = 1,  // Skyrim -> San Andreas
        ModelChunk = 2,      // San Andreas -> Skyrim (v5): CJ's model, each vehicle's (v6) and CJ's weapons' (v12)
        WeaponCommand = 3,   // Skyrim -> San Andreas (v12): set CJ's weapons, give a set of them, (v13) count his hits
        Shot = 4,            // San Andreas -> Skyrim (v13): a bullet, a shotgun's shot or a blow CJ dealt, for Skyrim to hit test
        Projectile = 5,      // San Andreas -> Skyrim (v15): a rocket, grenade, tear gas or Molotov CJ launched, for Skyrim to fly
        Effect = 6,          // Skyrim -> San Andreas (v15): what CJ's explosives did, for San Andreas's own sound and fire
        Cheat = 7,           // Skyrim -> San Andreas (v20): a cheat typed in Skyrim that San Andreas has a part in
        PickupCommand = 8,   // Skyrim -> San Andreas (v27): a pickup's model wanted, or one CJ took
        PickupEvent = 9,     // San Andreas -> Skyrim (v27): a pickup's model sent, or one San Andreas dropped
        Impact = 10,         // San Andreas -> Skyrim (v28): CJ's vehicle hit one of the actors in the proxy slot
        FrontendSound = 11,  // Skyrim -> San Andreas (v30): one of San Andreas's HUD sounds to play (protocol/cpp/hud_sounds.h)
        VehicleCommand = 12,  // Skyrim -> San Andreas (v45): a vehicle out of CJ's garage, or its tuning onto the one he drives (protocol/cpp/garage.h)
    };

    struct MessageHeader
    {
        std::uint16_t type;  // MessageType
        std::uint16_t reserved;
        std::uint32_t size;  // payload bytes after this header
    };

    // Payload: this header, then vertexCount * float[3] vertices (Skyrim units, relative to origin),
    // then indexCount uint32 triangle indices. Triangles wind counterclockwise seen from outside in
    // Skyrim space (from above for the land: cross(b - a, c - a) points up). A newer chunk with the
    // same x/y and generation replaces the older one.
    struct CollisionChunkHeader
    {
        std::int32_t  chunkX;
        std::int32_t  chunkY;
        std::uint32_t worldspace;  // form id
        std::uint32_t generation;  // InputState.handover this chunk belongs to
        float         origin[3];   // Skyrim world units
        std::uint32_t vertexCount;
        std::uint32_t indexCount;
        std::uint32_t landVertexCount;  // v34: the first this many vertices are the land's heightfield samples, the rest the statics'
    };

    enum class WeaponCommandKind : std::uint32_t
    {
        SetLoadout = 1,  // replace CJ's weapons with entries (a loaded save, a new game: all empty); argument is the slot he holds
        GiveSet = 2,     // give one of San Andreas's weapon sets: 1 to 3 are its three cheats', 4 the gear they leave out; argument is the set
        GiveWeapon = 3,  // give one weapon; argument is its type, entries[0].ammo its ammo (at least 1)
        Hit = 4,         // v13: CJ hit someone in Skyrim; argument is the weapon's type, entries[0].ammo how many hits. Raises his skill
    };

    // Payload of a WeaponCommand message (v12).
    struct WeaponCommand
    {
        std::uint32_t kind;      // WeaponCommandKind
        std::uint32_t argument;
        WeaponEntry   entries[kWeaponSlotCount];  // SetLoadout only
        std::uint16_t skills[kWeaponSkillCount];  // v13, SetLoadout only: the weapon skill stats to set
        std::uint16_t flags;                      // v45 (reserved before): kWeaponCommand*
    };

    inline constexpr std::uint16_t kWeaponCommandHold = 0x1;  // WeaponCommand.flags (v45), GiveWeapon only: on foot CJ takes it in his hands at once

    // Payload of a VehicleCommand message (v45): a vehicle as CJ's garage or the save keeps it.
    struct VehicleCommand
    {
        std::uint16_t model;       // San Andreas's vehicle model id
        std::uint8_t  flags;       // kVehicle*
        std::uint8_t  paintJob;    // 0 based, kTunePaintJobNone for none
        std::uint8_t  colours[4];  // its colour table indices
        std::uint16_t upgrades[kUpgradeMax];  // its upgrade parts (San Andreas model ids), 0 for none
        std::uint16_t reserved;
    };

    inline constexpr std::uint8_t kVehicleAirborne = 0x1;  // VehicleCommand.flags: a plane comes flying, CJ at its controls (as kSpawnAirborne)
    inline constexpr std::uint8_t kVehicleDress = 0x2;     // nothing is made: the vehicle CJ drives, if it is this model, gets the colours, paint job and parts

    inline constexpr std::uint8_t kShotBullet = 0;  // ShotEvent.kind (v13): a bullet, or a shotgun's shot
    inline constexpr std::uint8_t kShotMelee = 1;   // a blow at a melee weapon's (or the fists') hit frame
    inline constexpr std::uint8_t kShotFlame = 2;   // v15: one puff of the flamethrower; range is how far it reaches
    inline constexpr std::uint8_t kShotStealthGrab = 3;  // v38: CJ grabs target for the knife stealth kill (KILL_KNIFE_PLAYER starts); Skyrim holds it still
    inline constexpr std::uint8_t kShotStealthStab = 4;  // v38: the stealth kill's stab frame: Skyrim kills target
    inline constexpr std::uint8_t kShotSpread = 0x1;  // ShotEvent.flags: a shotgun's shot, which Skyrim fans out into its pellets (Damage::Pellets)
    inline constexpr std::uint8_t kShotFirstPerson = 0x2;  // fired from San Andreas's first-person camera (the scopes)
    inline constexpr std::uint8_t kShotVehicleGun = 0x4;   // v26: fired by the vehicle CJ drives (the Hunter's guns): Skyrim puts San Andreas's gunflash at origin

    // Payload of a Shot message (v13): San Andreas fired, Skyrim decides what it hit.
    struct ShotEvent
    {
        std::uint32_t handover;      // InputState.handover the origin belongs to
        std::uint8_t  weaponType;    // San Andreas's eWeaponType
        std::uint8_t  kind;          // kShot*
        std::uint8_t  skill;         // the skill level it was fired at: 0 poor, 1 gangster, 2 hitman
        std::uint8_t  flags;         // kShotSpread, kShotFirstPerson, kShotVehicleGun
        std::uint32_t strike;        // melee: counts CJ's blows; a blow hits each actor once, the chainsaw keeps cutting
        float         damage;        // San Andreas's damage for it (a shotgun's: per pellet), in its health points (weapon.dat, melee.dat)
        float         origin[3];     // where it starts (melee: the blow's centre), relative to InputState.anchor, Skyrim units
        float         direction[3];  // unit vector; melee: the way CJ faces
        float         range;         // Skyrim units: how far a bullet reaches; melee: the blow's radius
        std::uint32_t target;        // v38, kShotStealthGrab and kShotStealthStab: the victim's form id (its proxy's id); 0 otherwise
        std::uint8_t  shooter;       // v39: 0 CJ, 1 to kCrewMax a homie (his crew slot plus one)
        std::uint8_t  reserved0[3];
        std::uint32_t reserved[3];
    };

    inline constexpr std::uint8_t  kProjectileBurst = 0x1;  // ProjectileEvent.flags: San Andreas had no room to throw it, it goes off where it is
    inline constexpr std::uint8_t  kProjectileCannon = 0x2;  // v26: the Rhino's shell: Skyrim puts San Andreas's tank_fire (smoke and flash) at origin
    inline constexpr std::uint32_t kProjectilePartMax = 2;  // parts of a projectile's model sent with it

    // Payload of a Projectile message (v15): San Andreas launched it (CProjectileInfo::AddProjectile) and
    // dropped its own; Skyrim flies it, draws it and blows it up. From v17 a satchel charge (39) goes the same
    // way and sticks where it lands, and weaponType 40 (the detonator) is no projectile but CJ pressing it:
    // Skyrim blows every satchel he has out (only handover and id count).
    struct ProjectileEvent
    {
        std::uint32_t handover;     // InputState.handover the origin belongs to
        std::uint8_t  weaponType;   // San Andreas's projectile type: 16 grenade, 17 tear gas, 18 Molotov, 19 rocket, 20 heat seeker, 39 satchel; 40 detonation
        std::uint8_t  flags;        // kProjectileBurst, kProjectileCannon
        std::uint8_t  partCount;    // parts of its model in parts, 0 when it has none to draw
        std::uint8_t  reserved0;
        std::uint32_t model;        // ModelChunkHeader.model to draw it with (a kSkinModelWeapon), 0 for none
        std::uint32_t fuseMs;       // milliseconds until it goes off by itself (a grenade's fuse, a rocket's reach), 0 for never
        float         origin[3];    // where it starts, relative to InputState.anchor, Skyrim units
        float         velocity[3];  // Skyrim units a second
        float         rotation[4];  // its orientation, a unit quaternion x, y, z, w
        BodyBone      parts[kProjectilePartMax];  // each part of the model relative to the projectile
        std::uint32_t id;           // San Andreas's number for it, which an Effect names when it is over
        std::uint32_t reserved[3];
    };

    enum class EffectKind : std::uint8_t
    {
        ProjectileGone = 1,  // projectile `projectile` went off or is gone: San Andreas drops what it kept of it (a rocket's sound)
        Explosion = 2,       // a blast at `at`: San Andreas's explosion sound
        Fire = 3,            // fire on the ground at `at` for `seconds`: San Andreas's own (its crackle; CJ catches fire walking into it)
        BurnCj = 4,          // CJ was caught in fire: San Andreas sets him alight (his scream, the burn)
        KnockCj = 5,         // v22: a blow knocked the player down in Skyrim (a giant's club): San Andreas throws CJ away from `at` at `seconds` metres a second, with its own fall and get-up (protocol/cpp/knock.h)
        HitVehicle = 6,      // v31: one of Skyrim's attacks hit CJ's vehicle at `at`: San Andreas takes `seconds` off its health; weaponType is the attack (VehicleHits::Attack, protocol/cpp/vehicle_hits.h)
    };

    // Payload of an Effect message (v15).
    struct EffectEvent
    {
        std::uint32_t handover;    // InputState.handover `at` belongs to
        std::uint8_t  kind;        // EffectKind
        std::uint8_t  weaponType;  // the projectile type it came from (16 grenade .. 20 heat seeker, 39 satchel), 0 for none
        std::uint16_t reserved0;
        std::uint32_t projectile;  // ProjectileEvent.id, ProjectileGone only
        float         at[3];       // relative to InputState.anchor, Skyrim units
        float         seconds;     // Fire only
        std::uint32_t reserved1;
    };

    inline constexpr std::uint8_t kCheatOn = 0x1;  // CheatCommand.flags (v20): a toggle is on (a one-shot cheat always has it)

    // Payload of a Cheat message (v20): San Andreas's own cheat, found in its tables by its key. One with a function
    // (CCheat::m_aCheatFunctions) runs it when kCheatOn is set; one without is a toggle, set to kCheatOn.
    struct CheatCommand
    {
        std::uint32_t key;       // San Andreas's key of the code (CCheat::m_aCheatHashKeys, protocol/cpp/cheats.h)
        std::uint8_t  cheat;     // San Andreas's eCheats index it should be at; the key decides
        std::uint8_t  flags;     // kCheatOn
        std::uint16_t reserved;
    };

    // What a pickup is (v27, protocol/cpp/pickups.h): San Andreas's model for it and what it gives.
    enum class PickupKind : std::uint8_t
    {
        None = 0,
        Health = 1,     // the heart: full health
        Armour = 2,     // full armour
        Parachute = 3,  // the parachute, in CJ's hands
        Weapon = 4,     // a weapon (`weapon`) with its ammo
        Money = 5,      // a wad of money: Skyrim's gold
        Jetpack = 6,    // the jetpack, put on
    };

    enum class PickupCommandKind : std::uint8_t
    {
        Model = 1,      // build and send the model of `pickup` (`weapon` for a weapon); a PickupEvent Model names it
        Collected = 2,  // CJ took one: San Andreas plays its sound, puts the jetpack on him and the parachute in his hands
    };

    // Payload of a PickupCommand message (v27).
    struct PickupCommand
    {
        std::uint8_t  kind;    // PickupCommandKind
        std::uint8_t  pickup;  // PickupKind
        std::uint8_t  weapon;  // San Andreas's eWeaponType, a weapon's
        std::uint8_t  reserved0;
        std::uint32_t reserved[3];
    };

    enum class PickupEventKind : std::uint8_t
    {
        Model = 1,    // the model of `pickup` (`weapon`) comes as ModelChunks under `model`, its parts in `parts`
        Dropped = 2,  // San Andreas made a pickup of its own (the jetpack CJ took off) at `at` and dropped it: Skyrim keeps it
    };

    inline constexpr std::uint32_t kPickupPartMax = 4;  // parts of a pickup's model sent with it (the jetpack has 3)

    // Payload of a PickupEvent message (v27).
    struct PickupEvent
    {
        std::uint32_t handover;   // InputState.handover `at` belongs to (Dropped)
        std::uint8_t  kind;       // PickupEventKind
        std::uint8_t  pickup;     // PickupKind
        std::uint8_t  weapon;     // San Andreas's eWeaponType, a weapon's
        std::uint8_t  partCount;  // parts of the model in parts (Model)
        std::uint32_t model;      // ModelChunkHeader.model (a kSkinModelWeapon), Model only
        std::uint32_t amount;     // a weapon's ammo, a wad's money (Dropped)
        float         at[3];      // where it is, relative to InputState.anchor, Skyrim units (Dropped)
        BodyBone      parts[kPickupPartMax];  // each part of the model relative to the pickup (Model)
        std::uint32_t reserved;
    };

    inline constexpr std::uint8_t kImpactHeavy = 0x1;  // ImpactEvent.flags (v28): it hit a heavy one (kProxyHeavy) that stopped it (RunOver::IsWall)
    inline constexpr std::uint8_t kImpactBike = 0x2;   // CJ was on a bike or a bicycle

    // Payload of an Impact message (v28): CJ's vehicle hit a proxy hard enough to hurt.
    struct ImpactEvent
    {
        std::uint32_t handover;      // InputState.handover `at` belongs to
        std::uint32_t id;            // ActorProxy.id
        float         speed;         // how fast they closed, metres a second
        std::uint8_t  flags;         // kImpact*
        std::uint8_t  reserved0;
        std::uint16_t vehicleModel;  // San Andreas's model id of CJ's vehicle
        float         at[3];         // where they touched, relative to InputState.anchor, Skyrim units
        float         push[3];       // the velocity the hit gives the actor, Skyrim units a second (zero for a wall, kImpactHeavy)
        float         damage;        // San Andreas's damage for it, its health points (RunOver::ImpactDamage)
        std::uint32_t reserved1;
    };

    // Payload of a FrontendSound message (v30): San Andreas plays one of its HUD sounds
    // (CAudioEngine::ReportFrontendAudioEvent), if it is one of HudSounds::Sound.
    struct FrontendSoundCommand
    {
        std::uint8_t  event;  // San Andreas's eAudioEvents, an AE_FRONTEND_* one
        std::uint8_t  reserved0;
        std::uint16_t reserved1;
    };

    // Payload: this header, then size bytes of a model blob starting at offset. Chunks of one model
    // arrive in order; offset 0 starts a model.
    struct ModelChunkHeader
    {
        std::uint32_t model;      // id, new for every model San Andreas sends
        std::uint32_t totalSize;  // the whole blob
        std::uint32_t offset;
        std::uint32_t size;
    };

    // The model blob (v5, protocol/cpp/skin_model.h): SkinModelHeader, boneCount uint32 bone ids
    // (San Andreas's node ids, for the logs), the textures (SkinTexture + width * height RGBA8
    // bytes, top row first), then the meshes (SkinMesh + vertexCount SkinVertex + indexCount uint16
    // triangle indices).
    inline constexpr std::uint32_t kSkinTextureRgba8 = 1;
    inline constexpr std::uint32_t kSkinMeshCutout = 0x1;  // alpha tested
    inline constexpr std::uint32_t kSkinMeshBlend = 0x2;   // alpha blended
    inline constexpr std::uint32_t kSkinMeshAdditive = 0x4;  // with kSkinMeshBlend: added onto what's behind (Skyrim's own sprites only)
    // A vehicle lamp's mesh (one of the lights texture's materials): its BodyLights kLight* bit, shifted. Skyrim draws it
    // lit while that lamp burns. Added in v36's lights without a bump: an older Skyrim leaves these bits alone.
    inline constexpr std::uint32_t kSkinMeshLampShift = 4;
    inline constexpr std::uint32_t kSkinMeshLamp = 0xF0;
    inline constexpr std::uint32_t kSkinModelBody = 0;     // SkinModelHeader.kind: a ped (CJ)
    inline constexpr std::uint32_t kSkinModelVehicle = 1;  // v6: a vehicle, its parts as bones
    inline constexpr std::uint32_t kSkinModelWeapon = 2;   // v12: a weapon in CJ's hand, its parts as bones, bounded like CJ

    struct SkinModelHeader
    {
        char          name[32];
        std::uint32_t textureCount;
        std::uint32_t meshCount;
        std::uint32_t boneCount;
        std::uint32_t kind;  // kSkinModel* (v6)
    };

    struct SkinTexture
    {
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t format;  // kSkinTextureRgba8
        std::uint32_t reserved;
    };

    struct SkinMesh
    {
        std::int32_t  texture;  // index into the textures, -1 = none
        std::uint32_t vertexCount;
        std::uint32_t indexCount;
        std::uint32_t flags;     // kSkinMesh*
        std::uint8_t  color[4];  // RGBA, multiplies the texture
        std::uint32_t litTexture;  // a lamp's mesh (kSkinMeshLamp): 1 + the texture it shows while its lamp burns (the lights-on
                                   // texture), 0 for none. A reserved field before; an older Skyrim ignores it
    };

    // Bind pose, Skyrim axes and units; triangles wind counterclockwise seen from outside.
    struct SkinVertex
    {
        float        position[3];
        float        normal[3];
        float        uv[2];
        std::uint8_t bones[4];  // BodyState.bones indices
        float        weights[4];
    };

#pragma pack(pop)

    // Frozen header layout. Never change these.
    static_assert(sizeof(PeerInfo) == 32);
    static_assert(offsetof(PeerInfo, pid) == 4);
    static_assert(offsetof(PeerInfo, heartbeat) == 8);
    static_assert(sizeof(LinkHeader) == 128);
    static_assert(offsetof(LinkHeader, headerSize) == 4);
    static_assert(offsetof(LinkHeader, mappingSize) == 8);
    static_assert(offsetof(LinkHeader, creatorVersion) == 12);
    static_assert(offsetof(LinkHeader, peers) == 16);
    // Heartbeats are 64-bit atomics on both sides, so they must sit on 8-byte boundaries.
    static_assert((offsetof(LinkHeader, peers) + offsetof(PeerInfo, heartbeat)) % 8 == 0);
    static_assert((offsetof(LinkHeader, peers) + sizeof(PeerInfo) + offsetof(PeerInfo, heartbeat)) % 8 == 0);

    // Slots. Doubles sit on 8-byte boundaries in the mapping.
    static_assert(sizeof(InputState) == 136);
    static_assert(offsetof(InputState, sky) == 115);
    static_assert(offsetof(InputState, minuteOfDay) == 124);
    static_assert(offsetof(InputState, world) == 126);
    static_assert(offsetof(InputState, mouseX) == 8);
    static_assert(offsetof(InputState, mouseY) == 16);
    static_assert(offsetof(InputState, moveX) == 24);
    static_assert(offsetof(InputState, buttons) == 32);
    static_assert(offsetof(InputState, handover) == 36);
    static_assert(offsetof(InputState, heading) == 40);
    static_assert(offsetof(InputState, anchor) == 44);
    static_assert(offsetof(InputState, spawnModel) == 56);
    static_assert(offsetof(InputState, spawnCount) == 58);
    static_assert(offsetof(InputState, radioNext) == 60);
    static_assert(offsetof(InputState, radioPrev) == 62);
    static_assert(offsetof(InputState, sceneOffset) == 64);
    static_assert(offsetof(InputState, sceneHeading) == 76);
    static_assert(offsetof(InputState, shoutCount) == 80);
    static_assert(offsetof(InputState, carModel) == 82);
    static_assert(offsetof(InputState, insultCount) == 84);
    static_assert(offsetof(InputState, swearCount) == 90);
    static_assert(offsetof(InputState, carColours) == 86);
    static_assert(offsetof(InputState, carOffset) == 92);
    static_assert(offsetof(InputState, carHeading) == 104);
    static_assert(offsetof(InputState, lineCount) == 108);
    static_assert(offsetof(InputState, lineKind) == 110);
    static_assert(offsetof(InputState, spawnFlags) == 111);
    static_assert(offsetof(InputState, cueCount) == 112);
    static_assert(offsetof(InputState, cue) == 114);
    static_assert(offsetof(InputState, stealthKillCount) == 116);
    static_assert(offsetof(InputState, shopLeaveCount) == 122);
    static_assert(offsetof(InputState, tuneCount) == 131);
    static_assert(offsetof(InputState, tuneArg) == 133);
    static_assert(sizeof(InputSlot) == 144);
    static_assert(sizeof(WeaponEntry) == 8);
    static_assert(sizeof(WeaponCommand) == 8 + kWeaponSlotCount * sizeof(WeaponEntry) + 24);
    static_assert(offsetof(WeaponCommand, skills) == 112);
    static_assert(sizeof(ShotEvent) == 64);
    static_assert(offsetof(ShotEvent, damage) == 12);
    static_assert(offsetof(ShotEvent, origin) == 16);
    static_assert(offsetof(ShotEvent, direction) == 28);
    static_assert(offsetof(ShotEvent, range) == 40);
    static_assert(offsetof(ShotEvent, shooter) == 48);
    static_assert(sizeof(ProjectileEvent) == 128);
    static_assert(offsetof(ProjectileEvent, model) == 8);
    static_assert(offsetof(ProjectileEvent, origin) == 16);
    static_assert(offsetof(ProjectileEvent, velocity) == 28);
    static_assert(offsetof(ProjectileEvent, rotation) == 40);
    static_assert(offsetof(ProjectileEvent, parts) == 56);
    static_assert(offsetof(ProjectileEvent, id) == 112);
    static_assert(sizeof(EffectEvent) == 32);
    static_assert(sizeof(CheatCommand) == 8);
    static_assert(sizeof(VehicleCommand) == 40);
    static_assert(offsetof(VehicleCommand, upgrades) == 8);
    static_assert(offsetof(CheatCommand, cheat) == 4);
    static_assert(sizeof(PickupCommand) == 16);
    static_assert(sizeof(PickupEvent) == 144);
    static_assert(offsetof(PickupEvent, model) == 8);
    static_assert(offsetof(PickupEvent, at) == 16);
    static_assert(offsetof(PickupEvent, parts) == 28);
    static_assert(sizeof(FrontendSoundCommand) == 4);
    static_assert(offsetof(EffectEvent, projectile) == 8);
    static_assert(offsetof(EffectEvent, at) == 12);
    static_assert(offsetof(EffectEvent, seconds) == 24);
    static_assert(sizeof(PlayerState) == 280);
    static_assert(offsetof(PlayerState, vehicleUpgrades) == 248);
    static_assert(offsetof(PlayerState, offset) == 8);
    static_assert(offsetof(PlayerState, velocity) == 20);
    static_assert(offsetof(PlayerState, heading) == 32);
    static_assert(offsetof(PlayerState, viewHeading) == 36);
    static_assert(offsetof(PlayerState, viewPitch) == 40);
    static_assert(offsetof(PlayerState, handover) == 44);
    static_assert(offsetof(PlayerState, radioStation) == 48);
    static_assert(offsetof(PlayerState, vehicleModel) == 50);
    static_assert(offsetof(PlayerState, vehicleColours) == 52);
    static_assert(offsetof(PlayerState, vehicleOffset) == 56);
    static_assert(offsetof(PlayerState, vehicleHeading) == 68);
    static_assert(offsetof(PlayerState, damage) == 72);
    static_assert(offsetof(PlayerState, character) == 76);
    static_assert(offsetof(PlayerState, weaponType) == 80);
    static_assert(offsetof(PlayerState, weaponSlot) == 81);
    static_assert(offsetof(PlayerState, weaponFlags) == 82);
    static_assert(offsetof(PlayerState, shots) == 84);
    static_assert(offsetof(PlayerState, cameraMode) == 86);
    static_assert(offsetof(PlayerState, ammoStyle) == 87);
    static_assert(offsetof(PlayerState, muzzle) == 88);
    static_assert(offsetof(PlayerState, crosshair) == 112);
    static_assert(offsetof(PlayerState, loadout) == 120);
    static_assert(offsetof(PlayerState, skills) == 224);
    static_assert(offsetof(PlayerState, aimRadius) == 246);
    static_assert(sizeof(PlayerSlot) == 304);
    static_assert(sizeof(AudioState) == 32);
    static_assert(sizeof(AudioSlot) == 64);
    static_assert(sizeof(BodyBone) == 28);
    static_assert(sizeof(BodyFx) == 56);
    static_assert(offsetof(BodyFx, along) == 24);
    static_assert(offsetof(BodyFx, ground) == 48);
    static_assert(offsetof(BodyFx, gas) == 52);
    static_assert(sizeof(BodyLights) == 16);
    static_assert(sizeof(BodyState) == 64 + kBodyBoneMax * 28 + 36 + 56 + 4 + kSeatMax * 28 + 28 + 24 + 16);
    static_assert(offsetof(BodyState, lights) == 64 + kBodyBoneMax * 28 + 96 + kSeatMax * 28 + 28 + 24);
    static_assert(offsetof(BodyState, fx) == 64 + kBodyBoneMax * 28 + 36);
    static_assert(offsetof(BodyState, seatCount) == 64 + kBodyBoneMax * 28 + 36 + 56);
    static_assert(offsetof(BodyState, seats) == 64 + kBodyBoneMax * 28 + 96);
    static_assert(offsetof(BodyState, vehicleFrame) == 64 + kBodyBoneMax * 28 + 96 + kSeatMax * 28);
    static_assert(offsetof(BodyState, boxMin) == 64 + kBodyBoneMax * 28 + 96 + kSeatMax * 28 + 28);
    static_assert(offsetof(BodyState, cameraUp) == 64 + kBodyBoneMax * 28);
    static_assert(offsetof(BodyState, health) == 64 + kBodyBoneMax * 28 + 12);
    static_assert(offsetof(BodyState, engine) == 64 + kBodyBoneMax * 28 + 16);
    static_assert(offsetof(BodyState, hiddenParts) == 64 + kBodyBoneMax * 28 + 28);
    static_assert(offsetof(BodyState, feet) == 24);
    static_assert(offsetof(BodyState, cameraFov) == 60);
    static_assert(offsetof(BodyState, bones) == 64);
    static_assert(sizeof(BodySlot) == 2112);
    static_assert(sizeof(ActorProxy) == 64);
    static_assert(offsetof(ActorProxy, a) == 8);
    static_assert(offsetof(ActorProxy, radius) == 32);
    static_assert(offsetof(ActorProxy, velocity) == 40);
    static_assert(sizeof(ProxyState) == 16 + kProxyMax * 64);
    static_assert(sizeof(ProxySlot) == 1088);
    static_assert(sizeof(ImpactEvent) == 48);
    static_assert(offsetof(ImpactEvent, at) == 16);
    static_assert(offsetof(ImpactEvent, push) == 28);
    static_assert(offsetof(ImpactEvent, damage) == 40);
    static_assert(sizeof(RingHeader) == 64);
    static_assert(offsetof(RingHeader, head) == 8);
    static_assert(offsetof(RingHeader, tail) == 32);
    static_assert(sizeof(MessageHeader) == 8);
    static_assert(offsetof(MessageHeader, size) == 4);
    static_assert(sizeof(CollisionChunkHeader) == 40);
    static_assert(offsetof(CollisionChunkHeader, origin) == 16);
    static_assert(offsetof(CollisionChunkHeader, vertexCount) == 28);
    static_assert(offsetof(CollisionChunkHeader, indexCount) == 32);
    static_assert(sizeof(ModelChunkHeader) == 16);
    static_assert(sizeof(SkinModelHeader) == 48);
    static_assert(sizeof(SkinTexture) == 16);
    static_assert(sizeof(SkinMesh) == 24);
    static_assert(sizeof(SkinVertex) == 52);
    static_assert(offsetof(SkinVertex, bones) == 32);

    // Section layout follows from the struct sizes.
    static_assert(kOffsetInputSlot == kOffsetHeader + sizeof(LinkHeader));
    static_assert(kOffsetPlayerSlot == kOffsetInputSlot + sizeof(InputSlot));
    static_assert((kOffsetInputSlot + offsetof(InputSlot, value) + offsetof(InputState, mouseX)) % 8 == 0);
    static_assert(kOffsetAudioSlot == kOffsetPlayerSlot + sizeof(PlayerSlot));
    static_assert(kOffsetAudioSlot % 64 == 0);
    static_assert(kOffsetBodySlot == kOffsetAudioSlot + sizeof(AudioSlot));
    static_assert(kOffsetBodySlot % 64 == 0);
    static_assert(kOffsetVehicleSlots == kOffsetBodySlot + sizeof(BodySlot));
    static_assert(kOffsetWeaponSlots == kOffsetVehicleSlots + kVehicleMax * sizeof(BodySlot));
    static_assert(kOffsetWeaponSlots % 64 == 0);
    static_assert(kOffsetGearSlot == kOffsetWeaponSlots + kWeaponHandMax * sizeof(BodySlot));
    static_assert(kOffsetProxySlot == kOffsetGearSlot + sizeof(BodySlot));
    static_assert(kOffsetProxySlot % 64 == 0);
    static_assert(kOffsetRingToSanAndreas == kOffsetProxySlot + sizeof(ProxySlot));
    static_assert(kOffsetRingToSanAndreas % 64 == 0);
    static_assert(kOffsetRingToSkyrim == kOffsetRingToSanAndreas + sizeof(RingHeader) + kRingToSanAndreasCapacity);
    static_assert(kOffsetCrewInput == kOffsetRingToSkyrim + sizeof(RingHeader) + kRingToSkyrimCapacity);
    static_assert(kOffsetCrewInput % 64 == 0);
    static_assert(sizeof(CrewMember) == 48);
    static_assert(offsetof(CrewMember, feet) == 8);
    static_assert(offsetof(CrewMember, aim) == 24);
    static_assert(offsetof(CrewMember, seat) == 36);
    static_assert(sizeof(CrewInput) == 16 + kCrewMax * 48);
    static_assert(sizeof(CrewInputSlot) == 1216);
    static_assert(kOffsetCrewSlots == kOffsetCrewInput + sizeof(CrewInputSlot));
    static_assert(sizeof(CrewBody) == 8 + 2 * sizeof(BodyState));
    static_assert(sizeof(CrewSlot) == 4224);
    static_assert(sizeof(CrewSlot) % 64 == 0);
    static_assert(kOffsetRiderPose == kOffsetCrewSlots + kCrewMax * sizeof(CrewSlot));
    static_assert(sizeof(RiderJoint) == 40);
    static_assert(offsetof(RiderJoint, joint) == 28);
    static_assert(sizeof(RiderPose) == 32 + kRiderJointMax * 40);
    static_assert(offsetof(RiderPose, joints) == 32);
    static_assert(sizeof(RiderPoseSlot) == 1024);
    static_assert(kOffsetRiderPose % 64 == 0);
    static_assert(kMappingSize == kOffsetRiderPose + sizeof(RiderPoseSlot));
    static_assert((kRingToSanAndreasCapacity & (kRingToSanAndreasCapacity - 1)) == 0);
    static_assert((kRingToSkyrimCapacity & (kRingToSkyrimCapacity - 1)) == 0);
}
