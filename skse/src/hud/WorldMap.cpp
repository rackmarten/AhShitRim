#include "hud/WorldMap.h"

#include "hud/Overlay.h"
#include "hud/SaHud.h"
#include "player/Turf.h"
#include "territory_map.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <span>

namespace AhShitRim::WorldMap
{
    namespace
    {
        constexpr int   kCells = 16;           // the picture's patches a side
        constexpr float kStraightDown = 90.0f;  // the map camera's pitch, degrees

        // Main thread.
        struct State
        {
            bool  cj = false;           // San Andreas has the player
            bool  cannotDraw = false;  // drawing failed once: the map stays Skyrim's from then on
            Debug debug;
            // Tamriel's map camera data as the plugins have it, while ours is in its place.
            std::optional<RE::WORLD_MAP_DATA::CameraData> camera;
            std::optional<RE::NiFrustum>                  frustum;    // the map camera's own, while ours is in its place
            RE::NiPointer<RE::NiCamera>                   flattened;  // the camera it's for
            std::vector<Overlay::Shape>                   caption;    // the text about the square under the cursor, this frame's
        } state;

        RE::TESWorldSpace* Tamriel() { return RE::TESForm::LookupByID<RE::TESWorldSpace>(Turf::kTamriel); }

        bool Contains(std::string_view a_text, std::string_view a_match)
        {
            const auto it = std::search(a_text.begin(), a_text.end(), a_match.begin(), a_match.end(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
            return a_match.empty() || it != a_text.end();
        }

        RE::NiCamera* FindCamera(RE::NiAVObject* a_object, int a_depth = 0)
        {
            if (!a_object) {
                return nullptr;
            }
            if (auto* camera = netimmerse_cast<RE::NiCamera*>(a_object)) {
                return camera;
            }
            if (auto* node = a_object->AsNode(); node && a_depth < 4) {
                for (auto& child : node->GetChildren()) {
                    if (auto* camera = FindCamera(child.get(), a_depth + 1)) {
                        return camera;
                    }
                }
            }
            return nullptr;
        }

        RE::MapMenu* OpenMap()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui || !ui->IsMenuOpen(RE::MapMenu::MENU_NAME)) {
                return nullptr;
            }
            return ui->GetMenu<RE::MapMenu>().get();
        }

        RE::NiCamera* MapCameraOf(RE::MapMenu* a_menu)
        {
            auto* data = a_menu ? a_menu->GetRuntimeData2() : nullptr;
            return data ? FindCamera(data->camera.cameraRoot.get()) : nullptr;
        }

        // The worldspace whose map a_worldSpace shows: a walled city's is its parent's.
        RE::TESWorldSpace* MapOf(RE::TESWorldSpace* a_worldSpace)
        {
            while (a_worldSpace && a_worldSpace->parentWorld && a_worldSpace->parentUseFlags.any(RE::TESWorldSpace::ParentUseFlag::kUseMapData)) {
                a_worldSpace = a_worldSpace->parentWorld;
            }
            return a_worldSpace;
        }

        bool LocalMapUp(RE::MapMenu* a_menu)
        {
            auto* data = a_menu ? a_menu->GetRuntimeData() : nullptr;
            return data && data->localMapMenu.GetRuntimeData().showingMap;
        }

        // Once the camera looks down at the map; on the way there and back it's Skyrim's flight, with its perspective.
        bool LooksAtMap(RE::MapMenu* a_menu) { return skyrim_cast<RE::MapCameraStates::World*>(a_menu->GetRuntimeData2()->camera.currentState.get()) != nullptr; }

        std::optional<Radar::MapBounds> Bounds(std::uint32_t& a_texture)
        {
            Radar::MapBounds bounds;
            return SaHud::RadarMap(a_texture, bounds.left, bounds.top, bounds.right, bounds.bottom) ? std::optional(bounds) : std::nullopt;
        }

        // Whether the open map is ours to draw: Tamriel's world map, opened while CJ had the player and there was a picture
        // (HoldCamera).
        bool Ours(RE::MapMenu* a_menu)
        {
            auto* data = a_menu ? a_menu->GetRuntimeData2() : nullptr;
            auto* shown = data ? MapOf(data->camera.worldSpace) : nullptr;
            return state.camera && shown && shown->GetFormID() == Turf::kTamriel;
        }

