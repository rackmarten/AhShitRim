// CJ's wardrobe (docs/DESIGN.md, "The \ menu"), the game-free half: San Andreas's clothes as its shops sell them, read from
// the player's own install, the outfit CJ wears and the co-save record it is kept in. Nothing here is San Andreas's own
// data: the plugins read shopping.dat and the GXT at runtime, so no asset is ever shipped.
//
// The catalogue is shopping.dat's Clothes and Haircuts sections in file order: a row is "texture  GXTKEY  model  type
// stats  price", the type San Andreas's clothes texture slot (0 torso, 1 hair, 2 legs, 3 shoes, 13 chains, 14 watches, 15
// glasses, 16 hats; 17 are the uniforms, which the menu leaves out). Both plugins parse the same file with this code, so an
// item's index in the list means the same on both sides: a request over the input slot (Protocol::kWearItem) carries it.
//
// The outfit is what CJ wears over the clothes San Andreas gave him: only the slots the player changed. It goes in the
// co-save as its own record ("ASOF"), by texture key (San Andreas's own hash of the texture's name, so it survives another
// install's list). CJ keeps his clothes in San Andreas from one handover to the next, so every handover sends the whole
// state, a request for each of the eight slots (what he wears, the start's default, or bare), and a save with a smaller
// outfit than the one before it undresses him. San Andreas ignores a request for what he already wears. The requests go
// out a few San Andreas frames apart, since it reads the input once a frame and a request in the frame of another replaces it.
//
// Header-only and free of game types, so the protocol tests cover it; skse/src/player/WardrobeSync.cpp feeds it and
// sa/src/wardrobe.cpp puts the clothes on.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "../ahshitrim_protocol.h"
#include "gxt.h"
#include "tuning.h"

namespace AhShitRim::Wardrobe
{
    // San Andreas's eClothesTexturePart, for the slots the menu lists.
    inline constexpr std::uint8_t kTorso = 0;
    inline constexpr std::uint8_t kHair = 1;
    inline constexpr std::uint8_t kLegs = 2;
    inline constexpr std::uint8_t kShoes = 3;
    inline constexpr std::uint8_t kChains = 13;
    inline constexpr std::uint8_t kWatches = 14;
    inline constexpr std::uint8_t kGlasses = 15;
    inline constexpr std::uint8_t kHats = 16;
    inline constexpr std::size_t  kPartCount = 18;  // CPedClothesDesc::m_anTextureKeys

    inline constexpr std::uint32_t kRecordType = 0x464F5341;  // "ASOF"
    inline constexpr std::uint32_t kVersion = 1;
    inline constexpr std::uint32_t kRequestFrames = 3;  // San Andreas frames between two requests of a batch (it runs at 30 a second)

    // The menu's slots, in its order.
    enum class Slot : std::uint8_t
    {
        Hair,
        Torso,
        Legs,
        Shoes,
        Hats,
        Glasses,
        Chains,
        Watches,
        Count,
    };

    constexpr const char* NameOf(Slot a_slot)
    {
        switch (a_slot) {
        case Slot::Hair: return "Hair";
        case Slot::Torso: return "Torso";
        case Slot::Legs: return "Legs";
        case Slot::Shoes: return "Shoes";
        case Slot::Hats: return "Hats";
        case Slot::Glasses: return "Glasses";
        case Slot::Chains: return "Chains";
        default: return "Watches";
        }
    }

    constexpr std::uint8_t PartOf(Slot a_slot)
    {
        switch (a_slot) {
        case Slot::Hair: return kHair;
        case Slot::Torso: return kTorso;
        case Slot::Legs: return kLegs;
        case Slot::Shoes: return kShoes;
        case Slot::Hats: return kHats;
        case Slot::Glasses: return kGlasses;
        case Slot::Chains: return kChains;
        default: return kWatches;
        }
    }

    // The slot of a texture part; Count for one the menu doesn't list (tattoos, the uniforms).
    constexpr Slot SlotOf(int a_part)
    {
        for (int s = 0; s < static_cast<int>(Slot::Count); s++) {
            if (PartOf(static_cast<Slot>(s)) == a_part) {
                return static_cast<Slot>(s);
            }
        }
        return Slot::Count;
    }

    // A slot CJ can go without (hats, glasses, chains, watches); the rest always hold something.
    constexpr bool Optional(Slot a_slot) { return a_slot >= Slot::Hats; }

