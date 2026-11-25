#pragma once

#include <eterproto/Model.h>

#include <optional>
#include <string>
#include <string_view>

namespace eterproto::app {

// Invalid bytes become U+FFFD; decoding never fails.
std::string DecodeToUtf8(std::string_view bytes, unsigned codepage);
// nullopt when a character has no exact spelling in the code page (no best-fit substitutes).
// foldRomanian (locale "ro"): in 1250, ș ț Ș Ț are written as ş ţ Ş Ţ, the letters 1250 has.
std::optional<std::string> EncodeFromUtf8(std::string_view utf8, unsigned codepage, bool foldRomanian = false);

struct Codepages
{
    unsigned text = 949;
    unsigned locale = 1252;
    bool foldRomanian = false; // applies to LOCALE_NAME only

    unsigned For(Kind kind) const noexcept { return kind == Kind::LocaleName ? locale : text; }

    std::optional<std::string> Encode(std::string_view utf8, Kind kind) const
    {
        return EncodeFromUtf8(utf8, For(kind), kind == Kind::LocaleName && foldRomanian);
    }
};

}
