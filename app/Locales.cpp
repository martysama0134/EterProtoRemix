#include "Locales.h"

#include <string>

namespace eterproto::app {

namespace {

// Full names: the locale service names of the original server (locale_service.cpp) and client (Locale.cpp), plus a
// few spellings packs use. Code pages of the European / ae / br rows come from the official v24 client's
// locale_list.txt; the CJK / th / vn ones are the Windows code pages of those languages.
constexpr LocaleInfo kLocales[] = {
    { "ae", "arabia", "Arabic", 1256, true },
    { "br", "brazil", "Portuguese (Brazil)", 1252, true },
    { "cn", "newcibn cibn cibn10 ugo", "Chinese (Simplified)", 936, true },
    { "cz", "czech", "Czech", 1250, true },
    { "de", "germany", "German", 1252, true },
    { "en", "english uk common", "English", 1252, true },
    { "es", "spain", "Spanish", 1252, true },
    { "fr", "france", "French", 1252, true },
    { "gr", "greek greece", "Greek", 1253, true },
    { "hu", "hungary", "Hungarian", 1250, true },
    { "it", "italy", "Italian", 1252, true },
    { "pl", "poland", "Polish", 1250, true },
    { "pt", "portugal", "Portuguese", 1252, true },
    { "ro", "romania", "Romanian", 1250, true },
    { "tr", "turkey", "Turkish", 1254, true },
    { "bg", "bulgaria", "Bulgarian", 1251, false },
    { "ca", "canada", "English / French (Canada)", 1252, false },
    { "dk", "denmark", "Danish", 1252, false },
    { "hk", "hongkong", "Chinese (Hong Kong)", 950, false },
    { "hr", "croatia", "Croatian", 1250, false },
    { "jp", "japan", "Japanese", 932, false },
    { "kr", "korea we_korea", "Korean", 949, false },
    { "mx", "mexico", "Spanish (Mexico)", 1252, false },
    { "nl", "netherlands netherland", "Dutch", 1252, false },
    { "ru", "russia", "Russian", 1251, false },
    { "sg", "singapore", "English (Singapore)", 1252, false },
    { "th", "thailand", "Thai", 874, false },
    { "tw", "taiwan", "Chinese (Taiwan)", 950, false },
    { "us", "usa", "English (US)", 1252, false },
    { "vn", "vietnam", "Vietnamese", 1258, false },
};

}

std::vector<std::string_view> LocaleInfo::Names() const
{
    std::vector<std::string_view> names;
    std::string_view rest = fullNames;
    while (!rest.empty())
    {
        const auto space = rest.find(' ');
        names.push_back(rest.substr(0, space));
        rest = space == std::string_view::npos ? std::string_view{} : rest.substr(space + 1);
    }
    return names;
}

std::span<const LocaleInfo> Locales()
{
    return kLocales;
}

const LocaleInfo* FindLocale(std::string_view folderName)
{
    std::string lower(folderName);
    for (auto& c : lower)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    if (lower.empty())
        return nullptr;
    for (const auto& locale : kLocales)
    {
        if (locale.code == lower)
            return &locale;
        for (const auto& name : locale.Names())
            if (name == lower)
                return &locale;
    }
    return nullptr;
}

}
