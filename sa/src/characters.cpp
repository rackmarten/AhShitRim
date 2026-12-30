#include "characters.h"

#include "../../protocol/cpp/characters.h"
#include "cj_body.h"
#include "log.h"

#include <plugin.h>

#include <CClothes.h>
#include <CModelInfo.h>
#include <CPedIntelligence.h>
#include <CPedModelInfo.h>
#include <CPlayerPed.h>
#include <CStreaming.h>
#include <CTask.h>
#include <CWorld.h>
#include <common.h>

#include <safetyhook.hpp>

#include <format>
#include <string>

namespace AhShitRim::CharacterModels
{
    namespace
    {
        // ---- San Andreas 1.0 US addresses (gta-reversed names) ----
        constexpr std::uintptr_t kRebuildPlayer = 0x5A82C0;  // CClothes::RebuildPlayer(CPlayerPed*, bool), cdecl

        constexpr int kLoaded = 1;        // LOADSTATE_LOADED
        constexpr int kKeep = 0x2 | 0x8;  // game required, keep in memory
        constexpr int kSpecials[2] = { 298, 299 };  // the last two of peds.ide's places for the story's characters: one worn, one free for the next
        constexpr int kTaskSecondaryIk = 5;         // TASK_SECONDARY_IK

        SafetyHookInline g_rebuildPlayer;

        struct State
        {
            int  wanted = Characters::kNobody;
            int  worn = Characters::kNobody;
            int  model = 0;        // his ped's model now
            bool pending = false;
            int  refused = Characters::kNobody;  // the last one that couldn't be put on, for Skyrim
        } state;

        // The game builds CJ again from his clothes when his fat or muscle changes, onto whatever model his ped has: on
        // another character's that would put CJ's parts into it.
        void __cdecl RebuildPlayerHook(CPlayerPed* a_ped, bool a_ignoreStats)
        {
            if (Himself(a_ped)) {
                g_rebuildPlayer.ccall(a_ped, a_ignoreStats);
            }
        }

        bool Loaded(int a_model) { return CStreaming::ms_aInfoForModel[a_model].m_nLoadState == kLoaded; }

        int NodeCount(RpClump* a_clump)
        {
            const auto* hierarchy = a_clump ? GetAnimHierarchyFromSkinClump(a_clump) : nullptr;
            return hierarchy ? hierarchy->numNodes : 0;
        }

        // The model of a character in memory, its model id; -1 when it doesn't load.
        int Load(int a_character)
        {
            const auto* one = Characters::At(a_character);
            if (!one) {
                if (!Loaded(0)) {
                    CStreaming::RequestSpecialModel(0, "player", kKeep | 0x10);  // as the runner makes him
                    CStreaming::LoadAllRequestedModels(true);
                }
                return Loaded(0) ? 0 : -1;
            }
            // Asked for a model its files don't have, San Andreas reads from nowhere: a save can name someone this install lacks.
            int model = one->id;
            if (model) {
                auto* info = CModelInfo::GetModelInfo(model);
                if (!info || info->GetModelType() != MODEL_INFO_PED) {
                    return -1;
                }
                CStreaming::RequestModel(model, kKeep);
            } else {
                unsigned int offset = 0, size = 0;  // the directory keeps the models no .ide names, without their .dff
                if (!CStreaming::ms_pExtraObjectsDir || !CStreaming::ms_pExtraObjectsDir->FindItem(std::string(one->key).c_str(), offset, size)) {
                    return -1;
                }
                model = state.model == kSpecials[0] ? kSpecials[1] : kSpecials[0];
                CStreaming::RequestSpecialModel(model, std::string(one->key).c_str(), kKeep);
            }
            CStreaming::LoadAllRequestedModels(false);
            return Loaded(model) ? model : -1;
        }