        // ---- The camera ----

        void HoldCamera()
        {
            std::uint32_t texture = 0;
            auto*         tamriel = Tamriel();
            if (!state.cj || state.cannotDraw || !tamriel || !Bounds(texture)) {
                return;
            }
            auto& data = tamriel->worldMapData.cameraData;
            if (!state.camera) {
                state.camera = data;
            }
            data.initialPitch = kStraightDown;
            data.maxHeight = (std::max)(state.camera->maxHeight, TerritoryMap::kFarthest);
        }

        // The camera's own frustum, with its perspective, back in it.
        void Unflatten()
        {
            if (state.frustum && state.flattened && state.flattened->GetRuntimeData2().viewFrustum.bOrtho) {
                state.flattened->GetRuntimeData2().viewFrustum = *state.frustum;
                RE::NiUpdateData update{};
                state.flattened->Update(update);
            }
            state.frustum.reset();
            state.flattened.reset();
        }

        // Takes the perspective out of the map's camera (TerritoryMap::FlatHalf): the markers, the cursor's pick and the
        // picture all go through it.
        void Flatten(RE::NiCamera* a_camera)
        {
            auto& frustum = a_camera->GetRuntimeData2().viewFrustum;
            if (state.flattened.get() != a_camera) {
                Unflatten();
            }
            if (!frustum.bOrtho) {
                state.frustum = frustum;
                state.flattened.reset(a_camera);
            }
            if (!state.frustum) {
                return;
            }
            const float height = a_camera->world.translate.z;
            const float x = TerritoryMap::FlatHalf(state.frustum->fRight, height), y = TerritoryMap::FlatHalf(state.frustum->fTop, height);
            frustum.fLeft = -x;
            frustum.fRight = x;
            frustum.fTop = y;
            frustum.fBottom = -y;
            frustum.bOrtho = true;
            RE::NiUpdateData update{};
            a_camera->Update(update);
        }

        void LetGoOfCamera()
        {
            if (auto* tamriel = state.camera ? Tamriel() : nullptr) {
                tamriel->worldMapData.cameraData = *state.camera;
            }
            state.camera.reset();
            Unflatten();
        }

        // ---- Drawing ----

        std::optional<ScreenPoint> ProjectWith(RE::NiCamera* a_camera, const RE::NiPoint3& a_point, float a_width, float a_height)
        {
            float x = 0, y = 0, z = 0;
            if (!a_camera || !a_camera->WorldPtToScreenPt3(a_point, x, y, z, 1e-5f) || z < 0.0f) {
                return std::nullopt;
            }
            return ScreenPoint{ x * a_width, (1.0f - y) * a_height, z };
        }

        std::uint32_t Packed(HudLayout::Colour a_colour)
        {
            return a_colour.r | (a_colour.g << 8) | (a_colour.b << 16) | (static_cast<std::uint32_t>(a_colour.a) << 24);
        }

        // a_patches lying at sea level, through the map's camera; one with a corner behind it is left out.
        void Add(std::vector<Overlay::Shape>& a_out, RE::NiCamera* a_camera, std::span<const TerritoryMap::Patch> a_patches, std::uint32_t a_texture, float a_width,
            float a_height)
        {
            for (const auto& patch : a_patches) {
                Overlay::Shape shape{ a_texture, {}, Packed(patch.colour) };
                bool           seen = patch.colour.a > 0;
                for (std::size_t i = 0; i < patch.corners.size() && seen; i++) {
                    const auto& corner = patch.corners[i];
                    const auto  at = ProjectWith(a_camera, { corner.at.x, corner.at.y, 0.0f }, a_width, a_height);
                    seen = at.has_value();
                    if (seen) {
                        shape.corners[i] = { at->x, at->y, corner.u, corner.v };
                    }
                }
                if (seen) {
                    a_out.push_back(shape);
                }
            }
        }

