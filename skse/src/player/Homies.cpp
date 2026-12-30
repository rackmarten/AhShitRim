#include "player/Homies.h"

#include "Ini.h"
#include "backup.h"
#include "body.h"
#include "body/ModelView.h"
#include "crew.h"
#include "hud/SaHud.h"
#include "idles.h"
#include "melee.h"
#include "link/LinkService.h"
#include "player/Ground.h"
#include "player/Police.h"
#include "player/Riders.h"
#include "player/Spawner.h"
#include "player/Turf.h"
#include "wanted.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <mutex>
#include <numbers>
#include <optional>
#include <vector>

namespace AhShitRim::Homies
{
    namespace
    {
        constexpr RE::FormID kBase = Wanted::kCaptainImperial;  // a vanilla, non-unique soldier (Wanted::Spawnable); his 3D is hidden anyway
        constexpr RE::FormID kXMarker = 0x0000003B;
        constexpr RE::FormID kPlayerFaction = 0x00000DB1;
        constexpr RE::FormID kTamriel = 0x0000003C;
        constexpr float      kSnapFar = 600.0f;          // a spot's navmesh further than this from it is somewhere else
        constexpr float      kDrawWithin = 150.0f;       // metres: San Andreas plays the homies this near the player
        constexpr float      kGateNear = 220.0f;         // metres: the city gates looked at
        constexpr float      kHoldNear = 30000.0f;       // units: a gate belongs to the hold whose stable is this near
        constexpr float      kLookEvery = 0.25f;         // seconds between the followers' looks for a target
        constexpr float      kScanEvery = 1.0f;          // seconds between looks for spots
        constexpr float      kThanesEvery = 10.0f;       // seconds between reads of the Thane titles
        constexpr float      kThanesSettle = 1.0f;       // seconds after a load before the first read
        constexpr float      kOffsetEvery = 5.0f;        // seconds between telling a follower his place again ([Crew] FollowPackage=0)
        constexpr RE::FormID kFollowPackage = 0x0005C84B;  // Skyrim.esm's PlayerFollowerPackage: Lydia's, the player 256 to 384 units off
        constexpr float      kFollowEvery = 1.0f;        // seconds between checks that a follower still runs it
        constexpr float      kGearEvery = 1.0f;          // seconds between looks for Skyrim gear on a homie (his outfit comes back)
        constexpr float      kCullEvery = 0.5f;          // seconds between hiding his 3D again (a weapon drawn or a quiver adds shapes)
        constexpr float      kNoTalkFor = 30.0f;         // seconds his greeting and conversation countdowns are held at, every frame
        constexpr float      kDeadFor = 60.0f;           // a dead homie lies there this long (or until out of reach)
        constexpr float      kTargetRange = 50.0f;       // metres from CJ an enemy may be to be shot at
        constexpr float      kPostWithin = 1.5f;         // metres: a homie on turf this near his post is at it
        constexpr int        kPostTries = 4;             // walks back to his post after a fight before he stays where he is
        constexpr float      kRunSpeed = Crew::Stride::kRunGang * Crew::kMeter;  // units a second: San Andreas's gang run, so his feet don't slide
        constexpr float      kGroundOver = 90.0f, kGroundUnder = 120.0f;  // units above and below the navmesh the real ground is looked for
        constexpr int        kMakesPerFrame = 2;
        constexpr float      kCallNear = 15.0f;          // metres: the menu's whole crew: one further off than this comes to CJ again
        constexpr float      kHelpTryEvery = 0.2f;       // seconds between looks for a spot for the next who comes to help
        constexpr float      kStrollNear = 70.0f;        // metres from CJ they bother to stroll
        constexpr float      kStrollStop = 2.0f;         // metres: CJ this near stops one
        constexpr int        kRegroupTries = 5;          // spots behind CJ tried to put a straggler back on
        constexpr float      kRegroupRise = 300.0f;      // units: a spot this far above or below the player is a ledge
        constexpr float      kRegroupGain = 10.0f;       // metres nearer CJ a straggler must come to be moved at all
        constexpr float      kRegroupNear = 650.0f;      // units behind CJ a straggler is put first (out of view: the camera is behind CJ)
        constexpr std::uint32_t kCopyBase = 0x6A000000;  // even ids for the homies' copies of San Andreas's models

        // The stables and the open towns' ways in (Skyrim.esm's spots, as the parked vehicles' table has them), in
        // Wanted::kHolds' order of holds.
        struct Anchor
        {
            int          hold;    // Wanted::kHolds / Crew::kThaneHolds index
            RE::NiPoint3 at;
            bool         walled;  // a walled capital: the stable here, the gates found at runtime
            const char*  name;
        };

        const Anchor kAnchors[] = {
            { 0, { 17480.0f, -11640.0f, -4700.0f }, true, "the Whiterun stables" },
            { 4, { -73700.0f, 98500.0f, -11200.0f }, true, "the Solitude stables" },
            { 1, { 136900.0f, 25100.0f, -12790.0f }, true, "the Windhelm stables" },
            { 2, { 173450.0f, -91450.0f, 11130.0f }, true, "the Riften stables" },
            { 3, { -169500.0f, 5650.0f, -4060.0f }, true, "the Markarth stables" },
            { 8, { -30566.0f, -86850.0f, -3124.0f }, false, "Falkreath" },
            { 5, { -38384.0f, 63751.0f, -13910.0f }, false, "Morthal" },
            { 6, { 33278.0f, 105558.0f, -13633.0f }, false, "Dawnstar" },
            { 7, { 109299.0f, 102777.0f, -8867.0f }, false, "Winterhold" },
        };

        enum class SpotKind : std::uint8_t
        {
            Stable,
            GateOutside,
            GateInside,
            Town,
            Turf,  // a place Grove Street took (Turf.h): no hold, always the player's
        };

        struct Spot
        {
            std::uint64_t key = 0;
            int           hold = -1;
            SpotKind      kind = SpotKind::Stable;
            RE::FormID    world = 0;
            RE::NiPoint3  centre;
            float         heading = 0.0f;
            int           count = 0;
            Ground::Map   ground;     // the ground round it, which they move on: on turf read as they come, elsewhere for the first stroll
            bool          groundTried = false;  // read for a stroll
            std::size_t   posts = 0;  // that many of the places, the first, were taken from it (Walk::Posts)
            std::vector<Crew::Standing> places;
            std::vector<RE::FormID>     standing;  // per place: the homie there, 0 for none
            bool          filled = false;
            bool          seen = false;  // found by the last scan
            std::string   name;
        };

        struct Homie
        {
            RE::ActorHandle handle;
            RE::FormID      id = 0;
            std::uint16_t   model = 0;
            std::uint8_t    weapon = 0;
            bool            follower = false;
            int             formation = 0;
            std::uint64_t   spot = 0;  // where he stood, 0 for none
            float           deadFor = -1.0f;
            float           offsetIn = 0.0f;
            float           gearIn = 0.0f, cullIn = 0.0f;
            Crew::Burst     burst;
            float           aimIn = 0.0f;   // seconds left on his aim (Crew::kAimEvery)
            Crew::AimOff    aimOff;         // where it is, off the target's chest
            RE::FormID      aimedAt = 0;    // the target it was taken for
            bool            rode = false;   // he rode with CJ last frame
            bool            pooled = false; // GROVE4LIFE gave him its big health pool (Guard)
            float           health = 1.0f;  // his health's share of the full, as last seen while he was loaded: a follower is remembered by it
            Crew::Straggler straggler;
            Walk::Footwork  feet;         // on turf: when he moves to another spot in a fight
            RE::NiPoint3    post;         // where he stands with nothing on
            float           postHeading = 0.0f;
            RE::NiPoint3    to;           // where he walks to
            std::vector<Walk::Vec3> way;  // and the points on the way there
            int             postTries = 0;
            RE::NiPoint3    home;         // where he was put: his strolls stay round it
            bool            strolling = false;
            float           strollIn = 0.0f;
            bool            backup = false;  // he came to help (IsBackup); standing about after the fight he's no follower
            float           after = 0.0f;    // seconds since that was over
            RE::ActorHandle target;
            bool            aiming = false, firing = false;
            RE::NiPoint3    aim;
            Body::Interpolator body, gun;
            Protocol::BodyState drawn{};    // his body as last drawn, at drawnAt (his actor's place then); the test kit reads it
            RE::NiPoint3        drawnAt;
        };

        using Remembered = Crew::Remembered;

        struct Bound
        {
            RE::FormID                                id = 0;
            RE::BSTSmartPointer<RE::BSScript::Object> object;
        };

        struct State
        {
            bool                     enabled = true;
            int                      spotHomies = Crew::kSpotHomies;
            int                      turfHomies = Turf::kTurfHomies;
            float                    health = 150.0f;
            float                    damageFactor = Crew::kDamageFactor;
            Crew::FireStyle          fire;  // [Crew] Reaction*, Burst*, Pause*, HitChance*
            unsigned                 crewShots = 0, crewHits = 0;  // the test kit: their bullets and those that hit someone
            int                      forcedThanes = -1;
            std::uint16_t            thanes = 0;
            bool                     thanesLogged = false;
            bool                     thanesKnown = false;  // read since the load
            float                    thanesIn = 0.0f, scanIn = 0.0f, lookIn = 0.0f;
            std::vector<Spot>        spots;
            std::vector<Homie>       homies;
            Crew::Slots              slots;
            std::vector<Remembered>  remake;       // followers to make again behind CJ
            bool                     remakePending = false;
            bool                     immortal = false;  // GROVE4LIFE: the homies can't die; kept in the co-save record
            std::vector<RE::FormID>  purge;        // a loaded save's homies, taken out once it has settled
            bool                     lookForLeftovers = false;
            unsigned                 leftoversTaken = 0;  // homies a save kept that nobody tracked (Leftover), taken out so far
            float                    settle = 0.0f;
            std::vector<RE::ObjectRefHandle> leaving;  // to be disabled, a few a frame
            std::vector<RE::ObjectRefHandle> markers;  // ground probes, deleted the next frame
            std::vector<Bound>       bound;
            std::uint32_t            roll = 0x9E3779B9u;
            std::vector<Remembered>  called;       // homies the menu called, to be made at CJ
            bool                     strolls = true;     // [Crew] Strolls
            int                      backupHomies = Backup::kMost;  // [Crew] BackupHomies
            Backup::Call             call;
            Backup::Foes             foes;         // who fights CJ or the crew near him, at the last look
            int                      coming = 0;   // who are still to come to help
            int                      came = 0, helpTry = 0;
            float                    comeFor = 0.0f, helpIn = 0.0f;
            int                      calls = 0, strolled = 0;  // the test kit
            float                    lastStroll = 0.0f;           // and how far the last one went, metres
            std::vector<bool>        keys;  // G presses waiting for the next Update: whether the aim key was held
            RE::TESPackage*          follow = nullptr;  // kFollowPackage, or null to keep them in formation the old way
            unsigned                 followPuts = 0, gearStripped = 0;
            unsigned                 drawnFrames = 0;  // the test kit: frames a homie had a Skyrim weapon in hand
            unsigned                 fistsFrames = 0;  // the test kit: frames one had his (empty) hands raised for a Skyrim fight
            unsigned                 unwaited = 0;     // followers told to stop waiting (WaitingForPlayer)
            std::vector<std::pair<RE::FormID, float>> animalsFighting;  // animals that fight the crew, and since when (game seconds)
            std::vector<RE::FormID>  targeted;  // the test kit: everyone a homie has had as his target since asr.crewstats reset
            unsigned                 hushedLines = 0;   // subtitles of theirs taken off (a line each)
            unsigned                 hushedSounds = 0;  // their voice handles stopped
            std::uint32_t            handover = 0;
            std::uint32_t            freshFor = 0;
            float                    reanchorWait = 0.0f;
            float                    fresh = 0.0f;  // seconds left in which spots fill in view: the loading screen just went
            unsigned                 made = 0, drawn = 0;
            unsigned                 regroupMisses = 0, regrouped = 0;
            unsigned                 walks = 0, arrived = 0;  // the moves of the homies on turf
            float                    statIn = 5.0f;
        } state;

        std::uint32_t Roll()
        {
            state.roll ^= state.roll << 13;
            state.roll ^= state.roll >> 17;
            state.roll ^= state.roll << 5;
            return state.roll;
        }

