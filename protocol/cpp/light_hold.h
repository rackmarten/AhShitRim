// When the lights the plugin adds to Skyrim's renderer (the muzzle flash's, the vehicles' lamps') may be there. A light
// takes the rooms and portals of the cell it's added in, as raw pointers, and Skyrim's culling jobs use them for as long as
// the light is among the renderer's, burning or dark. Left there across a cell change, it can still have the old cell's
// after they are freed: PerkeleRim's lamps crashed Skyrim that way, on a culling job (BSGeometryListCullingProcess) a frame
// or so into the new cell (its lamp_hold.h). A precaution here: that crash was never pinned on these lights. So they all go
// out as a load screen opens, while the old cell is still there, and none is added until it has closed with the player in
// a cell; and should the rooms change with no load screen, they go out for a frame. Header-only and free of game types, so the protocol tests cover it.

#pragma once

namespace AhShitRim::LightHold
{
    class Hold
    {
    public:
        // A load screen opens: every light goes out now.
        void LoadScreen()
        {
            held_ = true;
            rooms_ = nullptr;
            any_ = false;
        }

        // Once a frame, before any light is asked for. a_rooms: the renderer's rooms now (its portal graph, null in most of
        // the open); a_loading: a load screen is open; a_inCell: the player is in a loaded cell. True when the lights there
        // have to go out this frame: they have other rooms.
        bool Frame(const void* a_rooms, bool a_loading, bool a_inCell)
        {
            skip_ = false;
            if (held_ && !a_loading && a_inCell) {
                held_ = false;
            }
            if (held_ || !any_ || a_rooms == rooms_) {
                return false;
            }
            any_ = false;
            skip_ = true;  // out and in again in one frame would drop a light
            return true;
        }

        // Whether a light may be added this frame.
        bool MayAdd() const { return !held_ && !skip_; }

        // One was, with these rooms.
        void Added(const void* a_rooms)
        {
            rooms_ = a_rooms;
            any_ = true;
        }

        bool Held() const { return held_; }

    private:
        bool        held_ = false;
        bool        skip_ = false;
        bool        any_ = false;  // a light was added since the last time they all went out
        const void* rooms_ = nullptr;
    };
}