        void AddBox(std::vector<Overlay::Shape>& a_out, const HudLayout::Rect& a_box, std::uint32_t a_colour)
        {
            a_out.push_back({ Overlay::kWhite, { { a_box.x0, a_box.y0 }, { a_box.x1, a_box.y0 }, { a_box.x1, a_box.y1 }, { a_box.x0, a_box.y1 } }, a_colour });
        }

        // The square under the cursor (a pad's is in the middle of the screen, the map moving under it): a white line round
        // it, a dot at each of its places, whose it is and how to take it.
        void AddHovered(std::vector<Overlay::Shape>& a_out, RE::NiCamera* a_camera, float a_width, float a_height)
        {
            const auto* cursor = RE::MenuCursor::GetSingleton();
            const auto  origin = ProjectWith(a_camera, { 0.0f, 0.0f, 0.0f }, a_width, a_height);
            const auto  corner = ProjectWith(a_camera, { Turf::kZoneUnits, Turf::kZoneUnits, 0.0f }, a_width, a_height);
            if (!cursor || !origin || !corner) {
                return;
            }
            const auto& at = cursor->GetRuntimeData();
            const auto  world = TerritoryMap::WorldUnder({ at.cursorPosX, at.cursorPosY }, { origin->x, origin->y }, { corner->x, corner->y }, Turf::kZoneUnits);
            const auto  about = world ? Turf::AboutAt(world->x, world->y) : std::nullopt;
            if (!about) {
                return;
            }
            const auto square = TerritoryMap::Painted(about->square);
            const auto topLeft = ProjectWith(a_camera, { square.left, square.top, 0.0f }, a_width, a_height);
            const auto bottomRight = ProjectWith(a_camera, { square.right, square.bottom, 0.0f }, a_width, a_height);
            const float pixel = a_height / 1080.0f;
            if (topLeft && bottomRight) {
                for (const auto& line : TerritoryMap::Outline({ topLeft->x, topLeft->y, bottomRight->x, bottomRight->y }, 2.5f * pixel)) {
                    AddBox(a_out, line, Packed({ 255, 255, 255, 230 }));
                }
            }
            for (const auto& spot : about->spots) {
                const auto on = ProjectWith(a_camera, { spot.at.x, spot.at.y, 0.0f }, a_width, a_height);
                if (!on) {
                    continue;
                }
                const auto dot = [&](float a_half, HudLayout::Colour a_colour) {
                    AddBox(a_out, { on->x - a_half * pixel, on->y - a_half * pixel, on->x + a_half * pixel, on->y + a_half * pixel }, Packed(a_colour));
                };
                dot(7.0f, { 0, 0, 0, 255 });
                dot(5.0f, spot.held ? HudLayout::Colour{ 70, 200, 0, 255 } : spot.cleared ? HudLayout::Colour{ 130, 130, 130, 255 } : HudLayout::Colour{ 255, 255, 255, 255 });
            }
            SaHud::MapCaption(about->caption.title, about->caption.line, at.cursorPosY > HudLayout::kMapCaptionClear * a_height, state.caption);
            state.debug.title = about->caption.title;
            state.debug.line = about->caption.line;
            state.debug.spots = static_cast<int>(about->spots.size());
        }

