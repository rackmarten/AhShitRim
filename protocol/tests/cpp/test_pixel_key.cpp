#include <doctest/doctest.h>

#include <cstdint>
#include <set>
#include <vector>

#include "../../cpp/pixel_key.h"

using namespace AhShitRim;

TEST_CASE("pixel key: the same picture has the same key, and any change another")
{
    std::vector<std::uint8_t> pixels(16 * 8 * 4);
    for (std::size_t i = 0; i < pixels.size(); i++) {
        pixels[i] = static_cast<std::uint8_t>(i * 7);
    }
    const auto key = Pixels::KeyOf(16, 8, pixels.data());
    CHECK(key == Pixels::KeyOf(16, 8, std::vector<std::uint8_t>(pixels).data()));
    CHECK(key != Pixels::KeyOf(8, 16, pixels.data()));  // the same bytes in another shape
    for (std::size_t i = 0; i < pixels.size(); i++) {
        auto changed = pixels;
        changed[i] ^= 1;
        CHECK(key != Pixels::KeyOf(16, 8, changed.data()));
    }
}

TEST_CASE("pixel key: one pixel, an odd count of them, and every plain colour")
{
    std::set<Pixels::Key> keys;
    for (int c = 0; c < 256; c++) {
        const std::uint8_t one[4] = { static_cast<std::uint8_t>(c), 0, 0, 255 };
        const std::uint8_t swapped[4] = { 0, static_cast<std::uint8_t>(c), 0, 255 };
        keys.insert(Pixels::KeyOf(1, 1, one));
        keys.insert(Pixels::KeyOf(1, 1, swapped));
    }
    CHECK(keys.size() == 511);  // black is in both
    std::vector<std::uint8_t> three(3 * 4, 9);
    const auto                key = Pixels::KeyOf(3, 1, three.data());
    three[11] = 10;  // the last byte, past the last whole word
    CHECK(key != Pixels::KeyOf(3, 1, three.data()));
}
