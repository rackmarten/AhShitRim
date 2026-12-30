#include "player/PlayerSync.h"

#include "Ini.h"
#include "ini_text.h"
#include "anchor.h"
#include "audio/SaAudio.h"
#include "body/ModelView.h"
#include "body/SceneLights.h"
#include "body.h"
#include "camera.h"
#include "cheats.h"
#include "cleo_scripts.h"
#include "collision/CollisionSampler.h"
#include "debug/HitTest.h"
#include "debug/LoadTest.h"
#include "debug/StreamTest.h"
#include "cosave.h"
#include "hud/Overlay.h"
#include "hud/SaHud.h"
#include "hud/SkyrimMessages.h"
#include "hud/WorldMap.h"
#include "input.h"
#include "knock.h"
#include "look_sensitivity.h"
#include "pad.h"
#include "pad_cheats.h"
#include "pickups.h"
#include "settle.h"
#include "wanted.h"
#include "link/LinkService.h"
#include "player/Activation.h"
#include "player/AmmuNation.h"
#include "player/Arms.h"
#include "player/Chatter.h"
#include "player/DebugMenu.h"
#include "player/CheatCodes.h"
#include "player/CombatBalance.h"
#include "player/People.h"
#include "player/Police.h"
#include "player/GunRewards.h"
#include "player/Respawns.h"
#include "player/Turf.h"
#include "player/LockOn.h"
#include "player/Looting.h"
#include "player/Missions.h"
#include "player/Conversation.h"
#include "player/Particles.h"
#include "player/CarHits.h"
#include "player/Hitboxes.h"
#include "player/Projectiles.h"
#include "player/Riders.h"
#include "player/GarageSync.h"
#include "player/Homies.h"
#include "player/Shots.h"
#include "player/Shouting.h"
#include "player/StealthKills.h"
#include "player/VehicleFx.h"
#include "player/Headlights.h"
#include "player/Vitals.h"
#include "player/WorldPickups.h"
#include "player/WardrobeSync.h"
#include "standing.h"
#include "pose.h"
#include "power/KeepAwake.h"
#include "scene.h"
#include "vehicle_kinds.h"
#include "weapons.h"

#include <bitset>

namespace AhShitRim::PlayerSync
{
    namespace
    {
        // Main thread only: the input and menu sinks and the Update hook all run there.
        struct State
        {
            bool           owned = false;
            bool           linkUp = false;  // the link was up last frame
            bool           linkSeen = false;  // and it has been up at some time this run
            std::uint32_t  handover = 0;
            float          heading = 0.0f;   // the player's heading when the handover started, or the last re-anchor
            RE::NiPoint3   anchor;           // the player's position then
            bool           reanchoring = false;  // re-anchored, and CJ isn't drawn there yet: the player's 3D stays hidden
            bool           positioned = false;   // Skyrim positioned the player (PositionPlayerEvent) since the last anchor
            bool           placing = false;      // Place is moving the player for CJ: not Skyrim positioning it
            RE::NiPoint3   lastPlaced;
            RE::TESObjectCELL* cell = nullptr;
            Scene::Control control = Scene::Control::Cj;  // who moves the player this frame
            Scene::Dash    dash;  // a shout carrying the player (Whirlwind Sprint)
            float          voiceRecovery = 0.0f;  // the player's shout cooldown last frame
            RE::FormID     seatLogged = 0;        // the furniture whose seat was last logged
            std::uint16_t  shoutCount = 0;
            bool           wasThirdPerson = false;
            Cosave::Record resume;               // what a loaded save held
            bool           resumePending = false;  // it had San Andreas on the player: take it again once the game is up
            Settle::Gate   settle;                 // and has been normal for a moment (Settle::kSeconds)
            Cosave::Car    carRequest;           // the saved car, sent along with the handover that resumes
            bool           carForNext = false;
            std::uint32_t  carHandover = 0;      // the handover the car request belongs to
            bool           sneak = false;     // what we last told Skyrim; its own flag can drop on its own
            int            sneakResend = 0;   // frames until a sneak event the graph ignored is sent again
            std::uint32_t  inputFrame = 0;
            Input::Builder input;
            std::bitset<256> debugKeys;  // held by the hit test (DebugKey), not by the keyboard
            Protocol::BodyState drawnPose{};  // the hit test's: CJ as DrawCj drew him (DebugDrawn)
            bool                drawnThisFrame = false;
            Body::Interpolator body;      // CJ's skeleton and San Andreas's camera, smoothed
            Body::Interpolator vehicles[Protocol::kVehicleMax];  // each vehicle's parts, smoothed
            Body::Follow       vehicleFollow[Protocol::kVehicleMax];  // each drawn at CJ's moment (bodyTime)
            double             bodyTime = 0.0;    // the moment on San Andreas's clock CJ was drawn at this frame
            bool               haveBodyTime = false;
            struct Drawn
            {
                bool          on = false;
                RE::NiPoint3  position;
                float         heading = 0.0f;
                std::uint32_t model = 0;
                float         rotation[4] = { 0.0f, 0.0f, 0.0f, 1.0f };  // its frame (BodyState.vehicleFrame), for the test kit's asr.drive
            };
            Drawn          vehiclesDrawn[Protocol::kVehicleMax];  // where each was drawn last (the test kit's cameras)
            Body::Interpolator gear;      // v19: the jetpack or the parachute on CJ, smoothed
            Body::Follow       gearFollow;  // drawn at CJ's moment (bodyTime), as the vehicles are
            VehicleKinds::DevPicker devPicker;  // v19: what ' spawns, ; steps through it
            bool           devKeys = true;      // [Debug] VehicleKeys
            WaitPress      lastWait;            // the last / press, for the test kit
            bool           playerHidden = false;  // we culled the player's own 3D for CJ's
            RE::NiAVObject* culledRoot[2] = {};   // third- and first-person roots this culled
            std::vector<RE::NiPointer<RE::BSGeometry>> culledShapes;  // and their shapes
            float          savedFov = 0.0f;       // Skyrim's field of view before San Andreas's, 0 = not changed
            bool           cameraParentLogged = false;
            Camera::Matrix cameraOffset{};          // Skyrim's camera node on top of the player's angles, from the last frame without a menu
            bool           haveCameraOffset = false;
            bool           cameraAxes = false;      // the offset is only Skyrim's own axes (Camera::AxesOf)
            bool           cjLogged = false;      // logged the first frame CJ was drawn this handover
            bool           shopActivate = false;  // E pressed while Ammu-Nation or the \ menu is open, for its next frame
            std::uint32_t  menuKey = Input::kDikBackslash;  // [Menu] Key: the \ menu's, a DirectInput scan code
            bool           padChord = false;      // L3 and R3 held together: the pad's way to the menu
            bool           menuWasOpen = false;   // the \ menu was open at the last Publish
            std::uint32_t  menuGate = 0;          // buttons held when it closed: kept from San Andreas until let go (F that closes it must not get CJ out)
            Knock::Down    down;                  // the player knocked down (ragdolled) in Skyrim, and for how long
            Knock::Skeleton skeleton;             // its skeleton left behind in its ragdoll after it's up again
            Scene::CraftingWatch crafting;        // the player on a crafting station with no crafting menu
            bool           standing = false;      // CJ stands (Standing::Stands), so the player does too
            Pad::Mapper    pad;                   // the gamepad (DESIGN.md, Controller), from Skyrim's own gamepad events
            Pad::Look      padLook;               // [Input] PadLookSpeed, PadAimSpeed, PadInvertY
            RE::Setting*   mouseSensitivity = nullptr;  // Skyrim's look sensitivity, read live: CJ's camera follows it
            RE::Setting*   padSensitivity = nullptr;
            LookSensitivity::Range mouseRange = LookSensitivity::kMouseRange;  // its sliders' ends
            LookSensitivity::Range padRange = LookSensitivity::kPadRange;
            bool           padOn = true;          // [Input] Pad
            bool           padLast = false;       // the pad was the last thing used: the help box names its buttons
            std::chrono::steady_clock::time_point padTime{};  // the last pad update, for Back's hold in real time
            bool           gunLock = false;       // the pad's gun lock holds someone (LockOn): the d-pad shifts it
            PadCheats::Buttons padCheats;         // San Andreas's console cheat sequences, as the pad's presses come
            Pad::HoldGate  tweenGate;             // B held: Skyrim's tween menu, while CJ has the player
            Pad::HoldGate  shoutGate;             // RB held: Skyrim's Shout, while CJ has the player on foot
            int            padCheatsDone = 0;     // console sequences finished, for the hit test
            int            padShift = 0;          // the d-pad's left or right for the gun lock, for LockOn's next frame

            // Per-second stats while owned.
            float         statTime = 0.0f;
            int           frames = 0;
            int           placed = 0;
            int           newPoses = 0;
            int           drawn = 0;
            std::uint32_t lastPoseFrame = 0;

            std::optional<DebugInput> debugInput;    // the test kit's held input (DebugHold)
            std::optional<std::chrono::steady_clock::time_point> crouchedAt;  // CJ last seen crouching (SinceCrouched)
            std::optional<std::pair<RE::NiPoint3, float>> debugCj;  // CJ's feet in Skyrim's world and his heading, from the last pose (DebugCj)
            std::function<void()>     debugFrame;    // the test kit's (SetDebugFrameHook)
            std::chrono::steady_clock::time_point debugInputUntil;  // and when it lets go unless held again
            DebugVehicleHook          debugVehicle;  // and its look at the vehicles drawn
        } state;

        void UpdatePad(RE::PlayerCharacter* a_player);  // the gamepad's frame, below its menu hooks

