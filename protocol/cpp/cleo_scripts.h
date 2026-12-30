#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The experimental CLEO switch ([Experimental] CleoScripts in AhShitRim.ini, off by default): San Andreas's script
// engine stays off, and with the switch on only the player's own CLEO scripts run, each frame, while CJ has the
// player. The rules here are game-free; sa/src/cleo_run.cpp walks the game's script list with them.

namespace CleoScripts
{
    // The ini value: on only for an explicit 1, true, on or yes (any case). Anything else, and a missing key, is off.
    inline bool Enabled(std::string_view a_text)
    {
        std::string text;
        for (const char c : a_text) {
            if (c != ' ' && c != '\t' && c != '\r') {
                text += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            }
        }
        return text == "1" || text == "true" || text == "on" || text == "yes";
    }

    // A block of memory the game keeps its own script code in.
    struct Block
    {
        std::uintptr_t begin = 0;
        std::size_t    size = 0;
        bool           Contains(std::uintptr_t a_address) const { return a_address >= begin && a_address - begin < size; }
    };

    // A running script is the player's own (a CLEO script) unless its code is in the game's main script block or its
    // mission block. The main script and the missions would play San Andreas's story, which never runs here (the game's
    // other scripts are only ever started by the main one).
    inline bool IsCustom(std::uintptr_t a_codeStart, const Block& a_main, const Block& a_mission)
    {
        return a_codeStart != 0 && !a_main.Contains(a_codeStart) && !a_mission.Contains(a_codeStart);
    }

    // A script's name: up to 8 characters, not necessarily ended by a NUL, lower-case letters kept as they are.
    inline std::string NameOf(const char (&a_name)[8])
    {
        std::size_t length = 0;
        while (length < sizeof(a_name) && a_name[length]) {
            ++length;
        }
        return std::string(a_name, length);
    }

    // Which scripts ran, and which one failed, across frames. A script is told apart by its address and its code's: a
    // script that ended and one started in its place at the same address (CLEO reloading) is a new one, logged again.
    class Roster
    {
    public:
        void BeginFrame()
        {
            for (auto& entry : _entries) {
                entry.seen = false;
            }
        }

        struct Verdict
        {
            bool first;   // the first frame this script runs: log its name
            bool failed;  // it failed before: leave it alone
        };

        Verdict Seen(std::uintptr_t a_script, std::uintptr_t a_code)
        {
            for (auto& entry : _entries) {
                if (entry.script == a_script && entry.code == a_code) {
                    entry.seen = true;
                    return { false, entry.failed };
                }
            }
            _entries.push_back({ a_script, a_code, true, false });
            return { true, false };
        }

        // A script that raised an exception: never run again (until it ends and one starts in its place).
        void Fail(std::uintptr_t a_script, std::uintptr_t a_code)
        {
            for (auto& entry : _entries) {
                if (entry.script == a_script && entry.code == a_code) {
                    entry.failed = true;
                }
            }
        }

        // Forgets the scripts that weren't in the list this frame.
        void EndFrame()
        {
            std::erase_if(_entries, [](const Entry& a_entry) { return !a_entry.seen; });
        }

        void Clear() { _entries.clear(); }
        std::size_t Count() const { return _entries.size(); }

    private:
        struct Entry
        {
            std::uintptr_t script;
            std::uintptr_t code;
            bool           seen;
            bool           failed;
        };
        std::vector<Entry> _entries;
    };

    // Whether the scripts run this frame: the switch is on in Skyrim's ini (it rides the input), CJ has the player and
    // the game isn't paused, and CJ isn't dying.
    inline bool ShouldRun(bool a_switchOn, bool a_owned, bool a_paused, bool a_wasted)
    {
        return a_switchOn && a_owned && !a_paused && !a_wasted;
    }
}