        void Draw(RE::MapMenu* a_menu)
        {
            state.caption.clear();
            state.debug.picture = false;
            state.debug.zones = 0;
            state.debug.rivals = 0;
            state.debug.title.clear();
            state.debug.line.clear();
            state.debug.spots = 0;
            if (!Ours(a_menu) || !LooksAtMap(a_menu)) {
                Unflatten();
            }
            std::uint32_t texture = 0;
            const auto    bounds = Bounds(texture);
            auto*         camera = MapCameraOf(a_menu);
            float         width = 0, height = 0;
            if (!bounds || !camera || !Ours(a_menu) || LocalMapUp(a_menu) || !Overlay::ScreenSize(width, height)) {
                return;
            }
            std::vector<Overlay::Shape> shapes;
            // San Andreas's sea all over the screen first: past the picture's edges it's what shows, not Skyrim's 3D map.
            shapes.push_back({ Overlay::kWhite, { { 0, 0 }, { width, 0 }, { width, height }, { 0, height } }, Packed(Radar::kSea) });
            Add(shapes, camera, TerritoryMap::Picture(*bounds, kCells), texture, width, height);
            const auto   zones = Turf::Squares(), rivals = Turf::Rivals();
            const double seconds = static_cast<double>(GetTickCount64()) / 1000.0;
            Add(shapes, camera, TerritoryMap::Zones(rivals, seconds), Overlay::kWhite, width, height);
            Add(shapes, camera, TerritoryMap::Zones(zones, seconds), Overlay::kWhite, width, height);
            if (LooksAtMap(a_menu)) {
                AddHovered(shapes, camera, width, height);
            }

            Overlay::Target target;
            if (Overlay::DrawNow(shapes, &target)) {
                auto& debug = state.debug;
                if (debug.pictures++ == 0) {
                    SKSE::log::info("world map: the territory map, {} zones held (a {}x{} target, DXGI format {})", zones.size(), target.width, target.height, target.format);
                }
                debug.picture = true;
                debug.zones = static_cast<int>(zones.size());
                debug.rivals = static_cast<int>(rivals.size());
                debug.targetWidth = target.width;
                debug.targetHeight = target.height;
                debug.targetFormat = target.format;
            } else {
                // Skyrim's terrain straight down without the picture is no map at all: Skyrim's own from the next time.
                SKSE::log::warn("world map: the territory map can't be drawn here, the map stays Skyrim's");
                state.cannotDraw = true;
                LetGoOfCamera();
            }
        }

        // ---- MapMenu ----

