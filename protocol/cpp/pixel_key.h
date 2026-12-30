// A picture's key: its size and a hash of its pixels. Skyrim's side keeps every texture it makes for good, and a vehicle's
// model comes again whole after each step of its tuning with nearly all of its textures the same: by this key it uses the
// ones it has (skse/src/body/ModelView.cpp). Header-only and free of game types, so the protocol tests cover it.

#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace AhShitRim::Pixels
{
    struct Key
    {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint64_t first = 0;   // two hashes with different multipliers: 128 bits, so two pictures never share a key by chance
        std::uint64_t second = 0;

        auto operator<=>(const Key&) const = default;
    };

    // a_rgba: a_width * a_height pixels of four bytes.
    inline Key KeyOf(std::uint32_t a_width, std::uint32_t a_height, const std::uint8_t* a_rgba)
    {
        Key               key{ a_width, a_height, 0xCBF29CE484222325ull, 0x9E3779B97F4A7C15ull };
        const std::size_t size = static_cast<std::size_t>(a_width) * a_height * 4;
        for (std::size_t at = 0; at < size; at += 8) {
            std::uint64_t word = 0;
            std::memcpy(&word, a_rgba + at, size - at < 8 ? size - at : 8);
            key.first = (key.first ^ word) * 0x100000001B3ull;
            key.first ^= key.first >> 32;
            key.second = (key.second ^ word) * 0xD6E8FEB86659FD93ull;
            key.second ^= key.second >> 29;
        }
        return key;
    }
}
