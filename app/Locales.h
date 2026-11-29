#pragma once

#include <span>
#include <string_view>
#include <vector>

namespace eterproto::app {

// One Metin2 locale: a country folder is found by its short code (a country code, not ISO 639: cz, dk, gr, ae) or by
// one of the full names the original client / server used for it (hongkong, germany, korea...).
struct LocaleInfo
{
    std::string_view code;       // short code, lower case
    std::string_view fullNames;  // space-separated, lower case; may be empty
    std::string_view language;   // shown in the GUI
    unsigned codepage = 1252;    // of its LOCALE_NAME text
    bool main = false;           // the locales servers actually use: first in every list

    std::vector<std::string_view> Names() const;
};

// Main locales first (alphabetical), then the others (alphabetical).
std::span<const LocaleInfo> Locales();

// Case-insensitive, by short code or full name; nullptr for any other name.
const LocaleInfo* FindLocale(std::string_view folderName);

}