    // What San Andreas dresses him in when a new game starts (sa/src/runner.cpp's CreateCj): the vest, jeans and sneakers, and
    // his own face and cut (the barber's first, "Cesar") when nothing is set for his hair.
    constexpr std::uint32_t DefaultKey(std::uint8_t a_part)
    {
        switch (a_part) {
        case kTorso: return Gxt::KeyHash("vest");
        case kLegs: return Gxt::KeyHash("jeansdenim");
        case kShoes: return Gxt::KeyHash("sneakerbincblk");
        case kHair: return Gxt::KeyHash("player_face");
        default: return 0;
        }
    }

    // ---- Requests ----

    // One request over the input slot (InputBuilder::RequestTune).
    struct Request
    {
        std::uint8_t kind = 0;
        std::uint8_t arg0 = 0;
        std::uint8_t arg1 = 0;

        bool operator==(const Request&) const = default;
    };

    constexpr Request WearRequest(std::uint16_t a_index)
    {
        return { Protocol::kWearItem, static_cast<std::uint8_t>(a_index & 0xFF), static_cast<std::uint8_t>(a_index >> 8) };
    }
    constexpr Request TakeOffRequest(std::uint8_t a_part) { return { Protocol::kWearOff, a_part, 0 }; }

    // The requests of a batch go out one at a time, kRequestFrames of San Andreas's own frames apart (the pose's counter, so a
    // stall in San Andreas doesn't lose one).
    class Queue
    {
    public:
        void Push(const Request& a_request) { _queue.push_back(a_request); }
        void Clear() { _queue.clear(); }
        bool Empty() const { return _queue.empty(); }
        std::size_t Size() const { return _queue.size(); }

        // a_frame: San Andreas's frame counter now (a pose for this handover has come in). The request to send now, if it is
        // time for one: the first at once, then one when the counter has moved kRequestFrames on.
        bool Step(std::uint32_t a_frame, Request& a_out)
        {
            if (_queue.empty() || (_sent && a_frame - _last < kRequestFrames)) {
                return false;
            }
            a_out = _queue.front();
            _queue.pop_front();
            _sent = true;
            _last = a_frame;
            return true;
        }

    private:
        std::deque<Request> _queue;
        bool                _sent = false;
        std::uint32_t       _last = 0;
    };

    // ---- The catalogue ----

    struct Item
    {
        std::string   texture;  // "sneakerbincblk"
        std::string   model;    // "sneaker"
        std::string   name;     // the shop's name for it ("Black Low-Tops"), else the texture's
        std::uint8_t  part = 0; // eClothesTexturePart
        std::uint32_t key = 0;  // KeyHash(texture): what CPedClothesDesc keeps
    };

    class Catalogue
    {
    public:
        // a_text: a GXT entry by its key, "" for none (Gxt::ReadMain's table, by the caller).
        using TextOf = std::function<std::string(std::string_view)>;

        // shopping.dat's text. Returns whether any item was read.
        bool Load(std::string_view a_shopping, const TextOf& a_text)
        {
            _items.clear();
            bool listed = false;  // inside section Clothes or Haircuts
            for (const auto line : Tuning::Lines(a_shopping)) {
                const auto words = Tuning::Words(line);
                if (words.empty()) {
                    continue;
                }
                if (words[0] == "section" && words.size() >= 2) {
                    listed = words[1] == "Clothes" || words[1] == "Haircuts";
                    continue;
                }
                if (words[0] == "end") {
                    listed = false;
                    continue;
                }
                int type = 0;
                if (!listed || words.size() < 4 || !Tuning::ToInt(words[3], type) || SlotOf(type) == Slot::Count) {
                    continue;
                }
                Item item;
                item.texture = std::string(words[0]);
                item.model = std::string(words[2]);
                item.part = static_cast<std::uint8_t>(type);
                item.key = Gxt::KeyHash(item.texture);
                const bool twice = std::any_of(_items.begin(), _items.end(), [&](const Item& a_other) { return a_other.key == item.key && a_other.part == item.part; });
                if (twice) {
                    continue;
                }
                item.name = a_text ? a_text(words[1]) : std::string();
                if (item.name.empty()) {
                    item.name = item.texture;
                }
                _items.push_back(std::move(item));
            }
            return !_items.empty();
        }

