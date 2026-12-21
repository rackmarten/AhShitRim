#include "hud/WorldMap.h"

#include "hud/Overlay.h"
#include "hud/SaHud.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <mutex>

namespace AhShitRim::WorldMap
{
    namespace
    {
        // The main thread sets these (the test kit's commands); MapMenu's PostDisplay reads them. In SE and AE both
        // run on the main thread, as do the menu event sink and Present; the lock keeps it safe if that changes.
        std::mutex lock;
        Picture    picture = Picture::Off;
        Area       area;
        bool       after = false;
        int        grid = 16;
        Debug      debug;

        struct Saved
        {
            RE::Setting*      setting = nullptr;
            RE::Setting::Data value;
            std::string       name;
        };
        std::vector<Saved> saved;  // main thread

        struct SavedCamera
        {
            RE::TESWorldSpace*             worldSpace = nullptr;
            RE::WORLD_MAP_DATA::CameraData value;
        };
        std::optional<SavedCamera> savedCamera;  // main thread

        bool Contains(std::string_view a_text, std::string_view a_match)
        {
            if (a_match.empty()) {
                return true;
            }
            const auto it = std::search(a_text.begin(), a_text.end(), a_match.begin(), a_match.end(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
            return it != a_text.end();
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
            return a_menu ? FindCamera(a_menu->GetRuntimeData2()->camera.cameraRoot.get()) : nullptr;
        }

        std::optional<ScreenPoint> ProjectWith(RE::NiCamera* a_camera, const RE::NiPoint3& a_point, float a_width, float a_height)
        {
            float x = 0, y = 0, z = 0;
            if (!a_camera || !a_camera->WorldPtToScreenPt3(a_point, x, y, z, 1e-5f) || z < 0.0f) {
                return std::nullopt;
            }
            return ScreenPoint{ x * a_width, (1.0f - y) * a_height, z };
        }

        // The picture as shapes: a grid over the area, each corner through the camera, so a tilted camera stays close
        // to the perspective it would have as one textured plane.
        std::vector<Overlay::Shape> Shapes(RE::NiCamera* a_camera, Picture a_picture, const Area& a_area, int a_grid)
        {
            float width = 0, height = 0;
            if (!Overlay::ScreenSize(width, height)) {
                return {};
            }
            Area          at = a_area;
            std::uint32_t texture = Overlay::kWhite, colour = 0x9000FF00;  // green, a little see-through
            if (a_picture == Picture::Radar) {
                if (!SaHud::RadarMap(texture, at.left, at.top, at.right, at.bottom)) {
                    return {};
                }
                colour = 0xD0FFFFFF;
            }
            const int                   cells = std::clamp(a_grid, 1, 64);
            std::vector<Overlay::Shape> out;
            out.reserve(static_cast<std::size_t>(cells * cells));
            std::vector<std::optional<ScreenPoint>> points(static_cast<std::size_t>((cells + 1) * (cells + 1)));
            for (int j = 0; j <= cells; j++) {
                for (int i = 0; i <= cells; i++) {
                    const float u = static_cast<float>(i) / cells, v = static_cast<float>(j) / cells;
                    const RE::NiPoint3 world{ at.left + u * (at.right - at.left), at.top + v * (at.bottom - at.top), at.z };
                    points[static_cast<std::size_t>(j * (cells + 1) + i)] = ProjectWith(a_camera, world, width, height);
                }
            }
            for (int j = 0; j < cells; j++) {
                for (int i = 0; i < cells; i++) {
                    const int corner[4][2] = { { i, j }, { i + 1, j }, { i + 1, j + 1 }, { i, j + 1 } };
                    Overlay::Shape shape{ texture, {}, colour };
                    bool           seen = true;
                    for (int k = 0; k < 4 && seen; k++) {
                        const auto& p = points[static_cast<std::size_t>(corner[k][1] * (cells + 1) + corner[k][0])];
                        seen = p.has_value();
                        if (seen) {
                            shape.corners[k] = { p->x, p->y, static_cast<float>(corner[k][0]) / cells, static_cast<float>(corner[k][1]) / cells };
                        }
                    }
                    if (seen) {
                        out.push_back(shape);
                    }
                }
            }
            return out;
        }

        void Draw(RE::MapMenu* a_menu)
        {
            Picture what;
            Area    where;
            int     cells;
            {
                std::scoped_lock guard(lock);
                what = picture;
                where = area;
                cells = grid;
            }
            if (what == Picture::Off) {
                return;
            }
            auto*            camera = MapCameraOf(a_menu);
            const auto       shapes = Shapes(camera, what, where, cells);
            Overlay::Target  target;
            const bool       drawn = !shapes.empty() && Overlay::DrawNow(shapes, &target);
            std::scoped_lock guard(lock);
            debug.shapes = static_cast<int>(shapes.size());
            if (drawn) {
                if (!debug.drawn) {
                    SKSE::log::info("world map: drew {} shapes into a {}x{} target (viewport {}x{}, DXGI format {}, depth {})", shapes.size(),
                        target.width, target.height, target.viewportWidth, target.viewportHeight, target.format, target.depth);
                }
                debug.drawn++;
                debug.targetWidth = target.width;
                debug.targetHeight = target.height;
                debug.targetFormat = target.format;
                debug.targetDepth = target.depth;
                debug.viewportWidth = target.viewportWidth;
                debug.viewportHeight = target.viewportHeight;
            }
        }

        struct PostDisplayHook
        {
            static void thunk(RE::MapMenu* a_this)
            {
                bool drawAfter;
                {
                    std::scoped_lock guard(lock);
                    debug.postDisplays++;
                    drawAfter = after;
                }
                if (!drawAfter) {
                    Draw(a_this);
                }
                original(a_this);
                if (drawAfter) {
                    Draw(a_this);
                }
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        struct PreDisplayHook
        {
            static void thunk(RE::MapMenu* a_this)
            {
                {
                    std::scoped_lock guard(lock);
                    debug.preDisplays++;
                }
                original(a_this);
            }
            static inline REL::Relocation<decltype(thunk)> original;
        };

        // The overrides put back when the map closes.
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && !a_event->opening && a_event->menuName == RE::MapMenu::MENU_NAME) {
                    Restore();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuSink menuSink;

        void Hook()
        {
            std::scoped_lock guard(lock);
            if (debug.hooked) {
                return;
            }
            REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_MapMenu[0] };
            PostDisplayHook::original = vtable.write_vfunc(0x6, PostDisplayHook::thunk);
            PreDisplayHook::original = vtable.write_vfunc(0x7, PreDisplayHook::thunk);
            if (auto* ui = RE::UI::GetSingleton()) {
                ui->AddEventSink<RE::MenuOpenCloseEvent>(&menuSink);
            }
            debug.hooked = true;
            SKSE::log::info("world map: MapMenu's PostDisplay and PreDisplay hooked");
        }

        RE::Setting* FindSetting(std::string_view a_name)
        {
            const std::string name(a_name);
            if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                if (auto* setting = ini->GetSetting(name.c_str())) {
                    return setting;
                }
            }
            if (auto* prefs = RE::INIPrefSettingCollection::GetSingleton()) {
                if (auto* setting = prefs->GetSetting(name.c_str())) {
                    return setting;
                }
            }
            if (auto* game = RE::GameSettingCollection::GetSingleton()) {
                if (auto* setting = game->GetSetting(name.c_str())) {
                    return setting;
                }
            }
            return nullptr;
        }

        std::string ValueOf(RE::Setting::Type a_type, const RE::Setting::Data& a_data)
        {
            using Type = RE::Setting::Type;
            switch (a_type) {
            case Type::kBool:
                return a_data.b ? "1" : "0";
            case Type::kFloat:
                return std::format("{}", a_data.f);
            case Type::kInteger:
                return std::to_string(a_data.i);
            case Type::kUnsignedInteger:
                return std::to_string(a_data.u);
            case Type::kString:
                return a_data.s ? a_data.s : "";
            default:
                return "?";
            }
        }

        std::string ValueOf(const RE::Setting& a_setting) { return ValueOf(a_setting.GetType(), a_setting.data); }
    }

    void SetPicture(Picture a_picture, const Area& a_area, bool a_after, int a_grid)
    {
        if (a_picture != Picture::Off) {
            Hook();
        }
        std::scoped_lock guard(lock);
        picture = a_picture;
        area = a_area;
        after = a_after;
        grid = a_grid;
        debug.drawn = 0;
    }

    std::optional<std::string> Override(std::string_view a_name, std::string_view a_value)
    {
        auto* setting = OpenMap() ? FindSetting(a_name) : nullptr;
        if (!setting) {
            return std::nullopt;
        }
        RE::Setting::Data value = setting->data;
        using Type = RE::Setting::Type;
        const auto* first = a_value.data();
        const auto* last = a_value.data() + a_value.size();
        const auto whole = [&](std::from_chars_result a_result) { return a_result.ec == std::errc{} && a_result.ptr == last; };
        switch (setting->GetType()) {
        case Type::kBool:
            if (a_value != "0" && a_value != "1" && a_value != "true" && a_value != "false") {
                return std::nullopt;
            }
            value.b = a_value == "1" || a_value == "true";
            break;
        case Type::kFloat:
            if (!whole(std::from_chars(first, last, value.f))) {
                return std::nullopt;
            }
            break;
        case Type::kInteger:
            if (!whole(std::from_chars(first, last, value.i))) {
                return std::nullopt;
            }
            break;
        case Type::kUnsignedInteger:
            if (!whole(std::from_chars(first, last, value.u))) {
                return std::nullopt;
            }
            break;
        default:
            return std::nullopt;
        }
        // Hooked here too, so the map's close puts the override back.
        Hook();
        if (std::none_of(saved.begin(), saved.end(), [&](const Saved& a_saved) { return a_saved.setting == setting; })) {
            saved.push_back({ setting, setting->data, std::string(a_name) });
        }
        setting->data = value;
        return std::format("{} = {}", setting->GetName(), ValueOf(*setting));
    }

    void Restore()
    {
        for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
            it->setting->data = it->value;
        }
        if (!saved.empty()) {
            SKSE::log::info("world map: {} map settings put back", saved.size());
        }
        saved.clear();
        if (savedCamera) {
            savedCamera->worldSpace->worldMapData.cameraData = savedCamera->value;
            SKSE::log::info("world map: the map camera data put back");
            savedCamera.reset();
        }
    }

