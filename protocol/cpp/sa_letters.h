#pragma once

// Skyrim's text as San Andreas's fonts can draw it, for [Hud] RestyleSkyrimText=0: text AhShitRim still draws itself
// with Skyrim's words in it (the activation prompt, the quest items taken). Skyrim's text is UTF-8 (a byte that isn't
// read as Windows-1252). San Andreas's Gothic, Subtitles and Menu fonts have ASCII and, in their own codes, the letters
// of its European versions (gta-reversed's CFont::FindSubFontCharacter): those are kept. Any other Latin-1 or Latin
// Extended-A letter becomes the nearest ASCII (Turkish ş, ğ, ı, İ: s, g, i, I), a few marks their ASCII look-alike,
// anything else '?'. The ASCII San Andreas draws otherwise ('^' as ¡, '_' as a space, '~' opening a colour token) gets a
// look-alike too. Skyrim SE's own text is UTF-8 (its HUD draws UTF-8 right); a translation's strings in a legacy code
// page (cp1254) would read as Windows-1252 and fold to other letters.

#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace AhShitRim::SaLetters
{
    // San Andreas's code for a letter its fonts have, 0 for none. Its codes run from 0x80 in this order (the font
    // texture's cells 96 to 143): À Á Â Ä Æ Ç È É Ê Ë Ì Í Î Ï Ò Ó Ô Ö Ù Ú Û Ü ß, à á â ä æ ç è é ê ë ì í î ï ò ó ô ö ù ú
    // û ü, Ñ ñ ¿. ¡ is drawn for '^' (cell 62).
    constexpr char SaCode(char32_t a_letter)
    {
        constexpr char32_t kOrder[] = {  // as listed above
            0xC0, 0xC1, 0xC2, 0xC4, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF, 0xD2, 0xD3,
            0xD4, 0xD6, 0xD9, 0xDA, 0xDB, 0xDC, 0xDF, 0xE0, 0xE1, 0xE2, 0xE4, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA,
            0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF2, 0xF3, 0xF4, 0xF6, 0xF9, 0xFA, 0xFB, 0xFC, 0xD1, 0xF1, 0xBF,
        };
        if (a_letter == 0xA1) {  // ¡
            return '^';
        }
        for (std::size_t i = 0; i < std::size(kOrder); i++) {
            if (kOrder[i] == a_letter) {
                return static_cast<char>(0x80 + i);
            }
        }
        return 0;
    }

    // The nearest ASCII for U+00C0 to U+017F (Latin-1's letters and Latin Extended-A), by their decomposition.
    inline constexpr std::string_view kFolds[] = {
        "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",  // U+00C0
        "D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "Th", "ss",  // U+00D0
        "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",  // U+00E0
        "d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "th", "y",  // U+00F0
        "A", "a", "A", "a", "A", "a", "C", "c", "C", "c", "C", "c", "C", "c", "D", "d",  // U+0100
        "D", "d", "E", "e", "E", "e", "E", "e", "E", "e", "E", "e", "G", "g", "G", "g",  // U+0110
        "G", "g", "G", "g", "H", "h", "H", "h", "I", "i", "I", "i", "I", "i", "I", "i",  // U+0120
        "I", "i", "IJ", "ij", "J", "j", "K", "k", "k", "L", "l", "L", "l", "L", "l", "L",  // U+0130
        "l", "L", "l", "N", "n", "N", "n", "N", "n", "n", "N", "n", "O", "o", "O", "o",  // U+0140
        "O", "o", "OE", "oe", "R", "r", "R", "r", "R", "r", "S", "s", "S", "s", "S", "s",  // U+0150
        "S", "s", "T", "t", "T", "t", "T", "t", "U", "u", "U", "u", "U", "u", "U", "u",  // U+0160
        "U", "u", "U", "u", "W", "w", "Y", "y", "Y", "Z", "z", "Z", "z", "Z", "z", "s",  // U+0170
    };

    // What a code point that isn't a letter San Andreas has becomes.
    constexpr std::string_view Fold(char32_t a_letter)
    {
        if (a_letter >= 0xC0 && a_letter < 0x180) {
            return kFolds[a_letter - 0xC0];
        }
        switch (a_letter) {
        case 0xA0: return " ";                                        // no-break space
        case 0xAB: case 0xBB: case 0x201C: case 0x201D: case 0x201E: return "\"";
        case 0x2018: case 0x2019: case 0x201A: case 0xB4: return "'";
        case 0x2013: case 0x2014: case 0xAD: return "-";
        case 0x2026: return "...";
        case 0x2022: case 0xB7: return ".";
        default: return "?";
        }
    }

    // Windows-1252's 0x80 to 0x9F (the rest of its upper half is Latin-1), 0 where it has none.
    inline constexpr char16_t kCp1252High[32] = { 0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0, 0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153,
        0, 0x017E, 0x0178 };

    // The code point at a_text[a_at] and how many bytes it takes: UTF-8 when the bytes are, else Windows-1252.
    constexpr char32_t Next(std::string_view a_text, std::size_t a_at, std::size_t& a_length)
    {
        const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(a_text[i]); };
        const std::uint8_t first = byte(a_at);
        a_length = 1;
        if (first < 0x80) {
            return first;
        }
        const std::size_t need = (first & 0xE0) == 0xC0 ? 2 : (first & 0xF0) == 0xE0 ? 3 : (first & 0xF8) == 0xF0 ? 4 : 0;
        if (need && a_at + need <= a_text.size()) {
            char32_t code = first & (0x7F >> need);
            bool     ok = true;
            for (std::size_t i = 1; i < need && ok; i++) {
                ok = (byte(a_at + i) & 0xC0) == 0x80;
                code = (code << 6) | (byte(a_at + i) & 0x3F);
            }
            constexpr char32_t kLeast[] = { 0, 0, 0x80, 0x800, 0x10000 };  // no overlong forms
            if (ok && code >= kLeast[need] && code <= 0x10FFFF) {
                a_length = need;
                return code;
            }
        }
        const char32_t code = first >= 0xA0 ? first : kCp1252High[first - 0x80];
        return code ? code : 0xFFFD;  // none: '?'
    }

    // a_text as San Andreas's fonts can draw it.
    inline std::string ForSaFont(std::string_view a_text)
    {
        std::string out;
        out.reserve(a_text.size());
        for (std::size_t at = 0; at < a_text.size();) {
            std::size_t    length = 1;
            const char32_t code = Next(a_text, at, length);
            at += length;
            if (code == '^') {
                out += '\'';  // San Andreas draws ¡ for it
            } else if (code == '_' || code == '~') {
                out += '-';  // drawn as a space, and the start of a colour token
            } else if (code < 0x80) {
                out += static_cast<char>(code);
            } else if (const char sa = SaCode(code)) {
                out += sa;
            } else {
                out += Fold(code);
            }
        }
        return out;
    }
}