        std::size_t        Size() const { return _items.size(); }
        const Item*        At(std::size_t a_index) const { return a_index < _items.size() ? &_items[a_index] : nullptr; }
        const Item*        Find(std::uint32_t a_key, std::uint8_t a_part) const
        {
            const auto at = IndexOf(a_key, a_part);
            return at < 0 ? nullptr : &_items[static_cast<std::size_t>(at)];
        }
        int IndexOf(std::uint32_t a_key, std::uint8_t a_part) const
        {
            for (std::size_t i = 0; i < _items.size(); i++) {
                if (_items[i].key == a_key && _items[i].part == a_part) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        // The items of a slot, as indexes into the list, in file order.
        std::vector<std::uint16_t> Of(Slot a_slot) const
        {
            std::vector<std::uint16_t> out;
            for (std::size_t i = 0; i < _items.size(); i++) {
                if (_items[i].part == PartOf(a_slot)) {
                    out.push_back(static_cast<std::uint16_t>(i));
                }
            }
            return out;
        }

    private:
        std::vector<Item> _items;
    };

    // ---- The outfit ----

    class Outfit
    {
    public:
        struct Entry
        {
            std::uint8_t  part = 0;
            std::uint32_t key = 0;

            bool operator==(const Entry&) const = default;
        };

        void Clear() { _entries.clear(); }
        bool Empty() const { return _entries.empty(); }
        const std::vector<Entry>& Entries() const { return _entries; }

        void Wear(const Item& a_item)
        {
            TakeOff(a_item.part);
            _entries.push_back({ a_item.part, a_item.key });
        }

        // The slot back to what San Andreas gave CJ (an optional slot: bare).
        void TakeOff(std::uint8_t a_part)
        {
            _entries.erase(std::remove_if(_entries.begin(), _entries.end(), [&](const Entry& a_entry) { return a_entry.part == a_part; }), _entries.end());
        }

        // The texture key worn in a part now, 0 for none.
        std::uint32_t KeyOf(std::uint8_t a_part) const
        {
            for (const auto& entry : _entries) {
                if (entry.part == a_part) {
                    return entry.key;
                }
            }
            return DefaultKey(a_part);
        }

        // Every part's key, for the menu's context.
        std::array<std::uint32_t, kPartCount> Worn() const
        {
            std::array<std::uint32_t, kPartCount> worn{};
            for (std::size_t part = 0; part < kPartCount; part++) {
                worn[part] = KeyOf(static_cast<std::uint8_t>(part));
            }
            return worn;
        }

        // What puts the whole outfit on, for a handover: for each slot, in the menu's order, a request to wear what CJ wears there
        // (an item the catalogue doesn't know, as another install's list may not, is left out) or, for a bare optional
        // slot, to take it off.
        std::vector<Request> Requests(const Catalogue& a_catalogue) const
        {
            std::vector<Request> out;
            for (int s = 0; s < static_cast<int>(Slot::Count); s++) {
                const auto part = PartOf(static_cast<Slot>(s));
                const auto key = KeyOf(part);
                if (key == 0) {
                    out.push_back(TakeOffRequest(part));
                } else if (const auto at = a_catalogue.IndexOf(key, part); at >= 0) {
                    out.push_back(WearRequest(static_cast<std::uint16_t>(at)));
                }
            }
            return out;
        }

        // ---- The co-save record ----
        // Version 1: a u8 count, then each entry as a u8 part and a u32 texture key.

        static constexpr std::size_t kEntryBytes = 5;

        std::vector<std::uint8_t> Write() const
        {
            std::vector<std::uint8_t> out;
            out.push_back(static_cast<std::uint8_t>(_entries.size()));
            for (const auto& entry : _entries) {
                out.push_back(entry.part);
                const auto* key = reinterpret_cast<const std::uint8_t*>(&entry.key);
                out.insert(out.end(), key, key + 4);
            }
            return out;
        }

        // False for a record of a later version, a short or a broken one; the outfit is left empty then.
        bool Read(std::uint32_t a_version, const std::uint8_t* a_data, std::size_t a_size)
        {
            _entries.clear();
            if (a_version == 0 || a_version > kVersion || !a_data || a_size < 1) {
                return false;
            }
            const std::size_t count = a_data[0];
            if (count > kPartCount || a_size < 1 + count * kEntryBytes) {
                return false;
            }
            std::vector<Entry> entries;
            for (std::size_t i = 0; i < count; i++) {
                const auto* at = a_data + 1 + i * kEntryBytes;
                Entry       entry;
                entry.part = at[0];
                std::memcpy(&entry.key, at + 1, 4);
                if (SlotOf(entry.part) == Slot::Count || entry.key == 0) {
                    return false;
                }
                entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const Entry& a_other) { return a_other.part == entry.part; }), entries.end());
                entries.push_back(entry);
            }
            _entries = std::move(entries);
            return true;
        }

    private:
        std::vector<Entry> _entries;
    };
}
