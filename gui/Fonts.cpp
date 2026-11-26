#include "Fonts.h"

#include <imgui.h>

#include <windows.h>

#include <filesystem>
#include <string>

namespace eterproto::gui {
namespace {

std::string FontPath(const char* file)
{
    const auto path = std::string("C:\\Windows\\Fonts\\") + file;
    std::error_code ignored;
    return std::filesystem::exists(path, ignored) ? path : std::string();
}

ImFont* g_title = nullptr;

}

ImFont* TitleFont()
{
    return g_title;
}

void LoadFonts(ImGuiIO& io, float scale)
{
    const auto size = 16.0f * scale;
    // Latin, Latin Extended (cp1250/1254), Cyrillic, Greek, Arabic letters, punctuation and the Euro sign.
    static ImVector<ImWchar> ranges;
    if (ranges.empty())
    {
        static const ImWchar extra[] = { 0x0100, 0x024F, 0x0600, 0x06FF, 0x2000, 0x206F, 0x20AC, 0x20AC, 0x2122, 0x2122, 0x25A0, 0x25FF, 0 };
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        builder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
        builder.AddRanges(io.Fonts->GetGlyphRangesGreek());
        builder.AddRanges(extra);
        builder.BuildRanges(&ranges);
    }

    ImFont* font = nullptr;
    if (const auto segoe = FontPath("segoeui.ttf"); !segoe.empty())
        font = io.Fonts->AddFontFromFileTTF(segoe.c_str(), size, nullptr, ranges.Data);
    if (!font)
    {
        ImFontConfig config;
        config.SizePixels = 13.0f * scale;
        io.Fonts->AddFontDefault(&config);
    }
    if (const auto malgun = FontPath("malgun.ttf"); !malgun.empty())
    {
        // Hangul plus every Hanja CP949 can encode: old names use them.
        static ImVector<ImWchar> korean;
        if (korean.empty())
        {
            ImFontGlyphRangesBuilder builder;
            builder.AddRanges(io.Fonts->GetGlyphRangesKorean());
            for (int lead = 0xCA; lead <= 0xFD; ++lead)
            {
                for (int trail = 0xA1; trail <= 0xFE; ++trail)
                {
                    const char bytes[2] = { static_cast<char>(lead), static_cast<char>(trail) };
                    wchar_t wide = 0;
                    if (MultiByteToWideChar(949, MB_ERR_INVALID_CHARS, bytes, 2, &wide, 1) == 1)
                        builder.AddChar(static_cast<ImWchar>(wide));
                }
            }
            builder.BuildRanges(&korean);
        }
        ImFontConfig merge;
        merge.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(malgun.c_str(), size, &merge, korean.Data);
    }
    // After the main font, which stays the default (Fonts[0]).
    g_title = nullptr;
    if (const auto semibold = FontPath("seguisb.ttf"); !semibold.empty())
        g_title = io.Fonts->AddFontFromFileTTF(semibold.c_str(), 32.0f * scale);
}

}
