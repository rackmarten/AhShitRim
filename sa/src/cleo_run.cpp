#include "cleo_run.h"

#include "log.h"

#include <plugin.h>

#include <CRunningScript.h>
#include <CTheScripts.h>
#include <CTimer.h>

#include <Windows.h>

#include <format>

#include "cleo_scripts.h"

namespace AhShitRim::CleoRun
{
    namespace
    {
        constexpr std::size_t kMainBlockSize = 200000;    // CTheScripts::ScriptSpace
        constexpr std::size_t kMissionBlockSize = 69000;  // CTheScripts::MissionBlock
        constexpr int         kMaxScripts = 512;          // a walk this long is a broken list

        ::CleoScripts::Roster roster;
        bool                  switchedOn = false;

        thread_local bool inScript = false;

        // The exception filter: says what happened, once for the script, and catches it.
        int OnScriptFault(EXCEPTION_POINTERS* a_info)
        {
            Log(std::format("cleo: exception 0x{:08X} at 0x{:08X} while a script ran", a_info->ExceptionRecord->ExceptionCode,
                reinterpret_cast<std::uintptr_t>(a_info->ExceptionRecord->ExceptionAddress)));
            return EXCEPTION_EXECUTE_HANDLER;
        }

        // No C++ objects here: __try can't share a function with unwinding.
        bool ProcessGuarded(CRunningScript* a_script)
        {
            inScript = true;
            __try {
                a_script->Process();
                inScript = false;
                return true;
            } __except (OnScriptFault(GetExceptionInformation())) {
                inScript = false;
                return false;
            }
        }
    }

    bool InScript() { return inScript; }

    void OnSwitch(bool a_on)
    {
        if (a_on == switchedOn) {
            return;
        }
        switchedOn = a_on;
        // The roster stays: a script that failed stays left alone, and one already named isn't named again, however
        // often a menu pauses the game or the player goes back to Skyrim; it forgets a script only once it has ended.
        Log(a_on ? "cleo: running the player's CLEO scripts ([Experimental] CleoScripts=1, experimental)" : "cleo: the player's CLEO scripts stopped (Skyrim has the player back or the switch is off)");
    }

    void RunFrame()
    {
        const ::CleoScripts::Block mainBlock{ reinterpret_cast<std::uintptr_t>(CTheScripts::ScriptSpace), kMainBlockSize };
        const ::CleoScripts::Block missionBlock{ reinterpret_cast<std::uintptr_t>(CTheScripts::MissionBlock), kMissionBlockSize };
        const int stepMs = static_cast<int>(CTimer::ms_fTimeStep / 50.0f * 1000.0f);  // CTimer::GetTimeStepInMS
        roster.BeginFrame();
        int guard = 0;
        CRunningScript* next = nullptr;
        for (auto* script = CTheScripts::pActiveScripts; script && guard < kMaxScripts; script = next, ++guard) {
            next = script->m_pNext;  // before Process: a script that ends is taken out of the list
            const auto code = reinterpret_cast<std::uintptr_t>(script->m_pBaseIP);
            if (!::CleoScripts::IsCustom(code, mainBlock, missionBlock)) {
                continue;
            }
            const auto self = reinterpret_cast<std::uintptr_t>(script);
            const auto verdict = roster.Seen(self, code);
            if (verdict.first) {
                Log(std::format("cleo: script \"{}\" runs", ::CleoScripts::NameOf(script->m_szName)));
            }
            if (verdict.failed) {
                continue;
            }
            // The script's own timers (TIMERA, TIMERB), which San Andreas's loop moves on before each script runs.
            script->m_anTimers[0] += stepMs;
            script->m_anTimers[1] += stepMs;
            if (!ProcessGuarded(script)) {
                roster.Fail(self, code);
                Log(std::format("cleo: script \"{}\" raised an exception and is left alone from now on", ::CleoScripts::NameOf(script->m_szName)));
            }
            // It ended the next one, which leads into the list of ended scripts now: the rest run next frame, as in
            // San Andreas's loop (0x46A226). They haven't ended, so the roster keeps what it knows of them.
            if (next && !next->m_bIsActive) {
                return;
            }
        }
        roster.EndFrame();
    }
}