        // CClothes::RebuildPlayer with another model in place of the clothes.
        bool Put(CPlayerPed* a_ped, int a_model, int a_character)
        {
            auto* info = static_cast<CPedModelInfo*>(CModelInfo::GetModelInfo(a_model));
            if (!info || !info->m_pRwObject || !a_ped->m_pRwClump) {
                return false;
            }
            // His animations drive the nodes of a clump by their order: only a skeleton like his can take them over.
            if (const int his = NodeCount(a_ped->m_pRwClump), theirs = NodeCount(reinterpret_cast<RpClump*>(info->m_pRwObject)); his != theirs) {
                Log(std::format("characters: model {} has {} bones and CJ {}, not put on", a_model, theirs, his));
                return false;
            }
            // Nor one Skyrim couldn't draw: CJ and the camera would stand still there.
            std::uint32_t bones = 0;
            if (a_character != Characters::kNobody &&
                CjBody::ReadSkinnedModel(reinterpret_cast<RpClump*>(info->m_pRwObject), Characters::LabelOf(a_character), Protocol::kSkinModelBody, bones).empty()) {
                return false;
            }
            auto* animations = RpAnimBlendClumpExtractAssociations(a_ped->m_pRwClump);
            if (auto* aiming = a_ped->m_pIntelligence->m_TaskMgr.GetTaskSecondary(kTaskSecondaryIk)) {
                aiming->MakeAbortable(a_ped, ABORT_PRIORITY_IMMEDIATE, nullptr);
            }
            a_ped->DeleteRwObject();
            CWorld::Remove(a_ped);
            // Dress gives the ped the model's own walk and temper (CPed::SetModelIndex): they are lent CJ's while it does.
            const auto walk = info->m_nAnimType;
            const auto temper = info->m_nStatType;
            auto*      cj = static_cast<CPedModelInfo*>(CModelInfo::GetModelInfo(0));
            info->m_nAnimType = static_cast<int>(a_ped->m_nAnimGroup);
            info->m_nStatType = cj->m_nStatType;
            a_ped->m_nModelIndex = static_cast<unsigned short>(a_model);
            a_ped->Dress();
            info->m_nAnimType = walk;
            info->m_nStatType = temper;
            RpAnimBlendClumpGiveAssociations(a_ped->m_pRwClump, animations);
            CjBody::LookLike(a_character);
            return true;
        }
    }

    void Install()
    {
        g_rebuildPlayer = safetyhook::create_inline(reinterpret_cast<void*>(kRebuildPlayer), reinterpret_cast<void*>(&RebuildPlayerHook));
        if (!g_rebuildPlayer) {
            Log("characters: could not hook CClothes::RebuildPlayer, CJ stays himself");
        }
    }

    bool Himself(const CPlayerPed* a_ped) { return !a_ped || a_ped->m_nModelIndex == 0; }

    void Apply(const std::uint8_t (&a_arg)[2])
    {
        const int index = a_arg[0] | (a_arg[1] << 8);
        if (index != Protocol::kSkinCj && !Characters::At(index)) {
            Log(std::format("characters: {} is not in the list of {}", index, Characters::kCount));
            return;
        }
        state.refused = Characters::kNobody;
        state.wanted = index == Protocol::kSkinCj ? Characters::kNobody : index;
        state.pending = state.wanted != state.worn;
    }

    void Update(CPlayerPed* a_ped, bool a_busy)
    {
        if (!state.pending || a_busy || !a_ped || !g_rebuildPlayer) {
            return;
        }
        state.pending = false;
        const int  before = state.model;
        const int  model = Load(state.wanted);
        const auto label = Characters::LabelOf(state.wanted);
        if (model < 0 || !Put(a_ped, model, state.wanted)) {
            Log(std::format("characters: {} didn't load, CJ stays as he is", label));
            state.refused = state.wanted;
            state.wanted = state.worn;
            return;
        }
        state.worn = state.wanted;
        state.model = model;
        if (before > 0) {
            CStreaming::SetModelIsDeletable(before);  // the one he was may leave memory (a homie's own model is asked for again)
        }
        if (model == 0) {
            CClothes::RebuildPlayer(a_ped, false);  // the clothes changed since, if any
        }
        Log(std::format("characters: CJ looks like {} (model {})", label, model));
    }

    void Fill(Protocol::PlayerState& a_pose)
    {
        const auto index = [](int a_character) { return a_character == Characters::kNobody ? Protocol::kSkinCj : static_cast<std::uint16_t>(a_character); };
        a_pose.character = index(state.worn);
        a_pose.characterRefused = index(state.refused);
    }
}