        double NowMs()
        {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        // Skyrim's look sensitivity now (its Settings, Controls, Look Sensitivity), along its slider: the scale for CJ's look
        // counts, San Andreas's own speed at the slider's middle (look_sensitivity.h).
        double LookScale(RE::Setting* a_setting, bool a_pad)
        {
            const float live = a_setting ? a_setting->GetFloat() : 0.0f;
            return LookSensitivity::Scale(live, a_pad ? state.padRange : state.mouseRange);
        }

        // A slider's ends, from Skyrim.ini's settings (or SkyrimPrefs.ini's), else the ones Skyrim SE ships with.
        LookSensitivity::Range LookRange(const char* a_min, const char* a_max, LookSensitivity::Range a_fallback)
        {
            auto find = [](const char* a_name) -> RE::Setting* {
                auto* ini = RE::INISettingCollection::GetSingleton();
                auto* setting = ini ? ini->GetSetting(a_name) : nullptr;
                if (!setting) {
                    auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
                    setting = prefs ? prefs->GetSetting(a_name) : nullptr;
                }
                return setting;
            };
            auto* min = find(a_min);
            auto* max = find(a_max);
            if (!min || !max) {
                return a_fallback;
            }
            return LookSensitivity::Checked({ min->GetFloat(), max->GetFloat() }, a_fallback);
        }

        // The look sliders' live values written into SkyrimPrefs.ini itself (the prefs collection's own file, its [Controls]),
        // the rest of the file as it was. Skyrim's WriteAllSettings, called here, left the file untouched (a test session:
        // its date and both values stayed), so the move to the middle lasted only until Skyrim quit. False when it can't.
        // a_to: write the result there instead (the test kit's copy), the player's file only read.
        bool WriteLookPrefs(const std::filesystem::path* a_to = nullptr)
        {
            auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
            if (!prefs || !prefs->subKey[0]) {
                SKSE::log::warn("player sync: no SkyrimPrefs.ini path to write the look sliders to");
                return false;
            }
            // The collection's own path; relative, it's beside SKSE's log folder (My Games\Skyrim Special Edition).
            std::filesystem::path path(prefs->subKey);
            if (path.is_relative()) {
                const auto logs = SKSE::log::log_directory();
                if (!logs) {
                    SKSE::log::warn("player sync: SkyrimPrefs.ini's path ({}) is relative and there's no log folder to find it by", prefs->subKey);
                    return false;
                }
                path = logs->parent_path() / path.filename();
            }
            std::string text;
            if (std::ifstream in(path, std::ios::binary); in) {
                text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            if (text.empty()) {
                SKSE::log::warn("player sync: {} is missing or empty: the look sliders aren't written to it", path.string());
                return false;
            }
            for (auto [setting, name] : { std::pair{ state.mouseSensitivity, LookSensitivity::kMouseSetting },
                     std::pair{ state.padSensitivity, LookSensitivity::kPadSetting } }) {
                if (!setting) {
                    continue;
                }
                const std::string_view full(name);  // "fMouseHeadingSensitivity:Controls"
                const auto             colon = full.find(':');
                text = IniText::WithValue(text, full.substr(colon + 1), full.substr(0, colon), std::format("{:.4f}", setting->GetFloat()));
            }
            if (a_to) {
                path = *a_to;
            }
            // Written beside it first, then put in its place: a crash or a full disk midway never leaves the player's
            // SkyrimPrefs.ini cut short.
            auto temp = path;
            temp += ".ahshitrim.tmp";
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                out << text;
                if (!out.flush()) {
                    SKSE::log::warn("player sync: couldn't write the look sliders to {}", temp.string());
                    std::error_code ignored;
                    std::filesystem::remove(temp, ignored);
                    return false;
                }
            }
            std::error_code error;
            std::filesystem::rename(temp, path, error);  // replaces the old file in one step
            if (error) {
                SKSE::log::warn("player sync: couldn't put the look sliders in {}: {}", path.string(), error.message());
                std::filesystem::remove(temp, error);
                return false;
            }
            SKSE::log::info("player sync: wrote the look sliders to {} (the prefs collection's path: {})", path.string(), prefs->subKey);
            return true;
        }

        // Once (until [Input] LookReset=1 is recorded): both look sliders to their middle, San Andreas's own speed, so
        // the player has room either way (Skyrim's defaults sit near their bottoms), written to SkyrimPrefs.ini (unless
        // a_write is false: the test kit's replay, whose session prefs aren't the file on disk).
        void ResetLookOnce(bool a_write = true)
        {
            const auto recorded = Ini::Value("Input", "LookReset");
            if (!LookSensitivity::ResetDue(recorded) || (!state.mouseSensitivity && !state.padSensitivity)) {
                return;
            }
            for (auto [setting, range, name] : { std::tuple{ state.mouseSensitivity, state.mouseRange, "mouse" },
                     std::tuple{ state.padSensitivity, state.padRange, "pad" } }) {
                if (setting) {
                    const float old = setting->GetFloat();
                    setting->data.f = LookSensitivity::Middle(range);
                    SKSE::log::info("player sync: Skyrim's {} look sensitivity moved once to its slider's middle: {:.4f} -> {:.4f} (x{:.2f} -> x1)",
                        name, old, setting->GetFloat(), LookSensitivity::Scale(old, range));
                }
            }
            if (a_write && !WriteLookPrefs()) {
                return;  // not recorded: tried again next start
            }
            if (Ini::Set("Input", "LookReset", "1", "1: AhShitRim has moved Skyrim's Look Sensitivity sliders to their middle once (never again)")) {
                SKSE::log::info("player sync: recorded [Input] LookReset=1 in {}", Ini::kPath);
            } else {
                SKSE::log::warn("player sync: couldn't record [Input] LookReset=1 in {}: the look sliders move to the middle again next start", Ini::kPath);
            }
        }

        // A Skyrim menu has the input: the game is paused, or it shows its cursor (dialogue, which
        // doesn't pause). CJ then stands still and the mouse doesn't turn San Andreas's camera.
        bool MenuHasInput()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::CursorMenu::MENU_NAME));
        }

        bool GamePaused()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && ui->GameIsPaused();
        }

        // Ammu-Nation's menu or the \ menu has the keys: CJ stands still and the mouse doesn't turn his camera.
        bool OwnMenuOpen() { return AmmuNation::IsOpen() || DebugMenu::IsOpen(); }

        // Where the player sits: the marker of the furniture it uses (Skyrim's process says which,
        // else the nearest), on the furniture's 3D. Its root goes there; its position can stay where
        // it got on (a carriage).
        bool SeatOf(RE::PlayerCharacter* a_player, RE::NiPoint3& a_at)
        {
            const auto furniture = a_player->GetOccupiedFurniture().get();
            auto*      root = furniture ? furniture->Get3D() : nullptr;
            auto*      node = root ? RE::BSFurnitureMarkerNode::FindBSFurnitureMarkerNode(root) : nullptr;
            if (!node || node->markers.empty()) {
                return false;
            }
            auto*               process = a_player->GetActorRuntimeData().currentProcess;
            const std::uint32_t id = process && process->middleHigh ? process->middleHigh->currentFurnitureMarkerID : UINT32_MAX;
            float               rotate[3][3];
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) {
                    rotate[r][c] = root->world.rotate.entry[r][c];
                }
            }
            const Pose::Vec3 translate{ root->world.translate.x, root->world.translate.y, root->world.translate.z };
            const auto       feet = a_player->GetPosition();
            std::uint32_t    best = id;
            Pose::Vec3       at{};
            float            nearest = (std::numeric_limits<float>::max)();
            for (std::uint32_t i = 0; i < node->markers.size(); i++) {
                const auto& m = node->markers[i].offset;
                const auto  p = Scene::MarkerInWorld(rotate, translate, root->world.scale, { m.x, m.y, m.z });
                const float d = std::hypot(p.x - feet.x, p.y - feet.y, p.z - feet.z);
                if (i == id || (id >= node->markers.size() && d < nearest)) {
                    at = p;
                    best = i;
                    nearest = d;
                }
            }
            if (best >= node->markers.size()) {
                return false;
            }
            a_at = RE::NiPoint3(at.x, at.y, at.z);
            if (state.seatLogged != furniture->GetFormID()) {
                state.seatLogged = furniture->GetFormID();
                SKSE::log::info("player sync: the player sits on {:08X} at marker {} of {} (process says {}), {:.0f} units from its position",
                    furniture->GetFormID(), best, node->markers.size(), id, a_at.GetDistance(feet));
            }
            return true;
        }

        void Publish(bool a_menu = MenuHasInput(), bool a_paused = GamePaused())
        {
            auto& link = LinkService::Get();
            if (!link.IsUp()) {
                return;
            }
            const bool wasted = state.owned && (Vitals::IsWasted() || Police::IsBusted());  // the player is dying or arrested: CJ stands still
            // In Ammu-Nation the keys are the shop's: CJ stands still.
            auto input = state.input.Build(++state.inputFrame, state.owned, !a_menu && !wasted && !OwnMenuOpen(), a_paused);
            if (state.owned && Vitals::IsDown()) {
                input.flags |= Protocol::kInputWasted | (Vitals::HasDeathCamera() ? Protocol::kInputWastedCamera : 0u);
            }
            if (state.owned && Police::IsArrested()) {
                input.flags |= Protocol::kInputBusted;  // v22: dragged out, knocked off, or his hands up
            }
            if (state.owned && state.carHandover == state.handover && state.carRequest.model) {
                input.carModel = state.carRequest.model;
                std::copy(std::begin(state.carRequest.colours), std::end(state.carRequest.colours), input.carColours);
                std::copy(std::begin(state.carRequest.offset), std::end(state.carRequest.offset), input.carOffset);
                input.carHeading = state.carRequest.heading;
            }
            if (state.debugInput && std::chrono::steady_clock::now() > state.debugInputUntil) {
                state.debugInput.reset();
            }
            if (state.owned && state.debugInput && !a_menu && !wasted && !OwnMenuOpen()) {
                input.moveX = state.debugInput->moveX;
                input.moveY = state.debugInput->moveY;
                input.buttons |= state.debugInput->buttons;
            }
            // The \ menu just closed: what is still held (F or Enter that went back out of it, L3 and R3) was for the menu, not CJ.
            if (const bool open = DebugMenu::IsOpen(); state.menuWasOpen != open) {
                if (!open) {
                    state.menuGate = input.buttons;
                }
                state.menuWasOpen = open;
            }
            state.menuGate &= input.buttons;
            input.buttons &= ~state.menuGate;
            input.handover = state.handover;
            input.heading = state.heading;
            input.anchor[0] = state.anchor.x;
            input.anchor[1] = state.anchor.y;
            input.anchor[2] = state.anchor.z;
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                // v37: the world the player is in now, for the parked vehicles' spots (an interior's coordinates are no place in Tamriel).
                const auto* cell = player->GetParentCell();
                const auto* worldspace = player->GetWorldspace();
                input.world = Pickups::WorldByteOf(worldspace ? worldspace->GetFormID() : 0, !cell || cell->IsInteriorCell());
            }
            input.shoutCount = state.shoutCount;
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && state.owned) {
                const auto feet = player->GetPosition();
                RE::NiPoint3 at = feet;
                if (state.control == Scene::Control::Seated) {
                    SeatOf(player, at);
                }
                const float offset[3] = { at.x - state.anchor.x, at.y - state.anchor.y, at.z - state.anchor.z };
                Scene::Follow(input, state.control, offset, player->GetAngleZ());
                // Talking: CJ turns to the speaker while the dialogue (and a barter or gift over it) is open.
                auto* topics = RE::MenuTopicManager::GetSingleton();
                if (auto speaker = topics && topics->menuOpen && a_menu ? topics->speaker.get() : nullptr) {
                    const auto at = speaker->GetPosition();
                    Scene::Face(input, feet.x, feet.y, at.x, at.y);
                }
            }
            Headlights::Sky(input);  // v36: San Andreas's clock and sky for its vehicles' lights
            link.WriteInput(input);
        }

        // Releases keys the keyboard no longer holds. A release event can get lost (a menu at the
        // wrong moment), and CJ would then run forever.
        void ReleaseStuckKeys()
        {
            auto* devices = RE::BSInputDeviceManager::GetSingleton();
            auto* keyboard = devices ? devices->GetKeyboard() : nullptr;
            if (!keyboard) {
                return;
            }
            const auto& down = keyboard->GetRuntimeData().curState;
            for (std::uint32_t dik = 0; dik < 0x100; dik++) {
                if ((down[dik] & 0x80) == 0 && state.input.IsKeyDown(dik) && !state.debugKeys.test(dik)) {
                    state.input.SetKey(dik, false);
                    SKSE::log::info("player sync: released stuck key (scan code {:02X})", dik);
                }
            }
        }

        // ---- CJ in Skyrim ----

        // The player's own 3D (third- and first-person) is hidden while CJ is drawn in its place.
        // Only the roots this culled are shown again: Skyrim culls one of them itself depending on
        // the camera, and that stays as it was.
        // Its shapes are culled one by one too: getting into a carriage, something showed the root
        // again after this culled it, and the player climbed in next to CJ.
        void HidePlayer(RE::PlayerCharacter* a_player, bool a_hide)
        {
            for (int i = 0; i < 2; i++) {
                auto* root = a_player->Get3D(i == 1);
                if (!root) {
                    continue;
                }
                if (a_hide && !root->GetAppCulled()) {
                    root->SetAppCulled(true);
                    state.culledRoot[i] = root;
                } else if (!a_hide && state.culledRoot[i] == root) {
                    root->SetAppCulled(false);
                }
                if (!a_hide) {
                    state.culledRoot[i] = nullptr;
                } else {
                    RE::BSVisit::TraverseScenegraphGeometries(root, [](RE::BSGeometry* a_shape) {
                        if (!a_shape->GetAppCulled()) {
                            a_shape->SetAppCulled(true);
                            state.culledShapes.emplace_back(a_shape);
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
                }
            }
            if (!a_hide) {
                for (auto& shape : state.culledShapes) {
                    shape->SetAppCulled(false);
                }
                state.culledShapes.clear();
            }
            state.playerHidden = a_hide;
        }

        // Skyrim's sneak indicator (the eye, a clip of the HUD movie) stays up after CJ stands up from a
        // crouch, as it did after Kumpo stood up in PerkeleRim, so it is hidden every frame CJ doesn't
        // crouch, and shown again once.
        void HideSneakEye(bool a_hide)
        {
            static bool hidden = false;
            if (!a_hide && !hidden) {
                return;
            }
            hidden = a_hide;
            SKSE::GetTaskInterface()->AddUITask([a_hide]() {
                auto* ui = RE::UI::GetSingleton();
                auto  menu = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : nullptr;
                auto* movie = menu ? menu->uiMovie.get() : nullptr;
                RE::GFxValue eye;
                if (!movie || !movie->GetVariable(&eye, "_root.HUDMovieBaseInstance.StealthMeterInstance") || !eye.IsDisplayObject()) {
                    static bool logged = false;
                    if (movie && !std::exchange(logged, true)) {
                        SKSE::log::warn("player sync: the sneak eye clip (_root.HUDMovieBaseInstance.StealthMeterInstance) was not found");
                    }
                    return;
                }
                eye.SetMember("_visible", RE::GFxValue(!a_hide));
            });
        }

        // Back to Skyrim drawing its own player: CJ and the vehicles hidden, the player's 3D and field
        // of view back.
        void DrawSkyrimPlayer()
        {
            ModelView::HideAll();
            Arms::Hide();
            HideSneakEye(false);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (player && state.playerHidden) {
                HidePlayer(player, false);
            }
            if (state.savedFov > 0.0f) {
                if (auto* camera = RE::PlayerCamera::GetSingleton()) {
                    camera->GetRuntimeData2().worldFOV = state.savedFov;
                }
                state.savedFov = 0.0f;
            }
            state.body.Reset();
            for (auto& vehicle : state.vehicles) {
                vehicle.Reset();
            }
            for (auto& drawn : state.vehiclesDrawn) {
                drawn.on = false;
            }
            state.gear.Reset();
            state.gearFollow.Reset();
        }

        constexpr float kCameraShakeMax = 0.5f;  // radians Skyrim's camera may be off its own axes and still count as a shake

        // Puts Skyrim's camera where San Andreas's is (BodyState camera, relative to the handover
        // spot), looking where it looks, with its field of view, so the view behind CJ is San
        // Andreas's own. Skyrim's camera stays in its first-person state, which only draws the
        // player's hidden arms; Skyrim builds the camera before this hook (from the angles the
        // player had, a_fromHeading and a_fromPitch), so the finished camera node is overridden, as
        // PerkeleRim does for MSC's camera.
        bool PoseCamera(const Protocol::BodyState& a_body, float a_fromHeading, float a_fromPitch, bool a_menu)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* root = camera ? camera->cameraRoot.get() : nullptr;
            if (!root || !camera->IsInFirstPerson()) {
                return false;
            }
            Camera::Matrix built, posed;
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) {
                    built[r][c] = root->world.rotate.entry[r][c];
                }
            }
            // In a dialogue Skyrim turns its camera to the speaker on top of the player's angles;
            // San Andreas's camera stays where it was, so the offset from before the menu is kept.
            // Only Skyrim's own axes are kept from it: a hit's shake, or Improved Camera turning the view
            // with the hidden player's head as it staggers, would otherwise shake San Andreas's camera.
            // A bigger turn than a shake keeps the axes from before.
            if (!a_menu || !state.haveCameraOffset) {
                Camera::Matrix offset;
                Camera::OffsetOf(built, a_fromHeading, a_fromPitch, offset);
                if (Camera::AxesOf(offset, kCameraShakeMax, state.cameraOffset)) {
                    state.cameraAxes = true;
                } else if (!state.haveCameraOffset || !state.cameraAxes) {
                    // No axes yet: the whole offset, as it is, until there are.
                    for (int r = 0; r < 3; r++) {
                        for (int c = 0; c < 3; c++) {
                            state.cameraOffset[r][c] = offset[r][c];
                        }
                    }
                    state.cameraAxes = false;
                }
                state.haveCameraOffset = true;
            }
            // With San Andreas's roll: looking down, its death camera swings about the view. In a
            // dialogue the cutscene's shot instead (Conversation), level.
            auto                 at = state.anchor + RE::NiPoint3(a_body.cameraPosition[0], a_body.cameraPosition[1], a_body.cameraPosition[2]);
            float                fov = a_body.cameraFov;
            auto                 angles = Camera::AnglesOf(a_body.cameraForward, a_body.cameraUp);
            const RE::NiPoint3   feet = state.anchor + RE::NiPoint3(a_body.feet[0], a_body.feet[1], a_body.feet[2]);
            Dialogue::CameraShot shot;
            if (Conversation::Shot(RE::PlayerCharacter::GetSingleton(), feet, at, shot)) {
                const float forward[3] = { shot.forward.x, shot.forward.y, shot.forward.z };
                constexpr float up[3] = { 0.0f, 0.0f, 1.0f };
                angles = Camera::AnglesOf(forward, up);
                at = RE::NiPoint3(shot.position.x, shot.position.y, shot.position.z);
                fov = shot.fov;
            }
            Camera::Apply(state.cameraOffset, angles.heading, angles.pitch, angles.roll, posed);
            RE::NiMatrix3 rotate;
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) {
                    rotate.entry[r][c] = posed[r][c];
                }
            }
            // Update keeps the node's local transform, so give it the wanted world one in its parent's
            // frame (scale 1).
            if (auto* parent = root->parent) {
                const auto toParent = parent->world.rotate.Transpose();
                root->local.rotate = toParent * rotate;
                root->local.translate = toParent * (at - parent->world.translate);
                if (!state.cameraParentLogged) {
                    state.cameraParentLogged = true;
                    SKSE::log::info("player sync: camera root hangs under {}", parent->name.c_str());
                }
            } else {
                root->local.rotate = rotate;
                root->local.translate = at;
            }
            RE::NiUpdateData update{};
            root->Update(update);
            if (fov > 1.0f && fov < 170.0f) {
                auto& data = camera->GetRuntimeData2();
                if (state.savedFov <= 0.0f) {
                    state.savedFov = data.worldFOV;
                }
                data.worldFOV = fov;
            }
            return true;
        }

        // CJ drawn where San Andreas has him, posed by his skeleton, and Skyrim's camera on San
        // Andreas's, both smoothed between San Andreas's frames. Until his model and skeleton are
        // in, Skyrim's first-person view of its own player as before.
        void DrawCj(RE::PlayerCharacter* a_player, float a_fromHeading, float a_fromPitch, bool a_menu, bool a_hideBody)
        {
            const double        now = NowMs();
            state.drawnThisFrame = false;
            state.haveBodyTime = false;
            Protocol::BodyState body{};
            if (LinkService::Get().ReadBody(body) && (body.flags & Protocol::kBodyValid) != 0 && body.handover == state.handover &&
                body.boneCount <= Protocol::kBodyBoneMax && Body::Finite(body)) {
                state.body.Push(body, now);
            }
            Protocol::BodyState pose{};
            if (state.body.Count() > 0) {
                // Never past his newest frame: Sample holds him there, and a vehicle that already has the next frame would be drawn
                // a frame or two ahead of him. San Andreas writes at 30 fps, Skyrim reads at 60, and about once a second a read
                // lands on the write and his frame comes a frame late: he dropped 0.3 m back in his seat at 18 m/s.
                state.bodyTime = (std::min)(state.body.TimeAt(now), static_cast<double>(state.body.Frame(state.body.Count() - 1).timeMs));
                state.haveBodyTime = true;
            }
            // Through a scope (sniper rifle, rocket launcher, camera) San Andreas's camera sits in CJ's head: he isn't drawn.
            if (!state.body.Sample(now, pose) || pose.handover != state.handover ||
                (!a_hideBody && !ModelView::Show(pose, state.anchor + RE::NiPoint3(pose.feet[0], pose.feet[1], pose.feet[2])))) {
                HidePlayer(a_player, state.reanchoring && state.playerHidden);  // CJ comes back in a frame or two
                return;
            }
            HidePlayer(a_player, true);
            state.reanchoring = false;
            PoseCamera(pose, a_fromHeading, a_fromPitch, a_menu);
            state.drawn++;
            state.drawnPose = pose;
            state.drawnThisFrame = true;
            if (!state.cjLogged) {
                state.cjLogged = true;
                SKSE::log::info("player sync: CJ drawn from San Andreas's model {:08X}, Skyrim's camera on San Andreas's (fov {:.0f})", pose.model,
                    pose.cameraFov);
            }
        }

        // San Andreas's vehicles where it has them, their parts posed, smoothed like CJ, with their damage's
        // smoke and fire (VehicleFx). A slot whose vehicle is gone reads with no flags and draws nothing.
        void DrawVehicles(RE::PlayerCharacter* a_player, float a_delta)
        {
            const double        now = NowMs();
            Protocol::BodyState driven{};
            RE::NiPoint3        drivenFeet;
            bool                anyDriven = false;
            for (std::uint32_t i = 0; i < Protocol::kVehicleMax; i++) {
                // A read that stayed torn keeps drawing from what came before.
                Protocol::BodyState vehicle{};
                if (LinkService::Get().ReadVehicle(i, vehicle)) {
                    if ((vehicle.flags & Protocol::kBodyValid) == 0 || vehicle.handover != state.handover) {
                        state.vehicles[i].Reset();
                        state.vehicleFollow[i].Reset();
                        state.vehiclesDrawn[i].on = false;
                        VehicleFx::Show(a_player, i, nullptr, {}, state.handover, a_delta);
                        Particles::ShowVehicle(i, nullptr, {}, a_delta);
                        Headlights::Show(i, nullptr, {});
                        continue;
                    }
                    if (vehicle.boneCount <= Protocol::kBodyBoneMax && Body::Finite(vehicle)) {
                        state.vehicles[i].Push(vehicle, now);
                    }
                }
                // At CJ's moment, so he sits where the vehicle is drawn (Body::Follow).
                Protocol::BodyState pose{};
                const bool          sampled = state.haveBodyTime ? state.vehicleFollow[i].Sample(state.body, state.bodyTime, state.vehicles[i], now, pose) :
                                                                   state.vehicles[i].Sample(now, pose);
                if (sampled) {
                    const RE::NiPoint3 feet = state.anchor + RE::NiPoint3(pose.feet[0], pose.feet[1], pose.feet[2]);
                    if (state.debugVehicle) {
                        state.debugVehicle(i, pose, feet);
                    }
                    ModelView::Show(pose, feet);
                    // Its heading from its frame (X right, Y forward, Z up): the turned Y axis, by the quaternion.
                    const float* q = pose.vehicleFrame.rotation;
                    const float  forwardX = 2.0f * (q[0] * q[1] - q[3] * q[2]);
                    const float  forwardY = 1.0f - 2.0f * (q[0] * q[0] + q[2] * q[2]);
                    state.vehiclesDrawn[i] = { true, feet, forwardX == 0.0f && forwardY == 0.0f ? 0.0f : std::atan2(forwardX, forwardY), pose.model,
                        { q[0], q[1], q[2], q[3] } };
                    VehicleFx::Show(a_player, i, &pose, feet, pose.handover, a_delta);
                    Particles::ShowVehicle(i, &pose, feet, a_delta);
                    Headlights::Show(i, &pose, feet);  // v36
                    if ((pose.flags & Protocol::kBodyDriven) != 0) {
                        driven = pose;
                        drivenFeet = feet;
                        anyDriven = true;
                    }
                } else {
                    Headlights::Show(i, nullptr, {});
                    state.vehiclesDrawn[i].on = false;  // nothing drawn this frame
                }
            }
            // CJ's followers ride in his (v28), smoothed with it, and Skyrim's attacks hit its shape (v31).
            // Getting in or out: San Andreas's enter or leave task, or already out while the smoothed vehicle is still drawn
            // driven (a frame or two), which isn't him staying in.
            Protocol::PlayerState player{};
            const bool            gettingInOut = LinkService::Get().ReadPlayer(player) && player.handover == state.handover &&
                                      ((player.flags & Protocol::kPlayerGettingInOut) != 0 || (player.flags & Protocol::kPlayerInVehicle) == 0);
            Riders::Update(a_player, anyDriven ? &driven : nullptr, drivenFeet, gettingInOut, a_delta);
            Hitboxes::SetVehicle(anyDriven ? &driven : nullptr, drivenFeet);
        }

        // CJ's gear (v19): the jetpack on his back or the open parachute over him, posed like his weapons, smoothed,
        // with (v26) the jetpack's flames.
        void DrawGear(float a_delta)
        {
            const double        now = NowMs();
            Protocol::BodyState gear{};
            if (LinkService::Get().ReadGear(gear)) {
                if ((gear.flags & Protocol::kBodyValid) == 0 || gear.handover != state.handover) {
                    state.gear.Reset();
                    state.gearFollow.Reset();
                    Particles::ShowGear(nullptr, {}, a_delta);
                    return;
                }
                if (gear.boneCount <= Protocol::kBodyBoneMax && Body::Finite(gear)) {
                    state.gear.Push(gear, now);
                }
            }
            Protocol::BodyState pose{};
            const bool sampled = state.haveBodyTime ? state.gearFollow.Sample(state.body, state.bodyTime, state.gear, now, pose) : state.gear.Sample(now, pose);
            if (sampled) {
                const RE::NiPoint3 feet = state.anchor + RE::NiPoint3(pose.feet[0], pose.feet[1], pose.feet[2]);
                ModelView::Show(pose, feet);
                Particles::ShowGear(&pose, feet, a_delta);
            } else {
                Particles::ShowGear(nullptr, {}, a_delta);
            }
        }

        // a_loading: a load or a new game, whose world Skyrim is about to tear down: nobody's AI is touched (no flee let
        // go, no AI reset, no animation event), only our own state is dropped.
        void Release(const char* a_reason, bool a_loading = false)
        {
            if (!state.owned) {
                return;
            }
            state.owned = false;
            state.reanchoring = false;
            state.control = Scene::Control::Cj;
            Vitals::OnRelease(RE::PlayerCharacter::GetSingleton());
            Looting::SetHandedOver(false);
            WorldMap::OnRelease();
            Police::OnRelease();
            CollisionSampler::Stop();
            Activation::Clear();
            AmmuNation::Close();
            DebugMenu::Close();
            Conversation::Clear();
            Conversation::SetMayTalk(true);
            Shots::Clear();
            Projectiles::Clear();
            WorldPickups::Clear();
            VehicleFx::Clear();
            Headlights::Clear();
            Particles::Clear();
            People::Clear(!a_loading);
            CarHits::Clear();
            LockOn::Clear();
            Riders::Clear();
            Homies::OnRelease(a_loading);  // v39: the crew goes, its followers come back at the next handover
            Hitboxes::Clear();
            DrawSkyrimPlayer();
            SaHud::ClearText();
            state.input.ReleaseAll();
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && !a_loading && (state.sneak || player->IsSneaking())) {
                player->AsActorState()->actorState1.sneaking = false;
                player->NotifyAnimationGraph("SneakStop"sv);
            }
            state.sneak = false;
            state.crouchedAt.reset();
            KeepAwake::Display(false);
            if (state.wasThirdPerson) {
                if (auto* camera = RE::PlayerCamera::GetSingleton()) {
                    camera->ForceThirdPerson();
                }
                state.wasThirdPerson = false;
            }
            Publish();
            SKSE::log::info("player sync: Skyrim owns the player ({})", a_reason);
        }

        // A new anchor at the player's feet: a handover, or a re-anchor. San Andreas puts CJ there.
        void AnchorAt(RE::PlayerCharacter* a_player)
        {
            state.handover++;
            state.carHandover = state.carForNext ? state.handover : 0;
            state.carForNext = false;
            state.positioned = false;
            state.anchor = a_player->GetPosition();
            state.lastPlaced = state.anchor;
            state.cell = a_player->GetParentCell();
            state.heading = a_player->GetAngleZ();
            state.statTime = 0.0f;
            state.frames = state.placed = state.newPoses = state.drawn = 0;
            state.body.Reset();
            state.cjLogged = false;
            Chatter::Seed();
            state.input.SetHostileNear(false);
            Publish();  // before the chunks: San Andreas takes this anchor's chunks once it has read it
            auto* worldspace = a_player->GetWorldspace();
            CollisionSampler::Reset(state.handover, worldspace ? worldspace->GetFormID() : 0);
        }

        void TakeOver(RE::PlayerCharacter* a_player)
        {
            if (!LinkService::Get().IsUp()) {
                SKSE::log::info("player sync: link is down, can't hand the player to San Andreas");
                LinkService::ShowNotConnected(state.linkSeen);  // never a silent F10
                return;
            }
            if (!a_player->GetParentCell()) {
                SKSE::log::info("player sync: the player is in no cell yet (a loading screen or the main menu), can't hand it to San Andreas");
                return;
            }
            // San Andreas's camera drives the view, and only Skyrim's first-person camera follows it.
            if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && !camera->IsInFirstPerson()) {
                state.wasThirdPerson = camera->IsInThirdPerson();
                camera->ForceFirstPerson();
            }
            state.owned = true;
            state.resumePending = false;  // F10 was quicker than the loaded save's own handover: it isn't owed any more, or it came once CJ let go
            state.control = Scene::Control::Cj;
            state.down.Reset();
            state.crafting = {};
            Vitals::OnTakeOver(a_player);
            Looting::SetHandedOver(true);
            WorldMap::OnTakeOver();
            state.haveCameraOffset = false;
            state.voiceRecovery = a_player->GetVoiceRecoveryTime();  // a cooldown already running isn't a shout
            AnchorAt(a_player);
            // An idle CJ would let the display sleep, and monitor speakers take both games' sound with them.
            if (!KeepAwake::Display(true)) {
                SKSE::log::warn("player sync: Windows refused to keep the display on");
            }
            SKSE::log::info("player sync: San Andreas owns the player (handover {} at ({:.0f},{:.0f},{:.0f}) heading {:.3f})",
                state.handover, state.anchor.x, state.anchor.y, state.anchor.z, state.heading);
        }

        // The game moved the player (a load door, fast travel, a script) while CJ has it: CJ goes
        // along. San Andreas drops its ground and every vehicle (a car is left behind), puts CJ at
        // the new anchor and holds him there until the ground under him is in; the handover goes on.
        void Reanchor(RE::PlayerCharacter* a_player, Anchor::Move a_move)
        {
            const auto from = state.anchor;
            if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && !camera->IsInFirstPerson()) {
                camera->ForceFirstPerson();  // a load can put Skyrim's camera back in its own state
            }
            for (auto& vehicle : state.vehicles) {
                vehicle.Reset();
            }
            for (auto& drawn : state.vehiclesDrawn) {
                drawn.on = false;
            }
            state.gear.Reset();
            state.gearFollow.Reset();
            VehicleFx::Clear();
            Headlights::Clear();
            Particles::Clear();
            People::Clear();
            CarHits::Clear();
            LockOn::Clear();
            Riders::Clear();
            Homies::OnReanchor();  // v39: the followers come again behind CJ
            Hitboxes::Clear();
            Activation::Clear();
            AmmuNation::Close();
            DebugMenu::Close();
            state.reanchoring = true;
            Vitals::OnReanchor();
            Police::OnReanchor();
            AnchorAt(a_player);
            auto* cell = a_player->GetParentCell();
            SKSE::log::info("player sync: the player {}, CJ re-anchored (handover {} at ({:.0f},{:.0f},{:.0f}) heading {:.3f}, {} {:08X}, from ({:.0f},{:.0f},{:.0f}))",
                Anchor::NameOf(a_move), state.handover, state.anchor.x, state.anchor.y, state.anchor.z, state.heading,
                cell && cell->IsInteriorCell() ? "interior" : "exterior", cell ? cell->GetFormID() : 0, from.x, from.y, from.z);
        }

        // Whether the game moved the player since CJ put it there last frame.
        Anchor::Move MovedByGame(RE::PlayerCharacter* a_player)
        {
            auto*         cell = a_player->GetParentCell();
            Anchor::Frame frame;
            frame.hasCell = cell != nullptr;
            frame.cellChanged = cell != state.cell;
            frame.interior = cell && cell->IsInteriorCell();
            frame.wasInterior = state.cell && state.cell->IsInteriorCell();
            frame.worldspaceChanged = cell && state.cell && cell->GetRuntimeData().worldSpace != state.cell->GetRuntimeData().worldSpace;
            frame.jump = a_player->GetPosition().GetDistance(state.lastPlaced);
            frame.positioned = state.positioned;
            const auto move = Anchor::Classify(frame);
            if (move == Anchor::Move::None) {
                state.cell = cell;  // walked into the next exterior cell
            }
            return move;
        }

        const char* StateName(RE::hkpCharacterStateType a_state)
        {
            switch (a_state) {
            case RE::hkpCharacterStateType::kOnGround: return "on the ground";
            case RE::hkpCharacterStateType::kJumping: return "jumping";
            case RE::hkpCharacterStateType::kInAir: return "in the air";
            case RE::hkpCharacterStateType::kClimbing: return "climbing";
            case RE::hkpCharacterStateType::kFlying: return "flying";
            case RE::hkpCharacterStateType::kSwimming: return "swimming";
            default: return "?";
            }
        }

        // The player's character controller on the ground, not jumping, not falling: what Skyrim asks before it fast
        // travels. Returns the state it was in.
        RE::hkpCharacterStateType Stand(RE::PlayerCharacter* a_player)
        {
            auto* controller = a_player->GetCharController();
            if (!controller) {
                return RE::hkpCharacterStateType::kOnGround;
            }
            const auto was = controller->context.currentState;
            if (was != RE::hkpCharacterStateType::kSwimming) {
                controller->context.currentState = RE::hkpCharacterStateType::kOnGround;
            }
            controller->flags.reset(RE::CHARACTER_FLAGS::kJumping);
            controller->fallStartHeight = a_player->GetPosition().z;
            controller->fallTime = 0.0f;
            return was;
        }

        // Skyrim's floor under a point, from up to Scene::kDashLift above it down to a little below: the first solid thing
        // the ray meets, going on through people (the player's own capsule), clutter and plants.
        std::optional<float> FloorUnder(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_at)
        {
            auto* cell = a_player->GetParentCell();
            auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            auto* world = bhk ? bhk->GetWorld1() : nullptr;
            if (!world) {
                return std::nullopt;
            }
            RE::BSReadLockGuard lock(bhk->worldLock);
            const float         scale = RE::bhkWorld::GetWorldScale();
            const float         bottom = a_at.z - 20.0f;
            float               top = a_at.z + Scene::kDashLift + 5.0f;
            for (int pass = 0; pass < 6 && top > bottom; pass++) {
                RE::hkpWorldRayCastInput input;
                input.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
                input.from = RE::hkVector4(a_at.x * scale, a_at.y * scale, top * scale, 0.0f);
                input.to = RE::hkVector4(a_at.x * scale, a_at.y * scale, bottom * scale, 0.0f);
                RE::hkpWorldRayCastOutput output;
                world->CastRay(input, output);
                if (!output.HasHit()) {
                    return std::nullopt;
                }
                const float z = top + (bottom - top) * output.hitFraction;
                switch (output.rootCollidable ? output.rootCollidable->GetCollisionLayer() : RE::COL_LAYER::kUnidentified) {
                case RE::COL_LAYER::kTrees:
                case RE::COL_LAYER::kClutter:
                case RE::COL_LAYER::kProps:
                case RE::COL_LAYER::kDebrisSmall:
                case RE::COL_LAYER::kDebrisLarge:
                case RE::COL_LAYER::kBiped:
                case RE::COL_LAYER::kDeadBip:
                case RE::COL_LAYER::kCharController:
                case RE::COL_LAYER::kTransparent:
                case RE::COL_LAYER::kTransparentSmall:
                    top = z - 1.0f;
                    continue;
                default: return z;
                }
            }
            return std::nullopt;
        }

        void Place(RE::PlayerCharacter* a_player, const Protocol::PlayerState& a_pose)
        {
            state.lastPlaced = state.anchor + RE::NiPoint3(a_pose.offset[0], a_pose.offset[1], a_pose.offset[2]);
            // A shout that may carry the player (Whirlwind Sprint): put it on Skyrim's own floor, not sunk in it at CJ's feet.
            if (state.dash.MayStart() && (a_pose.flags & Protocol::kPlayerInVehicle) == 0) {
                if (const auto floor = FloorUnder(a_player, state.lastPlaced)) {
                    state.lastPlaced.z = Scene::DashFloor(state.lastPlaced.z, *floor);
                }
            }
            state.placing = true;
            a_player->SetPosition(state.lastPlaced, true);
            state.placing = false;
            a_player->SetHeading(a_pose.viewHeading);  // first person: the body turns with the view
            a_player->data.angle.x = a_pose.viewPitch;
            if (auto* controller = a_player->GetCharController()) {
                controller->SetLinearVelocityImpl(RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f));
                // San Andreas works out CJ's falls (Vitals takes them off the player); the player itself never falls, so
                // Skyrim's own fall damage on landing (a jetpack, a parachute, a jump off a bike) would come on top.
                controller->fallStartHeight = state.lastPlaced.z;
                controller->fallTime = 0.0f;
            }
            // Its controller rarely finds the ground under CJ's feet (or his seat) and calls it falling, which stops
            // fast travel: it stands whenever he does.
            Standing::Frame frame;
            frame.valid = true;
            frame.grounded = (a_pose.flags & Protocol::kPlayerGrounded) != 0;
            frame.inVehicle = (a_pose.flags & Protocol::kPlayerInVehicle) != 0;
            frame.vehicle = frame.inVehicle ? VehicleKinds::KindOf(a_pose.vehicleModel) : VehicleKinds::Kind::Unknown;
            frame.rise = a_pose.velocity[2];
            state.standing = Standing::Stands(frame);
            if (state.standing) {
                Stand(a_player);
            }

            // CJ crouching: Skyrim sneaks. As in PerkeleRim, the actor state and the animation graph
            // are both kept in step, and the event is sent again if the graph ignored it.
            const bool sneak = (a_pose.flags & Protocol::kPlayerCrouching) != 0;
            auto*      actorState = a_player->AsActorState();
            if (sneak) {
                state.crouchedAt = std::chrono::steady_clock::now();
            }
            if (actorState && sneak != state.sneak) {
                state.sneak = sneak;
                a_player->NotifyAnimationGraph(sneak ? "SneakStart"sv : "SneakStop"sv);
                SKSE::log::info("player sync: sneak {}", sneak ? "on" : "off");
            }
            if (actorState && actorState->IsSneaking() != sneak) {
                actorState->actorState1.sneaking = sneak;
            }
            bool graphSneak = sneak;
            if (a_player->GetGraphVariableBool("IsSneaking"sv, graphSneak) && graphSneak != sneak) {
                if (--state.sneakResend <= 0) {
                    state.sneakResend = 15;
                    a_player->NotifyAnimationGraph(sneak ? "SneakStart"sv : "SneakStop"sv);
                }
            } else {
                state.sneakResend = 0;
            }
        }

        // Who moves the player this frame: CJ, or Skyrim in a scene (controls taken away, a package
        // walking the player, a bed) or a seat, where CJ follows the player instead.
        Scene::Control ControlOf(RE::PlayerCharacter* a_player)
        {
            Scene::PlayerFrame frame;
            if (auto* actorState = a_player->AsActorState()) {
                frame.sitSleepState = static_cast<std::uint8_t>(actorState->GetSitSleepState());
            }
            auto* controls = RE::ControlMap::GetSingleton();
            frame.movementEnabled = !controls || controls->IsMovementControlsEnabled();
            const auto& movement = a_player->GetActorRuntimeData().movementController;
            frame.aiDriven = movement && movement->GetAIDriven();
            const auto control = Scene::Classify(frame);
            if (control != state.control) {
                SKSE::log::info("player sync: {} moves the player (sit state {}, movement controls {}, AI driven {})",
                    control == Scene::Control::Cj ? "CJ" : std::string("Skyrim, ") + Scene::NameOf(control), frame.sitSleepState,
                    frame.movementEnabled ? "on" : "off", frame.aiDriven);
            }
            return control;
        }

        // Whether CJ drives or rides (the last pose says): E then is San Andreas's look right, not Skyrim's activate.
        bool InVehicle()
        {
            Protocol::PlayerState pose{};
            return LinkService::Get().ReadPlayer(pose) && pose.handover == state.handover && (pose.flags & Protocol::kPlayerInVehicle) != 0;
        }

        // A cheat's vehicle, jetpack or parachute (CheatCodes), asked for as a spawn key asks, or (a_airborne, AIR + a
        // plane's name) a plane flying with CJ in it. Returns why not, or nothing.
        std::string CheatSpawn(std::uint16_t a_model, bool a_airborne)
        {
            if (!VehicleKinds::Spawnable(a_model)) {
                return std::string(VehicleKinds::TraitsOf(VehicleKinds::KindOf(a_model)).refusal);
            }
            if (!VehicleKinds::IsGear(a_model) && InVehicle()) {
                return "Get out of the vehicle first";  // San Andreas spawns vehicles for CJ on foot
            }
            state.input.RequestSpawn(a_model, a_airborne ? Protocol::kSpawnAirborne : 0);
            Publish();
            return {};
        }

        // The model of the vehicle CJ is in (the last pose says), 0 on foot.
        std::uint16_t CjVehicle()
        {
            Protocol::PlayerState pose{};
            return LinkService::Get().ReadPlayer(pose) && pose.handover == state.handover && (pose.flags & Protocol::kPlayerInVehicle) != 0 ? pose.vehicleModel : 0;
        }

        // Whether the vehicle CJ drives has San Andreas's hydraulics (its slot says so, v20).
        bool CjHydraulics()
        {
            for (std::uint32_t i = 0; i < Protocol::kVehicleMax; i++) {
                Protocol::BodyState vehicle{};
                if (LinkService::Get().ReadVehicle(i, vehicle) && (vehicle.flags & Protocol::kBodyValid) && (vehicle.flags & Protocol::kBodyDriven) &&
                    vehicle.handover == state.handover) {
                    return (vehicle.flags & Protocol::kBodyHydraulics) != 0;
                }
            }
            return false;
        }

        // A key pressed while CJ has the player goes into San Andreas's cheat string (CheatCodes).
        void TypeCheat(std::uint32_t a_dik)
        {
            if (state.owned && !MenuHasInput() && !OwnMenuOpen() && !Vitals::IsWasted() && !Police::IsBusted() && Cheats::LetterOf(a_dik)) {
                static const CheatCodes::World world{ CheatSpawn, CjVehicle, CjHydraulics };
                CheatCodes::Key(a_dik, world);
            }
        }

        // v39: San Andreas's group key on foot, G: aimed at a homie, recruit or dismiss him (Homies::OnKey).
        void CrewKey(std::uint32_t a_dik)
        {
            if (a_dik == Input::kDikG && state.owned && !InVehicle() && !MenuHasInput() && !OwnMenuOpen() && !Vitals::IsWasted() && !Police::IsBusted()) {
                Homies::OnKey(state.input.Aiming());
            }
        }

        // The \ menu's key (or L3 and R3 on the pad): opens the menu, or closes it. Only while CJ is his own: not in a
        // cutscene or a scene, not Wasted or Busted, with no Skyrim menu or shop open.
        void MenuKey(bool a_pad)
        {
            if (DebugMenu::IsOpen()) {
                DebugMenu::Close();
                return;
            }
            if (!state.owned || MenuHasInput() || AmmuNation::IsOpen() || Vitals::IsWasted() || Police::IsBusted() || state.control != Scene::Control::Cj) {
                return;
            }
            DebugMenu::Toggle(state.input.Layout(), a_pad);
        }

        // Skyrim's own Shout key fires the shout from the player, which stands where CJ does and
        // looks where San Andreas's camera looks; San Andreas plays CJ's gesture and says his line for
        // the shout and its words when it goes off (Shouting).
        void WatchShout(RE::PlayerCharacter* a_player)
        {
            const float recovery = a_player->GetVoiceRecoveryTime();
            if (Scene::ShoutReleased(state.voiceRecovery, recovery)) {
                state.shoutCount++;
                state.input.AddLine(Shouting::Released(a_player, recovery));  // CJ's line for it
                const auto* power = a_player->GetActorRuntimeData().selectedPower;
                SKSE::log::info("player sync: the player shouted ({}, {:.0f} s cooldown), CJ gestures and shouts", power ? power->GetName() : "?", recovery);
            }
            state.voiceRecovery = recovery;
        }

        // Whether a blow knocked the player down in Skyrim (a giant's club, a mammoth, a shout): ragdolled, or getting up.
        bool KnockedDown(RE::PlayerCharacter* a_player)
        {
            const auto* actorState = a_player->AsActorState();
            return (actorState && actorState->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal) || a_player->IsInRagdollState();
        }

        const char* KnockStateName(RE::PlayerCharacter* a_player)
        {
            static constexpr const char* kNames[] = { "normal", "explode", "explode lead-in", "out", "out lead-in", "queued", "get-up", "down", "waiting" };
            const auto* actorState = a_player->AsActorState();
            const auto  knock = actorState ? static_cast<std::size_t>(actorState->GetKnockState()) : 0;
            return knock < std::size(kNames) ? kNames[knock] : "?";
        }

        // Down too long (Knock::kDownMost): Skyrim's own fix for an actor stuck in its ragdoll, and its knock state put back to
        // normal (in game the player was stuck queued and ragdolled, and only the reset got it up). The log says which state
        // it was stuck in and whether it took.
        void GetUp(RE::PlayerCharacter* a_player, int a_try)
        {
            const char* before = KnockStateName(a_player);
            const bool  ragdoll = a_player->IsInRagdollState();
            a_player->PotentiallyFixRagdollState();
            if (auto* actorState = a_player->AsActorState(); actorState && actorState->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal) {
                actorState->actorState1.knockState = RE::KNOCK_STATE_ENUM::kNormal;
            }
            SKSE::log::info("player sync: the player is still down after {:.1f} s (knock state {}{}), made to get up (try {}): now {}{}, back where CJ is",
                state.down.Seconds(), before, ragdoll ? ", ragdolled" : "", a_try, KnockStateName(a_player), a_player->IsInRagdollState() ? ", still ragdolled" : "");
        }

        // The head bone's flat distance from where the player stands, in units (the third-person skeleton's, which Skyrim's
        // AI looks for; the first-person one is drawn while CJ has the player and never ragdolls). -1 with no 3D.
        float HeadOffset(RE::PlayerCharacter* a_player)
        {
            static const RE::BSFixedString kHead{ "NPC Head [Head]" };
            auto* root = a_player->Get3D(false);
            auto* head = root ? root->GetObjectByName(kHead) : nullptr;
            if (!head) {
                return -1.0f;
            }
            const auto at = a_player->GetPosition();
            const auto bone = head->world.translate;
            return std::hypot(bone.x - at.x, bone.y - at.y);
        }

        // Its skeleton left behind in the ragdoll (Knock::Skeleton): the ragdoll reset in every animation graph, Skyrim's own
        // ragdoll fix, and the 3D put back where the player is. The log says whether it took.
        void Unstick(RE::PlayerCharacter* a_player, int a_try)
        {
            const float before = HeadOffset(a_player);
            int         graphs = 0;
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (a_player->GetAnimationGraphManager(manager) && manager) {
                for (auto& graph : manager->graphs) {
                    if (graph) {
                        graph->ResetRagdoll();
                        graphs++;
                    }
                }
            }
            a_player->PotentiallyFixRagdollState();
            a_player->Update3DPosition(true);
            SKSE::log::info("player sync: the player's skeleton was left {:.0f} units off it (knock state {}{}): ragdoll reset in {} graph(s) (try {}), now {:.0f}",
                before, KnockStateName(a_player), a_player->IsInRagdollState() ? ", ragdolled" : "", graphs, a_try, HeadOffset(a_player));
        }

        // San Andreas throws CJ away from the blow (Knock), as its explosions throw peds.
        void ThrowCj(RE::PlayerCharacter* a_player, const Protocol::PlayerState* a_pose)
        {
            RE::NiPoint3 from;
            const RE::NiPoint3 feet = a_pose ? state.anchor + RE::NiPoint3(a_pose->offset[0], a_pose->offset[1], a_pose->offset[2]) : a_player->GetPosition();
            if (!Police::LastBlow(Knock::kBlowSeconds, from)) {
                const float heading = a_player->GetAngleZ();
                from = feet + RE::NiPoint3(std::sin(heading), std::cos(heading), 0.0f) * 100.0f;  // no blow seen: from in front
            }
            Protocol::EffectEvent effect{};
            effect.handover = state.handover;
            effect.kind = static_cast<std::uint8_t>(Protocol::EffectKind::KnockCj);
            const auto at = from - state.anchor;
            effect.at[0] = at.x;
            effect.at[1] = at.y;
            effect.at[2] = at.z;
            effect.seconds = Knock::kSpeed;
            const bool sent = LinkService::Get().Send(Protocol::MessageType::Effect, &effect, sizeof(effect));
            SKSE::log::info("player sync: a blow from ({:.0f},{:.0f}) knocked the player down: it falls out of sight, San Andreas throws CJ{}", from.x, from.y,
                sent ? "" : " (the link is down)");
        }

        // On a crafting station with no crafting menu (Scene::CraftingWatch), where only the menu's own exit lets the player
        // go: it's made to get up, and CJ is his own again.
        void WatchCrafting(RE::PlayerCharacter* a_player, float a_delta)
        {
            const auto* actorState = a_player->AsActorState();
            const auto  sit = actorState ? static_cast<std::uint8_t>(actorState->GetSitSleepState()) : Scene::kSitNormal;
            const auto  furniture = a_player->GetOccupiedFurniture().get();
            auto*       base = furniture ? furniture->GetBaseObject() : nullptr;
            auto*       station = base ? base->As<RE::TESFurniture>() : nullptr;
            const bool  crafting = station && station->workBenchData.benchType.get() != RE::TESFurniture::WorkBenchData::BenchType::kNone;
            auto*       ui = RE::UI::GetSingleton();
            const bool  menu = ui && ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME);
            const auto  step = state.crafting.Tick(a_delta, sit, crafting, menu);
            if (step == Scene::CraftingWatch::Step::None) {
                return;
            }
            auto*      camera = RE::PlayerCamera::GetSingleton();
            const int  cameraState = camera && camera->currentState ? static_cast<int>(camera->currentState->id) : -1;
            SKSE::log::warn("player sync: the player sits on crafting station {:08X} ({}) with no crafting menu for {:.1f} s (sit state {}, camera state {}): "
                            "made to get up ({}, try {})",
                furniture->GetFormID(), furniture->GetName(), state.crafting.Seconds(), sit, cameraState,
                step == Scene::CraftingWatch::Step::GetUp ? "Skyrim's get-up" : "at once", state.crafting.Tries());
            if (step == Scene::CraftingWatch::Step::GetUp) {
                a_player->InitiateGetUpPackage();
            } else {
                a_player->StopInteractingQuick(true);
            }
        }

        void Drive(RE::PlayerCharacter* a_player, float a_delta)
        {
            auto& link = LinkService::Get();
            if (!link.IsUp()) {
                Release("link down");
                return;
            }
            if (a_player->IsDead()) {
                Release("the player died");
                return;
            }
            // A stealth kill's kill move eases the player it pairs with the victim into place: that isn't the game
            // moving it (a re-anchor would carry CJ off wherever the move took the hidden player).
            if (StealthKills::HoldsPlayer(a_player)) {
                StealthKills::Pushed(a_player->GetPosition() - state.lastPlaced);
                state.lastPlaced = a_player->GetPosition();
            }
            if (const auto move = MovedByGame(a_player); Anchor::Reanchors(move)) {
                Reanchor(a_player, move);
            }
            // A shout carrying the player (Whirlwind Sprint) moves it from where CJ put it last frame: CJ follows it.
            const auto moved = a_player->GetPosition() - state.lastPlaced;
            const bool dashing = state.dash.Update(std::sqrt(moved.x * moved.x + moved.y * moved.y), a_delta, !InVehicle(), Shouting::InProgress(a_player));
            if (dashing != (state.control == Scene::Control::Dashing)) {
                SKSE::log::info("player sync: {}", dashing ? "a shout carries the player (a dash), CJ follows it" : "the dash is over, CJ moves the player again");
            }
            // Dying or arrested, the player is nobody's to move: CJ stands where he is.
            if (const auto control = Vitals::IsWasted() || Police::IsBusted() ? Scene::Control::Cj : dashing ? Scene::Control::Dashing : ControlOf(a_player);
                control != state.control) {
                state.control = control;
                state.seatLogged = 0;
                Activation::Clear();
            }
            const bool scene = state.control != Scene::Control::Cj;
            if (scene) {
                state.lastPlaced = a_player->GetPosition();  // Skyrim moving the player in a scene isn't a jump
            }
            WatchCrafting(a_player, a_delta);
            WatchShout(a_player);
            // A dialogue's cutscene: CJ greets, answers each topic and says goodbye in his own voice.
            if (const auto line = Conversation::Update(a_delta); line != Dialogue::Category::None && !Vitals::IsDown()) {
                state.input.AddLine(static_cast<std::uint8_t>(line));
            }
            ReleaseStuckKeys();
            Chatter::Update(a_player, state.input, a_delta);  // v29: what may have CJ talk on his own
            Publish();

            Protocol::PlayerState pose{};
            const bool valid = link.ReadPlayer(pose) && (pose.flags & Protocol::kPlayerValid) != 0 &&
                               pose.handover == state.handover && Pose::Finite(pose);
            // Nobody starts a dialogue with CJ while he is in a vehicle (Dialogue::MayTalk).
            if (valid) {
                Conversation::SetMayTalk(Dialogue::MayTalk((pose.flags & Protocol::kPlayerInVehicle) != 0));
            }
            // The angles Skyrim built this frame's camera for, before Place changes them.
            const float fromHeading = a_player->GetAngleZ();
            const float fromPitch = a_player->data.angle.x;
            // Knocked down, Skyrim's player falls and gets up out of sight, unpinned (pinned to CJ every frame its ragdoll never
            // settled and its camera stuck), while San Andreas throws CJ; then it goes back to where he is. It may stay down
            // no longer than CJ does (Knock::Down): then it's made to get up and goes back to him anyway, so the pursuers
            // don't keep swinging at where it lies.
            const bool knocked = KnockedDown(a_player);
            switch (state.down.Tick(a_delta, knocked)) {
            case Knock::Step::Fell:
                ThrowCj(a_player, valid ? &pose : nullptr);
                Police::OnKnockedDown(a_player);
                break;
            case Knock::Step::Force:
                GetUp(a_player, state.down.Tries());
                Police::Retarget(a_player);
                break;
            case Knock::Step::Up:
                SKSE::log::info("player sync: the player is up again, back where CJ is");
                Police::Retarget(a_player);
                break;
            default: break;
            }
            const bool unpinned = state.down.Unpinned();
            if (unpinned) {
                state.lastPlaced = a_player->GetPosition();  // its fall isn't the game moving it
            }
            // Up again with its skeleton still lying where it fell: the pursuers can't see CJ (Knock::Skeleton).
            if (state.skeleton.Tick(a_delta, state.down.IsDown() || scene ? -1.0f : HeadOffset(a_player))) {
                Unstick(a_player, state.skeleton.Tries());
                Police::Retarget(a_player);
            }
            state.standing = false;  // Place says whether CJ stands
            state.debugCj = valid ? std::optional(std::pair(state.anchor + RE::NiPoint3(pose.offset[0], pose.offset[1], pose.offset[2]), pose.heading)) : std::nullopt;
            // In a stealth kill's kill move the hidden player is the pair's to line up with the victim (put at CJ's
            // feet every frame, Skyrim's move waits on it and runs twice as long), as long as it stays within
            // StealthKill::kKillMoveStray of him.
            const bool killMove = valid && StealthKills::HoldsPlayer(a_player) &&
                                  a_player->GetPosition().GetDistance(state.anchor + RE::NiPoint3(pose.offset[0], pose.offset[1], pose.offset[2])) <=
                                      StealthKill::kKillMoveStray * Pose::kUnitsPerMeter;
            if (valid && !scene && !unpinned && !killMove) {  // in a scene Skyrim moves the player, and San Andreas puts CJ there
                Place(a_player, pose);
                state.placed++;
                if (pose.frame != state.lastPoseFrame) {
                    state.newPoses++;
                    state.lastPoseFrame = pose.frame;
                }
            }
            Vitals::Update(a_player, valid ? &pose : nullptr, !state.reanchoring);
            Police::Update(a_player, state.anchor, valid ? &pose : nullptr, !state.reanchoring, scene, a_delta);
            if (const auto line = Police::TakeLine(); line && !Vitals::IsDown()) {
                state.input.AddLine(line);  // CJ chased or arrested
            }
            const bool held = Vitals::IsWasted() || Police::IsBusted();  // dying or arrested
            if (held || ((knocked || state.control == Scene::Control::Cj) && !MenuHasInput())) {
                // Bleeding out, busted or knocked down, Skyrim may take its camera elsewhere (its ragdoll and bleedout cameras);
                // San Andreas's drives the view whenever CJ is his own.
                if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && !camera->IsInFirstPerson()) {
                    camera->ForceFirstPerson();
                }
            }
            CollisionSampler::Update(a_player, valid ? RE::NiPoint3(pose.velocity[0], pose.velocity[1], pose.velocity[2]) : RE::NiPoint3());
            // Ammu-Nation: open until CJ leaves it (or walks off, or Skyrim takes the player over, or he dies).
            if (AmmuNation::IsOpen() && (scene || held)) {
                AmmuNation::Close();
            }
            if (AmmuNation::IsOpen() && !MenuHasInput()) {
                auto actions = state.input.Build(0, true, true);
                // On the pad the d-pad browses too (on foot its up and down are the crew's, nothing of San Andreas's).
                actions.buttons |= (state.pad.Held(Pad::kUp) ? Protocol::kButtonLeanForward : 0u) | (state.pad.Held(Pad::kDown) ? Protocol::kButtonLeanBack : 0u);
                AmmuNation::Update(a_player, { actions.moveY, actions.buttons, std::exchange(state.shopActivate, false) }, a_delta, valid ? &pose : nullptr);
            }
            // The \ menu: open until it is closed, a scene or a Skyrim menu takes over, or the shop opens.
            if (DebugMenu::IsOpen() && (scene || held || MenuHasInput() || AmmuNation::IsOpen())) {
                DebugMenu::Close();
            }
            if (DebugMenu::IsOpen()) {
                auto actions = state.input.Build(0, true, true);
                // On the pad the d-pad browses and the stick's sides change a value; A (a vehicle's weapon button) chooses in a car too.
                actions.buttons |= (state.pad.Held(Pad::kUp) ? Protocol::kButtonLeanForward : 0u) | (state.pad.Held(Pad::kDown) ? Protocol::kButtonLeanBack : 0u);
                float moveX = actions.moveX + (state.pad.Held(Pad::kRight) ? 1.0f : 0.0f) - (state.pad.Held(Pad::kLeft) ? 1.0f : 0.0f);
                if (actions.buttons & Protocol::kButtonVehicleFire) {
                    actions.buttons |= Protocol::kButtonSprint;
                }
                DebugMenu::Update({ moveX, actions.moveY, actions.buttons, std::exchange(state.shopActivate, false) }, a_delta, valid ? &pose : nullptr);
            }
            if (!OwnMenuOpen()) {
                state.shopActivate = false;  // an E pressed as the menu closed isn't the next one's
            }
            Activation::Update(a_player, state.anchor, valid ? &pose : nullptr, MenuHasInput() || scene || OwnMenuOpen());
            const auto scope = valid ? Weapons::ScopeOf(pose.cameraMode) : Weapons::Scope::None;
            // A vehicle's first-person view sits out in front of it (Camera::OutOfBox), and CJ isn't drawn in it: San
            // Andreas puts it at his head (on a bike at his neck), where he would only be in the way.
            const bool bumper = valid && (pose.flags & Protocol::kPlayerInVehicle) && pose.cameraMode == Weapons::kCamFirstPerson;
            const bool lookingThrough = scope == Weapons::Scope::Sniper || scope == Weapons::Scope::Rocket || scope == Weapons::Scope::Camera || bumper;
            DrawCj(a_player, fromHeading, fromPitch, MenuHasInput(), lookingThrough);
            DrawVehicles(a_player, a_delta);
            DrawGear(a_delta);
            Particles::Update(a_delta);
            if (valid) {
                Arms::Draw(state.anchor, state.handover, pose, NowMs(), a_delta, lookingThrough, state.haveBodyTime ? &state.body : nullptr, state.bodyTime);
            }
            if (state.debugFrame) {
                state.debugFrame();
            }
            Shots::Update(a_player, state.anchor, state.handover);
            const RE::NiPoint3 cjFeet = state.anchor + (valid ? RE::NiPoint3(pose.offset[0], pose.offset[1], pose.offset[2]) : RE::NiPoint3());
            // On foot CJ bumps into Skyrim's actors, and with fists or a melee weapon the right mouse button or a swing
            // turns him to one; aiming a gun marks the enemy nearest the crosshair.
            const bool onFoot = valid && !(pose.flags & Protocol::kPlayerInVehicle) && !scene && !held;
            LockOn::Aim aim;
            if (onFoot && !MenuHasInput()) {
                aim.melee = (pose.weaponFlags & Protocol::kWeaponMelee) != 0;
                aim.gun = Weapons::Flashes(pose.weaponType) && scope == Weapons::Scope::Aim;
                // The test kit's held buttons (DebugHold) count as the mouse's, so its lock-on and stealth kill go as a player's.
                const std::uint32_t kit = state.debugInput ? state.debugInput->buttons : 0u;
                aim.aim = state.input.Aiming() || (kit & Protocol::kButtonAim) != 0;
                aim.fire = state.input.Firing() || (kit & Protocol::kButtonFire) != 0;
                aim.heading = pose.heading;
                aim.weapon = pose.weaponType;
                // The pad's LT (not the mouse's button) locks a gun on (DESIGN.md, Controller).
                aim.padLock = state.padOn && state.pad.LeftTrigger() >= Pad::kTriggerHeld && !state.input.MouseAiming();
                aim.shift = std::exchange(state.padShift, 0);
                aim.rightX = state.pad.RightX();
                aim.rightY = state.pad.RightY();
            }
            state.padShift = 0;
            const auto target = LockOn::Update(a_player, cjFeet, aim, a_delta);
            state.gunLock = target.gunLock;
            if (target.gunLock) {
                state.input.AddMouseCounts(target.mouseX, target.mouseY);  // the camera onto the target, published next frame
            }
            CarHits::Update(a_player, state.anchor, state.handover, valid && (pose.flags & Protocol::kPlayerInVehicle) != 0 && !scene, onFoot, target.id, target.stealth);
            StealthKills::Update(a_player, a_delta);
            // The horn clears the way: the people and animals ahead of CJ's vehicle dive aside.
            const bool honking = valid && (pose.flags & Protocol::kPlayerInVehicle) && !scene && !held && !MenuHasInput() && state.input.HornHeld();
            CarHits::Horn(a_player, honking, cjFeet + RE::NiPoint3(pose.vehicleOffset[0], pose.vehicleOffset[1], pose.vehicleOffset[2]),
                RE::NiPoint3(pose.velocity[0], pose.velocity[1], pose.velocity[2]), pose.vehicleHeading);
            Hitboxes::Update(a_player, state.anchor, state.handover, valid ? &pose : nullptr, !scene && !held);
            Looting::Update(a_player, cjFeet, valid && !(pose.flags & Protocol::kPlayerInVehicle) && !scene && !held && !MenuHasInput(), a_delta);
            // The heat seeker aims while CJ aims it, and in the Hydra or the Hunter (v23) while the lock-on, the handbrake key, is held.
            const std::uint16_t vehicleModel = valid && (pose.flags & Protocol::kPlayerInVehicle) ? pose.vehicleModel : 0;
            const bool          seekerAimed = vehicleModel ? state.input.HandbrakeHeld() && !MenuHasInput() : valid && (pose.weaponFlags & Protocol::kWeaponAiming);
            Projectiles::Update(a_player, state.anchor, state.handover, a_delta, valid && (pose.flags & Protocol::kPlayerOnFire) ? &cjFeet : nullptr,
                valid ? pose.weaponType : 0, seekerAimed, vehicleModel);
            People::Update(a_player, state.anchor, valid ? &pose : nullptr, scene || MenuHasInput());
            WorldPickups::Update(a_player, state.anchor, state.handover, a_delta, valid ? &pose : nullptr, Vitals::IsWasted() || state.reanchoring);
            Homies::Update(a_player, state.anchor, state.handover, valid ? &pose : nullptr, onFoot && !MenuHasInput(), target.id, a_delta);  // v39: the Grove Street crew
            Garage::Update(valid ? &pose : nullptr, a_delta);  // v45: the save's car gets its tuning back
            Wardrobe::Update(state.owned, state.handover, valid, valid ? pose.frame : 0, valid ? pose.characterRefused : Protocol::kSkinCj);  // v42: CJ's outfit, sent whole at each handover
            ModelView::EndFrame();
            HideSneakEye(!state.sneak);

            state.frames++;
            state.statTime += a_delta;
            if (state.statTime >= 1.0f) {
                SKSE::log::info(
                    "player sync: frames={} placed={} new poses={} cj drawn={} offset=({:.0f},{:.0f},{:.0f}) speed={:.1f} m/s heading={:.2f} view=({:.2f},{:.2f}){}",
                    state.frames, state.placed, state.newPoses, state.drawn, pose.offset[0], pose.offset[1], pose.offset[2],
                    std::hypot(pose.velocity[0], pose.velocity[1]) * Pose::kMetersPerUnit, pose.heading, pose.viewHeading,
                    pose.viewPitch, (pose.flags & Protocol::kPlayerInVehicle) ? " in a vehicle" : (pose.flags & Protocol::kPlayerGrounded) ? "" : " in the air");
                state.statTime = 0.0f;
                state.frames = state.placed = state.newPoses = state.drawn = 0;
            }
        }

        // A save that had San Andreas on the player: once the game is up and the link too, the handover
        // resumes, and the car it was in goes back under CJ.
        // A loaded save had San Andreas on the player: it's taken again only once the game has settled (Settle::Gate: a
        // couple of seconds of normal frames after the loading screen), not while Skyrim is still finishing the load.
        void TryResume(RE::PlayerCharacter* a_player, float a_delta)
        {
            auto*         ui = RE::UI::GetSingleton();
            auto*         cell = a_player->GetParentCell();
            Settle::Frame frame;
            frame.linkUp = LinkService::Get().IsUp();
            frame.loadingMenu = ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
            frame.paused = GamePaused();
            frame.player3D = a_player->Is3DLoaded();
            frame.cellAttached = cell && cell->IsAttached();
            frame.busy = StreamTest::Running();  // the stream test moves the player first; CJ comes back after it
            frame.delta = a_delta;
            if (!state.settle.Armed()) {
                state.settle.Start();
            }
            if (!state.settle.Tick(frame)) {
                return;
            }
            state.resumePending = false;
            state.carRequest = state.resume.car;
            state.carForNext = state.carRequest.model != 0;
            Garage::Car tuned;  // the handover brings the car in its colours, this the rest
            tuned.model = state.carRequest.model;
            tuned.paintJob = state.carRequest.paintJob;
            std::copy(std::begin(state.carRequest.colours), std::end(state.carRequest.colours), tuned.colours);
            std::copy(std::begin(state.carRequest.upgrades), std::end(state.carRequest.upgrades), tuned.upgrades);
            Garage::DressWhenDriven(tuned);
            SKSE::log::info("player sync: the loaded save had San Andreas on the player, resuming{}",
                state.carForNext ? std::format(" in a vehicle of model {}", state.carRequest.model) : std::string());
            TakeOver(a_player);
            state.carForNext = false;
        }

        struct UpdateHook
        {
            static void thunk(RE::PlayerCharacter* a_player, float a_delta)
            {
                original(a_player, a_delta);
                // CJ's model comes whenever the link comes up, also while Skyrim has the player.
                LinkService::Get().Receive([](Protocol::MessageType a_type, const std::uint8_t* a_data, std::uint32_t a_size) {
                    if (a_type == Protocol::MessageType::ModelChunk) {
                        ModelView::OnChunk(a_data, a_size);
                    } else if (a_type == Protocol::MessageType::Shot && state.owned) {
                        Shots::Queue(a_data, a_size);
                    } else if (a_type == Protocol::MessageType::Projectile && state.owned) {
                        Projectiles::Queue(a_data, a_size);
                    } else if (a_type == Protocol::MessageType::PickupEvent) {
                        WorldPickups::Queue(a_data, a_size);
                    } else if (a_type == Protocol::MessageType::Impact && state.owned) {
                        CarHits::Queue(a_data, a_size);
                    }
                });
                // The link coming up while Skyrim has the player: San Andreas's first read of the input only seeds its
                // counts, so it reads them as they stand before a sound cue needs one.
                const bool up = LinkService::Get().IsUp();
                if (up && !state.linkUp && !state.owned) {
                    Publish();
                }
                if (!up) {
                    LinkService::ShowMismatch();
                }
                state.linkUp = up;
                state.linkSeen = state.linkSeen || up;
                SceneLights::Frame();  // before Drive lights any
                UpdatePad(a_player);  // before Drive publishes the input
                if (state.owned && a_delta > 0.0f) {
                    Drive(a_player, a_delta);
                } else if (state.resumePending && !state.owned) {
                    TryResume(a_player, a_delta);
                }
                if (!state.owned) {
                    StreamTest::Update(a_player, a_delta);
                }
                HitTest::Update(a_player, a_delta);
                LoadTest::Update(a_player, a_delta);
                Arms::Update();
                CheatCodes::Update();
                Police::Sweep(a_delta);
                Homies::Sweep(a_delta);
                GunRewards::Update();
                Respawns::Update(state.owned, a_delta);
                Turf::Update(state.owned, a_delta);
                if (a_delta > 0.0f) {
                    // A quest's title or its mission passed, CJ's intro line: San Andreas plays the sound, whoever has the player.
                    if (const auto cue = Missions::Update(a_delta)) {
                        state.input.AddCue(cue);
                        Publish();
                    }
                }
                Shouting::Update(a_player, state.owned);
                Protocol::PlayerState pose{};
                const bool posed = state.owned && LinkService::Get().ReadPlayer(pose) && pose.handover == state.handover;
                SaHud::SetWeapon(posed ? &pose : nullptr);
                if (Overlay::ScreenshotSaved()) {
                    SaHud::ShowHelp("Screenshot saved", 3.0f);
                }
                SkyrimMessages::Update(state.owned);
                SaHud::Update(a_delta, state.owned, MenuHasInput());
                Audio::Update(a_delta, state.owned, GamePaused(), posed ? &pose : nullptr, Missions::CuePlaying());
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        constexpr int kMovementHook = 0;
        constexpr int kActivateHook = 11;

        // Skyrim's own handlers refuse while San Andreas has the player, but for its movement and
        // activate keys while the player sits: those stand it up again. In a dialogue the activate
        // key skips the speaker's line, as in Skyrim. Its Shout key isn't blocked.
        template <int N>
        struct BlockHook
        {
            static bool thunk(RE::PlayerInputHandler* a_handler, RE::InputEvent* a_event)
            {
                const bool standUp = (N == kMovementHook || N == kActivateHook) && state.control == Scene::Control::Seated;
                const bool talking = N == kActivateHook && Conversation::DialogueOpen();
                return (!state.owned || standUp || talking) && original(a_handler, a_event);
            }
            static inline REL::Relocation<decltype(thunk)> original;

            static void Install(REL::VariantID a_vtable)
            {
                REL::Relocation<std::uintptr_t> vtable{ a_vtable };
                original = vtable.write_vfunc(0x1, thunk);
            }
        };

        struct FavoritesHook
        {
            static bool thunk(RE::FavoritesHandler* a_handler, RE::InputEvent* a_event)
            {
                return !state.owned && original(a_handler, a_event);
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        // Only Escape, Tab and the console open Skyrim's menus while San Andreas has the player (Input::OpensSkyrimMenu).
        // M, the map, doesn't: it's a letter of the cheat codes, and the map is in Tab's menu. Nor does T, the wait menu:
        // / opens it instead (WaitKey).
        // On the pad (DESIGN.md, Controller) Back is held back from Skyrim's wait menu in either game, so a second's hold can
        // hand the player over (Pad::Mapper), and a tap with Skyrim on the player opens the menu through Skyrim's own
        // handler (OpenWaitMenu). While CJ has the player only the pad's journal (Start) and tween menu (B) open.
        struct MenuOpenHook
        {
            static bool thunk(RE::MenuOpenHandler* a_handler, RE::InputEvent* a_event)
            {
                if (state.padOn && a_event && a_event->GetDevice() == RE::INPUT_DEVICE::kGamepad) {
                    auto* button = a_event->AsButtonEvent();
                    auto* events = RE::UserEvents::GetSingleton();
                    if (button && events) {
                        const auto& event = button->QUserEvent();
                        // B's tween menu waits for its hold while CJ has the player (UpdatePad opens it): a tap is Circle in a cheat.
                        if (event == events->wait || (state.owned && event != events->journal)) {
                            return false;
                        }
                    }
                }
                if (state.owned && a_event && a_event->GetDevice() == RE::INPUT_DEVICE::kKeyboard) {
                    if (auto* button = a_event->AsButtonEvent(); button && !Input::OpensSkyrimMenu(button->GetIDCode())) {
                        return false;
                    }
                }
                return original(a_handler, a_event);
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        // Back tapped on the pad while Skyrim has the player, or / while CJ has it: its wait menu, through Skyrim's own
        // menu open handler (which refuses it where Skyrim would: in combat, in the air), as the press MenuOpenHook held back.
        void OpenMenu(const RE::BSFixedString& a_userEvent, std::uint32_t a_id, RE::INPUT_DEVICE a_device = RE::INPUT_DEVICE::kGamepad)
        {
            auto* controls = RE::MenuControls::GetSingleton();
            auto* handler = controls ? controls->menuOpenHandler : nullptr;
            if (!handler) {
                return;
            }
            for (const float value : { 1.0f, 0.0f }) {
                auto* event = RE::ButtonEvent::Create(a_device, a_userEvent, a_id, value, value > 0.0f ? 0.0f : 0.1f);
                if (!event) {
                    return;
                }
                if (MenuOpenHook::original(handler, event)) {
                    handler->ProcessButton(event);
                }
                RE::free(event);
            }
        }

        void OpenWaitMenu()
        {
            if (auto* events = RE::UserEvents::GetSingleton()) {
                OpenMenu(events->wait, Pad::kBack);
            }
        }

        // / while CJ has the player, on foot: Skyrim's wait menu, since T is a letter of the cheat codes here.
        void WaitKey()
        {
            if (!state.owned || MenuHasInput() || OwnMenuOpen() || Vitals::IsWasted() || Police::IsBusted()) {
                return;
            }
            if (InVehicle()) {
                SaHud::ShowHelp("Get out of the vehicle to wait.", 3.0f);
                return;
            }
            auto* events = RE::UserEvents::GetSingleton();
            if (!events) {
                return;
            }
            // Skyrim refuses to wait "in the air", asking the hidden player's character controller, which rarely finds
            // the ground under CJ's feet (standing.h) and is put back in the air by the physics between Place's frames.
            // So right before Skyrim asks, the controller is made to say what CJ does: while he stands it stands, as
            // Place stands it for fast travel; while he jumps, falls or rises (not standing) it's in the air, which it
            // may not be (it sits where Place put it), and Skyrim refuses with its own message. Swimming is left to
            // Skyrim's own rule.
            auto*     player = RE::PlayerCharacter::GetSingleton();
            auto*     controller = player ? player->GetCharController() : nullptr;
            WaitPress press;
            press.pressed = true;
            press.standing = state.standing;
            press.controller = controller ? StateName(controller->context.currentState) : "none";
            press.midairBefore = player && player->IsInMidair();
            if (player && state.standing) {
                Stand(player);
            } else if (controller && controller->context.currentState != RE::hkpCharacterStateType::kSwimming) {
                controller->context.currentState = RE::hkpCharacterStateType::kInAir;
            }
            press.midairAfter = player && player->IsInMidair();
            state.lastWait = press;
            SKSE::log::info("player sync: / pressed: Skyrim's wait menu, as T without CJ (CJ {}, the player's controller {}, mid-air {} -> {})",
                press.standing ? "standing" : "not standing", press.controller, press.midairBefore, press.midairAfter);
            OpenMenu(events->wait, Input::kDikWait, RE::INPUT_DEVICE::kKeyboard);
        }

        // Skyrim's Shout on the pad (RB) is the handbrake while CJ is in a vehicle (DESIGN.md, Controller): Z still shouts.
        struct ShoutHook
        {
            static bool thunk(RE::ShoutHandler* a_handler, RE::InputEvent* a_event)
            {
                if (state.owned && state.padOn && a_event && a_event->GetDevice() == RE::INPUT_DEVICE::kGamepad && (InVehicle() || !state.shoutGate.Open())) {
                    return false;  // a tap of RB is R1 in a cheat; held, UpdatePad starts the Shout and the rest of the hold comes through
                }
                return original(a_handler, a_event);
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        // RB held kHoldGate on foot: Skyrim's Shout starts, as its press would have (ShoutHook held the press back).
        void StartShout()
        {
            auto* controls = RE::PlayerControls::GetSingleton();
            auto* events = RE::UserEvents::GetSingleton();
            auto* handler = controls ? controls->shoutHandler : nullptr;
            auto* event = handler && events ? RE::ButtonEvent::Create(RE::INPUT_DEVICE::kGamepad, events->shout, Pad::kRightShoulder, 1.0f, 0.0f) : nullptr;
            if (!event) {
                return;
            }
            if (ShoutHook::original(handler, event)) {
                handler->ProcessButton(event, &controls->data);
            }
            RE::free(event);
        }

        // A pad press while CJ has the player: into San Andreas's console cheat sequences (PadCheats).
        void PadCheat(std::uint32_t a_id)
        {
            if (!state.owned || MenuHasInput() || OwnMenuOpen() || Vitals::IsWasted() || Police::IsBusted()) {
                return;
            }
            if (const auto* cheat = state.padCheats.Press(a_id)) {
                static const CheatCodes::World world{ CheatSpawn, CjVehicle, CjHydraulics };
                SKSE::log::info("cheats: {} entered on the pad, as San Andreas's console sequence", cheat->code);
                state.padCheatsDone++;
                CheatCodes::Finish(*cheat, world);
            }
        }

        // F10, or Back held a second on the pad: the player to CJ or back to Skyrim.
        void ToggleHandover(const char* a_reason)
        {
            if (state.owned) {
                Release(a_reason);
            } else if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                TakeOver(player);
            }
        }

        // E pressed, or LB on the pad, with CJ on foot: buys in Ammu-Nation, swaps for a weapon pickup he stands on, or
        // activates what he faces through Skyrim.
        void ActivateKey(RE::PlayerCharacter* a_player)
        {
            if (MenuHasInput() || Police::IsBusted()) {
                return;
            }
            if (OwnMenuOpen()) {
                state.shopActivate = true;  // buys, in the shop; chooses, in the \ menu
            } else if (WorldPickups::Activate()) {
                // CJ stands on a weapon pickup: E swaps his gun for it, and nothing of Skyrim's is activated
            } else if (a_player) {
                Activation::Activate(a_player, state.input.Layout());  // what CJ faces, through Skyrim's own activation
            }
        }

        // Once a frame, whoever has the player: the pad's actions (Pad::Mapper) into the input CJ gets, Back's tap and hold.
        void UpdatePad(RE::PlayerCharacter* a_player)
        {
            const auto now = std::chrono::steady_clock::now();
            const float seconds = state.padTime == std::chrono::steady_clock::time_point{} ? 0.0f
                                                                                           : (std::min)(std::chrono::duration<float>(now - state.padTime).count(), 0.25f);
            state.padTime = now;
            if (!state.padOn) {
                return;
            }
            Protocol::PlayerState pose{};
            const bool posed = state.owned && LinkService::Get().ReadPlayer(pose) && pose.handover == state.handover;
            const bool inVehicle = posed && (pose.flags & Protocol::kPlayerInVehicle) != 0;
            const auto context = !inVehicle ? Pad::Context::OnFoot : pose.vehicleModel == Pad::kModelHydra ? Pad::Context::Hydra : Pad::Context::Vehicle;
            const bool scoped = posed && !inVehicle && Weapons::ScopeOf(pose.cameraMode) != Weapons::Scope::None;
            const bool live = state.owned && !MenuHasInput();
            const auto frame = state.pad.Update(seconds, context, state.owned, live, scoped, state.padLook);
            if (frame.handover) {
                SKSE::log::info("player sync: Back held on the pad: the handover, as F10");
                ToggleHandover("Back held on the pad");
                return;
            }
            if (frame.waitTap && !state.owned && !MenuHasInput()) {
                OpenWaitMenu();
            }
            if (!state.owned) {
                state.tweenGate.Update(false, seconds);
                state.shoutGate.Update(false, seconds);
                return;
            }
            // B and RB do Skyrim's thing once held (DESIGN.md, Controller): their taps are Circle and R1 in a cheat sequence.
            if (state.tweenGate.Update(state.pad.Held(Pad::kB) && !MenuHasInput(), seconds)) {
                if (auto* events = RE::UserEvents::GetSingleton()) {
                    SKSE::log::info("player sync: B held on the pad: Skyrim's tween menu");
                    OpenMenu(events->tweenMenu, Pad::kB);
                }
            }
            if (state.shoutGate.Update(state.pad.Held(Pad::kRightShoulder) && live && !inVehicle, seconds)) {
                SKSE::log::info("player sync: RB held on the pad: Skyrim's Shout");
                StartShout();
            }
            state.input.SetPad(frame.actions);
            const bool locked = state.gunLock && !inVehicle && state.pad.LeftTrigger() >= Pad::kTriggerHeld;
            if (!locked) {
                // The right stick looks, but not while the gun lock steers the camera (pushed hard it drops the lock instead).
                const double scale = LookScale(state.padSensitivity, true);
                state.input.AddMouseCounts(frame.mouseX * scale, OwnMenuOpen() ? 0.0 : frame.mouseY * scale);
            }
            const bool forCj = live && !OwnMenuOpen();
            const bool own = forCj && state.control == Scene::Control::Cj && !Vitals::IsDown();
            if (locked) {
                state.padShift = frame.nextSteps - frame.prevSteps;  // the d-pad shifts the lock, as San Andreas's L2 and R2 while targeting
            } else {
                for (int i = 0; i < frame.nextSteps + frame.prevSteps && forCj; ++i) {
                    state.input.AddWheel(i < frame.nextSteps);  // weapons on foot, stations in a vehicle
                }
            }
            if (frame.insult && own && !state.pad.Held(Pad::kLeftThumb)) {  // R3 with L3 down is the menu's chord
                state.input.AddInsult();
            }
            if (frame.activate && (!inVehicle || DebugMenu::IsOpen())) {
                ActivateKey(a_player);
            }
            // L3 and R3 together: the \ menu, as the key opens it.
            const bool chord = state.pad.Held(Pad::kLeftThumb) && state.pad.Held(Pad::kRightThumb);
            if (chord && !state.padChord) {
                MenuKey(true);
            }
            state.padChord = chord;
        }

        // F5 and F9: as in San Andreas, no saving (or loading) while wanted. Skyrim's load clearing the world with the
        // pursuit mid-fight in it crashed in its combat code; quicksaves and quickloads wait until the heat is gone.
        struct QuickSaveLoadHook
        {
            // Skyrim asks this of every input event (every key, the mouse): only F5's and F9's own (their user events) are
            // looked at, and the message comes once per press, at most every few seconds (Wanted::QuickNag).
            static bool thunk(RE::QuickSaveLoadHandler* a_handler, RE::InputEvent* a_event)
            {
                auto* button = state.owned && a_event ? a_event->AsButtonEvent() : nullptr;
                auto* events = RE::UserEvents::GetSingleton();
                if (!button || !events || (button->QUserEvent() != events->quicksave && button->QUserEvent() != events->quickload)) {
                    return original(a_handler, a_event);
                }
                const bool pressed = button->IsDown();
                if (Police::QuickAllowed(pressed)) {
                    return original(a_handler, a_event);
                }
                static auto shown = std::chrono::steady_clock::time_point{};
                const auto  now = std::chrono::steady_clock::now();
                const float since = shown == std::chrono::steady_clock::time_point{} ? 1e9f : std::chrono::duration<float>(now - shown).count();
                if (Wanted::QuickNag(pressed, since)) {
                    shown = now;
                    SaHud::ShowHelp(Turf::Attackers() > 0 ? "Finish the fight first. You can't quick save or quickload while Grove Street's turf is under attack."
                                                          : "Lose the heat first. You can't quick save or quickload while the law is after you.",
                        4.0f);
                }
                return false;
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        class InputSink : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
            {
                bool changed = false;
                for (auto* e = a_event ? *a_event : nullptr; e; e = e->next) {
                    if (e->GetDevice() == RE::INPUT_DEVICE::kGamepad) {
                        // The pad (DESIGN.md, Controller): its state here, its actions once a frame in UpdatePad.
                        if (!state.padOn) {
                            continue;
                        }
                        if (e->GetEventType() == RE::INPUT_EVENT_TYPE::kThumbstick) {
                            auto* stick = static_cast<RE::ThumbstickEvent*>(e);
                            state.pad.SetStick(stick->IsRight(), stick->xValue, stick->yValue);
                            state.padLast = true;
                        } else if (auto* pressed = e->AsButtonEvent()) {
                            if (state.pad.SetButton(pressed->GetIDCode(), pressed->Value())) {
                                PadCheat(pressed->GetIDCode());
                            }
                            state.padLast = true;
                        }
                        continue;
                    }
                    if (e->GetDevice() == RE::INPUT_DEVICE::kKeyboard || e->GetEventType() == RE::INPUT_EVENT_TYPE::kButton) {
                        state.padLast = false;  // a key or a mouse button: the help box names keys again
                    }
                    if (auto* move = e->AsMouseMoveEvent()) {
                        if (MenuHasInput() || OwnMenuOpen()) {
                            continue;  // moves the menu's cursor, not San Andreas's camera
                        }
                        const double scale = LookScale(state.mouseSensitivity, false);
                        state.input.AddMouseCounts(move->mouseInputX * scale, move->mouseInputY * scale);
                        changed = true;
                        continue;
                    }
                    auto* button = e->AsButtonEvent();
                    if (button && button->GetDevice() == RE::INPUT_DEVICE::kMouse) {
                        if (!state.owned) {
                            continue;
                        }
                        const auto id = button->GetIDCode();
                        const bool forCj = !MenuHasInput() && !OwnMenuOpen();  // CJ's to use: no menu or shop has the input
                        if (id == RE::BSWin32MouseDevice::Key::kLeftButton) {
                            state.input.SetFire(button->IsPressed() && forCj);  // fires the weapon on foot
                            changed = true;
                        } else if (id == RE::BSWin32MouseDevice::Key::kRightButton) {
                            state.input.SetAim(button->IsPressed() && forCj);
                            changed = true;
                        } else if (id == RE::BSWin32MouseDevice::Key::kMiddleButton) {
                            // In a vehicle San Andreas's look behind, held (v23). On foot the swear key: CJ swears to
                            // himself, San Andreas plays it.
                            state.input.SetLookBehind(button->IsPressed() && forCj);
                            changed = true;
                            if (button->IsDown() && forCj && state.control == Scene::Control::Cj && !Vitals::IsDown() && !InVehicle()) {
                                state.input.AddSwear();
                            }
                        } else if (button->IsDown() && forCj &&
                                   (id == RE::BSWin32MouseDevice::Key::kWheelUp || id == RE::BSWin32MouseDevice::Key::kWheelDown)) {
                            state.input.AddWheel(id == RE::BSWin32MouseDevice::Key::kWheelUp);  // the radio in a vehicle, the weapons on foot
                            changed = true;
                        }
                        continue;
                    }
                    if (!button || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                        continue;
                    }
                    const auto code = button->GetIDCode();
                    if (code == Input::kDikF10) {
                        if (button->IsDown()) {
                            Toggle();
                        }
                        continue;
                    }
                    if (code == Input::kDikF11) {
                        // A screenshot of what's on screen, San Andreas's HUD and Skyrim's own included.
                        if (button->IsDown()) {
                            Overlay::Screenshot(Ini::Value("Screenshots", "Dir"));  // the launcher's Screenshots folder
                        }
                        continue;
                    }
                    // Every letter goes into San Andreas's cheat string as well.
                    if (button->IsDown()) {
                        TypeCheat(code);
                    }
                    if (code == Input::kDikX && state.owned) {
                        // The insult key: CJ insults whoever's about, San Andreas plays it.
                        if (button->IsDown() && !MenuHasInput() && !OwnMenuOpen() && state.control == Scene::Control::Cj && !Vitals::IsDown()) {
                            state.input.AddInsult();
                            changed = true;
                        }
                        continue;
                    }
                    if (code == Input::kDikG && state.owned && !InVehicle()) {
                        if (button->IsDown()) {
                            CrewKey(code);
                        }
                        continue;
                    }
                    if (code == Input::kDikE && state.owned && (!InVehicle() || DebugMenu::IsOpen())) {
                        if (button->IsDown()) {
                            ActivateKey(RE::PlayerCharacter::GetSingleton());
                        }
                        continue;
                    }
                    if (code == Input::kDikEquals && state.owned && Arms::DebugKeyEnabled()) {
                        if (button->IsDown() && !MenuHasInput()) {
                            Arms::DebugKey();  // the dev key: San Andreas's next weapon set
                        }
                        continue;
                    }
                    if (code == Input::kDikSemicolon && state.owned && state.devKeys) {
                        if (button->IsDown() && !MenuHasInput()) {
                            NextDevPick();  // the dev key: the next vehicle ' spawns
                        }
                        continue;
                    }
                    if (code == Input::kDikApostrophe && state.owned && state.devKeys && button->IsDown() && !MenuHasInput() &&
                        !VehicleKinds::Spawnable(state.input.DevModel())) {
                        const auto model = state.input.DevModel();
                        SaHud::ShowHelp(std::string(VehicleKinds::TraitsOf(VehicleKinds::KindOf(model)).refusal), 4.0f);
                        SKSE::log::info("player sync: the dev key would spawn {}, which can't come: {}", VehicleKinds::Label(model),
                            VehicleKinds::TraitsOf(VehicleKinds::KindOf(model)).refusal);
                        continue;
                    }
                    if (code == Input::kDikApostrophe && !state.devKeys) {
                        continue;
                    }
                    if (code == state.menuKey && state.owned) {
                        if (button->IsDown()) {
                            MenuKey(false);
                        }
                        continue;
                    }
                    if (code == Input::kDikWait && state.owned) {
                        if (button->IsDown()) {
                            WaitKey();  // Skyrim's wait menu, as T opens it without CJ
                        }
                        continue;
                    }
                    // San Andreas's radio keys (v23), in a vehicle: a station on each press, as the wheel's steps.
                    if (const int step = Input::RadioStepFromScanCode(code); step && button->IsDown() && state.owned && !MenuHasInput() && InVehicle()) {
                        state.input.AddWheel(step > 0);
                    }
                    // A spawn key typed into the console or a menu (or the shop) spawns nothing.
                    state.input.SetKey(code, button->IsPressed(), !MenuHasInput() && !OwnMenuOpen());
                    changed = true;
                }
                if (changed && state.owned) {
                    Publish();
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            static void NextDevPick()
            {
                const auto model = state.devPicker.Next();
                state.input.SetDevModel(model);
                const bool can = VehicleKinds::Spawnable(model);
                SaHud::ShowHelp(can ? std::format("Dev pick: {}. ' spawns it", VehicleKinds::Label(model))
                                    : std::format("Dev pick: {}, which can't spawn", VehicleKinds::Label(model)),
                    4.0f);
                SKSE::log::info("player sync: dev pick {}", VehicleKinds::Label(model));
            }

            static void Toggle() { ToggleHandover("F10"); }
        };

        // Skyrim positioning the player: a load door (a city's gate too), fast travel, coc, a script's
        // MoveTo. Drive re-anchors CJ once the player has a cell there.
        class PositionSink : public RE::BSTEventSink<RE::PositionPlayerEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::PositionPlayerEvent* a_event, RE::BSTEventSource<RE::PositionPlayerEvent>*) override
            {
                if (state.owned && !state.placing && a_event && a_event->type.any(RE::PositionPlayerEvent::EVENT_TYPE::kFinish)) {
                    state.positioned = true;
                    SKSE::log::info("player sync: Skyrim positioned the player");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // A menu opening pauses the game in the same frame; tell San Andreas right away.
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                bool pauses = false;
                if (a_event && a_event->opening && a_event->menuName == RE::LoadingMenu::MENU_NAME) {
                    SceneLights::OnLoadScreen();  // whoever has the player: the lights stay there, dark, after F10 too
                }
                if (state.owned && a_event) {
                    if (a_event->opening) {
                        Looting::OnMenuOpening(a_event->menuName.c_str());  // no inventory, barter or container menu as CJ
                        // The map pauses the game: nothing moves the player until it fast travels, so it stands as CJ does.
                        if (a_event->menuName == RE::MapMenu::MENU_NAME && state.standing && !state.down.Unpinned()) {
                            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                                const auto was = Stand(player);
                                SKSE::log::info("player sync: the map opens with CJ standing: the player stands too (it was {})", StateName(was));
                            }
                        } else if (a_event->menuName == RE::MapMenu::MENU_NAME) {
                            SKSE::log::info("player sync: the map opens with CJ not standing{}: fast travel is Skyrim's call", state.down.Unpinned() ? " (knocked down)" : "");
                        }
                        auto* ui = RE::UI::GetSingleton();
                        auto  menu = ui ? ui->GetMenu(a_event->menuName) : nullptr;
                        pauses = menu && menu->PausesGame();
                    }
                    Publish(pauses || MenuHasInput(), pauses || GamePaused());
                }
                if (pauses || GamePaused()) {
                    Audio::SetPaused(true);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_PlayerCharacter[0] };
        UpdateHook::original = vtable.write_vfunc(0xAD, UpdateHook::thunk);
        REL::Relocation<std::uintptr_t> favorites{ RE::VTABLE_FavoritesHandler[0] };
        FavoritesHook::original = favorites.write_vfunc(0x1, FavoritesHook::thunk);
        REL::Relocation<std::uintptr_t> menuOpen{ RE::VTABLE_MenuOpenHandler[0] };
        MenuOpenHook::original = menuOpen.write_vfunc(0x1, MenuOpenHook::thunk);
        REL::Relocation<std::uintptr_t> shout{ RE::VTABLE_ShoutHandler[0] };
        ShoutHook::original = shout.write_vfunc(0x1, ShoutHook::thunk);
        REL::Relocation<std::uintptr_t> quick{ RE::VTABLE_QuickSaveLoadHandler[0] };
        QuickSaveLoadHook::original = quick.write_vfunc(0x1, QuickSaveLoadHook::thunk);
        BlockHook<kMovementHook>::Install(RE::VTABLE_MovementHandler[0]);
        BlockHook<1>::Install(RE::VTABLE_LookHandler[0]);
        BlockHook<2>::Install(RE::VTABLE_SprintHandler[0]);
        BlockHook<3>::Install(RE::VTABLE_AutoMoveHandler[0]);
        BlockHook<4>::Install(RE::VTABLE_ToggleRunHandler[0]);
        BlockHook<5>::Install(RE::VTABLE_RunHandler[0]);
        BlockHook<6>::Install(RE::VTABLE_JumpHandler[0]);
        BlockHook<7>::Install(RE::VTABLE_SneakHandler[0]);
        BlockHook<8>::Install(RE::VTABLE_TogglePOVHandler[0]);
        BlockHook<9>::Install(RE::VTABLE_AttackBlockHandler[0]);
        BlockHook<10>::Install(RE::VTABLE_ReadyWeaponHandler[0]);
        BlockHook<kActivateHook>::Install(RE::VTABLE_ActivateHandler[0]);
        BlockHook<13>::Install(RE::VTABLE_FirstPersonState[1]);  // its zoom and POV keys
        BlockHook<14>::Install(RE::VTABLE_ThirdPersonState[1]);
        Conversation::Install();
        Police::Install();
        Vitals::Install();
        SKSE::log::info("player sync: PlayerCharacter::Update and Skyrim's player input handlers hooked, F10 hands the player to San Andreas");
    }

    bool PadInUse() { return state.padOn && state.padLast; }

    void DebugPad(std::uint32_t a_id, float a_value)
    {
        if (state.pad.SetButton(a_id, a_value)) {
            PadCheat(a_id);  // as the input sink does
        }
        state.padLast = true;
    }

    int DebugPadCheats() { return state.padCheatsDone; }

    DebugLookState DebugLook()
    {
        return DebugLookState{ .mouse = state.mouseSensitivity ? state.mouseSensitivity->GetFloat() : 0.0f,
            .pad = state.padSensitivity ? state.padSensitivity->GetFloat() : 0.0f, .mouseMin = state.mouseRange.min, .mouseMax = state.mouseRange.max,
            .padMin = state.padRange.min, .padMax = state.padRange.max, .mouseScale = LookScale(state.mouseSensitivity, false),
            .padScale = LookScale(state.padSensitivity, true) };
    }

    void DebugSetLook(float a_mouse, float a_pad)
    {
        if (a_mouse >= 0.0f && state.mouseSensitivity) {
            state.mouseSensitivity->data.f = a_mouse;
        }
        if (a_pad >= 0.0f && state.padSensitivity) {
            state.padSensitivity->data.f = a_pad;
        }
    }

    bool DebugResetLook(const std::filesystem::path& a_copy)
    {
        Ini::Set("Input", "LookReset", "0", "1: AhShitRim has moved Skyrim's Look Sensitivity sliders to their middle once (never again)");
        // Not written to SkyrimPrefs.ini: in a test session the file on disk is the player's own once Skyrim has loaded.
        // The same write goes to a_copy instead.
        ResetLookOnce(false);
        return WriteLookPrefs(&a_copy);
    }

    void DebugStick(bool a_right, float a_x, float a_y)
    {
        state.pad.SetStick(a_right, a_x, a_y);
        state.padLast = true;
    }

    void OnDataLoaded()
    {
        static InputSink inputSink;
        static MenuSink  menuSink;
        Conversation::OnDataLoaded();
        SkyrimMessages::OnDataLoaded();
        const auto layout = Ini::Value("Input", "KeyLayout");
        state.input.SetLayout(Input::ParseKeyLayout(layout));
        SKSE::log::info("player sync: {} key layout ([Input] KeyLayout={} in {})", Input::NameOf(state.input.Layout()), layout.empty() ? "unset" : layout,
            Ini::kPath);
        // The pad (DESIGN.md, Controller), from Skyrim's own gamepad events: Skyrim's gamepad setting has to be on.
        const auto pad = Ini::Value("Input", "Pad");
        state.padOn = pad.empty() || pad != "0";
        state.padLook.lookSpeed = Pad::ParseNumber(Ini::Value("Input", "PadLookSpeed"), state.padLook.lookSpeed, 100.0f, 10000.0f);
        state.padLook.aimShare = Pad::ParseNumber(Ini::Value("Input", "PadAimSpeed"), state.padLook.aimShare, 0.05f, 2.0f);
        state.padLook.invertY = Ini::Value("Input", "PadInvertY") == "1";
        if (auto* prefs = RE::INIPrefSettingCollection::GetSingleton()) {
            state.mouseSensitivity = prefs->GetSetting(LookSensitivity::kMouseSetting);
            state.padSensitivity = prefs->GetSetting(LookSensitivity::kPadSetting);
        }
        state.mouseRange = LookRange(LookSensitivity::kMouseMinSetting, LookSensitivity::kMouseMaxSetting, LookSensitivity::kMouseRange);
        state.padRange = LookRange(LookSensitivity::kPadMinSetting, LookSensitivity::kPadMaxSetting, LookSensitivity::kPadRange);
        SKSE::log::info("player sync: look sliders: mouse {:.4f} to {:.4f}, pad {:.4f} to {:.4f}", state.mouseRange.min, state.mouseRange.max,
            state.padRange.min, state.padRange.max);
        ResetLookOnce();
        SKSE::log::info("player sync: CJ's look follows Skyrim's look sensitivity: mouse {}, pad {}",
            state.mouseSensitivity ? std::format("{:.4f} (x{:.2f})", state.mouseSensitivity->GetFloat(), LookScale(state.mouseSensitivity, false)) : "not found, x1",
            state.padSensitivity ? std::format("{:.4f} (x{:.2f})", state.padSensitivity->GetFloat(), LookScale(state.padSensitivity, true)) : "not found, x1");
        auto*      devices = RE::BSInputDeviceManager::GetSingleton();
        const bool skyrimPad = devices && devices->IsGamepadEnabled();
        SKSE::log::info("player sync: the pad is {} ([Input] Pad), look speed {:.0f}, aiming {:.2f}{}; Skyrim's gamepad setting is {}", state.padOn ? "on" : "off",
            state.padLook.lookSpeed, state.padLook.aimShare, state.padLook.invertY ? ", inverted" : "", skyrimPad ? "on" : "off (Settings, Controls, Gamepad: no pad events reach us)");
        // [Menu] Key: the \ menu's key, a DirectInput scan code (decimal, or hex with 0x); \ by default.
        if (const auto menuKey = Ini::Value("Menu", "Key"); !menuKey.empty()) {
            try {
                const auto code = std::stoul(menuKey, nullptr, 0);
                if (code > 0 && code < 256) {
                    state.menuKey = static_cast<std::uint32_t>(code);
                }
            } catch (...) {
                SKSE::log::warn("player sync: [Menu] Key={} is not a scan code, the menu stays on \\", menuKey);
            }
        }
        SKSE::log::info("player sync: the menu key is scan code 0x{:02X} ([Menu] Key)", state.menuKey);
        const auto devKeys = Ini::Value("Debug", "VehicleKeys");
        state.devKeys = devKeys.empty() || devKeys != "0";
        const auto devList = Ini::Value("Debug", "Vehicles");
        state.devPicker.SetModels(VehicleKinds::ParseModels(devList));
        state.input.SetDevModel(state.devKeys ? state.devPicker.Current() : 0);
        SKSE::log::info("player sync: the dev vehicle keys (; picks, ' spawns) are {} ([Debug] VehicleKeys={}), {} picks{} ([Debug] Vehicles={}), the first {}",
            state.devKeys ? "on" : "off", devKeys.empty() ? "unset" : devKeys, state.devPicker.Count(), devList.empty() ? " built in" : "",
            devList.empty() ? "unset" : devList, VehicleKinds::Label(state.devPicker.Current()));
        const auto cleo = Ini::Value("Experimental", "CleoScripts");
        state.input.SetCleoScripts(CleoScripts::Enabled(cleo));
        SKSE::log::info("player sync: CLEO scripts in San Andreas are {} ([Experimental] CleoScripts={} in {}, experimental)",
            CleoScripts::Enabled(cleo) ? "ON" : "off", cleo.empty() ? "unset" : cleo, Ini::kPath);
        Balance::OnDataLoaded();
        Arms::OnDataLoaded();
        CheatCodes::OnDataLoaded();
        Homies::OnDataLoaded();
        Shots::OnDataLoaded();
        StealthKills::OnDataLoaded();
        People::OnDataLoaded();
        Projectiles::OnDataLoaded();
        GunRewards::OnDataLoaded();
        Respawns::OnDataLoaded();
        Turf::OnDataLoaded();
        Missions::OnDataLoaded();
        Shouting::OnDataLoaded();
        Riders::OnDataLoaded();
        Hitboxes::OnDataLoaded();
        DebugMenu::OnDataLoaded();
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink(&inputSink);
        }
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&menuSink);
        }
        static PositionSink positionSink;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            player->AsPositionPlayerEventSource()->AddEventSink(&positionSink);
        }
    }

    void OnGameLoad()
    {
        SceneLights::OnLoadScreen();  // should the load come before its load screen
        state.wasThirdPerson = false;  // the loaded save has its own camera
        state.resumePending = false;
        GunRewards::OnGameLoad();
        Respawns::OnGameLoad();
        Turf::OnGameLoad();
        WorldMap::OnGameLoad();
        Missions::OnGameLoad();
        Release("game loading", true);
        CheatCodes::OnGameLoad();
        Police::OnGameLoad();
    }

    bool DebugOwned() { return state.owned; }

    bool DebugCleoScripts(int a_set)
    {
        if (a_set >= 0) {
            state.input.SetCleoScripts(a_set != 0);
            SKSE::log::info("player sync: test: CLEO scripts in San Andreas {}", a_set ? "ON" : "off");
        }
        return state.input.CleoScripts();
    }

    const char* DebugControl() { return Scene::NameOf(state.control); }

    std::uint32_t DebugHandover() { return state.handover; }

    float SinceCrouched()
    {
        return state.crouchedAt ? std::chrono::duration<float>(std::chrono::steady_clock::now() - *state.crouchedAt).count() : -1.0f;
    }

    bool DebugCj(RE::NiPoint3& a_feet, float& a_heading)
    {
        if (!state.owned || !state.debugCj) {
            return false;
        }
        a_feet = state.debugCj->first;
        a_heading = state.debugCj->second;
        return true;
    }

    bool DebugVehicle(std::uint32_t a_slot, RE::NiPoint3& a_position, float& a_heading, std::uint32_t* a_model, float (*a_rotation)[4])
    {
        if (!state.owned || a_slot >= Protocol::kVehicleMax || !state.vehiclesDrawn[a_slot].on) {
            return false;
        }
        a_position = state.vehiclesDrawn[a_slot].position;
        a_heading = state.vehiclesDrawn[a_slot].heading;
        if (a_model) {
            *a_model = state.vehiclesDrawn[a_slot].model;
        }
        if (a_rotation) {
            std::copy(std::begin(state.vehiclesDrawn[a_slot].rotation), std::end(state.vehiclesDrawn[a_slot].rotation), std::begin(*a_rotation));
        }
        return true;
    }

    void DebugToggle()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (state.owned) {
            Release("the load test");
        } else if (player && LinkService::Get().IsUp()) {
            TakeOver(player);  // the load test's, with no one at the keyboard: no message box when San Andreas isn't there
        }
    }

    void DebugButtons(bool a_aim, bool a_fire)
    {
        state.input.SetAim(a_aim);
        state.input.SetFire(a_fire);
    }

    void DebugKey(std::uint32_t a_dik, bool a_down)
    {
        if (a_dik < 256) {
            state.debugKeys.set(a_dik, a_down);
            state.input.SetKey(a_dik, a_down);
        }
    }

    bool DebugDrawn(Protocol::BodyState& a_pose, RE::NiPoint3& a_feet, RE::NiPoint3& a_camera)
    {
        const auto& p = state.drawnPose;
        a_pose = p;
        a_feet = state.anchor + RE::NiPoint3(p.feet[0], p.feet[1], p.feet[2]);
        a_camera = state.anchor + RE::NiPoint3(p.cameraPosition[0], p.cameraPosition[1], p.cameraPosition[2]);
        return state.drawnThisFrame;
    }
    void DebugWait() { WaitKey(); }

    WaitPress DebugLastWait() { return state.lastWait; }

    bool DebugStanding() { return state.standing; }

    void DebugHold(const std::optional<DebugInput>& a_input, std::chrono::milliseconds a_for)
    {
        state.debugInput = a_input;
        state.debugInputUntil = std::chrono::steady_clock::now() + a_for;
        Publish();
    }

    void SetDebugVehicleHook(DebugVehicleHook a_hook)
    {
        state.debugVehicle = std::move(a_hook);
    }

    void SetDebugFrameHook(std::function<void()> a_hook)
    {
        state.debugFrame = std::move(a_hook);
    }

    void DebugType(const char* a_code)
    {
        for (const char* c = a_code; c && *c; ++c) {
            for (std::uint32_t dik = 0; dik < 0x100; dik++) {
                if (Cheats::LetterOf(dik) == *c) {
                    TypeCheat(dik);
                    if (dik == Input::kDikG) {
                        CrewKey(dik);  // as the key does: the hit test types G with a crew and no aim
                    }
                    break;
                }
            }
        }
    }

    void Snapshot(Cosave::Record& a_out)
    {
        a_out = {};
        a_out.handover = state.owned;
        a_out.armor = Vitals::Armor();
        a_out.essentialOurs = Vitals::EssentialOurs();
        Arms::Snapshot(a_out.weapons);
        a_out.pickupsTaken = WorldPickups::Taken();
        Protocol::PlayerState pose{};
        if (state.owned && LinkService::Get().ReadPlayer(pose) && (pose.flags & Protocol::kPlayerValid) != 0 && pose.handover == state.handover &&
            (pose.flags & Protocol::kPlayerInVehicle) != 0 && pose.vehicleModel && Pose::Finite(pose)) {
            a_out.car.model = pose.vehicleModel;
            std::copy(std::begin(pose.vehicleColours), std::end(pose.vehicleColours), a_out.car.colours);
            std::copy(std::begin(pose.vehicleOffset), std::end(pose.vehicleOffset), a_out.car.offset);
            a_out.car.heading = pose.vehicleHeading;
            a_out.car.paintJob = pose.paintJob;
            std::copy(std::begin(pose.vehicleUpgrades), std::end(pose.vehicleUpgrades), a_out.car.upgrades);
        }
    }

    void Restore(const Cosave::Record& a_record)
    {
        state.resume = a_record;
        state.resumePending = a_record.handover;
        state.settle.Reset();  // armed again by the first frame after the load
        Vitals::SetArmor(a_record.armor);
        Vitals::OnRestore(a_record.essentialOurs);
        Arms::Restore(a_record.weapons);
        WorldPickups::Restore(a_record.pickupsTaken);
    }

    std::string MenuSpawn(std::uint16_t a_model, bool a_airborne)
    {
        if (!state.owned) {
            return "San Andreas doesn't have the player";
        }
        return CheatSpawn(a_model, a_airborne);
    }

    void RequestTune(std::uint8_t a_kind, std::uint8_t a_arg0, std::uint8_t a_arg1)
    {
        state.input.RequestTune(a_kind, a_arg0, a_arg1);
        Publish();
    }

    std::string DebugSpawn(std::uint16_t a_model)
    {
        if (!state.owned) {
            return "San Andreas doesn't have the player";
        }
        return CheatSpawn(a_model, false);
    }

    void TakeOverInVehicle(std::uint16_t a_model)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        if (state.owned) {
            Release("the hit test hands it over again, in a vehicle");
        }
        state.carRequest = {};
        state.carRequest.model = a_model;
        state.carRequest.heading = player->GetAngleZ();
        state.carForNext = true;
        TakeOver(player);
        state.carForNext = false;
    }

    void Revert()
    {
        state.resume = {};
        state.resumePending = false;
        Vitals::SetArmor(0.0f);
        Vitals::OnRevert();
        Arms::Revert();
        WorldPickups::Revert();
    }
}
