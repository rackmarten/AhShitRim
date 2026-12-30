#pragma once

#include "../ahshitrim_protocol.h"
#include "debug_menu.h"
#include "input.h"

// The \ menu (docs/DESIGN.md, "The \ menu"): San Andreas's standard menu (Ammu-Nation's look, drawn by SaHud) while CJ has
// the player, with a section for each thing San Andreas's shops do: Vehicles (spawn any of its land and air vehicles) and
// Tuning (the colours, paint job and upgrade parts of the car CJ drives), the Garage that keeps such cars, Weapons, the
// Wardrobe, Characters (who CJ looks like) and Homies. The rules are in
// protocol/cpp/debug_menu.h; this is Skyrim's half: it reads San Andreas's files from the player's install, feeds the menu
// CJ's actions and the last pose, and does what a row asks (a vehicle through PlayerSync's spawn, a tuning request over the
// link). CJ stands still while it is open (the game runs on). Main thread only.
namespace AhShitRim::DebugMenu
{
    // Once Skyrim's data is loaded: reads the vehicle names, colours and parts from the San Andreas install and builds the
    // sections. Without the install the menu stays off.
    void OnDataLoaded();

    bool IsOpen();

    // The menu key (or the pad's L3 and R3 together): opens the menu, or closes it. a_layout and a_pad only choose the
    // keys the help box names. Opens only if it can (a section is there); the caller has checked CJ is free to use it.
    void Toggle(Input::KeyLayout a_layout, bool a_pad);
    void Close();

    // Every frame San Andreas has the player: a_controls are CJ's actions this frame (the menu has them while it is open,
    // San Andreas none), a_pose San Andreas's latest pose or nullptr.
    void Update(const Controls& a_controls, float a_delta, const Protocol::PlayerState* a_pose);

    // The test kit's view: what the menu shows now, as text lines (the title, then each row with its value).
    struct DebugView
    {
        bool                     open = false;
        std::string              title;
        std::vector<std::string> rows;      // "name | value", the highlighted one with a leading ">", a greyed one in brackets
        std::string              help;
        std::size_t              selected = 0;
        std::size_t              depth = 0;
    };
    DebugView DebugShow();
    // The test kit: the highlight onto the row of this name (or, a_name empty, row a_index) of the page now. False if it isn't there.
    bool DebugSelect(const std::string& a_name, std::size_t a_index);
}
