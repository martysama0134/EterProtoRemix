#include "Flags.h"

#include "Locales.h"

#include <cmath>
#include <numbers>
#include <string>

namespace eterproto::gui {
namespace {

// The flag is drawn in a 24 x 16 design space scaled into the target rectangle.
class Canvas
{
public:
    Canvas(ImDrawList* draw, ImVec2 min, ImVec2 size) : draw_(draw), min_(min), sx_(size.x / 24.0f), sy_(size.y / 16.0f) {}

    ImVec2 P(float x, float y) const { return { min_.x + x * sx_, min_.y + y * sy_ }; }
    float R(float r) const { return r * (sx_ + sy_) * 0.5f; }

    void Rect(float x, float y, float w, float h, unsigned rgb) const { draw_->AddRectFilled(P(x, y), P(x + w, y + h), Col(rgb)); }
    void Tri(ImVec2 a, ImVec2 b, ImVec2 c, unsigned rgb) const { draw_->AddTriangleFilled(P(a.x, a.y), P(b.x, b.y), P(c.x, c.y), Col(rgb)); }
    void Circle(float x, float y, float r, unsigned rgb) const { draw_->AddCircleFilled(P(x, y), R(r), Col(rgb), 24); }
    void Line(ImVec2 a, ImVec2 b, float width, unsigned rgb) const { draw_->AddLine(P(a.x, a.y), P(b.x, b.y), Col(rgb), width * sy_); }
    // A filled polygon that may be concave (stars, leaves).
    void Poly(std::initializer_list<ImVec2> points, unsigned rgb) const
    {
        ImVec2 scaled[24];
        int n = 0;
        for (const auto& p : points)
            scaled[n++] = P(p.x, p.y);
        draw_->AddConcavePolyFilled(scaled, n, Col(rgb));
    }
    // A five-pointed star (point up).
    void Star(float cx, float cy, float outer, unsigned rgb) const
    {
        ImVec2 points[10];
        for (int i = 0; i < 10; ++i)
        {
            const auto r = i % 2 == 0 ? outer : outer * 0.4f;
            const auto a = -std::numbers::pi_v<float> / 2 + static_cast<float>(i) * std::numbers::pi_v<float> / 5;
            points[i] = P(cx + r * std::cos(a), cy + r * std::sin(a));
        }
        draw_->AddConcavePolyFilled(points, 10, Col(rgb));
    }
    // An ellipse around (cx, cy) turned by angle radians.
    void Ellipse(float cx, float cy, float rx, float ry, float angle, unsigned rgb) const
    {
        draw_->AddEllipseFilled(P(cx, cy), { rx * sx_, ry * sy_ }, Col(rgb), angle, 16);
    }
    // The upper (top = true) or lower half disc.
    void HalfDisc(float cx, float cy, float r, bool top, unsigned rgb) const
    {
        const auto pi = std::numbers::pi_v<float>;
        draw_->PathArcTo(P(cx, cy), R(r), top ? pi : 0.0f, top ? 2 * pi : pi, 16);
        draw_->PathFillConvex(Col(rgb));
    }
    void H3(unsigned a, unsigned b, unsigned c) const { Rect(0, 0, 24, 5.34f, a); Rect(0, 5.33f, 24, 5.34f, b); Rect(0, 10.66f, 24, 5.34f, c); }
    void V3(unsigned a, unsigned b, unsigned c) const { Rect(0, 0, 8, 16, a); Rect(8, 0, 8, 16, b); Rect(16, 0, 8, 16, c); }