        // Skyrim reads the camera data as the map opens, so it's set before the menu hears it's to show.
        struct ProcessMessageHook
        {
            static RE::UI_MESSAGE_RESULTS thunk(RE::MapMenu* a_this, RE::UIMessage& a_message)
            {
                if (a_message.type.get() == RE::UI_MESSAGE_TYPE::kShow) {
                    state.debug.pictures = 0;
                    HoldCamera();
                }
                return original(a_this, a_message);
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        // Rendering gives the camera its perspective back every frame. The menu then hears a click before it moves its camera,
        // so it's flat again here: else a waypoint would land where the perspective has the cursor, far off in the mountains.
        struct AdvanceMovieHook
        {
            static void thunk(RE::MapMenu* a_this, float a_interval, std::uint32_t a_currentTime)
            {
                if (auto* camera = Ours(a_this) && LooksAtMap(a_this) ? MapCameraOf(a_this) : nullptr) {
                    Flatten(camera);
                }
                original(a_this, a_interval, a_currentTime);
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        struct PostDisplayHook
        {
            static void thunk(RE::MapMenu* a_this)
            {
                Draw(a_this);
                original(a_this);
                // Over the menu's movie, so no marker lies on the text.
                if (state.debug.picture && !state.caption.empty()) {
                    Overlay::DrawNow(state.caption);
                }
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        // The camera's state that looks at the map moves it (MapMenu updates its camera before it places the markers).
        struct WorldStateHook
        {
            static void thunk(RE::MapCameraStates::World* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_nextState)
            {
                auto* menu = OpenMap();
                if (Ours(menu)) {
                    // The right mouse button and the pad's right stick would turn and tilt it a few degrees.
                    menu->GetRuntimeData2()->camera.rotationInput = {};
                }
                original(a_this, a_nextState);
                auto* camera = Ours(menu) ? MapCameraOf(menu) : nullptr;
                if (camera && menu->GetRuntimeData2()->camera.currentState.get() == a_this) {
                    Flatten(camera);
                }
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && !a_event->opening && a_event->menuName == RE::MapMenu::MENU_NAME) {
                    LetGoOfCamera();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuSink menuSink;
    }

    void OnTakeOver()
    {
        state.cj = true;
        // Not hooked until CJ first has the player, so a game played as the Dragonborn is Skyrim's alone.
        if (state.debug.hooked || REL::Module::IsVR()) {
            return;
        }
        state.debug.hooked = true;
        REL::Relocation<std::uintptr_t> menu{ RE::VTABLE_MapMenu[0] };
        ProcessMessageHook::original = menu.write_vfunc(0x4, ProcessMessageHook::thunk);
        AdvanceMovieHook::original = menu.write_vfunc(0x5, AdvanceMovieHook::thunk);
        PostDisplayHook::original = menu.write_vfunc(0x6, PostDisplayHook::thunk);
        REL::Relocation<std::uintptr_t> world{ RE::VTABLE_MapCameraStates__World[0] };
        WorldStateHook::original = world.write_vfunc(0x3, WorldStateHook::thunk);
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&menuSink);
        }
        SKSE::log::info("world map: MapMenu and its camera hooked");
    }

    void OnRelease()
    {
        state.cj = false;
        if (auto* queue = Ours(OpenMap()) ? RE::UIMessageQueue::GetSingleton() : nullptr) {
            queue->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
        LetGoOfCamera();
    }

    void OnGameLoad() { LetGoOfCamera(); }

    std::optional<ScreenPoint> Project(float a_x, float a_y, float a_z)
    {
        float width = 0, height = 0;
        if (!Overlay::ScreenSize(width, height)) {
            return std::nullopt;
        }
        return ProjectWith(MapCameraOf(OpenMap()), { a_x, a_y, a_z }, width, height);
    }

    std::vector<Marker> Markers(std::string_view a_match)
    {
        std::vector<Marker> out;
        auto*               menu = OpenMap();
        if (!menu) {
            return out;
        }
        for (const auto& marker : menu->GetRuntimeData2()->mapMarkers) {
            const char* name = marker.fullName ? marker.fullName->GetFullName() : nullptr;
            if (!name || !Contains(name, a_match)) {
                continue;
            }
            RE::NiPointer<RE::TESObjectREFR> ref;
            if (!RE::TESObjectREFR::LookupByHandle(marker.ref, ref) || !ref) {
                continue;
            }
            const auto at = ref->GetPosition();
            out.push_back({ name, at.x, at.y, at.z, static_cast<int>(marker.type) });
        }
        // "Whiterun" is Whiterun before Whiterun Dwemer Oil.
        std::stable_partition(out.begin(), out.end(), [&](const Marker& a_marker) {
            return a_marker.name.size() == a_match.size() && Contains(a_marker.name, a_match);
        });
        return out;
    }

    Debug DebugState()
    {
        auto  out = state.debug;
        auto* menu = OpenMap();
        out.open = menu != nullptr;
        out.picture = out.open && out.picture;
        out.localMap = LocalMapUp(menu);
        out.cameraHeld = state.camera.has_value();
        if (auto* camera = MapCameraOf(menu)) {
            const auto& world = camera->world;
            out.cameraX = world.translate.x;
            out.cameraY = world.translate.y;
            out.cameraZ = world.translate.z;
            out.forwardX = world.rotate.entry[0][0];
            out.forwardY = world.rotate.entry[1][0];
            out.forwardZ = world.rotate.entry[2][0];
            out.north = world.rotate.entry[1][1];
        }
        if (auto* camera = menu ? MapCameraOf(menu) : RE::Main::WorldRootCamera()) {
            out.flat = camera->GetRuntimeData2().viewFrustum.bOrtho;
        }
        RE::TESWorldSpace* worldSpace = nullptr;
        if (menu) {
            auto& camera = menu->GetRuntimeData2()->camera;
            worldSpace = camera.worldSpace;
            if (auto* now = camera.currentState.get()) {
                out.state = skyrim_cast<RE::MapCameraStates::World*>(now) ? "World" : skyrim_cast<RE::MapCameraStates::Transition*>(now) ? "Transition" :
                            skyrim_cast<RE::MapCameraStates::Exit*>(now)                                                                   ? "Exit" :
                                                                                                                                             "other";
            }
        } else if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            worldSpace = player->GetWorldspace();
        }
        if (worldSpace) {
            out.worldSpace = worldSpace->GetFormEditorID();
        }
        if (auto* tamriel = Tamriel()) {
            const auto& data = tamriel->worldMapData.cameraData;
            out.pitch = data.initialPitch;
            out.minHeight = data.minHeight;
            out.maxHeight = data.maxHeight;
        }
        return out;
    }
}
