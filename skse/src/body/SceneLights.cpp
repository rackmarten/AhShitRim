#include "body/SceneLights.h"

#include <algorithm>
#include <vector>

#include "light_hold.h"

namespace AhShitRim::SceneLights
{
    namespace
    {
        std::vector<RE::NiPointer<RE::NiPointLight>> added;       // every one added once, burning or dark now
        LightHold::Hold                              hold;
        int                                          logged = 0;  // the adds logged, a few dozen at most
        int                                          loggedOut = 0;

        RE::ShadowSceneNode* ShadowScene()
        {
            return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
        }

        template <class T>
        bool Among(const RE::BSTArray<RE::NiPointer<T>>& a_lights, const RE::NiLight* a_light)
        {
            for (const auto& light : a_lights) {
                if (light && light->light.get() == a_light) {
                    return true;
                }
            }
            return false;
        }

        // Among the renderer's lights, or added already: it takes those in on its next frame.
        bool There(RE::ShadowSceneNode& a_scene, const RE::NiLight* a_light)
        {
            auto& data = a_scene.GetRuntimeData();
            if (Among(data.activeLights, a_light) || Among(data.activeShadowLights, a_light)) {
                return true;
            }
            RE::BSSpinLockGuard guard(data.lightQueueLock);
            return Among(data.lightQueueAdd, a_light);
        }

        void AllOut(const char* a_why)
        {
            auto* scene = ShadowScene();
            int   out = 0;
            for (const auto& light : added) {
                if (scene && There(*scene, light.get())) {
                    scene->RemoveLight(light.get());
                    out++;
                }
            }
            if (out > 0 && loggedOut++ < 40) {
                SKSE::log::info("scene lights: {}: {} out of the renderer's lights", a_why, out);
            }
        }
    }

    void Frame()
    {
        auto*       scene = ShadowScene();
        auto*       ui = RE::UI::GetSingleton();
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* cell = player ? player->GetParentCell() : nullptr;
        if (hold.Frame(scene ? scene->GetRuntimeData().portalGraph : nullptr, ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME),
                cell && cell->IsAttached())) {
            AllOut("other rooms with no load screen");
        }
    }

    void OnLoadScreen()
    {
        hold.LoadScreen();
        AllOut("a load screen");
    }

    bool Keep(RE::NiPointLight* a_light)
    {
        auto* shadowScene = ShadowScene();
        if (!a_light || !shadowScene || !hold.MayAdd()) {
            return false;
        }
        if (There(*shadowScene, a_light)) {
            return true;
        }
        // Every kind of surface lit, not the convenience overload's defaults (which leave the land out).
        RE::ShadowSceneNode::LIGHT_CREATE_PARAMS params{};
        params.dynamic = true;
        params.shadowLight = false;
        params.portalStrict = false;
        params.affectLand = true;
        params.affectWater = true;
        params.neverFades = true;
        params.falloff = 1.0f;
        shadowScene->AddLight(a_light, params);
        hold.Added(shadowScene->GetRuntimeData().portalGraph);
        const bool again = std::ranges::any_of(added, [&](const auto& light) { return light.get() == a_light; });
        if (!again) {
            added.emplace_back(a_light);
        }
        if (logged++ < 40) {
            SKSE::log::info("scene lights: {} {} the renderer's lights", a_light->name.c_str(),
                again ? "added back to" : "added to");
        }
        return true;
    }
}