    static ImU32 Col(unsigned rgb) { return IM_COL32((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff, 0xff); }

private:
    ImDrawList* draw_;
    ImVec2 min_;
    float sx_;
    float sy_;
};

constexpr unsigned kWhite = 0xffffff;

void DrawKnown(const Canvas& c, std::string_view code)
{
    if (code == "ae") { c.Rect(0, 0, 24, 16, 0x00732f); c.Rect(6, 5.33f, 18, 5.34f, kWhite); c.Rect(6, 10.66f, 18, 5.34f, 0x000000); c.Rect(0, 0, 6, 16, 0xff0000); }
    else if (code == "br") { c.Rect(0, 0, 24, 16, 0x009c3b); c.Poly({ { 12, 2 }, { 22, 8 }, { 12, 14 }, { 2, 8 } }, 0xffdf00); c.Circle(12, 8, 3.6f, 0x002776); }
    else if (code == "cn")
    {
        c.Rect(0, 0, 24, 16, 0xde2910);
        c.Star(5, 5, 2.6f, 0xffde00);
        for (const auto& [x, y] : { std::pair{ 9.5f, 2.2f }, { 11.0f, 3.6f }, { 11.0f, 5.6f }, { 9.5f, 7.2f } })
            c.Circle(x, y, 0.6f, 0xffde00);
    }
    else if (code == "cz") { c.Rect(0, 0, 24, 8, kWhite); c.Rect(0, 8, 24, 8, 0xd7141a); c.Tri({ 0, 0 }, { 12, 8 }, { 0, 16 }, 0x11457e); }
    else if (code == "de") c.H3(0x000000, 0xdd0000, 0xffce00);
    else if (code == "en")
    {
        c.Rect(0, 0, 24, 16, 0x012169);
        c.Line({ 0, 0 }, { 24, 16 }, 3, kWhite);
        c.Line({ 24, 0 }, { 0, 16 }, 3, kWhite);
        c.Line({ 0, 0 }, { 24, 16 }, 1, 0xc8102e);
        c.Line({ 24, 0 }, { 0, 16 }, 1, 0xc8102e);
        c.Rect(9.5f, 0, 5, 16, kWhite);
        c.Rect(0, 5.5f, 24, 5, kWhite);
        c.Rect(10.5f, 0, 3, 16, 0xc8102e);
        c.Rect(0, 6.5f, 24, 3, 0xc8102e);
    }
    else if (code == "es") { c.Rect(0, 0, 24, 16, 0xaa151b); c.Rect(0, 4, 24, 8, 0xf1bf00); }
    else if (code == "fr") c.V3(0x0055a4, kWhite, 0xef4135);
    else if (code == "gr")
    {
        c.Rect(0, 0, 24, 16, 0x0d5eaf);
        for (const auto y : { 1.78f, 5.33f, 8.89f, 12.44f })
            c.Rect(0, y, 24, 1.78f, kWhite);
        c.Rect(0, 0, 8.89f, 8.89f, 0x0d5eaf);
        c.Rect(3.56f, 0, 1.78f, 8.89f, kWhite);
        c.Rect(0, 3.56f, 8.89f, 1.78f, kWhite);
    }
    else if (code == "hu") c.H3(0xcd2a3e, kWhite, 0x436f4d);
    else if (code == "it") c.V3(0x009246, kWhite, 0xce2b37);
    else if (code == "pl") { c.Rect(0, 0, 24, 8, kWhite); c.Rect(0, 8, 24, 8, 0xdc143c); }
    else if (code == "pt") { c.Rect(0, 0, 24, 16, 0xff0000); c.Rect(0, 0, 9.6f, 16, 0x006600); c.Circle(9.6f, 8, 3, 0xffe000); c.Circle(9.6f, 8, 1.6f, 0xff0000); }
    else if (code == "ro") c.V3(0x002b7f, 0xfcd116, 0xce1126);
    else if (code == "tr") { c.Rect(0, 0, 24, 16, 0xe30a17); c.Circle(9, 8, 4.5f, kWhite); c.Circle(10.2f, 8, 3.6f, 0xe30a17); c.Star(15.4f, 8, 2, kWhite); }
    else if (code == "bg") c.H3(kWhite, 0x00966e, 0xd62612);
    else if (code == "ca")
    {
        c.Rect(0, 0, 24, 16, kWhite);
        c.Rect(0, 0, 6, 16, 0xd52b1e);
        c.Rect(18, 0, 6, 16, 0xd52b1e);
        c.Poly({ { 12, 3.5f }, { 13.2f, 6 }, { 14.8f, 5.5f }, { 14.2f, 8.5f }, { 15.5f, 9 }, { 12.6f, 10.8f }, { 12.6f, 12.5f }, { 11.4f, 12.5f },
                   { 11.4f, 10.8f }, { 8.5f, 9 }, { 9.8f, 8.5f }, { 9.2f, 5.5f }, { 10.8f, 6 } }, 0xd52b1e);
    }
    else if (code == "dk") { c.Rect(0, 0, 24, 16, 0xc8102e); c.Rect(7, 0, 3, 16, kWhite); c.Rect(0, 6.5f, 24, 3, kWhite); }
    else if (code == "hk")
    {
        c.Rect(0, 0, 24, 16, 0xde2910);
        for (int i = 0; i < 5; ++i)
        {
            // a petal: centred 2.7 above the middle, turned around it
            const auto a = static_cast<float>(i) * 2 * std::numbers::pi_v<float> / 5;
            c.Ellipse(12 + 2.7f * std::sin(a), 8 - 2.7f * std::cos(a), 1.2f, 2.5f, a, kWhite);
        }
    }
    else if (code == "hr")
    {
        c.H3(0xff0000, kWhite, 0x171796);
        c.Rect(9.5f, 4, 5, 6, kWhite);
        c.Rect(9.5f, 4, 2.5f, 2, 0xff0000);
        c.Rect(12, 6, 2.5f, 2, 0xff0000);
        c.Rect(9.5f, 8, 2.5f, 2, 0xff0000);
    }
    else if (code == "jp") { c.Rect(0, 0, 24, 16, kWhite); c.Circle(12, 8, 4.8f, 0xbc002d); }
    else if (code == "kr")
    {
        c.Rect(0, 0, 24, 16, kWhite);
        c.HalfDisc(12, 8, 3.6f, true, 0xcd2e3a);
        c.HalfDisc(12, 8, 3.6f, false, 0x0047a0);
        // the four trigrams, one bar each
        c.Line({ 3.2f, 2.2f }, { 6.0f, 4.2f }, 1.4f, 0x000000);
        c.Line({ 20.8f, 2.2f }, { 18.0f, 4.2f }, 1.4f, 0x000000);
        c.Line({ 3.2f, 13.8f }, { 6.0f, 11.8f }, 1.4f, 0x000000);
        c.Line({ 20.8f, 13.8f }, { 18.0f, 11.8f }, 1.4f, 0x000000);
    }
    else if (code == "mx") { c.V3(0x006847, kWhite, 0xce1126); c.Circle(12, 8, 1.8f, 0x8b5a2b); }
    else if (code == "nl") c.H3(0xae1c28, kWhite, 0x21468b);
    else if (code == "ru") c.H3(kWhite, 0x0039a6, 0xd52b1e);
    else if (code == "sg")
    {
        c.Rect(0, 0, 24, 8, 0xef3340);
        c.Rect(0, 8, 24, 8, kWhite);
        c.Circle(5.2f, 4, 2.6f, kWhite);
        c.Circle(6.2f, 4, 2.3f, 0xef3340);
        for (const auto& [x, y] : { std::pair{ 8.6f, 2.6f }, { 9.9f, 3.5f }, { 9.4f, 5.1f }, { 7.8f, 5.1f }, { 7.3f, 3.5f } })
            c.Circle(x, y, 0.45f, kWhite);
    }
    else if (code == "th")
    {
        c.Rect(0, 0, 24, 16, 0xa51931);
        c.Rect(0, 2.67f, 24, 10.66f, 0xf4f5f8);
        c.Rect(0, 5.33f, 24, 5.34f, 0x2d2a4a);
    }
    else if (code == "tw") { c.Rect(0, 0, 24, 16, 0xfe0000); c.Rect(0, 0, 12, 8, 0x000095); c.Circle(6, 4, 2, kWhite); }
    else if (code == "us")
    {
        c.Rect(0, 0, 24, 16, kWhite);
        for (int i = 0; i < 7; ++i)
            c.Rect(0, static_cast<float>(i) * 16.0f / 6.5f, 24, 16.0f / 13.0f, 0xb22234);
        c.Rect(0, 0, 9.6f, 8.6f, 0x3c3b6e);
    }
    else if (code == "vn") { c.Rect(0, 0, 24, 16, 0xda251d); c.Star(12, 8.3f, 4.2f, 0xffff00); }
}

}

void DrawFlag(ImDrawList* draw, ImVec2 min, ImVec2 size, std::string_view folderName)
{
    const ImVec2 max{ min.x + size.x, min.y + size.y };
    draw->PushClipRect(min, max, true);
    if (const auto* const locale = app::FindLocale(folderName))
        DrawKnown(Canvas(draw, min, size), locale->code);
    else
    {
        // Unknown: a neutral badge with the first two letters, upper case.
        draw->AddRectFilled(min, max, IM_COL32(0x4a, 0x4a, 0x4a, 0xff), 2.0f);
        std::string letters(folderName.substr(0, 2));
        for (auto& ch : letters)
            if (ch >= 'a' && ch <= 'z')
                ch = static_cast<char>(ch - 'a' + 'A');
        auto* const font = ImGui::GetFont();
        const auto fontSize = size.y * 0.8f;
        const auto text = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, letters.c_str());
        draw->AddText(font, fontSize, { min.x + (size.x - text.x) * 0.5f, min.y + (size.y - text.y) * 0.5f }, IM_COL32(0xe6, 0xe6, 0xe6, 0xff), letters.c_str());
    }
    // A hairline frame, so white flags (jp, pl) keep their edge on light themes.
    draw->AddRect(min, max, IM_COL32(0, 0, 0, 0x50));
    draw->PopClipRect();
}

void Flag(std::string_view folderName, ImVec2 size)
{
    const auto min = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    DrawFlag(ImGui::GetWindowDrawList(), min, size, folderName);
}

ImVec2 FlagSize()
{
    const auto h = std::round(ImGui::GetFontSize() * 0.8f);
    return { std::round(h * 24.0f / 16.0f), h };
}

}