        double NowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        Crew::Vec3 V(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y, a_p.z }; }
        RE::NiPoint3 N(const Crew::Vec3& a_p) { return { a_p.x, a_p.y, a_p.z }; }
        Wanted::Point Flat(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y }; }

        RE::Actor* Get(const Homie& a_homie) { return a_homie.handle.get().get(); }

        int Followers()
        {
            return static_cast<int>(std::count_if(state.homies.begin(), state.homies.end(), [](const Homie& a_h) { return a_h.follower && !a_h.backup; }));
        }

        // ---- Papyrus (KeepOffsetFromActor has no CommonLib function) ----

        template <class... Args>
        bool CallActor(RE::Actor* a_actor, const char* a_function, Args... a_args)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            auto* binder = vm ? vm->GetObjectBindPolicy() : nullptr;
            if (!policy || !binder) {
                return false;
            }
            const auto handle = policy->GetHandleForObject(a_actor->GetFormType(), a_actor);
            if (handle == policy->EmptyHandle()) {
                return false;
            }
            RE::BSTSmartPointer<RE::BSScript::Object> object;
            if (!vm->FindBoundObject(handle, "Actor", object) || !object) {
                if (!vm->CreateObject("Actor", object) || !object) {
                    return false;
                }
                binder->BindObject(object, handle);
                state.bound.push_back({ a_actor->GetFormID(), object });
            }
            auto*                                                    args = RE::MakeFunctionArguments(std::move(a_args)...);
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            return vm->DispatchMethodCall(object, a_function, args, callback);
        }

        void Unbind(RE::FormID a_id)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            std::erase_if(state.bound, [&](const Bound& a_bound) {
                if (a_bound.id != a_id && a_id != 0) {
                    return false;
                }
                if (vm && a_bound.object) {
                    vm->UnbindObject(a_bound.object);
                }
                return true;
            });
        }

        // ---- The Thane titles ----

        void ReadThanes()
        {
            std::array<int, 9> imperial{}, sons{};
            auto* quest = RE::TESForm::LookupByEditorID<RE::TESQuest>(Crew::kThaneQuest);
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            bool  read = false;
            if (quest && policy) {
                const auto handle = policy->GetHandleForObject(quest->GetFormType(), quest);
                RE::BSTSmartPointer<RE::BSScript::Object> object;
                if (handle != policy->EmptyHandle() && vm->FindBoundObject(handle, std::string(Crew::kThaneScript).c_str(), object) && object) {
                    read = true;
                    for (std::size_t i = 0; i < Crew::kThaneHolds.size(); i++) {
                        const auto& hold = Crew::kThaneHolds[i];
                        if (auto* v = object->GetProperty(std::string(hold.imperial)); v && v->IsInt()) {
                            imperial[i] = v->GetSInt();
                        }
                        if (auto* v = object->GetProperty(std::string(hold.sons)); v && v->IsInt()) {
                            sons[i] = v->GetSInt();
                        }
                    }
                }
            }
            const auto mask = Crew::ThaneMask(imperial, sons, state.forcedThanes);
            if (mask != state.thanes || !state.thanesLogged) {
                std::string holds;
                for (std::size_t i = 0; i < Crew::kThaneHolds.size(); i++) {
                    if (mask & (1u << i)) {
                        holds += std::format(" {}", Crew::kThaneHolds[i].name);
                    }
                }
                SKSE::log::info("homies: Thane of{} ({} titles, a crew of {}){}", holds.empty() ? " nowhere" : holds, Crew::Titles(mask), Crew::SizeFor(Crew::Titles(mask)),
                    state.forcedThanes >= 0 ? ", as [Debug] CrewThanes says" : read ? "" : ": the Thane quest's script wasn't found");
                state.thanesLogged = true;
            }
            state.thanes = mask;
            state.thanesKnown = read || state.forcedThanes >= 0;
        }

        int Titles() { return Crew::Titles(state.thanes); }

        // ---- Making and taking out ----

        // The loaded cell a_at is in, in the player's worldspace, else the player's own. A reference belongs in the cell
        // it stands in: a probe's navmesh search (MoveToNearestNavmesh) only looks at its own cell's navmesh, and the
        // player's cell, with CJ walking where Skyrim has none (up against Whiterun's walls), had none in reach.
        RE::TESObjectCELL* CellAt(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_at)
        {
            auto* own = a_player->GetParentCell();
            if (!own || own->IsInteriorCell()) {
                return own;
            }
            auto* tes = RE::TES::GetSingleton();
            auto* cell = tes ? tes->GetCell(a_at) : nullptr;
            return cell && cell->IsAttached() && !cell->IsInteriorCell() && cell->GetRuntimeData().worldSpace == a_player->GetWorldspace() ? cell : own;
        }

        RE::NiPointer<RE::TESObjectREFR> Create(RE::PlayerCharacter* a_player, RE::TESBoundObject* a_base, const RE::NiPoint3& a_at, float a_heading,
            RE::TESObjectCELL* a_cell = nullptr)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* cell = a_cell ? a_cell : CellAt(a_player, a_at);
            if (!data || !a_base || !cell) {
                return {};
            }
            return data
                ->CreateReferenceAtLocation(a_base, a_at, RE::NiPoint3(0.0f, 0.0f, a_heading), cell, a_player->GetWorldspace(), nullptr, nullptr,
                    RE::ObjectRefHandle(), false, true)
                .get();
        }

        // The nearest navmesh to a_at, on loaded ground close to it (Police's probe: a marker, deleted the next frame).
        bool GroundAt(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_at, RE::NiPoint3& a_out, RE::NiPointer<RE::TESObjectREFR>* a_marker = nullptr)
        {
            auto marker = Create(a_player, RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker), a_at, 0.0f);
            if (!marker) {
                return false;
            }
            const bool found = marker->MoveToNearestNavmesh();
            a_out = marker->GetPosition();
            state.markers.push_back(marker->CreateRefHandle());
            if (a_marker) {
                *a_marker = marker;
            }
            auto* cell = marker->GetParentCell();
            return found && std::hypot(a_out.x - a_at.x, a_out.y - a_at.y) <= kSnapFar && cell && cell->IsAttached();
        }

        // The soldier's Skyrim gear that could show or be used: his bow, quiver and arrows, any blade, shield or torch. Only
        // San Andreas's gun is his. His armour stays: it's hidden with the rest of his 3D and keeps him as tough as before.
        // His outfit comes back now and then (on his 3D loading, a reset), so Update looks every kGearEvery.
        bool IsGear(RE::TESBoundObject& a_object)
        {
            if (a_object.IsWeapon() || a_object.IsAmmo() || a_object.Is(RE::FormType::Light)) {
                return true;
            }
            const auto* armor = a_object.As<RE::TESObjectARMO>();
            return armor && armor->IsShield();
        }

        void Strip(RE::Actor* a_actor)
        {
            auto gear = a_actor->GetInventory([](RE::TESBoundObject& a_object) { return IsGear(a_object); });
            int removed = 0;
            for (auto& [object, entry] : gear) {
                if (object && entry.first > 0) {
                    a_actor->RemoveItem(object, entry.first, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    removed += entry.first;
                }
            }
            if (removed && state.gearStripped++ % 20 == 0) {
                SKSE::log::info("homies: {:08X}'s Skyrim gear taken off: {} item(s) ({} times so far)", a_actor->GetFormID(), removed, state.gearStripped);
            }
            if (removed && a_actor->AsActorState()->IsWeaponDrawn()) {
                a_actor->DrawWeaponMagicHands(false);
            }
        }

        // His soldier's hellos to the player ("Hmm?", "Out with it.", "I'm waiting.", as CJ comes near or looks at him)
        // never start: Skyrim only greets the player from an actor that may talk to him, a race's Allow PC Dialogue,
        // which ExtraCanTalkToPlayer overrides for this one actor (Papyrus's AllowPCDialogue). Hush still stops anything
        // else of Skyrim's he says. E never picks a homie, so nothing is lost.
        void Mute(RE::Actor* a_actor)
        {
            if (a_actor->CanTalkToPlayer()) {
                a_actor->AllowPCDialogue(false);
            }
        }

        // A follower on Skyrim's follower package who has been told to wait (its WaitingForPlayer actor value, which the
        // follower template stands still on, saying "I'm waiting.") is told to follow again: the crew never waits.
        void Unwait(const Homie& a_homie, RE::Actor* a_actor)
        {
            auto*       av = a_actor->AsActorValueOwner();
            const float waiting = av->GetActorValue(RE::ActorValue::kWaitingForPlayer);
            if (waiting != 0.0f) {
                av->SetActorValue(RE::ActorValue::kWaitingForPlayer, 0.0f);
                if (state.unwaited++ % 20 == 0) {
                    SKSE::log::info("homies: {:08X} was waiting (WaitingForPlayer {:.0f}): told to follow ({} so far)", a_homie.id, waiting, state.unwaited);
                }
            }
        }

        // A homie at a_at: the soldier in nobody's faction but the player's, with San Andreas's Families model and gun.
        Homie* Make(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_at, float a_heading, std::uint16_t a_model, std::uint8_t a_weapon, bool a_follower,
            float a_healthShare = 1.0f)
        {
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(kBase);
            // A follower in the player's cell: Skyrim moves him on to the ones he walks into. One who stands about has his AI
            // off: in the cell he stands in, or he'd go with the player's.
            auto  ref = Create(a_player, base, a_at, a_heading, a_follower ? a_player->GetParentCell() : CellAt(a_player, a_at));
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor) {
                if (ref) {
                    state.leaving.push_back(ref->CreateRefHandle());
                }
                SKSE::log::warn("homies: base {:08X} made no actor at ({:.0f},{:.0f},{:.0f})", kBase, a_at.x, a_at.y, a_at.z);
                return nullptr;
            }
            std::vector<RE::TESFaction*> factions;
            actor->VisitFactions([&](RE::TESFaction* a_faction, std::int8_t a_rank) {
                if (a_faction && a_rank >= 0) {
                    factions.push_back(a_faction);
                }
                return false;
            });
            for (auto* faction : factions) {
                actor->RemoveFromFaction(faction);
            }
            if (auto* player = RE::TESForm::LookupByID<RE::TESFaction>(kPlayerFaction)) {
                actor->AddToFaction(player, 0);
            }
            auto* av = actor->AsActorValueOwner();
            av->SetActorValue(RE::ActorValue::kAggression, 0.0f);     // he starts no fight of his own: his are picked here
            av->SetActorValue(RE::ActorValue::kConfidence, 4.0f);     // and runs from none
            av->SetBaseActorValue(RE::ActorValue::kHealth, state.health);
            if (a_healthShare < 1.0f) {
                av->DamageActorValue(RE::ActorValue::kHealth, state.health * (1.0f - (std::max)(0.05f, a_healthShare)));
            }
            actor->formFlags |= RE::TESObjectREFR::RecordFlags::kIgnoreFriendlyHits;
            actor->SetDisplayName(RE::BSFixedString(std::string(Crew::kHomieName).c_str()), true);  // not "Imperial Soldier"
            Strip(actor);
            Mute(actor);
            Homie h;
            h.handle = actor->CreateRefHandle();
            h.id = actor->GetFormID();
            h.model = a_model;
            h.weapon = a_weapon;
            h.follower = a_follower;
            h.post = a_at;
            h.postHeading = a_heading;
            h.home = a_at;
            h.strollIn = Walk::StrollWait(static_cast<float>(Roll() >> 8) / 16777216.0f);
            h.health = (std::max)(0.05f, a_healthShare);
            h.burst = Crew::Burst(Roll(), state.fire);
            if (a_follower) {
                actor->GetActorRuntimeData().boolBits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
            } else {
                actor->EnableAI(false);  // he stands about, San Andreas plays his idles
            }
            state.homies.push_back(std::move(h));
            state.made++;
            return &state.homies.back();
        }

        void Leave(Homie& a_homie, const char* a_why)
        {
            if (auto* actor = Get(a_homie)) {
                CallActor(actor, "ClearKeepOffsetFromActor");
                actor->GetActorRuntimeData().boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
                if (state.follow && actor->GetCurrentPackage() == state.follow) {
                    actor->EvaluatePackage(true, false);  // off the follow package, onto his own
                }
                state.leaving.push_back(actor->CreateRefHandle());
            }
            Unbind(a_homie.id);
            state.slots.Free(a_homie.id);
            for (auto& spot : state.spots) {
                for (auto& id : spot.standing) {
                    if (id == a_homie.id) {
                        id = 0;
                    }
                }
            }
            SKSE::log::info("homies: {:08X} goes ({})", a_homie.id, a_why);
        }

        // A follower's health share: from his actor while it's loaded, else as last seen. The player moving far (fast travel)
        // is only heard of once he's in the new place and the old cells are gone, and their actors with them.
        float ShareOf(const Homie& a_homie, RE::Actor* a_actor)
        {
            if (!a_actor) {
                return a_homie.health;
            }
            auto*       av = a_actor->AsActorValueOwner();
            const float max = (std::max)(1.0f, av->GetPermanentActorValue(RE::ActorValue::kHealth));
            return std::clamp(av->GetActorValue(RE::ActorValue::kHealth) / max, 0.05f, 1.0f);
        }

        void LeaveAll(bool a_rememberFollowers, const char* a_why)
        {
            if (a_rememberFollowers && !state.remakePending) {
                state.remake.clear();  // followers still owed from an earlier move or a load stay: nobody is about to name them again
            }
            for (auto& h : state.homies) {
                auto* actor = Get(h);
                if (a_rememberFollowers && h.follower && !h.backup && (!actor || !actor->IsDead())) {
                    state.remake.push_back({ h.model, h.weapon, ShareOf(h, actor) });
                }
                Leave(h, a_why);
            }
            state.homies.clear();
            state.spots.clear();
            state.slots.Clear();
            state.remakePending = !state.remake.empty();
        }

        // ---- Spots ----

        std::uint64_t KeyOf(RE::FormID a_world, const RE::NiPoint3& a_at, SpotKind a_kind)
        {
            const auto x = static_cast<std::uint64_t>(static_cast<std::int64_t>(a_at.x / 64.0f) & 0xFFFFF);
            const auto y = static_cast<std::uint64_t>(static_cast<std::int64_t>(a_at.y / 64.0f) & 0xFFFFF);
            return (static_cast<std::uint64_t>(a_world & 0xFFFF) << 44) ^ (x << 22) ^ y ^ (static_cast<std::uint64_t>(a_kind) << 60);
        }

        int HoldNear(const RE::NiPoint3& a_at, bool* a_walled = nullptr)
        {
            int   best = -1;
            float bestDistance = kHoldNear;
            for (const auto& a : kAnchors) {
                const float d = std::hypot(a.at.x - a_at.x, a.at.y - a_at.y);
                if (d < bestDistance) {
                    bestDistance = d;
                    best = a.hold;
                    if (a_walled) {
                        *a_walled = a.walled;
                    }
                }
            }
            return best;
        }

        void Offer(std::vector<Spot>& a_found, int a_hold, SpotKind a_kind, RE::FormID a_world, const RE::NiPoint3& a_centre, float a_heading, std::string a_name)
        {
            Spot s;
            s.key = KeyOf(a_world, a_centre, a_kind);
            s.hold = a_hold;
            s.kind = a_kind;
            s.world = a_world;
            s.centre = a_centre;
            s.heading = a_heading;
            s.name = std::move(a_name);
            a_found.push_back(std::move(s));
        }

        // The load doors between Tamriel and a city's own worldspace near the player: where walking through one of them
        // puts the player on this side, a few metres further in.
        void FindGates(RE::PlayerCharacter* a_player, std::vector<Spot>& a_found)
        {
            auto* here = a_player->GetWorldspace();
            auto* tes = RE::TES::GetSingleton();
            if (!here || !tes) {
                return;
            }
            const auto feet = a_player->GetPosition();
            tes->ForEachReferenceInRange(a_player, kGateNear * Crew::kMeter, [&](RE::TESObjectREFR* a_ref) {
                if (!a_ref || !a_ref->GetBaseObject() || !a_ref->GetBaseObject()->Is(RE::FormType::Door)) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                auto* teleport = a_ref->extraList.GetByType<RE::ExtraTeleport>();
                auto* data = teleport ? teleport->teleportData : nullptr;
                auto  other = data ? data->linkedDoor.get() : RE::NiPointer<RE::TESObjectREFR>();
                auto* there = other ? other->GetWorldspace() : nullptr;
                if (!other || !there || there == here || (here->GetFormID() != kTamriel && there->GetFormID() != kTamriel)) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                // Where the far door's teleport puts the player: in front of this one.
                auto* back = other->extraList.GetByType<RE::ExtraTeleport>();
                auto* landing = back ? back->teleportData : nullptr;
                if (!landing) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                RE::NiPoint3 out = landing->position - a_ref->GetPosition();
                out.z = 0.0f;
                const float length = out.Length();
                const RE::NiPoint3 dir = length > 1.0f ? out / length : RE::NiPoint3(0.0f, 1.0f, 0.0f);
                const RE::NiPoint3 centre = landing->position + dir * (6.0f * Crew::kMeter);
                bool       walled = false;
                const int  hold = HoldNear(centre, &walled);
                if (hold < 0) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                const bool inside = here->GetFormID() != kTamriel;
                Offer(a_found, hold, inside ? SpotKind::GateInside : SpotKind::GateOutside, here->GetFormID(), centre, Pose::HeadingOf(dir.x, dir.y),
                    std::format("{} gate {}", Crew::kThaneHolds[static_cast<std::size_t>(hold)].name, inside ? "inside" : "outside"));
                (void)feet;
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }

        void Scan(RE::PlayerCharacter* a_player)
        {
            auto* world = a_player->GetWorldspace();
            auto* cell = a_player->GetParentCell();
            if (!world || !cell || cell->IsInteriorCell()) {
                return;
            }
            std::vector<Spot> found;
            const auto        feet = a_player->GetPosition();
            if (world->GetFormID() == kTamriel) {
                for (const auto& a : kAnchors) {
                    if (std::hypot(a.at.x - feet.x, a.at.y - feet.y) <= kGateNear * Crew::kMeter) {
                        Offer(found, a.hold, a.walled ? SpotKind::Stable : SpotKind::Town, kTamriel, a.at, 0.0f, a.name);
                    }
                }
            }
            FindGates(a_player, found);
            if (world->GetFormID() == kTamriel) {
                for (auto& t : Turf::SpotsNear(feet, kGateNear * Crew::kMeter)) {
                    Offer(found, -1, SpotKind::Turf, kTamriel, t.at, t.heading, std::move(t.name));
                }
            }
            static std::size_t lastFound = SIZE_MAX;
            if (found.size() != lastFound) {
                lastFound = found.size();
                SKSE::log::info("homies: {} spot(s) near the player at ({:.0f},{:.0f},{:.0f}) in {:08X}", found.size(), feet.x, feet.y, feet.z, world->GetFormID());
            }
            // The hold's share, split among its spots of each kind.
            for (auto& s : found) {
                if (s.kind == SpotKind::Turf) {
                    s.count = state.turfHomies;
                    continue;
                }
                bool walled = s.kind != SpotKind::Town;
                const auto share = Crew::ShareFor(walled, state.spotHomies);
                const int  total = s.kind == SpotKind::Stable ? share.stable : s.kind == SpotKind::GateOutside ? share.gateOutside :
                                   s.kind == SpotKind::GateInside ? share.gateInside : share.town;
                const int  same = static_cast<int>(std::count_if(found.begin(), found.end(), [&](const Spot& a_o) { return a_o.hold == s.hold && a_o.kind == s.kind; }));
                s.count = (std::max)(2, total / (std::max)(1, same));
            }
            for (auto& spot : state.spots) {
                spot.seen = false;
            }
            for (auto& s : found) {
                auto it = std::find_if(state.spots.begin(), state.spots.end(), [&](const Spot& a_o) { return a_o.key == s.key; });
                if (it != state.spots.end()) {
                    it->seen = true;
                    continue;
                }
                s.places = Crew::Groups(V(s.centre), s.heading, s.count);
                s.standing.assign(s.places.size(), 0);
                s.seen = true;
                SKSE::log::info("homies: a spot at {} for {} ({:.0f},{:.0f},{:.0f}){}", s.name, s.count, s.centre.x, s.centre.y, s.centre.z,
                    s.kind == SpotKind::Turf ? ", Grove Street's turf" : (state.thanes >> s.hold) & 1 ? "" : ", not the player's hold");
                state.spots.push_back(std::move(s));
            }
        }

        // Fills and empties the spots of the player's holds, a couple of homies a frame.
        void Tend(RE::PlayerCharacter* a_player, float a_viewHeading)
        {
            const auto feet = a_player->GetPosition();
            const auto world = a_player->GetWorldspace() ? a_player->GetWorldspace()->GetFormID() : 0;
            const auto camera = Wanted::CameraOf(Flat(feet), a_viewHeading);
            int        made = 0;
            for (auto& spot : state.spots) {
                // A turf spot is ours while the last scan still found it held (it isn't once Grove Street loses the place).
                const bool  ours = spot.kind == SpotKind::Turf ? spot.seen : spot.hold >= 0 && ((state.thanes >> spot.hold) & 1);
                const float distance = spot.world == world ? std::hypot(spot.centre.x - feet.x, spot.centre.y - feet.y) / Crew::kMeter : INFINITY;
                if (!ours || Crew::Empties(distance, true)) {
                    for (auto& id : spot.standing) {
                        if (!id) {
                            continue;
                        }
                        auto it = std::find_if(state.homies.begin(), state.homies.end(), [&](const Homie& a_h) { return a_h.id == id && !a_h.follower; });
                        if (it != state.homies.end()) {
                            Leave(*it, "his spot is far");
                            state.homies.erase(it);
                        }
                        id = 0;
                    }
                    spot.filled = false;
                    continue;
                }
                // On turf they have room round the place, on ground that can be walked to: its marker may be on a ledge, where
                // the groups' ring came down on one spot and they pushed one another off it.
                // Read again while nobody stands there yet, as more of the cells round it load.
                const bool nobody = std::none_of(spot.standing.begin(), spot.standing.end(), [](RE::FormID a_id) { return a_id != 0; });
                if (spot.kind == SpotKind::Turf && nobody && Ground::Loaded(a_player, spot.centre) > spot.ground.cells) {
                    spot.ground = Ground::Read(a_player, spot.centre);
                    const auto posts = Walk::Posts(spot.ground.spots, spot.count);
                    spot.posts = (std::min)(posts.size(), spot.places.size());
                    std::string where;
                    for (const auto& post : posts) {
                        where += std::format(" ({:.0f},{:.0f},{:.0f})", post.x, post.y, post.z);
                    }
                    SKSE::log::info("homies: {} of {} at {} have a post with room round it:{}", spot.posts, spot.count, spot.name, where);
                    for (std::size_t i = 0; i < spot.posts; i++) {
                        const auto& next = posts[(i + 1) % posts.size()];
                        spot.places[i] = { posts[i], posts.size() > 1 ? Pose::HeadingOf(next.x - posts[i].x, next.y - posts[i].y) : spot.heading };
                    }
                }
                const bool missing = std::any_of(spot.standing.begin(), spot.standing.end(), [](RE::FormID a_id) { return a_id == 0; });
                const bool fresh = state.fresh > 0.0f;
                const bool inView = !fresh && Wanted::InView(camera, a_viewHeading, Flat(spot.centre));
                if (!Crew::Fills(distance, inView, !missing)) {
                    continue;
                }
                for (std::size_t i = 0; i < spot.places.size() && made < (fresh ? 8 : kMakesPerFrame); i++) {
                    if (spot.standing[i]) {
                        continue;
                    }
                    const auto&  place = spot.places[i];
                    RE::NiPoint3 at;
                    const bool   exact = i < spot.posts;  // on the navmesh already: looking for the nearest again came down elsewhere
                    if (exact) {
                        auto* tes = RE::TES::GetSingleton();
                        auto* cell = tes ? tes->GetCell(N(place.at)) : nullptr;
                        if (!cell || !cell->IsAttached()) {
                            continue;
                        }
                        at = N(place.at);
                    } else if (!GroundAt(a_player, RE::NiPoint3(place.at.x, place.at.y, spot.centre.z + 50.0f), at)) {
                        continue;
                    }
                    if ((!fresh && Wanted::InView(camera, a_viewHeading, Flat(at)))) {
                        continue;
                    }
                    const auto model = Crew::ModelFor(Roll());
                    if (auto* h = Make(a_player, at, place.heading, model, Crew::WeaponFor(Titles(), Roll()), false)) {
                        h->spot = spot.key;
                        spot.standing[i] = h->id;
                        made++;
                    }
                }
                spot.filled = std::none_of(spot.standing.begin(), spot.standing.end(), [](RE::FormID a_id) { return a_id == 0; });
            }
            // Spots no scan found any more (another worldspace) are dropped once empty.
            std::erase_if(state.spots, [](const Spot& a_s) {
                return !a_s.seen && std::none_of(a_s.standing.begin(), a_s.standing.end(), [](RE::FormID a_id) { return a_id != 0; });
            });
        }

        // ---- The crew ----

        int FreeFormation()
        {
            for (int i = 0; i < Crew::kFollowerMax; i++) {
                if (std::none_of(state.homies.begin(), state.homies.end(), [&](const Homie& a_h) { return a_h.follower && !a_h.backup && a_h.formation == i; })) {
                    return i;
                }
            }
            return Crew::kFollowerMax - 1;
        }

        // a_repath: he was just moved (a regroup), so his package starts over from where he is now: still running from
        // before the move, it kept him standing there until CJ was 25 m off (the test kit saw it).
        void TellPlace(RE::PlayerCharacter* a_player, Homie& a_homie, bool a_repath = false)
        {
            auto* actor = Get(a_homie);
            if (!actor) {
                return;
            }
            if (state.follow) {
                // Skyrim's own follower package: he paths after the player round rocks and walls as Lydia does, keeps 4 to
                // 5.5 m off and stops there. Put on him as a temporary package, which his AI drops when it re-evaluates
                // (a fight called off, a door): looked at again every kFollowEvery.
                a_homie.offsetIn = kFollowEvery;
                if (a_repath) {
                    actor->EvaluatePackage(true, false);
                } else if (actor->GetCurrentPackage() == state.follow) {
                    return;
                }
                actor->PutCreatedPackage(state.follow, true, false, true);
                if (state.followPuts++ % 20 == 0) {
                    auto* now = actor->GetCurrentPackage();
                    SKSE::log::info("homies: {:08X} put on the follow package ({} so far); he runs {:08X}{}", a_homie.id, state.followPuts,
                        now ? now->GetFormID() : 0, now == state.follow ? "" : ": NOT the follow package");
                }
                return;
            }
            const auto offset = Crew::FormationOffset(a_homie.formation);
            if (!CallActor(actor, "KeepOffsetFromActor", static_cast<RE::Actor*>(a_player), offset.x, offset.y, 0.0f, 0.0f, 0.0f, 0.0f, 300.0f, 60.0f)) {
                SKSE::log::warn("homies: {:08X} couldn't be told his place (KeepOffsetFromActor didn't go)", a_homie.id);
            }
            a_homie.offsetIn = kOffsetEvery;
        }

        // A follower whose AI found no way to CJ (Crew::Straggler): put on the navmesh behind CJ, out of view, near enough
        // to come up to his place (Wanted::SpawnSpot's near ring, straight behind first, then round to either side).
        void Regroup(RE::PlayerCharacter* a_player, Homie& a_homie, RE::Actor* a_actor, float a_viewHeading)
        {
            const auto  feet = a_player->GetPosition();
            const auto  camera = Wanted::CameraOf(Flat(feet), a_viewHeading);
            const float was = a_actor->GetPosition().GetDistance(feet) / Crew::kMeter;
            // About 9 m behind CJ first (behind the camera, so out of view, and near enough that he walks straight up),
            // else the wanted level's near ring, 19 m.
            for (int i = 0; i < 2 * kRegroupTries; i++) {
                const float  distance = i < kRegroupTries ? kRegroupNear : Wanted::kSpawnNear + 100.0f;
                const auto   spot = Wanted::SpawnSpot(Flat(feet), a_viewHeading, i % kRegroupTries, distance);
                RE::NiPoint3                     at;
                RE::NiPointer<RE::TESObjectREFR> marker;
                if (!GroundAt(a_player, RE::NiPoint3(spot.x, spot.y, feet.z + 50.0f), at, &marker) || std::abs(at.z - feet.z) > kRegroupRise ||
                    Wanted::InView(camera, a_viewHeading, Flat(at))) {
                    continue;
                }
                a_actor->MoveTo(marker.get());  // into the marker's cell, which SetPosition wouldn't change
                TellPlace(a_player, a_homie, true);
                state.regrouped++;
                SKSE::log::info("homies: {:08X} was {:.0f} m off with no way to CJ: put back {:.0f} m behind him", a_homie.id, was, at.GetDistance(feet) / Crew::kMeter);
                return;
            }
            // None there (CJ in a cell with no navmesh at all): the navmesh nearest CJ in the follower's own cell, as close
            // as his AI can get, if that's out of view and kRegroupGain nearer.
            auto*       own = CellAt(a_player, a_actor->GetPosition());
            std::string why = own && own->IsAttached() ? "no navmesh in his cell" : "his cell isn't loaded";
            auto        marker = own && own->IsAttached() ? Create(a_player, RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker), feet, 0.0f, own) : nullptr;
            if (marker) {
                state.markers.push_back(marker->CreateRefHandle());
                if (marker->MoveToNearestNavmesh()) {
                    const auto  at = marker->GetPosition();
                    const float off = at.GetDistance(feet) / Crew::kMeter;
                    const bool  seen = Wanted::InView(camera, a_viewHeading, Flat(at));
                    if (was - off >= kRegroupGain && std::abs(at.z - feet.z) <= kRegroupRise && !seen) {
                        a_actor->MoveTo(marker.get());
                        TellPlace(a_player, a_homie, true);
                        state.regrouped++;
                        SKSE::log::info("homies: {:08X} was {:.0f} m off with no way to CJ: put back on the navmesh nearest him, {:.0f} m off", a_homie.id, was, off);
                        return;
                    }
                    why = std::format("the nearest in his cell {:.0f} m from CJ{}{}", off, seen ? ", in view" : "",
                        std::abs(at.z - feet.z) > kRegroupRise ? ", too high or low" : "");
                }
            }
            if (state.regroupMisses++ % 10 == 0) {
                SKSE::log::info("homies: {:08X} is {:.0f} m off and no navmesh behind CJ out of view to put him back on ({}; tried again every {:.0f} s)", a_homie.id,
                    was, why, Crew::kRegroupWait);
            }
        }

        // One standing about comes after CJ.
        void Follow(RE::PlayerCharacter* a_player, Homie& a_homie)
        {
            auto* actor = Get(a_homie);
            if (!actor) {
                return;
            }
            for (auto& spot : state.spots) {
                for (auto& id : spot.standing) {
                    if (id == a_homie.id) {
                        id = 0;  // the spot fills again, out of view
                    }
                }
            }
            a_homie.feet = {};
            a_homie.way.clear();
            a_homie.strolling = false;
            // Out of any fight first: whoever fought him while his AI was off, Skyrim would have him flee from.
            actor->StopCombat();
            Spawner::Unlink(actor);
            a_homie.formation = a_homie.backup ? Crew::kFollowerMax - 1 : FreeFormation();
            a_homie.follower = true;
            a_homie.spot = 0;
            actor->GetActorRuntimeData().boolBits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
            actor->EnableAI(true);
            TellPlace(a_player, a_homie);
        }

        void Join(RE::PlayerCharacter* a_player, Homie& a_homie)
        {
            if (!Get(a_homie)) {
                return;
            }
            a_homie.backup = false;
            Follow(a_player, a_homie);
            SKSE::log::info("homies: {:08X} joins the crew ({} of {}), place {}", a_homie.id, Followers(), Crew::SizeFor(Titles()), a_homie.formation);
        }

        void Still(RE::Actor* a_actor)
        {
            if (auto* controller = a_actor->GetCharController()) {
                controller->SetLinearVelocityImpl(RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f));
                controller->fallStartHeight = a_actor->GetPosition().z;
                controller->fallTime = 0.0f;
            }
        }

        // One who came to help stays where he is, the fight over.
        void StandDown(Homie& a_homie)
        {
            auto* actor = Get(a_homie);
            a_homie.follower = false;
            a_homie.after = 0.0f;
            if (!actor || actor->IsDead()) {
                return;
            }
            CallActor(actor, "ClearKeepOffsetFromActor");
            actor->GetActorRuntimeData().boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
            actor->StopCombat();
            actor->EnableAI(false);
            Still(actor);
            a_homie.home = a_homie.post = actor->GetPosition();
            a_homie.postHeading = actor->GetAngleZ();
        }

        // CJ's fights on Grove Street's turf (Backup::Call): who hung about from the last one goes at it again, and the rest come
        // in out of view behind CJ and run up, one at a time.
        void Help(RE::PlayerCharacter* a_player, float a_viewHeading, bool a_onFoot, float a_delta)
        {
            const bool ours = state.backupHomies > 0 && a_onFoot && !state.remakePending && state.fresh <= 0.0f && !Turf::Fighting() && Turf::Ours(a_player);
            const auto feet = a_player->GetPosition();
            auto       foes = state.foes;
            if (state.call.Out() && Turf::Fighting()) {
                foes.people++;  // a counter-attack came on top: they stay at it till that's over too
            }
            const bool about = std::any_of(state.homies.begin(), state.homies.end(), [&](const Homie& a_h) {
                auto* actor = a_h.backup && !a_h.follower ? Get(a_h) : nullptr;
                return actor && !actor->IsDead() && actor->GetPosition().GetDistance(feet) <= Backup::kNear * Crew::kMeter;
            });
            switch (state.call.Update(a_delta, ours, foes, about)) {
            case Backup::Call::Do::Come: {
                int there = 0, again = 0;
                for (auto& h : state.homies) {
                    auto* actor = Get(h);
                    if (!actor || actor->IsDead() || actor->GetPosition().GetDistance(feet) > Backup::kNear * Crew::kMeter) {
                        continue;
                    }
                    there++;
                    if (h.backup && !h.follower) {
                        Follow(a_player, h);
                        again++;
                    }
                }
                state.coming = !state.call.Fresh() ? 0 :
                    Backup::Count(there, static_cast<int>(Protocol::kCrewMax) - static_cast<int>(state.homies.size()), state.backupHomies);
                state.came = again;
                state.comeFor = Backup::kTryFor;
                state.helpTry = 0;
                state.helpIn = 0.0f;
                state.calls++;
                SKSE::log::info("homies: CJ is in a fight on Grove Street's turf ({} people, {} animals): {} there, {} of them back at it, {} to come", state.foes.people,
                    state.foes.animals, there, again, state.coming);
                if (state.coming + again == 0) {
                    state.call.Nobody();
                }
                break;
            }
            case Backup::Call::Do::Over: {
                int stay = 0;
                for (auto& h : state.homies) {
                    if (h.backup && h.follower) {
                        StandDown(h);
                        stay++;
                    }
                }
                state.coming = 0;
                SKSE::log::info("homies: the fight on the turf is over: {} who came hang about", stay);
                break;
            }
            default: break;
            }
            if (state.coming <= 0) {
                return;
            }
            if ((state.comeFor -= a_delta) <= 0.0f) {
                SKSE::log::info("homies: no spot out of view for {} more to come from", state.coming);
                state.coming = 0;
                if (state.came == 0) {
                    state.call.Nobody();
                }
                return;
            }
            if ((state.helpIn -= a_delta) > 0.0f) {
                return;
            }
            state.helpIn = kHelpTryEvery;
            const auto   camera = Wanted::CameraOf(Flat(feet), a_viewHeading);
            const auto   spot = Wanted::SpawnSpot(Flat(feet), a_viewHeading, state.helpTry++);
            RE::NiPoint3 at;
            if (!GroundAt(a_player, RE::NiPoint3(spot.x, spot.y, feet.z + 50.0f), at) || std::abs(at.z - feet.z) > 2.0f * kRegroupRise ||
                Wanted::InView(camera, a_viewHeading, Flat(at))) {
                return;
            }
            auto* h = Make(a_player, at, Pose::HeadingOf(feet.x - at.x, feet.y - at.y), Crew::ModelFor(Roll()), Crew::WeaponFor(Titles(), Roll()), true);
            if (!h) {
                return;
            }
            h->backup = true;
            h->formation = Crew::kFollowerMax - 1 - state.came % Crew::kFollowerMax;  // from the back: the crew's own places are free for it
            TellPlace(a_player, *h);
            SKSE::log::info("homies: {:08X} heard the fight and comes to help from {:.0f} m off", h->id, at.GetDistance(feet) / Crew::kMeter);
            if (state.came++ == 0) {
                SaHud::ShowHelp("Your homies heard the fight: they're coming to help.", 5.0f, HudHelp::Kind::News);
            }
            state.coming--;
        }

        // The homies the menu called, one a frame, at CJ's back.
        void Bring(RE::PlayerCharacter* a_player)
        {
            if (state.called.empty()) {
                return;
            }
            const auto r = state.called.front();
            state.called.erase(state.called.begin());
            const auto   feet = a_player->GetPosition();
            const float  heading = a_player->GetAngleZ();
            const int    formation = FreeFormation();
            RE::NiPoint3 at;
            if (!GroundAt(a_player, N(Crew::FormationAt(V(feet), heading, formation)) + RE::NiPoint3(0.0f, 0.0f, 50.0f), at) || std::abs(at.z - feet.z) > kRegroupRise) {
                at = feet;
            }
            if (auto* h = Make(a_player, at, heading, r.model, r.weapon, true, r.health)) {
                h->formation = formation;
                TellPlace(a_player, *h);
                SKSE::log::info("homies: {:08X} called from the menu, {:.0f} m from CJ, {} following", h->id, at.GetDistance(feet) / Crew::kMeter, Followers());
            }
        }

        void Dismiss(Homie& a_homie)
        {
            a_homie.follower = false;
            Leave(a_homie, "dismissed");
        }

        // Every living homie, followers and not, for G: the one CJ's lock-on is on, or, aiming a gun, the one nearest his
        // crosshair (as LockOn marks an enemy), flagged.
        std::vector<Crew::Candidate> Candidates(RE::FormID a_target, bool a_crosshair)
        {
            float x = 0.0f, y = 0.0f, aspect = 0.0f;
            auto* camera = RE::Main::WorldRootCamera();
            const bool crosshair = a_crosshair && camera && SaHud::AimCrosshair(x, y, aspect);
            std::vector<Crew::Candidate> out;
            std::vector<Melee::OnScreen> shown;
            for (const auto& h : state.homies) {
                auto* actor = Get(h);
                if (!actor || actor->IsDead()) {
                    continue;
                }
                out.push_back({ h.id, V(actor->GetPosition()), h.id == a_target });
                Melee::OnScreen on;
                if (crosshair) {
                    float depth = 0.0f;
                    on.visible = camera->WorldPtToScreenPt3(actor->GetPosition() + RE::NiPoint3(0.0f, 0.0f, 0.65f * actor->GetHeight()), on.x, on.y, depth, 1e-5f);
                    on.y = 1.0f - on.y;  // Skyrim's screen points go up
                    on.distance = actor->GetPosition().GetDistance(RE::PlayerCharacter::GetSingleton()->GetPosition()) / Crew::kMeter;
                }
                shown.push_back(on);
            }
            if (crosshair) {
                if (const auto closest = Melee::NearCrosshair(shown, x, y, aspect); !closest.empty()) {
                    out[closest.front()].targeted = true;
                }
            }
            return out;
        }

        // G: only while CJ aims, at the homie he aims at (Crew::AimPick). One standing about joins, one of the crew
        // leaves. Typed in a cheat, with no aim, it does nothing.
        // a_crosshair: the camera's crosshair counts (in play CJ aims where it is; the test kit gives an aim line instead).
        void HandleKey(RE::PlayerCharacter* a_player, bool a_aiming, float a_heading, RE::FormID a_target, bool a_crosshair = true)
        {
            if (!a_aiming) {
                return;
            }
            const auto pick = Crew::AimPick(V(a_player->GetPosition()), a_heading, Candidates(a_target, a_crosshair));
            auto       it = std::find_if(state.homies.begin(), state.homies.end(), [&](const Homie& a_h) { return a_h.id == pick; });
            if (!pick || it == state.homies.end()) {
                SKSE::log::info("homies: G while aiming, at no homie");
                return;
            }
            if (it->follower && !it->backup) {
                Dismiss(*it);
                state.homies.erase(it);
                return;
            }
            if (Titles() == 0) {
                SaHud::ShowHelp(std::string(Crew::kNoThaneLine), 4.0f);
                return;
            }
            if (Followers() >= Crew::SizeFor(Titles())) {
                SaHud::ShowHelp(std::string(Crew::kFullLine), 4.0f);
                SKSE::log::info("homies: the crew is full at {}", Crew::SizeFor(Titles()));
                return;
            }
            Join(a_player, *it);
        }

        // A homie never fights Skyrim's way: no Skyrim attack or spell of his own (his shots are San Andreas's), any
        // Skyrim fight he's drawn into (a wolf going for him, the player's teammates joining the player's) called off the
        // frame it starts rather than at the next look, his raised fists lowered, and no Skyrim line of his own: he may
        // not speak (kCanSpeak), so a fight's calls ("Get 'em!") never come either.
        void Calm(const Homie& a_homie, RE::Actor* a_actor)
        {
            auto& flags = a_actor->GetActorRuntimeData().boolFlags;
            flags.set(RE::Actor::BOOL_FLAGS::kAttackingDisabled, RE::Actor::BOOL_FLAGS::kCastingDisabled);
            flags.reset(RE::Actor::BOOL_FLAGS::kCanSpeak);
            if (a_homie.follower && a_actor->IsInCombat()) {
                a_actor->StopCombat();
            }
            if (a_actor->AsActorState()->IsWeaponDrawn()) {
                a_actor->DrawWeaponMagicHands(false);
            }
        }

        // Their soldier's Skyrim lines (greetings, idle chatter, combat calls): a homie says nothing of Skyrim's. His
        // voice is stopped as it starts and its subtitle taken off.
        void Hush()
        {
            for (auto& h : state.homies) {
                auto* actor = Get(h);
                if (actor && !actor->IsDead()) {
                    Calm(h, actor);
                }
                auto* process = actor ? actor->GetActorRuntimeData().currentProcess : nullptr;
                auto* high = process ? process->high : nullptr;
                if (!high) {
                    continue;
                }
                // At the source: Skyrim greets (hellos, "Hmm?", "Need something?") once an actor's greeting countdown
                // runs out, and starts a conversation with another once its talk countdown does (the test kit watched
                // both count down a sixtieth a frame and go below zero as a line came). Held up, neither comes.
                high->greetingTimer = (std::max)(high->greetingTimer, kNoTalkFor);
                high->checkToTalkTimer = (std::max)(high->checkToTalkTimer, kNoTalkFor);
                for (auto& sound : high->soundHandles) {
                    if (sound.IsPlaying()) {
                        sound.Stop();
                        if (state.hushedSounds++ % 20 == 0) {
                            SKSE::log::info("homies: a homie's Skyrim voice stopped ({} so far)", state.hushedSounds);
                        }
                    }
                }
            }
            if (auto* manager = RE::SubtitleManager::GetSingleton(); manager && !state.homies.empty()) {
                RE::BSSpinLockGuard guard(manager->lock);
                for (auto it = manager->subtitles.begin(); it != manager->subtitles.end();) {
                    auto speaker = it->speaker.get();
                    if (speaker && IsHomie(speaker.get())) {
                        if (state.hushedLines++ < 10) {
                            SKSE::log::info("homies: a homie's Skyrim subtitle taken off: \"{}\"", it->subtitle.c_str());
                        }
                        it = manager->subtitles.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
        }

        // Whether he stands at a place Grove Street took.
        bool OnTurf(const Homie& a_homie)
        {
            return std::any_of(state.spots.begin(), state.spots.end(), [&](const Spot& a_spot) {
                return a_spot.kind == SpotKind::Turf && std::find(a_spot.standing.begin(), a_spot.standing.end(), a_homie.id) != a_spot.standing.end();
            });
        }

        // Whether a_actor is one the homies shoot (Crew::IsFoe): hostile to the player, or fighting him or the crew
        // without fleeing; never an animal that isn't aggressive (an elk running from CJ has him as its combat target).
        bool IsFoe(RE::PlayerCharacter* a_player, RE::Actor* a_actor)
        {
            auto*       foe = a_actor->GetActorRuntimeData().currentCombatTarget.get().get();
            const bool  hostile = a_actor->IsHostileToActor(a_player);
            const bool  fightsUs = foe == a_player || (foe && IsHomie(foe));
            if (!hostile && !fightsUs) {
                return false;  // the common case, before the keyword scan
            }
            const auto* combat = a_actor->GetActorRuntimeData().combatController;
            const bool  fleeing = combat && combat->state && combat->IsFleeing();
            const bool  animal = a_actor->HasKeywordString("ActorTypeAnimal");
            const bool  aggressive = a_actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) > 0.0f;
            return Crew::IsFoe(hostile, fightsUs, fleeing, animal, aggressive);
        }

        RE::NiPoint3 ChestOf(RE::Actor* a_actor)
        {
            const float height = (std::max)(60.0f, (a_actor->GetBoundMax().z - a_actor->GetBoundMin().z) * a_actor->GetScale());
            return a_actor->GetPosition() + RE::NiPoint3(0.0f, 0.0f, height * 0.65f);
        }

        // Whether a homie sees someone: nothing solid between their chests. Not Skyrim's HasLineOfSight, which goes by the way he
        // faces in Skyrim: with his AI off that stays as it was while San Andreas turns him, so he never saw whoever stood beside
        // or behind him, two metres off.
        bool Sees(RE::Actor* a_homie, RE::Actor* a_other)
        {
            return Ground::Clear(ChestOf(a_homie), ChestOf(a_other));
        }

        // The homies' targets: the nearest foe (IsFoe) in sight and in his gun's range. The followers' and those's on Grove
        // Street's turf, who defend it, are anyone who fights the player or a homie; those at a hold's gate
        // only defend their own, so they leave the guards after CJ alone. The followers' are within kTargetRange of CJ; the
        // others fight round their place wherever he is. Skyrim's own fights are called off: theirs are
        // picked here.
        void Look(RE::PlayerCharacter* a_player)
        {
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return;
            }
            const auto                   cj = a_player->GetPosition();
            struct Enemy
            {
                RE::Actor* actor;
                bool       nearCj;
                bool       onHomie;  // he fights a homie
            };
            std::vector<Enemy>           enemies;
            const float                  now = RE::GetDurationOfApplicationRunTime() / 1000.0f;
            std::vector<std::pair<RE::FormID, float>> animals;
            Backup::Foes                              foes;
            for (auto& handle : lists->highActorHandles) {
                auto  ptr = handle.get();
                auto* actor = ptr.get();
                if (!actor || actor == a_player || actor->IsDead() || actor->IsDisabled() || !actor->Is3DLoaded() || IsHomie(actor) ||
                    actor->IsPlayerTeammate()) {
                    continue;
                }
                if (!Turf::IsAttacker(actor) && !IsFoe(a_player, actor)) {
                    continue;
                }
                if (actor->HasKeywordString("ActorTypeAnimal")) {
                    // An animal only once it has kept up its fight (Crew::kAnimalFightsFor): prey turns before it runs.
                    const auto was = std::find_if(state.animalsFighting.begin(), state.animalsFighting.end(),
                        [&](const auto& a_entry) { return a_entry.first == actor->GetFormID(); });
                    const float since = was != state.animalsFighting.end() ? was->second : now;
                    animals.emplace_back(actor->GetFormID(), since);
                    if (now - since < Crew::kAnimalFightsFor) {
                        continue;
                    }
                }
                auto* foe = actor->GetActorRuntimeData().currentCombatTarget.get().get();
                const bool nearCj = actor->GetPosition().GetDistance(cj) <= kTargetRange * Crew::kMeter;
                enemies.push_back({ actor, nearCj, foe && IsHomie(foe) });
                if (nearCj && actor->IsInCombat() && foe && (foe == a_player || IsHomie(foe)) && !Turf::IsAttacker(actor) && !Police::OfThePursuit(actor)) {
                    const float health = actor->GetActorValueMax(RE::ActorValue::kHealth);
                    (Backup::Small(actor->HasKeywordString("ActorTypeAnimal"), health) ? foes.animals : foes.people)++;
                }
            }
            state.foes = foes;
            state.animalsFighting = std::move(animals);  // one that stopped fighting starts over
            for (auto& h : state.homies) {
                auto* actor = Get(h);
                h.target = {};
                if (!actor || actor->IsDead()) {
                    continue;
                }
                if (h.follower && actor->IsInCombat()) {
                    actor->StopCombat();
                }
                RE::Actor* best = nullptr;
                float      bestDistance = INFINITY;
                const bool onTurf = !h.follower && OnTurf(h);
                for (const auto& [e, nearCj, onHomie] : enemies) {
                    if (h.follower ? !nearCj : !onTurf && !onHomie) {
                        continue;
                    }
                    const float d = e->GetPosition().GetDistance(actor->GetPosition()) / Crew::kMeter;
                    if (d < bestDistance && d <= Crew::RangeOf(h.weapon) && Crew::MayShoot(d, h.weapon, Sees(actor, e))) {
                        best = e;
                        bestDistance = d;
                    }
                }
                if (best) {
                    h.target = best->CreateRefHandle();
                    if (std::find(state.targeted.begin(), state.targeted.end(), best->GetFormID()) == state.targeted.end() && state.targeted.size() < 64) {
                        state.targeted.push_back(best->GetFormID());
                    }
                }
            }
        }

        // Puts a homie on turf a step on along his way, on the ground. His AI stays off as it is while he stands about: with it on
        // Skyrim made him flee whoever attacked him (its FleePackage), and as his fights are called off (Calm) crashed in it.
        void Step(Homie& a_homie, RE::Actor* a_actor, const Ground::Map& a_ground, float a_delta)
        {
            const auto  was = a_actor->GetPosition();
            const float speed = a_homie.strolling ? Crew::Stride::Natural(a_homie.model, Scene::Motion::Walk) * Crew::kMeter : kRunSpeed;
            const auto  on = Walk::Along(a_homie.way, V(was), speed * a_delta);
            auto       to = N(on);
            // The navmesh runs a little over or under what it's laid on: the real ground, where there is some near it.
            if (const int t = Walk::TriangleAt(a_ground.mesh, on); t >= 0) {
                const auto& triangle = a_ground.mesh[static_cast<std::size_t>(t)];
                if (Walk::Beside(triangle, on) == 0.0f) {
                    to.z = Walk::HeightOn(triangle, on.x, on.y);
                }
            }
            to.z = Ground::Under(to, kGroundOver, kGroundUnder).value_or(to.z);
            a_actor->SetPosition(to, true);
            if (std::hypot(to.x - was.x, to.y - was.y) > 0.1f) {
                a_actor->SetHeading(Pose::HeadingOf(to.x - was.x, to.y - was.y));
            }
            if (auto* controller = a_actor->GetCharController()) {
                controller->SetLinearVelocityImpl(RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f));
                controller->fallStartHeight = to.z;
                controller->fallTime = 0.0f;
            }
        }

        // The ground round a hold's place, read once when it's first needed (turf's is read as its homies come).
        void ReadGround(RE::PlayerCharacter* a_player, Spot& a_spot)
        {
            if (a_spot.ground.mesh.empty() && !a_spot.groundTried && Ground::Loaded(a_player, a_spot.centre) > 0) {
                a_spot.groundTried = true;
                a_spot.ground = Ground::Read(a_player, a_spot.centre);
            }
        }

        // A stroll is over, there or cut short: he stands where he is now, turned to whoever is beside him.
        void EndStroll(Homie& a_homie, RE::Actor* a_actor)
        {
            a_homie.strolling = false;
            a_homie.way.clear();
            a_homie.feet.walking = false;
            a_homie.strollIn = Walk::StrollWait(static_cast<float>(Roll() >> 8) / 16777216.0f);
            state.lastStroll = a_actor->GetPosition().GetDistance(a_homie.post) / Crew::kMeter;  // his post was where he set off
            a_homie.post = a_actor->GetPosition();
            a_homie.postHeading = a_actor->GetAngleZ();
            float nearest = Idles::kCompany * Crew::kMeter;
            for (const auto& o : state.homies) {
                auto* other = &o != &a_homie ? Get(o) : nullptr;
                if (!other || other->IsDead()) {
                    continue;
                }
                const auto to = other->GetPosition() - a_homie.post;
                if (const float d = to.Length(); d < nearest && d > 1.0f) {
                    nearest = d;
                    a_homie.postHeading = Pose::HeadingOf(to.x, to.y);
                }
            }
            a_actor->SetHeading(a_homie.postHeading);
        }

        // One standing about at a_spot is due a stroll: whether he sets off.
        bool Stroll(RE::PlayerCharacter* a_player, Homie& a_homie, RE::Actor* a_actor, Spot& a_spot, float a_delta)
        {
            if (!state.strolls || (a_homie.strollIn -= a_delta) > 0.0f) {
                return false;
            }
            a_homie.strollIn = 5.0f;  // looked at again
            const auto  at = a_actor->GetPosition();
            const auto  cj = a_player->GetPosition();
            const float off = at.GetDistance(cj) / Crew::kMeter;
            if (a_homie.target || off < kStrollStop || off > kStrollNear || a_actor->IsInRagdollState()) {
                return false;
            }
            std::vector<Walk::Vec3> others{ V(cj) };
            int                     about = 1, walking = 0;
            for (const auto& o : state.homies) {
                auto* other = &o != &a_homie ? Get(o) : nullptr;
                if (!other || other->IsDead()) {
                    continue;
                }
                others.push_back(V(o.feet.walking ? o.to : other->GetPosition()));
                about += o.spot == a_homie.spot ? 1 : 0;
                walking += o.spot == a_homie.spot && o.feet.walking ? 1 : 0;
            }
            if (walking >= Walk::Strollers(about)) {
                return false;
            }
            ReadGround(a_player, a_spot);
            const auto to = Walk::PickStroll(a_spot.ground.spots, V(a_homie.home), V(at), others, Roll());
            auto       way = to ? Walk::Route(a_spot.ground.mesh, V(at), *to, Walk::kStrollWay) : std::vector<Walk::Vec3>{};
            if (way.empty()) {
                a_homie.strollIn = 20.0f;
                return false;
            }
            a_homie.way = std::move(way);
            a_homie.to = N(*to);
            a_homie.strolling = true;
            a_homie.feet.Went();
            state.strolled++;
            return true;
        }

        // The homies of the place under attack, a frame (Walk::Footwork): spread out over its ground as the fight starts, they
        // shoot from where they stand and run to another spot between, and go back to their posts once it is over. With nothing on,
        // whoever stands about anywhere strolls a little (Stroll). a_aiming: CJ aims, maybe at one of them for G: they stand.
        void Move(RE::PlayerCharacter* a_player, bool a_aiming, float a_delta)
        {
            const auto battle = Turf::Fighting();
            const auto roll = [] { return static_cast<float>(Roll() >> 8) / 16777216.0f; };
            for (auto& h : state.homies) {
                auto*      actor = h.follower ? nullptr : Get(h);
                const auto spot = std::find_if(state.spots.begin(), state.spots.end(), [&](const Spot& a_s) { return a_s.key == h.spot; });
                if (!actor || spot == state.spots.end()) {
                    continue;
                }
                if (actor->IsDead() || !actor->Is3DLoaded()) {
                    h.feet = {};
                    h.way.clear();
                    h.strolling = false;
                    continue;
                }
                const bool fight = battle && spot->kind == SpotKind::Turf && spot->centre.GetDistance(battle->at) < 1.0f;
                const auto at = actor->GetPosition();
                if (h.strolling && (fight || a_aiming || h.target || at.GetDistance(a_player->GetPosition()) < kStrollStop * Crew::kMeter)) {
                    EndStroll(h, actor);
                }
                if (fight) {
                    h.postTries = 0;
                    if (!h.feet.fighting && Ground::Loaded(a_player, spot->centre) > spot->ground.cells) {
                        spot->ground = Ground::Read(a_player, spot->centre);  // more of it is loaded than when they came
                    }
                } else if (!h.feet.walking && !h.feet.fighting && (h.postTries >= kPostTries || at.GetDistance(h.post) <= kPostWithin * Crew::kMeter)) {
                    if (!a_aiming) {
                        Stroll(a_player, h, actor, *spot, a_delta);
                    }
                    continue;  // the common case: he stands about
                } else if (ReadGround(a_player, *spot); spot->ground.mesh.empty()) {
                    continue;  // pushed off his place with no ground to walk back on
                }
                std::optional<Walk::Vec3> foe;
                float                     off = INFINITY;
                if (fight) {
                    for (auto* attacker : battle->attackers) {
                        const auto where = attacker->GetPosition();
                        if (const float metres = where.GetDistance(at) / Crew::kMeter; metres < off) {
                            off = metres;
                            foe = V(where);
                        }
                    }
                }
                const auto go = [&](const RE::NiPoint3& a_to) {
                    h.way = Walk::Route(spot->ground.mesh, V(at), V(a_to), Walk::kWayMost);
                    if (h.way.empty()) {
                        h.feet.Stayed();
                        return;
                    }
                    h.to = a_to;
                    h.feet.Went();
                    state.walks++;
                };
                switch (h.feet.Update(a_delta, fight, off, static_cast<bool>(h.target), h.way.empty(), roll())) {
                case Walk::Footwork::Do::Stop:
                    if (h.strolling) {
                        EndStroll(h, actor);
                        break;
                    }
                    state.arrived += h.way.empty() ? 1 : 0;
                    h.way.clear();
                    if (!fight) {
                        actor->SetHeading(h.postHeading);
                    }
                    break;
                case Walk::Footwork::Do::Go: {
                    if (!fight) {
                        h.postTries++;
                        go(h.post);
                        break;
                    }
                    std::vector<Walk::Vec3> others;
                    for (const auto& o : state.homies) {
                        if (auto* other = &o != &h ? Get(o) : nullptr; other && !other->IsDead()) {
                            others.push_back(V(o.feet.walking ? o.to : other->GetPosition()));
                        }
                    }
                    const RE::NiPoint3 chest(0.0f, 0.0f, 85.0f);
                    const auto         sees = [&](const Walk::Vec3& a_from) { return Ground::Clear(N(a_from) + chest, N(*foe) + chest); };
                    if (const auto to = Walk::PickStand(spot->ground.spots, V(at), others, foe, Roll(), sees, battle->press)) {
                        go(N(*to));
                    } else {
                        h.feet.Stayed();
                    }
                    break;
                }
                default:
                    if (h.feet.walking && !actor->IsInRagdollState()) {
                        Step(h, actor, spot->ground, a_delta);
                    }
                    break;
                }
            }
        }

        // A homie nobody tracks: an actor made at runtime from the homies' soldier (kBase), in the player's faction or with a
        // homie's name, as Make leaves him, and not one of state.homies. The crew hears that the player moved (OnReanchor)
        // only once he's in the new place, when the old cells are already gone: the homies left behind there (at Whiterun's
        // inside gate, after CJ went out through it) were never disabled, and the next time their cell loaded they stood
        // there as frozen Imperial soldiers (their AI off, their 3D no longer hidden) among the crew made again, kept in
        // every save from then on. The co-save's list of them didn't help either: it's looked up once a loaded game
        // settles, when their cell isn't loaded. So he's looked for wherever he turns up: in the cells loaded when a loaded
        // game settles, and as each runtime-made actor's cell attaches (AttachSink).
        bool Leftover(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor->IsPlayerRef() || a_actor->GetFormID() < 0xFF000000 || a_actor->IsDisabled() || a_actor->IsDeleted()) {
                return false;
            }
            auto*       base = a_actor->GetActorBase();
            const auto* leveled = a_actor->extraList.GetByType<RE::ExtraLeveledCreature>();
            const bool  made = (base && base->GetFormID() == kBase) || (leveled && leveled->originalBase && leveled->originalBase->GetFormID() == kBase);
            if (!made || IsHomie(a_actor)) {
                return false;
            }
            auto*       faction = RE::TESForm::LookupByID<RE::TESFaction>(kPlayerFaction);
            const char* name = a_actor->GetDisplayFullName();
            return (faction && a_actor->IsInFaction(faction)) || (name && Crew::kHomieName == name);
        }

        void TakeLeftover(RE::Actor* a_actor, const char* a_when)
        {
            const auto  at = a_actor->GetPosition();
            const auto* cell = a_actor->GetParentCell();
            const char* cellName = cell ? cell->GetFormEditorID() : nullptr;
            SKSE::log::info("homies: {:08X} '{}' is a homie nobody tracks ({}, AI {}, {}, at ({:.0f},{:.0f},{:.0f}) in {}): taken out", a_actor->GetFormID(),
                a_actor->GetDisplayFullName(), a_when, a_actor->IsAIEnabled() ? "on" : "off", a_actor->IsDead() ? "dead" : "alive", at.x, at.y, at.z,
                cellName && *cellName ? std::string(cellName) : std::format("{:08X}", cell ? cell->GetFormID() : 0));
            a_actor->Disable();  // never deleted: an actor deleted as his cell came in crashed Skyrim's movement update
            state.leftoversTaken++;
        }

        // Every homie nobody tracks in the loaded cells (the cells a load brings in send no attach events here).
        void TakeLeftoversLoaded(RE::PlayerCharacter* a_player)
        {
            auto* tes = RE::TES::GetSingleton();
            if (!a_player || !tes) {
                return;
            }
            std::vector<RE::Actor*> found;
            tes->ForEachReferenceInRange(a_player, 30000.0f, [&](RE::TESObjectREFR* a_ref) {
                if (auto* actor = a_ref ? a_ref->As<RE::Actor>() : nullptr; actor && Leftover(actor)) {
                    found.push_back(actor);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            for (auto* actor : found) {
                TakeLeftover(actor, "in a loaded game");
            }
        }

        // Runtime-made references whose cell attached, looked at on the main thread (Sweep): the event may come off it.
        std::mutex              g_attachedLock;
        std::vector<RE::FormID> g_attached;

        struct AttachSink : RE::BSTEventSink<RE::TESCellAttachDetachEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_event, RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
            {
                if (a_event && a_event->attached && a_event->reference && a_event->reference->GetFormID() >= 0xFF000000 && a_event->reference->As<RE::Actor>()) {
                    std::scoped_lock guard(g_attachedLock);
                    if (g_attached.size() < 4096) {
                        g_attached.push_back(a_event->reference->GetFormID());
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // His Skyrim 3D hidden, shape by shape (the skeleton stays for his AI), again every kCullEvery: a drawn weapon, a
        // quiver or an outfit put back adds shapes to it after the first pass.
        void Cull(Homie& a_homie, RE::Actor* a_actor, float a_delta)
        {
            auto* root = a_actor->Get3D();
            if (!root || (a_homie.cullIn -= a_delta) > 0.0f) {
                return;
            }
            a_homie.cullIn = kCullEvery;
            RE::BSVisit::TraverseScenegraphGeometries(root, [](RE::BSGeometry* a_shape) {
                if (!a_shape->GetAppCulled()) {
                    a_shape->SetAppCulled(true);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }

        std::uint32_t CopyId(std::uint32_t a_slot, std::uint32_t a_of, bool a_gun)
        {
            return kCopyBase | (a_slot << 16) | ((a_of & 0x3FFF) << 2) | (a_gun ? 2u : 0u);
        }

        void Draw(Homie& a_homie, int a_slot, RE::Actor* a_actor, std::uint32_t a_handover)
        {
            const double       now = NowMs();
            Protocol::CrewBody body{};
            if (LinkService::Get().ReadCrew(static_cast<std::uint32_t>(a_slot), body) && body.id == a_homie.id) {
                if ((body.body.flags & Protocol::kBodyValid) && body.body.handover == a_handover && Body::Finite(body.body)) {
                    a_homie.body.Push(body.body, now);
                }
                if ((body.weapon.flags & Protocol::kBodyValid) && body.weapon.handover == a_handover && Body::Finite(body.weapon)) {
                    a_homie.gun.Push(body.weapon, now);
                } else {
                    a_homie.gun.Reset();
                }
            }
            const auto         feet = a_actor->GetPosition();
            Protocol::BodyState pose{};
            if (a_homie.body.Sample(now, pose) && ModelView::Has(pose.model)) {
                a_homie.drawn = pose;
                a_homie.drawnAt = feet;
                const auto copy = CopyId(static_cast<std::uint32_t>(a_slot), pose.model, false);
                if (ModelView::AddCopy(pose.model, copy)) {
                    pose.model = copy;
                    if (ModelView::Show(pose, feet)) {
                        state.drawn++;
                    }
                }
            }
            Protocol::BodyState gun{};
            if (a_homie.gun.Sample(now, gun) && ModelView::Has(gun.model)) {
                const auto copy = CopyId(static_cast<std::uint32_t>(a_slot), gun.model, true);
                if (ModelView::AddCopy(gun.model, copy)) {
                    gun.model = copy;
                    ModelView::Show(gun, feet);
                }
            }
        }

        // GROVE4LIFE: Skyrim's damage to a homie is undone every frame, as BAGUVIX does for the player (he can still be hit and
        // stagger), and his health pool is a big one while it's on so that no single hit takes him from full to dead
        // between two frames. Off again, he's back to [Crew] Health, at his full health.
        void Guard(Homie& a_homie, RE::Actor* a_actor)
        {
            if (a_actor->IsDead()) {
                return;
            }
            auto* av = a_actor->AsActorValueOwner();
            if (state.immortal) {
                if (!a_homie.pooled) {
                    av->SetBaseActorValue(RE::ActorValue::kHealth, Crew::kImmortalHealth);
                    a_homie.pooled = true;
                }
                const float max = a_actor->GetActorValueMax(RE::ActorValue::kHealth);
                if (const float now = av->GetActorValue(RE::ActorValue::kHealth); now < max) {
                    av->RestoreActorValue(RE::ActorValue::kHealth, max - now);
                }
            } else if (a_homie.pooled) {
                av->SetBaseActorValue(RE::ActorValue::kHealth, state.health);
                a_homie.pooled = false;
                const float max = a_actor->GetActorValueMax(RE::ActorValue::kHealth);
                if (const float now = av->GetActorValue(RE::ActorValue::kHealth); now < max) {
                    av->RestoreActorValue(RE::ActorValue::kHealth, max - now);
                }
            }
        }

        // Nobody comes any more: CJ is elsewhere, or Skyrim has the player. The next call has its rest still to wait out.
        void StopHelp()
        {
            state.coming = 0;
            state.foes = {};
            state.call.Off();
        }

        void Remake(RE::PlayerCharacter* a_player)
        {
            const auto feet = a_player->GetPosition();
            const float heading = a_player->GetAngleZ();
            int         i = 0;
            for (const auto& r : state.remake) {
                const auto   place = Crew::FormationAt(V(feet), heading, i);
                RE::NiPoint3 at;
                if (!GroundAt(a_player, N(place) + RE::NiPoint3(0.0f, 0.0f, 50.0f), at)) {
                    at = feet;
                }
                if (auto* h = Make(a_player, at, heading, r.model, r.weapon, true, r.health)) {
                    h->formation = i;
                    TellPlace(a_player, *h);
                }
                i++;
            }
            SKSE::log::info("homies: {} follower(s) back behind CJ", state.remake.size());
            state.remake.clear();
            state.remakePending = false;
        }
    }

    void OnDataLoaded()
    {
        static AttachSink attachSink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESCellAttachDetachEvent>(&attachSink);
        }
        const auto number = [](const char* a_section, const char* a_key, float a_default) {
            const auto text = Ini::Value(a_section, a_key);
            if (text.empty()) {
                return a_default;
            }
            try {
                return std::stof(text);
            } catch (...) {
                SKSE::log::warn("homies: [{}] {}={} isn't a number, kept {}", a_section, a_key, text, a_default);
                return a_default;
            }
        };
        state.enabled = number("Crew", "Enabled", 1.0f) != 0.0f;
        state.spotHomies = std::clamp(static_cast<int>(number("Crew", "SpotHomies", static_cast<float>(Crew::kSpotHomies))), 0, 15);
        state.turfHomies = std::clamp(static_cast<int>(number("Crew", "TurfHomies", static_cast<float>(Turf::kTurfHomies))), 0, 15);
        state.backupHomies = std::clamp(static_cast<int>(number("Crew", "BackupHomies", static_cast<float>(Backup::kMost))), 0, 7);
        state.strolls = number("Crew", "Strolls", 1.0f) != 0.0f;
        state.health = (std::max)(10.0f, number("Crew", "Health", 150.0f));
        state.damageFactor = (std::max)(0.0f, number("Crew", "DamageFactor", Crew::kDamageFactor));
        const Crew::FireStyle fire;
        const auto            seconds = [&](const char* a_key, float a_default) { return std::clamp(number("Crew", a_key, a_default), 0.0f, 30.0f); };
        const auto            share = [&](const char* a_key, float a_default) { return std::clamp(number("Crew", a_key, a_default), 0.0f, 1.0f); };
        state.fire.reactMin = seconds("ReactionMin", fire.reactMin);
        state.fire.reactMax = (std::max)(state.fire.reactMin, seconds("ReactionMax", fire.reactMax));
        state.fire.burstMin = (std::max)(0.05f, seconds("BurstMin", fire.burstMin));
        state.fire.burstMax = (std::max)(state.fire.burstMin, seconds("BurstMax", fire.burstMax));
        state.fire.pauseMin = (std::max)(0.05f, seconds("PauseMin", fire.pauseMin));
        state.fire.pauseMax = (std::max)(state.fire.pauseMin, seconds("PauseMax", fire.pauseMax));
        state.fire.hitNear = share("HitChanceNear", fire.hitNear);
        state.fire.hitFar = share("HitChanceFar", fire.hitFar);
        SKSE::log::info("homies: they react in {:.1f} to {:.1f} s, fire {:.1f} to {:.1f} s bursts with {:.1f} to {:.1f} s between, {:.0f}% of aims on the target "
                        "up close and {:.0f}% from {:.0f} m",
            state.fire.reactMin, state.fire.reactMax, state.fire.burstMin, state.fire.burstMax, state.fire.pauseMin, state.fire.pauseMax, state.fire.hitNear * 100.0f,
            state.fire.hitFar * 100.0f, Crew::kHitFarMetres);
        state.forcedThanes = static_cast<int>(number("Debug", "CrewThanes", -1.0f));
        state.follow = nullptr;
        if (number("Crew", "FollowPackage", 1.0f) != 0.0f) {
            state.follow = RE::TESForm::LookupByID<RE::TESPackage>(kFollowPackage);
            if (!state.follow) {
                SKSE::log::warn("homies: no follow package {:08X} (PlayerFollowerPackage): the followers keep to their formation instead", kFollowPackage);
            }
        }
        SKSE::log::info("homies: the followers {}", state.follow ? "follow with Skyrim's follower package" : "keep to San Andreas's formation (KeepOffsetFromActor)");
        SKSE::log::info("homies: the crew {} ({} homies a hold, {} a place on Grove Street's turf, health {:.0f}, their shots {:.2f} of CJ's{})", state.enabled ? "is on" : "is off ([Crew] Enabled=0)",
            state.spotHomies, state.turfHomies, state.health, state.damageFactor, state.forcedThanes >= 0 ? std::format(", [Debug] CrewThanes={}", state.forcedThanes) : "");
    }

    void Update(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_anchor, std::uint32_t a_handover, const Protocol::PlayerState* a_pose, bool a_onFoot,
        RE::FormID a_target, float a_delta)
    {
        if (!state.enabled || !a_player) {
            return;
        }
        state.handover = a_handover;
        state.slots.Tick(a_delta);
        auto* cell = a_player->GetParentCell();
        const bool settled = a_player->Is3DLoaded() && cell && cell->IsAttached() && !state.lookForLeftovers;
        const float viewHeading = a_pose ? a_pose->viewHeading : a_player->GetAngleZ();

        if (state.remakePending && settled) {
            state.reanchorWait -= a_delta;
            if (state.reanchorWait <= 0.0f) {
                Remake(a_player);
            }
        }
        if (a_handover != state.freshFor) {
            state.freshFor = a_handover;  // a handover or a re-anchor: its first moments come out of a load or F10
            state.fresh = 3.0f;
            state.scanIn = 0.0f;
        }
        if (settled && (state.scanIn -= a_delta) <= 0.0f) {
            state.scanIn = kScanEvery;
            Scan(a_player);
        }
        if (settled) {
            state.fresh -= a_delta;
        }
        if (settled) {
            Tend(a_player, viewHeading);
            Help(a_player, viewHeading, a_onFoot, a_delta);
            if (!state.remakePending) {
                Bring(a_player);
            }
        }
        Hush();
        for (const bool aimHeld : std::exchange(state.keys, {})) {
            if (a_onFoot) {
                const bool aiming = aimHeld || (a_pose && (a_pose->weaponFlags & Protocol::kWeaponAiming));
                HandleKey(a_player, aiming, a_pose ? a_pose->heading : a_player->GetAngleZ(), a_target);
            }
        }
        if ((state.lookIn -= a_delta) <= 0.0f) {
            state.lookIn = kLookEvery;
            Look(a_player);
        }

        if (settled) {
            Move(a_player, a_pose && (a_pose->weaponFlags & Protocol::kWeaponAiming), a_delta);
        }

        // Each homie: dead, lost, his fight, his place, his 3D hidden, then San Andreas's input and his drawing.
        const auto  cj = a_player->GetPosition();
        const float cjHeading = a_pose ? a_pose->heading : a_player->GetAngleZ();
        Protocol::CrewInput input{};
        input.frame = static_cast<std::uint32_t>(RE::GetDurationOfApplicationRunTime());
        input.handover = a_handover;
        for (auto it = state.homies.begin(); it != state.homies.end();) {
            auto& h = *it;
            auto* actor = Get(h);
            if (!actor || actor->IsDisabled()) {
                Leave(h, "gone");
                it = state.homies.erase(it);
                continue;
            }
            const float distance = actor->GetPosition().GetDistance(cj) / Crew::kMeter;
            Guard(h, actor);
            if (actor->IsDead()) {
                if (h.deadFor < 0.0f) {
                    h.deadFor = 0.0f;
                    if (h.follower) {
                        h.follower = false;
                        SKSE::log::info("homies: {:08X} of the crew is dead", h.id);
                    }
                }
                h.deadFor += a_delta;
                if (h.deadFor > kDeadFor || distance > kDrawWithin) {
                    Leave(h, "dead");
                    it = state.homies.erase(it);
                    continue;
                }
            } else if (h.follower) {
                h.health = ShareOf(h, actor);
                if (distance > Crew::kLostAfter) {
                    Leave(h, "lost");
                    it = state.homies.erase(it);
                    continue;
                }
                // Put back only on foot (a car's passengers are Riders'), in the player's worldspace (a load door or fast
                // travel is Remake's), and not while a remake or a load's first moments are under way.
                auto*      at = actor->GetParentCell();
                const bool here = at && at->IsAttached() && actor->GetWorldspace() == a_player->GetWorldspace() &&
                                  (!at->IsInteriorCell() || at == cell);
                if (!a_onFoot || !settled || !here || state.remakePending || state.fresh > 0.0f || Riders::Rides(h.id)) {
                    h.straggler.Hold();
                } else if (h.straggler.Update(distance, a_delta)) {
                    Regroup(a_player, h, actor, viewHeading);
                }
                const bool rides = Riders::Rides(h.id);
                if (h.rode && !rides) {
                    // Out of CJ's vehicle: Riders held him in his seat and then beside his door, so his package starts over
                    // from there (left running from before, it kept one standing while CJ walked 16 m off; the kit saw it),
                    // and his graph is told to stand once more, should Riders' stand event have come while it couldn't take it.
                    actor->NotifyAnimationGraph("IdleForceDefaultState");
                    TellPlace(a_player, h, true);
                } else if ((h.offsetIn -= a_delta) <= 0.0f && !rides) {
                    TellPlace(a_player, h);  // not while he rides with CJ: Riders seats him
                }
                h.rode = rides;
            }
            if (h.backup && !h.follower && !actor->IsDead()) {
                h.after += a_delta;
                const bool seen = Wanted::InView(Wanted::CameraOf(Flat(cj), viewHeading), viewHeading, Flat(actor->GetPosition()));
                if (distance > Backup::kGoneFrom || (h.after > Backup::kStayFor && !seen)) {
                    Leave(h, "he came to help and goes home");
                    it = state.homies.erase(it);
                    continue;
                }
            }
            if (actor->Is3DLoaded()) {
                Cull(h, actor, a_delta);
            }
            if (actor->GetEquippedObject(false) || actor->GetEquippedObject(true)) {
                state.drawnFrames++;
            } else if (actor->AsActorState()->IsWeaponDrawn()) {
                state.fistsFrames++;
            }
            if ((h.gearIn -= a_delta) <= 0.0f) {
                h.gearIn = kGearEvery;
                Strip(actor);
                Mute(actor);
                if (h.follower) {
                    Unwait(h, actor);
                }
            }
            // His fight: aim at his target and fire in bursts.
            auto* target = h.target.get().get();
            auto* targetActor = target ? target->As<RE::Actor>() : nullptr;
            const bool may = targetActor && !targetActor->IsDead() && !actor->IsDead() && !h.feet.walking;  // he runs, then shoots
            h.firing = h.burst.Update(a_delta, may);
            h.aiming = may;
            if (may) {
                // His aim, taken afresh every Crew::kAimEvery: on the target's chest (Crew::HitChance, less with range) or
                // past him to some side, so a share of his bullets miss.
                const auto chest = ChestOf(targetActor);
                if ((h.aimIn -= a_delta) <= 0.0f || h.aimedAt != targetActor->GetFormID()) {
                    h.aimIn = Crew::kAimEvery;
                    h.aimedAt = targetActor->GetFormID();
                    const float metres = chest.GetDistance(actor->GetPosition()) / Crew::kMeter;
                    h.aimOff = Crew::AimOffset(state.fire, metres, h.burst.Roll(), h.burst.Roll(), h.burst.Roll());
                }
                RE::NiPoint3 to = chest - actor->GetPosition();
                to.z = 0.0f;
                const float  flat = to.Length();
                const auto   across = flat > 1.0f ? RE::NiPoint3(to.y / flat, -to.x / flat, 0.0f) : RE::NiPoint3(1.0f, 0.0f, 0.0f);
                h.aim = chest + across * (h.aimOff.side * Crew::kMeter) + RE::NiPoint3(0.0f, 0.0f, h.aimOff.up * Crew::kMeter);
            } else {
                h.aimedAt = 0;
            }
            const int slot = distance <= kDrawWithin && actor->Is3DLoaded() ? state.slots.Take(h.id) : -1;
            if (slot >= 0) {
                auto& m = input.members[slot];
                m.id = h.id;
                m.model = h.model;
                m.weapon = h.weapon;
                m.flags = Protocol::kCrewPresent;
                if (h.follower) {
                    m.flags |= Protocol::kCrewFollower;
                }
                if (actor->IsDead()) {
                    m.flags |= Protocol::kCrewDead;
                }
                if (Riders::Sits(h.id)) {  // not once he steps out with CJ (Riders): he stands up as he walks out
                    m.flags |= Protocol::kCrewSeated;
                }
                if (h.aiming) {
                    m.flags |= Protocol::kCrewAiming;
                }
                if (h.firing) {
                    m.flags |= Protocol::kCrewFiring;
                }
                const auto feet = actor->GetPosition() - a_anchor;
                m.feet[0] = feet.x;
                m.feet[1] = feet.y;
                m.feet[2] = feet.z;
                // Which way he faces standing: his aim, CJ's way for a follower on foot, else his own. San Andreas
                // turns him the way he goes while he walks or runs (Crew::Facing).
                if (h.aiming) {
                    m.heading = Pose::HeadingOf(h.aim.x - actor->GetPosition().x, h.aim.y - actor->GetPosition().y);
                } else if (h.follower && !Riders::Rides(h.id)) {
                    m.heading = cjHeading;
                } else {
                    m.heading = actor->GetAngleZ();
                }
                const auto aim = (h.aiming ? h.aim : actor->GetPosition() + RE::NiPoint3(std::sin(m.heading), std::cos(m.heading), 0.0f) * 500.0f) - a_anchor;
                m.aim[0] = aim.x;
                m.aim[1] = aim.y;
                m.aim[2] = aim.z;
                Draw(h, slot, actor, a_handover);
            } else {
                state.slots.Free(h.id);
            }
            ++it;
        }
        LinkService::Get().WriteCrewInput(input);

        if ((state.statIn -= a_delta) <= 0.0f) {
            state.statIn = 5.0f;
            if (!state.homies.empty() || state.made) {
                SKSE::log::info("homies: {} about ({} following, crew of {}), {} spots, {} made and {} drawn in the last 5 s", state.homies.size(), Followers(),
                    Crew::SizeFor(Titles()), state.spots.size(), state.made, state.drawn);
            }
            state.made = state.drawn = 0;
        }
    }

    void Sweep(float a_delta)
    {
        // The titles, whoever has the player and with the crew off too: the turf's cities go by them.
        if ((state.thanesIn -= a_delta) <= 0.0f) {
            state.thanesIn = kThanesEvery;
            ReadThanes();
        }
        for (auto& marker : state.markers) {
            if (auto ref = marker.get()) {
                ref->SetDelete(true);
            }
        }
        state.markers.clear();
        int steps = 0;
        while (!state.leaving.empty() && steps++ < 4) {
            if (auto ref = state.leaving.back().get()) {
                Spawner::Unlink(ref->As<RE::Actor>());  // the attackers go for the homies: nobody is left fighting one who goes
                ref->Disable();
            }
            state.leaving.pop_back();
        }
        if (state.lookForLeftovers) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            const bool settled = player && player->Is3DLoaded() && cell && cell->IsAttached() && !(ui && (ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->GameIsPaused()));
            state.settle = settled ? state.settle + a_delta : 0.0f;
            if (state.settle >= Wanted::kLeftoverSettle) {
                state.lookForLeftovers = false;
                int taken = 0;
                for (const auto id : state.purge) {
                    if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && !actor->IsDisabled()) {
                        Spawner::Unlink(actor);
                        actor->Disable();
                        taken++;
                    }
                }
                SKSE::log::info("homies: the loaded game has settled: {} homie(s) the save kept taken out, {} follower(s) to come back", taken, state.remake.size());
                state.purge.clear();
                TakeLeftoversLoaded(player);
            }
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* ui = RE::UI::GetSingleton();
        auto* here = player ? player->GetParentCell() : nullptr;
        if (!state.lookForLeftovers && player && player->Is3DLoaded() && here && here->IsAttached() && !(ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME))) {
            // Once a loaded game has settled (the crew made since then is tracked): any untracked homie whose cell attached
            // (the homies left behind when the player went: Leave can't disable them once their cell is gone).
            std::vector<RE::FormID> attached;
            {
                std::scoped_lock guard(g_attachedLock);
                attached.swap(g_attached);
            }
            for (const auto id : attached) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && Leftover(actor)) {
                    TakeLeftover(actor, "his cell loaded");
                }
            }
        }
    }

    void OnKey(bool a_aiming)
    {
        state.keys.push_back(a_aiming);
    }

    void OnRelease(bool a_loading)
    {
        state.keys.clear();
        if (a_loading) {
            // The world goes with the load: nothing of it is touched. The save being loaded says who comes back.
            state.homies.clear();
            state.spots.clear();
            state.slots.Clear();
            state.leaving.clear();
            state.markers.clear();
            state.called.clear();
            StopHelp();
            Unbind(0);
            return;
        }
        LeaveAll(true, "Skyrim has the player back");
        // The menu's that CJ hadn't got yet come with the rest at the next handover.
        state.remake.insert(state.remake.end(), state.called.begin(), state.called.end());
        state.remakePending = !state.remake.empty();
        state.called.clear();
        StopHelp();
        LinkService::Get().WriteCrewInput(Protocol::CrewInput{});
    }

    void OnReanchor()
    {
        LeaveAll(true, "the player moved");
        StopHelp();
        state.reanchorWait = 1.0f;  // once the new cell is in
    }

    bool IsBackup(const RE::TESObjectREFR* a_ref)
    {
        return a_ref && std::any_of(state.homies.begin(), state.homies.end(), [&](const Homie& a_h) { return a_h.backup && a_h.id == a_ref->GetFormID(); });
    }

    bool On() { return state.enabled; }

    int CrewCount() { return Followers() + static_cast<int>(state.called.size() + (state.remakePending ? state.remake.size() : 0)); }

    void CallHere(RE::PlayerCharacter* a_player, int a_count)
    {
        if (!state.enabled || !a_player) {
            return;
        }
        if (a_count <= 0) {
            // The whole crew: whoever of it isn't here (left in another cell, too far off) comes again at CJ.
            const auto* cell = a_player->GetParentCell();
            for (auto it = state.homies.begin(); it != state.homies.end();) {
                if (!it->follower || it->backup) {
                    ++it;
                    continue;
                }
                auto*      actor = Get(*it);
                const auto* at = actor ? actor->GetParentCell() : nullptr;
                const bool here = at && at->IsAttached() && actor->GetWorldspace() == a_player->GetWorldspace() && (!at->IsInteriorCell() || at == cell) &&
                                  actor->GetPosition().GetDistance(a_player->GetPosition()) <= kCallNear * Crew::kMeter;
                if (here || (actor && actor->IsDead())) {
                    ++it;
                    continue;
                }
                state.called.push_back({ it->model, it->weapon, ShareOf(*it, actor) });
                Leave(*it, "called to CJ");
                it = state.homies.erase(it);
            }
        }
        const int coming = static_cast<int>(state.called.size() + (state.remakePending ? state.remake.size() : 0));
        const int room = Crew::CallRoom(CrewCount(), static_cast<int>(state.homies.size()), coming);
        for (int i = 0; i < (a_count <= 0 ? room : (std::min)(room, a_count)); i++) {
            state.called.push_back({ Crew::ModelFor(Roll()), Crew::WeaponFor(Titles(), Roll()), 1.0f });
        }
        if (room == 0 && CrewCount() < Crew::kFollowerMax) {
            SaHud::ShowHelp("Too many homies are about already. Call again a little further off.", 4.0f);
        }
        SKSE::log::info("homies: the menu calls {} homie(s) to CJ", state.called.size());
    }

    void SendHome()
    {
        for (auto it = state.homies.begin(); it != state.homies.end();) {
            if (it->follower && !it->backup) {
                Dismiss(*it);
                it = state.homies.erase(it);
            } else {
                ++it;
            }
        }
        state.called.clear();
        state.remake.clear();
        state.remakePending = false;
    }

    void SetImmortal(bool a_on)
    {
        state.immortal = a_on;
        SKSE::log::info("homies: the homies {} (GROVE4LIFE), {} about", a_on ? "can't die" : "can die again", state.homies.size());
    }

    bool Immortal() { return state.immortal; }

    bool IsHomie(const RE::TESObjectREFR* a_ref)
    {
        if (!a_ref) {
            return false;
        }
        const auto id = a_ref->GetFormID();
        return std::any_of(state.homies.begin(), state.homies.end(), [&](const Homie& a_h) { return a_h.id == id; });
    }

    RE::Actor* ActorOf(std::uint32_t a_slot)
    {
        const auto id = state.slots.IdAt(a_slot);
        if (!id) {
            return nullptr;
        }
        for (const auto& h : state.homies) {
            if (h.id == id) {
                return Get(h);
            }
        }
        return nullptr;
    }

    std::optional<std::uint16_t> Thanes() { return state.thanesKnown ? std::optional(state.thanes) : std::nullopt; }

    void ForgetThanes()
    {
        state.thanesKnown = false;
        state.thanesIn = kThanesSettle;
    }

    float DamageFactor() { return state.damageFactor; }

    int DebugSlotOf(RE::FormID a_id) { return state.slots.Find(a_id); }

    bool DebugDrawnOf(RE::FormID a_id, Protocol::BodyState& a_pose, RE::NiPoint3& a_feet)
    {
        for (const auto& h : state.homies) {
            if (h.id == a_id && (h.drawn.flags & Protocol::kBodyValid)) {
                a_pose = h.drawn;
                a_feet = h.drawnAt;
                return true;
            }
        }
        return false;
    }

    void CountShot(bool a_hit)
    {
        state.crewShots++;
        state.crewHits += a_hit ? 1u : 0u;
    }

    void DebugThanes(int a_count)
    {
        state.forcedThanes = a_count;
        ReadThanes();
    }

    int DebugRecruit(RE::PlayerCharacter* a_player, int a_count)
    {
        int joined = 0;
        const auto feet = a_player->GetPosition();
        std::sort(state.homies.begin(), state.homies.end(), [&](const Homie& a, const Homie& b) {
            auto* x = Get(a);
            auto* y = Get(b);
            return (x ? x->GetPosition().GetDistance(feet) : 1e9f) < (y ? y->GetPosition().GetDistance(feet) : 1e9f);
        });
        for (auto& h : state.homies) {
            auto* actor = Get(h);
            if (joined >= a_count || (h.follower && !h.backup) || !actor || actor->IsDead()) {
                continue;
            }
            if (Followers() >= Crew::SizeFor(Titles())) {
                SKSE::log::info("homies: the crew is full at {}", Crew::SizeFor(Titles()));
                break;
            }
            Join(a_player, h);
            joined++;
        }
        return joined;
    }

    bool DebugTargets(const RE::Actor* a_actor)
    {
        for (const auto& h : state.homies) {
            if (h.follower && a_actor && h.target.get().get() == a_actor) {
                return true;
            }
        }
        return false;
    }

    unsigned DebugHushed() { return state.hushedLines; }
    unsigned DebugHushedSounds() { return state.hushedSounds; }

    RE::Actor* Nearest(const RE::NiPoint3& a_at)
    {
        RE::Actor* nearest = nullptr;
        for (const auto& h : state.homies) {
            auto* actor = Get(h);
            if (!h.follower && actor && !actor->IsDead() && actor->Is3DLoaded() &&
                (!nearest || actor->GetPosition().GetDistance(a_at) < nearest->GetPosition().GetDistance(a_at))) {
                nearest = actor;
            }
        }
        return nearest;
    }

    DebugFeet DebugFeetNow()
    {
        DebugFeet               out;
        std::vector<RE::Actor*> stand;
        for (const auto& h : state.homies) {
            auto* actor = Get(h);
            if (!actor || actor->IsDead() || !OnTurf(h)) {
                continue;
            }
            for (auto* other : stand) {
                const float apart = other->GetPosition().GetDistance(actor->GetPosition()) / Crew::kMeter;
                out.apart = out.apart < 0.0f ? apart : (std::min)(out.apart, apart);
            }
            stand.push_back(actor);
            const auto  at = actor->GetPosition();
            out.each.push_back(std::format("({:.0f},{:.0f},{:.0f}) {} {:.1f} m left, AI {}, {}{:.1f} m from his post{}", at.x, at.y, at.z, h.feet.walking ? "walks" : "stands",
                h.feet.walking ? at.GetDistance(h.to) / Crew::kMeter : 0.0f, actor->IsAIEnabled() ? "on" : "off", actor->IsInCombat() ? "in combat, " : "",
                at.GetDistance(h.post) / Crew::kMeter, actor->GetParentCell() == (RE::TES::GetSingleton() ? RE::TES::GetSingleton()->GetCell(at) : nullptr) ? "" : ", ANOTHER CELL'S"));
            out.walking += h.feet.walking ? 1 : 0;
            out.atPost += actor->GetPosition().GetDistance(h.post) <= kPostWithin * Crew::kMeter ? 1 : 0;
        }
        out.strolling = static_cast<int>(std::count_if(state.homies.begin(), state.homies.end(), [](const Homie& a_h) { return a_h.strolling; }));
        out.strolls = state.strolled;
        out.lastStroll = state.lastStroll;
        out.walks = static_cast<int>(state.walks);
        out.arrived = static_cast<int>(state.arrived);
        return out;
    }

    std::vector<DebugSight> DebugSightsOf(RE::Actor* a_actor)
    {
        std::vector<DebugSight> out;
        for (const auto& h : state.homies) {
            if (auto* actor = Get(h); actor && a_actor && !actor->IsDead()) {
                out.push_back({ h.id, a_actor->GetPosition().GetDistance(actor->GetPosition()) / Crew::kMeter, Sees(actor, a_actor), h.target.get().get() == a_actor });
            }
        }
        return out;
    }

    int DebugCount(bool a_followers)
    {
        return a_followers ? Followers() : static_cast<int>(state.homies.size());
    }

    std::vector<RE::Actor*> DebugFollowers()
    {
        std::vector<RE::Actor*> out;
        for (const auto& h : state.homies) {
            if (auto* actor = h.follower && !h.backup ? Get(h) : nullptr) {
                out.push_back(actor);
            }
        }
        return out;
    }

    void DebugStrollNow()
    {
        for (auto& h : state.homies) {
            h.strollIn = 0.0f;
        }
    }

    void DebugBackupMost(int a_most)
    {
        state.backupHomies = std::clamp(a_most, 0, 7);
        state.call = {};  // no rest left over from an earlier test's call
        state.calls = 0;
        StopHelp();
    }

    DebugBackup DebugBackupNow()
    {
        DebugBackup out;
        for (const auto& h : state.homies) {
            auto* actor = h.backup ? Get(h) : nullptr;
            if (actor && !actor->IsDead()) {
                (h.follower ? out.helping : out.after)++;
            }
        }
        out.calls = state.calls;
        out.out = state.call.Out();
        out.people = state.foes.people;
        out.animals = state.foes.animals;
        out.ours = Turf::Ours(RE::PlayerCharacter::GetSingleton());
        return out;
    }

    int DebugRegrouped() { return static_cast<int>(state.regrouped); }

    float DebugStray(RE::PlayerCharacter* a_player, float a_metres)
    {
        auto* follower = DebugFollower();
        if (!follower) {
            return -1.0f;
        }
        const auto feet = a_player->GetPosition();
        for (int i = 0; i < 8; i++) {
            const auto                       spot = Wanted::SpawnSpot(Flat(feet), a_player->GetAngleZ(), i, a_metres * Crew::kMeter);
            RE::NiPoint3                     at;
            RE::NiPointer<RE::TESObjectREFR> marker;
            if (GroundAt(a_player, RE::NiPoint3(spot.x, spot.y, feet.z + 50.0f), at, &marker) && std::abs(at.z - feet.z) <= kRegroupRise) {
                follower->MoveTo(marker.get());
                return at.GetDistance(feet) / Crew::kMeter;
            }
        }
        return -1.0f;
    }

    bool DebugNavmesh(RE::PlayerCharacter* a_player, RE::NiPoint3& a_nearest)
    {
        auto marker = Create(a_player, RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker), a_player->GetPosition(), 0.0f);
        if (!marker) {
            return false;
        }
        const bool found = marker->MoveToNearestNavmesh();
        a_nearest = marker->GetPosition();
        state.markers.push_back(marker->CreateRefHandle());
        return found;
    }

    void DebugFresh()
    {
        state.fresh = (std::max)(state.fresh, 3.0f);  // as after a handover: the spots fill in view too
    }

    void DebugDismissAll() { SendHome(); }

    DebugFoeInfo DebugFoe(RE::PlayerCharacter* a_player, RE::Actor* a_actor)
    {
        DebugFoeInfo out;
        if (!a_actor) {
            return out;
        }
        auto* foe = a_actor->GetActorRuntimeData().currentCombatTarget.get().get();
        out.combatTarget = foe ? foe->GetFormID() : 0;
        out.hostile = a_actor->IsHostileToActor(a_player);
        out.fightsUs = foe == a_player || (foe && IsHomie(foe));
        const auto* combat = a_actor->GetActorRuntimeData().combatController;
        out.fleeing = combat && combat->state && combat->IsFleeing();
        out.animal = a_actor->HasKeywordString("ActorTypeAnimal");
        out.aggressive = a_actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) > 0.0f;
        out.foe = IsFoe(a_player, a_actor);
        out.metres = a_actor->GetPosition().GetDistance(a_player->GetPosition()) / Crew::kMeter;
        for (const auto& h : state.homies) {
            auto* actor = Get(h);
            if (!actor || !h.follower) {
                continue;
            }
            const bool  sight = Sees(actor, a_actor);
            const float d = a_actor->GetPosition().GetDistance(actor->GetPosition()) / Crew::kMeter;
            out.followers.push_back({ h.id, d, sight, Crew::MayShoot(d, h.weapon, sight), h.weapon });
        }
        return out;
    }

    void DebugKey(RE::PlayerCharacter* a_player, bool a_aiming, float a_heading, RE::FormID a_target)
    {
        HandleKey(a_player, a_aiming, a_heading, a_target, false);
    }

    RE::Actor* DebugFree(RE::PlayerCharacter* a_player, int a_index)
    {
        std::vector<RE::Actor*> free;
        for (const auto& h : state.homies) {
            if (auto* actor = Get(h); actor && !h.follower && !actor->IsDead() && actor->Is3DLoaded()) {
                free.push_back(actor);
            }
        }
        const auto feet = a_player->GetPosition();
        std::sort(free.begin(), free.end(), [&](RE::Actor* a, RE::Actor* b) { return a->GetPosition().GetDistance(feet) < b->GetPosition().GetDistance(feet); });
        return a_index >= 0 && a_index < static_cast<int>(free.size()) ? free[a_index] : nullptr;
    }

    DebugProbe DebugProbeOf(RE::Actor* a_actor)
    {
        DebugProbe out;
        if (!a_actor) {
            return out;
        }
        for (auto& [object, entry] : a_actor->GetInventory([](RE::TESBoundObject& a_object) { return IsGear(a_object); })) {
            if (object && entry.first > 0) {
                out.gear.push_back(object->GetName());
            }
        }
        for (const bool left : { false, true }) {
            if (auto* hand = a_actor->GetEquippedObject(left)) {
                out.hands.push_back(hand->GetName());
            }
        }
        out.weaponDrawn = a_actor->AsActorState()->IsWeaponDrawn();
        out.followPackage = state.follow && a_actor->GetCurrentPackage() == state.follow;
        out.canTalk = a_actor->CanTalkToPlayer();
        out.rides = Riders::Rides(a_actor->GetFormID());
        out.waiting = a_actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kWaitingForPlayer);
        out.sitState = static_cast<int>(a_actor->AsActorState()->GetSitSleepState());
        bool graphSitting = false;
        out.graphSitting = a_actor->GetGraphVariableBool("bIsSitting", graphSitting) && graphSitting;
        if (auto* process = a_actor->GetActorRuntimeData().currentProcess; process && process->high) {
            auto* high = process->high;
            out.greetingTimer = high->greetingTimer;
            out.detectGreetTimer = high->detectGreetTimer;
            out.checkToTalkTimer = high->checkToTalkTimer;
            out.voiceTimer = high->voiceTimer;
            out.greeting = static_cast<bool>(high->greetTopic);
            out.greetingPlayer = high->greetingPlayer;
        }
        for (const auto& h : state.homies) {
            if (h.id == a_actor->GetFormID()) {
                auto* target = h.target.get().get();
                out.target = target ? target->GetFormID() : 0;
                out.follower = h.follower;
            }
        }
        return out;
    }

    DebugLeftovers DebugLeftoversOf(RE::PlayerCharacter* a_player, float a_metres)
    {
        DebugLeftovers out;
        out.taken = state.leftoversTaken;
        auto* tes = RE::TES::GetSingleton();
        if (!a_player || !tes) {
            return out;
        }
        tes->ForEachReferenceInRange(a_player, a_metres * Crew::kMeter, [&](RE::TESObjectREFR* a_ref) {
            auto* actor = a_ref ? a_ref->As<RE::Actor>() : nullptr;
            if (!actor || actor->IsDisabled() || actor->IsDeleted()) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            auto*       base = actor->GetActorBase();
            const auto* leveled = actor->extraList.GetByType<RE::ExtraLeveledCreature>();
            const bool  made = (base && base->GetFormID() == kBase) || (leveled && leveled->originalBase && leveled->originalBase->GetFormID() == kBase);
            if (made && !IsHomie(actor)) {
                out.strays.push_back(actor->GetFormID());
                out.frozen += actor->IsAIEnabled() ? 0 : 1;
                out.leftovers += Leftover(actor) ? 1 : 0;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        return out;
    }

    RE::Actor* DebugMakeLeftover(RE::PlayerCharacter* a_player)
    {
        if (!a_player) {
            return nullptr;
        }
        const float heading = a_player->GetAngleZ();
        const auto  at = a_player->GetPosition() + RE::NiPoint3(std::sin(heading), std::cos(heading), 0.0f) * (3.0f * Crew::kMeter);
        auto*       homie = Make(a_player, at, heading + std::numbers::pi_v<float>, Crew::kModels[0], 0, false);
        if (!homie) {
            return nullptr;
        }
        auto* actor = Get(*homie);
        state.homies.pop_back();  // forgotten, as a save could leave him: made, his AI off, and not tracked
        return actor;
    }

    DebugStats DebugStatsOf(bool a_reset)
    {
        DebugStats out{ state.hushedLines, state.hushedSounds, state.followPuts, state.gearStripped, state.drawnFrames, state.fistsFrames, state.unwaited,
            state.crewShots, state.crewHits, state.targeted };
        if (a_reset) {
            state.hushedLines = state.hushedSounds = state.followPuts = state.gearStripped = state.drawnFrames = state.fistsFrames = state.unwaited = 0;
            state.crewShots = state.crewHits = 0;
            state.targeted.clear();
        }
        return out;
    }

    RE::Actor* DebugFollower()
    {
        for (const auto& h : state.homies) {
            if (h.follower) {
                return Get(h);
            }
        }
        return nullptr;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        Crew::Record record;
        record.followers = state.remake;
        record.followers.insert(record.followers.end(), state.called.begin(), state.called.end());
        for (const auto& h : state.homies) {
            record.ids.push_back(h.id);
            auto* actor = Get(h);
            if (h.follower && !h.backup && (!actor || !actor->IsDead())) {
                record.followers.push_back({ h.model, h.weapon, ShareOf(h, actor) });
            }
        }
        for (const auto& l : state.leaving) {
            if (auto ref = l.get()) {
                record.ids.push_back(ref->GetFormID());
            }
        }
        record.immortal = state.immortal;
        const auto bytes = Crew::WriteRecord(record);
        if (!a_intfc->WriteRecord(kRecordType, kRecordVersion, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
            SKSE::log::error("homies: the crew's co-save record could not be written");
            return;
        }
        SKSE::log::info("homies: saved {} follower(s) and {} homie(s) to take out on load, GROVE4LIFE {}", record.followers.size(), record.ids.size(),
            record.immortal ? "on" : "off");
    }

    void Load(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size)
    {
        state.remake.clear();
        state.purge.clear();
        if (a_version != kRecordVersion) {
            SKSE::log::warn("homies: the crew's co-save record is version {}, not {}: ignored", a_version, kRecordVersion);
            return;
        }
        Crew::Record record;
        if (!Crew::ReadRecord(a_data, a_size, record)) {
            state.remake = record.followers;  // as far as it read
            return;
        }
        state.remake = record.followers;
        state.purge.assign(record.ids.begin(), record.ids.end());
        state.immortal = record.immortal;
        state.lookForLeftovers = true;
        state.settle = 0.0f;
        state.remakePending = !state.remake.empty();
        state.reanchorWait = 1.0f;
        SKSE::log::info("homies: loaded {} follower(s), {} homie(s) of the save to take out once it settles, GROVE4LIFE {}", state.remake.size(),
            state.purge.size(), state.immortal ? "on" : "off");
    }

    void Revert()
    {
        {
            std::scoped_lock guard(g_attachedLock);
            g_attached.clear();  // the old game's: the loaded game's own come after this
        }
        ForgetThanes();
        state.homies.clear();
        state.spots.clear();
        state.slots.Clear();
        state.remake.clear();
        state.remakePending = false;
        state.called.clear();
        state.call = {};
        StopHelp();
        state.immortal = false;  // the loaded game's own says (Load)
        state.purge.clear();
        state.lookForLeftovers = false;
        state.leaving.clear();
        state.markers.clear();
        Unbind(0);
    }
}
