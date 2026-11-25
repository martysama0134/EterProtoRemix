#include "Codepage.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace eterproto::app {
namespace {

std::optional<std::wstring> Widen(std::string_view bytes, unsigned codepage, DWORD flags)
{
    if (bytes.empty())
        return std::wstring();
    const auto size = MultiByteToWideChar(codepage, flags, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (size <= 0)
        return std::nullopt;
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(codepage, flags, bytes.data(), static_cast<int>(bytes.size()), wide.data(), size);
    return wide;
}

std::string Narrow(std::wstring_view wide, unsigned codepage, bool* lossy)
{
    if (wide.empty())
        return {};
    // CP_UTF8 rejects the default-char arguments and the best-fit flag.
    const auto utf8 = codepage == CP_UTF8;
    const DWORD flags = utf8 ? 0 : WC_NO_BEST_FIT_CHARS;
    BOOL usedDefault = FALSE;
    auto* const used = utf8 ? nullptr : &usedDefault;
    const auto size = WideCharToMultiByte(codepage, flags, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, used);
    if (size <= 0)
    {
        if (lossy)
            *lossy = true;
        return {};
    }
    std::string bytes(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(codepage, flags, wide.data(), static_cast<int>(wide.size()), bytes.data(), size, nullptr, used);
    if (lossy && usedDefault)
        *lossy = true;
    return bytes;
}

}

std::string DecodeToUtf8(std::string_view bytes, unsigned codepage)
{
    const auto wide = Widen(bytes, codepage, 0);
    return wide ? Narrow(*wide, CP_UTF8, nullptr) : std::string();
}

std::optional<std::string> EncodeFromUtf8(std::string_view utf8, unsigned codepage, bool foldRomanian)
{
    auto wide = Widen(utf8, CP_UTF8, MB_ERR_INVALID_CHARS);
    if (!wide)
        return std::nullopt;
    // 1250 has only the cedilla forms of the Romanian s and t (ş ţ Ş Ţ), not the comma-below ones.
    if (foldRomanian && codepage == 1250)
        for (auto& c : *wide)
        {
            switch (c)
            {
            case L'Ș': c = L'Ş'; break;
            case L'ș': c = L'ş'; break;
            case L'Ț': c = L'Ţ'; break;
            case L'ț': c = L'ţ'; break;
            default: break;
            }
        }
    if (codepage == CP_UTF8)
        return std::string(utf8);
    auto lossy = false;
    auto bytes = Narrow(*wide, codepage, &lossy);
    if (lossy)
        return std::nullopt;
    return bytes;
}

}