    std::optional<std::string> SetCameraData(const CameraData& a_data)
    {
        RE::TESWorldSpace* worldSpace = nullptr;
        if (auto* menu = OpenMap()) {
            worldSpace = menu->GetRuntimeData2()->camera.worldSpace;
        } else if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            worldSpace = player->GetWorldspace();
        }
        // A city's worldspace (WhiterunWorld) shows its parent's map, with the parent's camera data.
        while (worldSpace && worldSpace->parentWorld && worldSpace->parentUseFlags.any(RE::TESWorldSpace::ParentUseFlag::kUseMapData)) {
            worldSpace = worldSpace->parentWorld;
        }
        if (!worldSpace) {
            return std::nullopt;
        }
        auto& camera = worldSpace->worldMapData.cameraData;
        if (a_data.pitch || a_data.minHeight || a_data.maxHeight) {
            // Hooked here too, so the map's close puts it back.
            Hook();
            if (savedCamera && savedCamera->worldSpace != worldSpace) {
                savedCamera->worldSpace->worldMapData.cameraData = savedCamera->value;
                savedCamera.reset();
            }
            if (!savedCamera) {
                savedCamera = SavedCamera{ worldSpace, camera };
            }
            camera.initialPitch = a_data.pitch.value_or(camera.initialPitch);
            camera.minHeight = a_data.minHeight.value_or(camera.minHeight);
            camera.maxHeight = a_data.maxHeight.value_or(camera.maxHeight);
        }
        return std::format("{}: pitch={} min={} max={}", worldSpace->GetFormEditorID(), camera.initialPitch, camera.minHeight, camera.maxHeight);
    }

