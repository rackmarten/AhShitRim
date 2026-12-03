#include <doctest/doctest.h>

#include "../../cpp/sa_letters.h"

#include <ostream>  // doctest prints strings

using namespace AhShitRim::SaLetters;

TEST_CASE("ASCII stays as it is")
{
    CHECK(ForSaFont("E: Open Breezehome") == "E: Open Breezehome");
    CHECK(ForSaFont("") == "");
}

TEST_CASE("Turkish letters San Andreas's fonts lack fold to the nearest ASCII")
{
    CHECK(ForSaFont("Şş Ğğ ıİ") == "Ss Gg iI");
    CHECK(ForSaFont("Aç: Kılıç") == "A\x9C: Kili\x9C");  // ç is San Andreas's own (0x9C)
    CHECK(ForSaFont("Konuş: Hulda") == "Konus: Hulda");
}

TEST_CASE("letters San Andreas's fonts have are kept in its codes")
{
    CHECK(ForSaFont("À") == "\x80");
    CHECK(ForSaFont("ß") == "\x96");
    CHECK(ForSaFont("à") == "\x97");
    CHECK(ForSaFont("é") == "\x9E");
    CHECK(ForSaFont("ü") == "\xAC");
    CHECK(ForSaFont("Ñ") == "\xAD");
    CHECK(ForSaFont("ñ") == "\xAE");
    CHECK(ForSaFont("¿") == "\xAF");
    CHECK(ForSaFont("¡") == "^");
    CHECK(ForSaFont("Öffnen: Drachenfeste") == "\x91" "ffnen: Drachenfeste");
}

TEST_CASE("other Latin letters fold; ligatures and marks too")
{
    CHECK(ForSaFont("Ãã Õõ Åå Øø") == "Aa Oo Aa Oo");
    CHECK(ForSaFont("Łódź") == "L\xA6" "dz");  // ó is San Andreas's own (0xA6)
    CHECK(ForSaFont("Œuvre") == "OEuvre");
    CHECK(ForSaFont("Þór") == "Th\xA6r");
    CHECK(ForSaFont("“Hi” – ‘ok’…") == "\"Hi\" - 'ok'...");
    CHECK(ForSaFont("Ж") == "?");  // nothing near in ASCII
    CHECK(ForSaFont("€") == "?");
}

TEST_CASE("bytes that aren't UTF-8 are read as Windows-1252")
{
    CHECK(ForSaFont("caf\xE9") == "caf\x9E");     // é
    CHECK(ForSaFont("\x8A" "a") == "Sa");          // Š
    CHECK(ForSaFont("\x81") == "?");               // nothing in Windows-1252
    CHECK(ForSaFont("\xC3") == "A");               // a UTF-8 lead byte cut short: Ã
    CHECK(ForSaFont("\xC0\x80") == "\x80?");       // an overlong form isn't UTF-8: À, then nothing
    CHECK(ForSaFont("\xE2\x80" "a") == "\x99" "?a");  // cut short mid-text: â (San Andreas's own), then nothing, then a
    CHECK(ForSaFont("\xED\xA0\x80") == "?");         // an encoded surrogate: one '?'
}

TEST_CASE("ASCII San Andreas draws as something else gets a look-alike")
{
    CHECK(ForSaFont("a^b") == "a'b");  // '^' is San Andreas's ¡
    CHECK(ForSaFont("a_b") == "a-b");  // '_' draws as a space
    CHECK(ForSaFont("~r~") == "-r-");  // '~' opens a colour token
}
