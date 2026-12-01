#include "Fonts.h"

#include "IconCodes.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <windows.h>

#include <cmath>
#include <filesystem>
#include <optional>
#include <string>

namespace eterproto::gui {
namespace {

#include "FontsData.inc"

struct Data
{
    const unsigned char* bytes;
    int size;
};

template <std::size_t N>
constexpr Data Of(const unsigned char (&bytes)[N])
{
    return { bytes, static_cast<int>(N) };
}

struct Family
{
    Data regular;
    Data bold;
};

std::optional<Family> Bundled(app::ThemeFont font)
{
    switch (font)
    {
    case app::ThemeFont::Manrope:
        return Family{ Of(kFont_Manrope_Regular), Of(kFont_Manrope_Bold) };
    case app::ThemeFont::PlusJakartaSans:
        return Family{ Of(kFont_PlusJakartaSans_Regular), Of(kFont_PlusJakartaSans_Bold) };
    case app::ThemeFont::IbmPlexSans:
        return Family{ Of(kFont_EterProtoSans_Regular), Of(kFont_EterProtoSans_Bold) };
    case app::ThemeFont::SpaceGrotesk:
        return Family{ Of(kFont_SpaceGrotesk_Regular), Of(kFont_SpaceGrotesk_Bold) };
    case app::ThemeFont::Segoe:
        break;
    }
    return std::nullopt;
}

std::string FontPath(const char* file)
{
    const auto path = std::string("C:\\Windows\\Fonts\\") + file;
    std::error_code ignored;
    return std::filesystem::exists(path, ignored) ? path : std::string();
}

ImFont* g_bold = nullptr;
ImFont* g_small = nullptr;
ImFont* g_title = nullptr;
ImFont* g_mono = nullptr;
ImFont* g_icons = nullptr;
float g_scale = 1.0f;
std::optional<app::ThemeFont> g_reload;

// Latin, Latin Extended (cp1250/1254), Cyrillic, Greek, Arabic letters, punctuation, the Euro sign and box shapes.
const ImWchar* TextRanges(ImGuiIO& io)
{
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
    return ranges.Data;
}

// Hangul plus every Hanja CP949 can encode: old names use them.
const ImWchar* KoreanRanges(ImGuiIO& io)
{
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
    return korean.Data;
}

const ImWchar kIconRanges[] = { static_cast<ImWchar>(icon_codes::kFirst), static_cast<ImWchar>(icon_codes::kLast), 0 };

ImFont* AddMemory(ImGuiIO& io, Data data, float size, const ImWchar* ranges, bool merge, float offsetY = 0.0f)
{
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;   // the bytes are static
    config.MergeMode = merge;
    config.GlyphOffset.y = offsetY;
    return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data.bytes), data.size, size, &config, ranges);
}

ImFont* AddFile(ImGuiIO& io, const char* file, float size, const ImWchar* ranges, bool merge)
{
    const auto path = FontPath(file);
    if (path.empty())
        return nullptr;
    ImFontConfig config;
    config.MergeMode = merge;
    return io.Fonts->AddFontFromFileTTF(path.c_str(), size, &config, ranges);
}

// Icons in the text fonts: as wide as they are tall, a little lower to sit on the text's centre line.
void MergeIcons(ImGuiIO& io, float size)
{
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.MergeMode = true;
    config.GlyphMinAdvanceX = size;
    config.GlyphOffset.y = std::floor(size * 0.12f);
    io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kFont_Lucide), static_cast<int>(sizeof(kFont_Lucide)), size, &config, kIconRanges);
}

}

ImFont* BoldFont()
{
    return g_bold;
}

ImFont* SmallFont()
{
    return g_small;
}

ImFont* TitleFont()
{
    return g_title;
}

ImFont* MonoFont()
{
    return g_mono;
}

ImFont* IconFont()
{
    return g_icons;
}

bool FontHasGlyphs(ImFont* font, std::string_view utf8)
{
    if (!font)
        return false;
    const auto* text = utf8.data();
    const auto* const end = text + utf8.size();
    while (text < end)
    {
        unsigned int c = 0;
        const auto length = ImTextCharFromUtf8(&c, text, end);
        if (length <= 0)
            return false;
        text += length;
        if (c >= 0x20 && !font->FindGlyphNoFallback(static_cast<ImWchar>(c)))
            return false;
    }
    return true;
}

void LoadFonts(ImGuiIO& io, float scale, app::ThemeFont font)
{
    g_scale = scale;
    io.Fonts->Clear();
    const auto size = 16.0f * scale;
    const auto* const text = TextRanges(io);
    const auto family = Bundled(font);

    // Body: the theme's font, Segoe UI for the scripts it lacks (ImGui keeps the first font's glyphs), Hangul, icons.
    ImFont* body = family ? AddMemory(io, family->regular, size, text, false) : AddFile(io, "segoeui.ttf", size, text, false);
    if (!body)
    {
        ImFontConfig config;
        config.SizePixels = 13.0f * scale;
        body = io.Fonts->AddFontDefault(&config);
    }
    else if (family)
        AddFile(io, "segoeui.ttf", size, text, true);
    AddFile(io, "malgun.ttf", size, KoreanRanges(io), true);
    MergeIcons(io, size);

    g_bold = family ? AddMemory(io, family->bold, size, text, false) : AddFile(io, "seguisb.ttf", size, text, false);
    if (g_bold)
    {
        if (family)
            AddFile(io, "seguisb.ttf", size, text, true);
        MergeIcons(io, size);
    }
    else
        g_bold = body;

    const auto smallSize = 13.0f * scale;
    g_small = family ? AddMemory(io, family->regular, smallSize, text, false) : AddFile(io, "segoeui.ttf", smallSize, text, false);
    if (g_small && family)
        AddFile(io, "segoeui.ttf", smallSize, text, true);
    if (!g_small)
        g_small = body;

    const auto titleSize = 34.0f * scale;
    g_title = family ? AddMemory(io, family->bold, titleSize, text, false) : AddFile(io, "seguisb.ttf", titleSize, text, false);
    if (!g_title)
        g_title = g_bold;   // Classic without Segoe UI Semibold
    g_mono = AddMemory(io, Of(kFont_JetBrainsMono_Regular), 14.0f * scale, text, false);
    {
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        g_icons = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kFont_Lucide), static_cast<int>(sizeof(kFont_Lucide)), 40.0f * scale,
            &config, kIconRanges);
    }
    io.FontDefault = body;
}

void RequestFontReload(app::ThemeFont font)
{
    g_reload = font;
}

bool ReloadFontsIfRequested(ImGuiIO& io)
{
    if (!g_reload)
        return false;
    const auto font = *g_reload;
    g_reload.reset();
    LoadFonts(io, g_scale, font);
    return true;
}

}