    std::vector<std::string> Settings(std::string_view a_match)
    {
        std::vector<std::string> out;
        const auto               add = [&](const RE::Setting* a_setting) {
            if (a_setting && a_setting->GetName() && Contains(a_setting->GetName(), a_match)) {
                out.push_back(std::format("{} = {}", a_setting->GetName(), ValueOf(*a_setting)));
            }
        };
        if (auto* ini = RE::INISettingCollection::GetSingleton()) {
            for (auto* setting : ini->settings) {
                add(setting);
            }
        }
        if (auto* prefs = RE::INIPrefSettingCollection::GetSingleton()) {
            for (auto* setting : prefs->settings) {
                add(setting);
            }
        }
        if (auto* game = RE::GameSettingCollection::GetSingleton()) {
            for (auto& entry : game->settings) {
                add(entry.second);
            }
        }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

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
        Debug out;
        {
            std::scoped_lock guard(lock);
            out = debug;
        }
        auto* menu = OpenMap();
        out.open = menu != nullptr;
        if (auto* camera = MapCameraOf(menu)) {
            out.cameraFound = true;
            out.cameraIsWorldRoot = camera == RE::Main::WorldRootCamera();
            const auto& world = camera->world;
            out.cameraX = world.translate.x;
            out.cameraY = world.translate.y;
            out.cameraZ = world.translate.z;
            out.forwardX = world.rotate.entry[0][0];
            out.forwardY = world.rotate.entry[1][0];
            out.forwardZ = world.rotate.entry[2][0];
        }
        if (menu) {
            auto& camera = menu->GetRuntimeData2()->camera;
            if (auto* state = camera.currentState.get()) {
                if (auto* world = skyrim_cast<RE::MapCameraStates::World*>(state)) {
                    out.state = "World";
                    out.stateX = world->currentPosition.x;
                    out.stateY = world->currentPosition.y;
                    out.stateZ = world->currentPosition.z;
                } else if (skyrim_cast<RE::MapCameraStates::Transition*>(state)) {
                    out.state = "Transition";
                } else if (skyrim_cast<RE::MapCameraStates::Exit*>(state)) {
                    out.state = "Exit";
                } else {
                    out.state = "other";
                }
            }
        }
        for (const auto& entry : saved) {
            out.overrides.push_back(std::format("{} (was {})", entry.name, ValueOf(entry.setting->GetType(), entry.value)));
        }
        if (savedCamera) {
            const auto& was = savedCamera->value;
            out.overrides.push_back(std::format("map camera data (was pitch={} min={} max={})", was.initialPitch, was.minHeight, was.maxHeight));
        }
        return out;
    }
}
