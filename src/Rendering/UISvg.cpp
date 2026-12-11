#include "NoxUI/Rendering/UISvg.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>

#ifdef NOXUI_HAS_THORVG
#include <thorvg.h>
#endif

namespace NoxUI
{
    namespace
    {
        constexpr float kPi = 3.14159265358979323846f;

        struct Mat2D
        {
            // Column-major 2x3 affine: [a c e; b d f]
            float a = 1.0f, b = 0.0f, c = 0.0f, d = 1.0f, e = 0.0f, f = 0.0f;

            glm::vec2 Apply(const glm::vec2& p) const
            {
                return { a * p.x + c * p.y + e, b * p.x + d * p.y + f };
            }

            static Mat2D Mul(const Mat2D& m1, const Mat2D& m2)
            {
                Mat2D r;
                r.a = m1.a * m2.a + m1.c * m2.b;
                r.b = m1.b * m2.a + m1.d * m2.b;
                r.c = m1.a * m2.c + m1.c * m2.d;
                r.d = m1.b * m2.c + m1.d * m2.d;
                r.e = m1.a * m2.e + m1.c * m2.f + m1.e;
                r.f = m1.b * m2.e + m1.d * m2.f + m1.f;
                return r;
            }
        };

        struct SvgStyle
        {
            bool HasFill = true;
            UIColor Fill{ 0.0f, 0.0f, 0.0f, 1.0f };
            bool HasStroke = false;
            UIColor Stroke{ 0.0f, 0.0f, 0.0f, 1.0f };
            float StrokeWidth = 1.0f;
            // SVG defaults: butt caps, miter joins. Lucide-style icons use round for both.
            enum class Cap : uint8_t { Butt, Round, Square } LineCap = Cap::Butt;
            enum class Join : uint8_t { Miter, Round, Bevel } LineJoin = Join::Miter;
            float Opacity = 1.0f;
            float FillOpacity = 1.0f;
            float StrokeOpacity = 1.0f;
            bool EvenOdd = false;
            Mat2D Transform{};
        };

        struct Polyline
        {
            std::vector<glm::vec2> Points;
            bool Closed = false;
        };

        struct SvgShape
        {
            std::vector<Polyline> Subpaths;
            SvgStyle Style;
        };

        std::string_view TrimSV(std::string_view s)
        {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
            return s;
        }

        std::string LowerStr(std::string_view s)
        {
            std::string r;
            r.reserve(s.size());
            for (char ch : s)
                r.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
            return r;
        }

        bool ParseSvgFloat(const char*& p, const char* end, float& out)
        {
            while (p < end && (std::isspace(static_cast<unsigned char>(*p)) || *p == ','))
                ++p;
            if (p >= end)
                return false;
            const char* start = p;
            if (*p == '+' || *p == '-')
                ++p;
            bool hasDigits = false;
            while (p < end && std::isdigit(static_cast<unsigned char>(*p)))
            {
                hasDigits = true;
                ++p;
            }
            if (p < end && *p == '.')
            {
                ++p;
                while (p < end && std::isdigit(static_cast<unsigned char>(*p)))
                {
                    hasDigits = true;
                    ++p;
                }
            }
            if (!hasDigits)
            {
                p = start;
                return false;
            }
            if (p < end && (*p == 'e' || *p == 'E'))
            {
                const char* expStart = p++;
                if (p < end && (*p == '+' || *p == '-'))
                    ++p;
                bool expDigits = false;
                while (p < end && std::isdigit(static_cast<unsigned char>(*p)))
                {
                    expDigits = true;
                    ++p;
                }
                if (!expDigits)
                    p = expStart;
            }
            char buf[64];
            const size_t len = std::min<size_t>(static_cast<size_t>(p - start), sizeof(buf) - 1);
            std::memcpy(buf, start, len);
            buf[len] = '\0';
            out = std::strtof(buf, nullptr);
            return std::isfinite(out);
        }

        bool ParseSvgFlag(const char*& p, const char* end, int& out)
        {
            while (p < end && (std::isspace(static_cast<unsigned char>(*p)) || *p == ','))
                ++p;
            if (p >= end || (*p != '0' && *p != '1'))
                return false;
            out = (*p == '1') ? 1 : 0;
            ++p;
            return true;
        }

        float ParseLengthPx(std::string_view sv, float fallback = 0.0f)
        {
            sv = TrimSV(sv);
            if (sv.empty())
                return fallback;
            const char* p = sv.data();
            float v = fallback;
            if (!ParseSvgFloat(p, sv.data() + sv.size(), v))
                return fallback;
            return v;
        }

        bool ParseSvgColor(std::string_view raw, bool& outNone, UIColor& outColor)
        {
            std::string s = LowerStr(TrimSV(raw));
            if (s.empty())
                return false;
            if (s == "none" || s == "transparent")
            {
                outNone = true;
                outColor = { 0, 0, 0, 0 };
                return true;
            }
            outNone = false;
            if (s == "white") { outColor = { 1, 1, 1, 1 }; return true; }
            if (s == "black") { outColor = { 0, 0, 0, 1 }; return true; }
            if (s == "red") { outColor = { 1, 0, 0, 1 }; return true; }
            if (s == "green") { outColor = { 0, 0.502f, 0, 1 }; return true; }
            if (s == "blue") { outColor = { 0, 0, 1, 1 }; return true; }
            if (s == "gray" || s == "grey") { outColor = { 0.5f, 0.5f, 0.5f, 1 }; return true; }
            if (s == "currentcolor") { outColor = { 1, 1, 1, 1 }; return true; }

            if (s[0] == '#')
            {
                auto hexVal = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
                    return -1;
                };
                if (s.size() == 4) // #rgb
                {
                    const int r = hexVal(s[1]), g = hexVal(s[2]), b = hexVal(s[3]);
                    if (r < 0 || g < 0 || b < 0) return false;
                    outColor = { (r * 17) / 255.0f, (g * 17) / 255.0f, (b * 17) / 255.0f, 1.0f };
                    return true;
                }
                if (s.size() == 7 || s.size() == 9) // #rrggbb or #rrggbbaa
                {
                    auto byteAt = [&](size_t i) -> int {
                        const int hi = hexVal(s[i]), lo = hexVal(s[i + 1]);
                        return (hi < 0 || lo < 0) ? -1 : (hi * 16 + lo);
                    };
                    const int r = byteAt(1), g = byteAt(3), b = byteAt(5);
                    const int a = (s.size() == 9) ? byteAt(7) : 255;
                    if (r < 0 || g < 0 || b < 0 || a < 0) return false;
                    outColor = { r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f };
                    return true;
                }
                return false;
            }
            if (s.rfind("rgb(", 0) == 0 || s.rfind("rgba(", 0) == 0)
            {
                const size_t open = s.find('(');
                const char* p = s.c_str() + open + 1;
                const char* end = s.c_str() + s.size();
                float r = 0, g = 0, b = 0, a = 1.0f;
                if (!ParseSvgFloat(p, end, r) || !ParseSvgFloat(p, end, g) || !ParseSvgFloat(p, end, b))
                    return false;
                ParseSvgFloat(p, end, a);
                outColor = { std::clamp(r / 255.0f, 0.0f, 1.0f),
                             std::clamp(g / 255.0f, 0.0f, 1.0f),
                             std::clamp(b / 255.0f, 0.0f, 1.0f),
                             std::clamp(a, 0.0f, 1.0f) };
                return true;
            }
            return false;
        }

        Mat2D ParseTransform(std::string_view sv)
        {
            Mat2D result{};
            const char* p = sv.data();
            const char* end = p + sv.size();
            while (p < end)
            {
                while (p < end && (std::isspace(static_cast<unsigned char>(*p)) || *p == ','))
                    ++p;
                const char* nameStart = p;
                while (p < end && std::isalpha(static_cast<unsigned char>(*p)))
                    ++p;
                std::string name = LowerStr(std::string_view(nameStart, static_cast<size_t>(p - nameStart)));
                while (p < end && *p != '(') ++p;
                if (p >= end) break;
                ++p; // '('
                const char* close = p;
                while (close < end && *close != ')') ++close;
                std::vector<float> args;
                const char* ap = p;
                float val = 0.0f;
                while (ParseSvgFloat(ap, close, val))
                    args.push_back(val);
                p = (close < end) ? close + 1 : end;

                Mat2D m{};
                if (name == "translate" && !args.empty())
                {
                    m.e = args[0];
                    m.f = args.size() > 1 ? args[1] : 0.0f;
                }
                else if (name == "scale" && !args.empty())
                {
                    m.a = args[0];
                    m.d = args.size() > 1 ? args[1] : args[0];
                }
                else if (name == "rotate" && !args.empty())
                {
                    const float rad = args[0] * (kPi / 180.0f);
                    const float cs = std::cos(rad), sn = std::sin(rad);
                    m.a = cs; m.b = sn; m.c = -sn; m.d = cs;
                    if (args.size() >= 3)
                    {
                        const float cx = args[1], cy = args[2];
                        Mat2D t1{}; t1.e = cx; t1.f = cy;
                        Mat2D t2{}; t2.e = -cx; t2.f = -cy;
                        m = Mat2D::Mul(Mat2D::Mul(t1, m), t2);
                    }
                }
                else if (name == "matrix" && args.size() >= 6)
                {
                    m.a = args[0]; m.b = args[1]; m.c = args[2];
                    m.d = args[3]; m.e = args[4]; m.f = args[5];
                }
                result = Mat2D::Mul(result, m);
            }
            return result;
        }

        void FlattenCubic(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3,
                          std::vector<glm::vec2>& out, float tolSq, int depth = 0)
        {
            const glm::vec2 d = p3 - p0;
            const float dLenSq = glm::dot(d, d);
            float errSq = 0.0f;
            if (dLenSq < 1e-6f)
            {
                errSq = std::max(glm::dot(p1 - p0, p1 - p0), glm::dot(p2 - p0, p2 - p0));
            }
            else
            {
                const float c1 = (p1.x - p0.x) * d.y - (p1.y - p0.y) * d.x;
                const float c2 = (p2.x - p0.x) * d.y - (p2.y - p0.y) * d.x;
                errSq = std::max(c1 * c1, c2 * c2) / dLenSq;
            }
            if (errSq <= tolSq || depth >= 10)
            {
                out.push_back(p3);
                return;
            }
            const glm::vec2 p01 = 0.5f * (p0 + p1);
            const glm::vec2 p12 = 0.5f * (p1 + p2);
            const glm::vec2 p23 = 0.5f * (p2 + p3);
            const glm::vec2 p012 = 0.5f * (p01 + p12);
            const glm::vec2 p123 = 0.5f * (p12 + p23);
            const glm::vec2 mid = 0.5f * (p012 + p123);
            FlattenCubic(p0, p01, p012, mid, out, tolSq, depth + 1);
            FlattenCubic(mid, p123, p23, p3, out, tolSq, depth + 1);
        }

        void FlattenQuad(const glm::vec2& p0, const glm::vec2& q, const glm::vec2& p2,
                         std::vector<glm::vec2>& out, float tolSq)
        {
            const glm::vec2 c1 = p0 + (q - p0) * (2.0f / 3.0f);
            const glm::vec2 c2 = p2 + (q - p2) * (2.0f / 3.0f);
            FlattenCubic(p0, c1, c2, p2, out, tolSq);
        }

        void FlattenArc(const glm::vec2& p0, float rx, float ry, float xAxisRotDeg,
                        int largeArc, int sweep, const glm::vec2& p1, std::vector<glm::vec2>& out)
        {
            if (glm::length(p1 - p0) < 1e-5f)
                return;
            rx = std::abs(rx);
            ry = std::abs(ry);
            if (rx < 1e-5f || ry < 1e-5f)
            {
                out.push_back(p1);
                return;
            }
            const float phi = xAxisRotDeg * (kPi / 180.0f);
            const float cosP = std::cos(phi), sinP = std::sin(phi);
            const glm::vec2 half = 0.5f * (p0 - p1);
            const float x1p = cosP * half.x + sinP * half.y;
            const float y1p = -sinP * half.x + cosP * half.y;

            const float lambda = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry);
            if (lambda > 1.0f)
            {
                const float s = std::sqrt(lambda);
                rx *= s;
                ry *= s;
            }
            const float rx2 = rx * rx, ry2 = ry * ry;
            const float x1p2 = x1p * x1p, y1p2 = y1p * y1p;
            const float num = std::max(0.0f, rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2);
            const float den = std::max(1e-6f, rx2 * y1p2 + ry2 * x1p2);
            const float coef = ((largeArc == sweep) ? -1.0f : 1.0f) * std::sqrt(num / den);
            const float cxp = coef * (rx * y1p / ry);
            const float cyp = coef * (-ry * x1p / rx);
            const glm::vec2 mid = 0.5f * (p0 + p1);
            const float cx = cosP * cxp - sinP * cyp + mid.x;
            const float cy = sinP * cxp + cosP * cyp + mid.y;

            auto vecAngle = [](glm::vec2 u, glm::vec2 v) -> float {
                const float dot = glm::dot(u, v) / std::max(1e-6f, glm::length(u) * glm::length(v));
                const float a = std::acos(std::clamp(dot, -1.0f, 1.0f));
                return (u.x * v.y - u.y * v.x < 0.0f) ? -a : a;
            };
            const glm::vec2 u{ (x1p - cxp) / rx, (y1p - cyp) / ry };
            const glm::vec2 v{ (-x1p - cxp) / rx, (-y1p - cyp) / ry };
            const float theta1 = vecAngle({ 1.0f, 0.0f }, u);
            float dTheta = vecAngle(u, v);
            if (!sweep && dTheta > 0.0f) dTheta -= 2.0f * kPi;
            if (sweep && dTheta < 0.0f) dTheta += 2.0f * kPi;

            const int steps = std::max(4, static_cast<int>(std::ceil(std::abs(dTheta) / (kPi / 12.0f))));
            for (int i = 1; i <= steps; ++i)
            {
                const float ang = theta1 + dTheta * (static_cast<float>(i) / static_cast<float>(steps));
                const float ex = rx * std::cos(ang);
                const float ey = ry * std::sin(ang);
                out.push_back({ cx + cosP * ex - sinP * ey, cy + sinP * ex + cosP * ey });
            }
        }

        void ParsePathD(std::string_view d, std::vector<Polyline>& out, float tolSq)
        {
            const char* p = d.data();
            const char* end = p + d.size();
            glm::vec2 cur{ 0.0f, 0.0f };
            glm::vec2 subStart{ 0.0f, 0.0f };
            glm::vec2 lastCubicCtrl{ 0.0f, 0.0f };
            glm::vec2 lastQuadCtrl{ 0.0f, 0.0f };
            char cmd = 0;
            char prevUpper = 0;

            auto ensureSubpath = [&]() -> Polyline& {
                if (out.empty())
                {
                    out.push_back({});
                    out.back().Points.push_back(cur);
                }
                return out.back();
            };

            while (p < end)
            {
                while (p < end && (std::isspace(static_cast<unsigned char>(*p)) || *p == ','))
                    ++p;
                if (p >= end) break;
                if (std::isalpha(static_cast<unsigned char>(*p)))
                {
                    cmd = *p++;
                }
                else if (cmd == 0)
                {
                    ++p;
                    continue;
                }

                const bool rel = std::islower(static_cast<unsigned char>(cmd)) != 0;
                const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(cmd)));

                if (upper == 'M')
                {
                    float x = 0, y = 0;
                    if (!ParseSvgFloat(p, end, x) || !ParseSvgFloat(p, end, y)) break;
                    cur = rel ? (cur + glm::vec2(x, y)) : glm::vec2(x, y);
                    subStart = cur;
                    out.push_back({});
                    out.back().Points.push_back(cur);
                    cmd = rel ? 'l' : 'L';
                }
                else if (upper == 'L')
                {
                    float x = 0, y = 0;
                    if (!ParseSvgFloat(p, end, x) || !ParseSvgFloat(p, end, y)) break;
                    cur = rel ? (cur + glm::vec2(x, y)) : glm::vec2(x, y);
                    ensureSubpath().Points.push_back(cur);
                }
                else if (upper == 'H')
                {
                    float x = 0;
                    if (!ParseSvgFloat(p, end, x)) break;
                    cur.x = rel ? (cur.x + x) : x;
                    ensureSubpath().Points.push_back(cur);
                }
                else if (upper == 'V')
                {
                    float y = 0;
                    if (!ParseSvgFloat(p, end, y)) break;
                    cur.y = rel ? (cur.y + y) : y;
                    ensureSubpath().Points.push_back(cur);
                }
                else if (upper == 'C')
                {
                    float x1, y1, x2, y2, x, y;
                    if (!ParseSvgFloat(p, end, x1) || !ParseSvgFloat(p, end, y1) ||
                        !ParseSvgFloat(p, end, x2) || !ParseSvgFloat(p, end, y2) ||
                        !ParseSvgFloat(p, end, x) || !ParseSvgFloat(p, end, y)) break;
                    const glm::vec2 base = rel ? cur : glm::vec2(0.0f);
                    const glm::vec2 c1 = base + glm::vec2(x1, y1);
                    const glm::vec2 c2 = base + glm::vec2(x2, y2);
                    const glm::vec2 dst = base + glm::vec2(x, y);
                    FlattenCubic(cur, c1, c2, dst, ensureSubpath().Points, tolSq);
                    lastCubicCtrl = c2;
                    cur = dst;
                }
                else if (upper == 'S')
                {
                    float x2, y2, x, y;
                    if (!ParseSvgFloat(p, end, x2) || !ParseSvgFloat(p, end, y2) ||
                        !ParseSvgFloat(p, end, x) || !ParseSvgFloat(p, end, y)) break;
                    const glm::vec2 c1 = (prevUpper == 'C' || prevUpper == 'S') ? (2.0f * cur - lastCubicCtrl) : cur;
                    const glm::vec2 base = rel ? cur : glm::vec2(0.0f);
                    const glm::vec2 c2 = base + glm::vec2(x2, y2);
                    const glm::vec2 dst = base + glm::vec2(x, y);
                    FlattenCubic(cur, c1, c2, dst, ensureSubpath().Points, tolSq);
                    lastCubicCtrl = c2;
                    cur = dst;
                }
                else if (upper == 'Q')
                {
                    float x1, y1, x, y;
                    if (!ParseSvgFloat(p, end, x1) || !ParseSvgFloat(p, end, y1) ||
                        !ParseSvgFloat(p, end, x) || !ParseSvgFloat(p, end, y)) break;
                    const glm::vec2 base = rel ? cur : glm::vec2(0.0f);
                    const glm::vec2 q = base + glm::vec2(x1, y1);
                    const glm::vec2 dst = base + glm::vec2(x, y);
                    FlattenQuad(cur, q, dst, ensureSubpath().Points, tolSq);
                    lastQuadCtrl = q;
                    cur = dst;
                }
                else if (upper == 'T')
                {
                    float x, y;
                    if (!ParseSvgFloat(p, end, x) || !ParseSvgFloat(p, end, y)) break;
                    const glm::vec2 q = (prevUpper == 'Q' || prevUpper == 'T') ? (2.0f * cur - lastQuadCtrl) : cur;
                    const glm::vec2 base = rel ? cur : glm::vec2(0.0f);
                    const glm::vec2 dst = base + glm::vec2(x, y);
                    FlattenQuad(cur, q, dst, ensureSubpath().Points, tolSq);
                    lastQuadCtrl = q;
                    cur = dst;
                }
                else if (upper == 'A')
                {
                    float rx, ry, rot, x, y;
                    int largeArc = 0, sweep = 0;
                    if (!ParseSvgFloat(p, end, rx) || !ParseSvgFloat(p, end, ry) ||
                        !ParseSvgFloat(p, end, rot) || !ParseSvgFlag(p, end, largeArc) ||
                        !ParseSvgFlag(p, end, sweep) || !ParseSvgFloat(p, end, x) ||
                        !ParseSvgFloat(p, end, y)) break;
                    const glm::vec2 dst = rel ? (cur + glm::vec2(x, y)) : glm::vec2(x, y);
                    FlattenArc(cur, rx, ry, rot, largeArc, sweep, dst, ensureSubpath().Points);
                    cur = dst;
                }
                else if (upper == 'Z')
                {
                    if (!out.empty())
                        out.back().Closed = true;
                    cur = subStart;
                    cmd = 0;
                }
                else
                {
                    cmd = 0;
                }
                prevUpper = upper;
            }
        }

        void ApplyStyleKeyVal(SvgStyle& st, std::string_view key, std::string_view val)
        {
            const std::string k = LowerStr(TrimSV(key));
            val = TrimSV(val);
            if (k == "fill")
            {
                bool none = false;
                UIColor c{};
                if (ParseSvgColor(val, none, c))
                {
                    st.HasFill = !none;
                    st.Fill = c;
                }
            }
            else if (k == "stroke")
            {
                bool none = false;
                UIColor c{};
                if (ParseSvgColor(val, none, c))
                {
                    st.HasStroke = !none;
                    st.Stroke = c;
                }
            }
            else if (k == "stroke-width")
            {
                st.StrokeWidth = std::max(0.0f, ParseLengthPx(val, st.StrokeWidth));
            }
            else if (k == "stroke-linecap")
            {
                const std::string v = LowerStr(val);
                st.LineCap = v == "round" ? SvgStyle::Cap::Round : (v == "square" ? SvgStyle::Cap::Square : SvgStyle::Cap::Butt);
            }
            else if (k == "stroke-linejoin")
            {
                const std::string v = LowerStr(val);
                st.LineJoin = v == "round" ? SvgStyle::Join::Round : (v == "bevel" ? SvgStyle::Join::Bevel : SvgStyle::Join::Miter);
            }
            else if (k == "opacity")
            {
                st.Opacity *= std::clamp(ParseLengthPx(val, 1.0f), 0.0f, 1.0f);
            }
            else if (k == "fill-opacity")
            {
                st.FillOpacity = std::clamp(ParseLengthPx(val, 1.0f), 0.0f, 1.0f);
            }
            else if (k == "stroke-opacity")
            {
                st.StrokeOpacity = std::clamp(ParseLengthPx(val, 1.0f), 0.0f, 1.0f);
            }
            else if (k == "fill-rule")
            {
                st.EvenOdd = (LowerStr(val) == "evenodd");
            }
            else if (k == "transform")
            {
                st.Transform = Mat2D::Mul(st.Transform, ParseTransform(val));
            }
            else if (k == "style")
            {
                size_t pos = 0;
                while (pos < val.size())
                {
                    size_t semi = val.find(';', pos);
                    if (semi == std::string_view::npos) semi = val.size();
                    std::string_view decl = val.substr(pos, semi - pos);
                    size_t colon = decl.find(':');
                    if (colon != std::string_view::npos)
                        ApplyStyleKeyVal(st, decl.substr(0, colon), decl.substr(colon + 1));
                    pos = semi + 1;
                }
            }
        }

        // Scanline rasterizer with 4x4 supersampling (anti-aliased, exact nonzero & evenodd winding).
        struct Edge
        {
            float yMin, yMax;
            float xAtYMin;
            float dxPerDy;
            int dir; // +1 downward, -1 upward
        };

        void RasterizeFillPolys(const std::vector<Polyline>& polys, bool evenOdd, const UIColor& col,
                                uint32_t outW, uint32_t outH, std::vector<float>& accumRGBA)
        {
            if (col.a <= 0.001f || outW == 0 || outH == 0)
                return;

            constexpr int kSS = 4;
            const int ssW = static_cast<int>(outW) * kSS;
            const int ssH = static_cast<int>(outH) * kSS;

            std::vector<Edge> edges;
            edges.reserve(256);
            for (const Polyline& pl : polys)
            {
                if (pl.Points.size() < 3)
                    continue;
                const size_t n = pl.Points.size();
                for (size_t i = 0; i < n; ++i)
                {
                    const glm::vec2 a = pl.Points[i] * static_cast<float>(kSS);
                    const glm::vec2 b = pl.Points[(i + 1) % n] * static_cast<float>(kSS);
                    if (std::abs(a.y - b.y) < 1e-5f)
                        continue;
                    Edge e{};
                    if (a.y < b.y)
                    {
                        e.yMin = a.y; e.yMax = b.y;
                        e.xAtYMin = a.x;
                        e.dxPerDy = (b.x - a.x) / (b.y - a.y);
                        e.dir = 1;
                    }
                    else
                    {
                        e.yMin = b.y; e.yMax = a.y;
                        e.xAtYMin = b.x;
                        e.dxPerDy = (a.x - b.x) / (a.y - b.y);
                        e.dir = -1;
                    }
                    if (e.yMax < 0.0f || e.yMin >= static_cast<float>(ssH))
                        continue;
                    edges.push_back(e);
                }
            }
            if (edges.empty())
                return;

            // Bucket edges by starting supersampled scanline for O(E + H*active) speed (fast even on 100KB paths!)
            std::vector<std::vector<uint32_t>> buckets(static_cast<size_t>(ssH));
            for (uint32_t i = 0; i < edges.size(); ++i)
            {
                const int sy0 = std::clamp(static_cast<int>(std::ceil(edges[i].yMin - 0.5f)), 0, ssH - 1);
                buckets[static_cast<size_t>(sy0)].push_back(i);
            }

            std::vector<uint32_t> active;
            active.reserve(128);
            struct Hit { float x; int dir; };
            std::vector<Hit> hits;
            hits.reserve(128);
            std::vector<uint8_t> rowCoverage(outW, 0);

            const float srcA = std::clamp(col.a, 0.0f, 1.0f);
            for (uint32_t py = 0; py < outH; ++py)
            {
                std::fill(rowCoverage.begin(), rowCoverage.end(), uint8_t{ 0 });
                for (int sub = 0; sub < kSS; ++sub)
                {
                    const int sy = static_cast<int>(py) * kSS + sub;
                    const float scanY = static_cast<float>(sy) + 0.5f;

                    for (uint32_t ei : buckets[static_cast<size_t>(sy)])
                        active.push_back(ei);

                    hits.clear();
                    size_t writeIdx = 0;
                    for (size_t i = 0; i < active.size(); ++i)
                    {
                        const Edge& e = edges[active[i]];
                        if (scanY >= e.yMax)
                            continue;
                        active[writeIdx++] = active[i];
                        if (scanY >= e.yMin)
                        {
                            const float x = e.xAtYMin + (scanY - e.yMin) * e.dxPerDy;
                            hits.push_back({ x, e.dir });
                        }
                    }
                    active.resize(writeIdx);
                    if (hits.size() < 2)
                        continue;

                    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.x < b.x; });

                    int winding = 0;
                    for (size_t i = 0; i + 1 < hits.size(); ++i)
                    {
                        winding += hits[i].dir;
                        const bool inside = evenOdd ? ((winding & 1) != 0) : (winding != 0);
                        if (!inside)
                            continue;
                        const int sx0 = std::clamp(static_cast<int>(std::ceil(hits[i].x - 0.5f)), 0, ssW);
                        const int sx1 = std::clamp(static_cast<int>(std::ceil(hits[i + 1].x - 0.5f)), 0, ssW);
                        for (int sx = sx0; sx < sx1; ++sx)
                            ++rowCoverage[static_cast<size_t>(sx / kSS)];
                    }
                }

                // Alpha-composite over destination buffer
                for (uint32_t px = 0; px < outW; ++px)
                {
                    const uint8_t cov = rowCoverage[px];
                    if (cov == 0)
                        continue;
                    const float a = srcA * (static_cast<float>(cov) / static_cast<float>(kSS * kSS));
                    const size_t idx = (static_cast<size_t>(py) * outW + px) * 4u;
                    const float dstA = accumRGBA[idx + 3];
                    const float outA = a + dstA * (1.0f - a);
                    if (outA > 1e-6f)
                    {
                        accumRGBA[idx + 0] = (col.r * a + accumRGBA[idx + 0] * dstA * (1.0f - a)) / outA;
                        accumRGBA[idx + 1] = (col.g * a + accumRGBA[idx + 1] * dstA * (1.0f - a)) / outA;
                        accumRGBA[idx + 2] = (col.b * a + accumRGBA[idx + 2] * dstA * (1.0f - a)) / outA;
                        accumRGBA[idx + 3] = outA;
                    }
                }
            }
        }

        // A disc as a polygon wound like the segment quads below (negative signed area), so the non-zero fill unions them.
        void AddStrokeDisc(const glm::vec2& c, float r, std::vector<Polyline>& out)
        {
            const int segs = std::clamp(static_cast<int>(std::ceil(r * 2.5f)), 12, 64);
            Polyline disc;
            disc.Closed = true;
            disc.Points.reserve(static_cast<size_t>(segs));
            for (int i = 0; i < segs; ++i)
            {
                const float ang = -2.0f * kPi * static_cast<float>(i) / static_cast<float>(segs);
                disc.Points.push_back({ c.x + r * std::cos(ang), c.y + r * std::sin(ang) });
            }
            out.push_back(std::move(disc));
        }

        // The stroke outline as polygons for the non-zero fill: one quad per segment, plus the joins (round: a disc; miter and bevel:
        // a bevel, the miter tip is not drawn) and the caps of an open subpath (round: a disc; square: the end quads extended by half
        // the width; butt: nothing). A subpath of one point, or of zero length, draws a dot with round caps (SVG's rule).
        void BuildStrokePolys(const std::vector<Polyline>& src, float halfW, std::vector<Polyline>& out,
                              SvgStyle::Cap cap = SvgStyle::Cap::Butt, SvgStyle::Join join = SvgStyle::Join::Miter)
        {
            if (halfW <= 0.01f)
                return;
            for (const Polyline& pl : src)
            {
                // Drop repeated points: they have no direction.
                std::vector<glm::vec2> pts;
                pts.reserve(pl.Points.size());
                for (const glm::vec2& p : pl.Points)
                    if (pts.empty() || glm::length(p - pts.back()) > 1e-4f)
                        pts.push_back(p);
                if (pl.Closed && pts.size() > 2 && glm::length(pts.front() - pts.back()) <= 1e-4f)
                    pts.pop_back();
                if (pts.size() < 2)
                {
                    if (!pl.Points.empty() && cap == SvgStyle::Cap::Round)
                        AddStrokeDisc(pl.Points.front(), halfW, out);
                    continue;
                }

                const bool closed = pl.Closed && pts.size() > 2;
                const size_t segCount = closed ? pts.size() : (pts.size() - 1);
                for (size_t i = 0; i < segCount; ++i)
                {
                    glm::vec2 a = pts[i];
                    glm::vec2 b = pts[(i + 1) % pts.size()];
                    const glm::vec2 d = b - a;
                    const float len = glm::length(d);
                    const glm::vec2 dir = d / len;
                    if (!closed && cap == SvgStyle::Cap::Square)
                    {
                        if (i == 0)
                            a -= dir * halfW;
                        if (i + 1 == segCount)
                            b += dir * halfW;
                    }
                    const glm::vec2 n{ -dir.y * halfW, dir.x * halfW };
                    Polyline quad;
                    quad.Closed = true;
                    quad.Points = { a + n, b + n, b - n, a - n };
                    out.push_back(std::move(quad));
                }

                // Joins at the inner points (all points of a closed subpath).
                const size_t first = closed ? 0 : 1;
                const size_t last = closed ? pts.size() : pts.size() - 1;
                for (size_t i = first; i < last; ++i)
                {
                    const glm::vec2 p = pts[i];
                    if (join == SvgStyle::Join::Round)
                    {
                        AddStrokeDisc(p, halfW, out);
                        continue;
                    }
                    const glm::vec2 prev = pts[(i + pts.size() - 1) % pts.size()];
                    const glm::vec2 next = pts[(i + 1) % pts.size()];
                    const glm::vec2 d0 = glm::normalize(p - prev);
                    const glm::vec2 d1 = glm::normalize(next - p);
                    const glm::vec2 n0{ -d0.y * halfW, d0.x * halfW };
                    const glm::vec2 n1{ -d1.y * halfW, d1.x * halfW };
                    // A bevel on both sides (the outer side fills the gap; the inner one lies under the quads). Wound like the quads.
                    Polyline bevel;
                    bevel.Closed = true;
                    bevel.Points = { p + n0, p + n1, p - n1, p - n0 };
                    const float area = (bevel.Points[0].x * bevel.Points[1].y - bevel.Points[1].x * bevel.Points[0].y) +
                                       (bevel.Points[1].x * bevel.Points[2].y - bevel.Points[2].x * bevel.Points[1].y) +
                                       (bevel.Points[2].x * bevel.Points[3].y - bevel.Points[3].x * bevel.Points[2].y) +
                                       (bevel.Points[3].x * bevel.Points[0].y - bevel.Points[0].x * bevel.Points[3].y);
                    if (area > 0.0f)
                        std::reverse(bevel.Points.begin(), bevel.Points.end());
                    out.push_back(std::move(bevel));
                }

                if (!closed && cap == SvgStyle::Cap::Round)
                {
                    AddStrokeDisc(pts.front(), halfW, out);
                    AddStrokeDisc(pts.back(), halfW, out);
                }
            }
        }

        void FinalizeBuffer(const std::vector<float>& accumRGBA, uint32_t w, uint32_t h, UISvgImage& out)
        {
            out.Width = w;
            out.Height = h;
            out.PixelsRGBA8.resize(static_cast<size_t>(w) * h * 4u);
            for (size_t i = 0; i < out.PixelsRGBA8.size(); ++i)
            {
                const float v = std::clamp(accumRGBA[i], 0.0f, 1.0f);
                out.PixelsRGBA8[i] = static_cast<uint8_t>(std::lround(v * 255.0f));
            }
        }
    }

    bool UISvg::IsThorVGEnabled()
    {
#ifdef NOXUI_HAS_THORVG
        return true;
#else
        return false;
#endif
    }

    bool UISvg::EnsureThorVGInitialized()
    {
#ifdef NOXUI_HAS_THORVG
        struct ThorVGGuard
        {
            bool Ready = false;
            ThorVGGuard() { Ready = (tvg::Initializer::init(0) == tvg::Result::Success); }
            ~ThorVGGuard() { if (Ready) tvg::Initializer::term(); }
        };
        static ThorVGGuard s_Guard;
        return s_Guard.Ready;
#else
        return false;
#endif
    }

    namespace
    {
#ifdef NOXUI_HAS_THORVG
        bool RasterizeSvgWithThorVG(std::string_view svgXml, const char* rpath, uint32_t maxDim, UISvgImage& out)
        {
            if (svgXml.empty() || maxDim == 0 || !UISvg::EnsureThorVGInitialized())
                return false;

            auto* pic = tvg::Picture::gen();
            if (!pic)
                return false;
            if (pic->load(svgXml.data(), static_cast<uint32_t>(svgXml.size()), "svg", rpath, true) != tvg::Result::Success)
            {
                tvg::Paint::rel(pic);
                return false;
            }

            float vw = 0.0f, vh = 0.0f;
            pic->size(&vw, &vh);
            if (vw <= 0.0f || vh <= 0.0f)
            {
                vw = static_cast<float>(maxDim);
                vh = static_cast<float>(maxDim);
            }
            const float scale = static_cast<float>(maxDim) / std::max(vw, vh);
            const uint32_t outW = std::max(1u, static_cast<uint32_t>(std::round(vw * scale)));
            const uint32_t outH = std::max(1u, static_cast<uint32_t>(std::round(vh * scale)));
            pic->size(static_cast<float>(outW), static_cast<float>(outH));

            auto* canvas = tvg::SwCanvas::gen();
            if (!canvas)
            {
                tvg::Paint::rel(pic);
                return false;
            }

            std::vector<uint32_t> buffer(static_cast<size_t>(outW) * outH, 0u);
            if (canvas->target(buffer.data(), outW, outW, outH, tvg::ColorSpace::ABGR8888S) != tvg::Result::Success ||
                canvas->add(pic) != tvg::Result::Success)
            {
                tvg::Paint::rel(pic);
                delete canvas;
                return false;
            }

            canvas->draw(true);
            canvas->sync();
            delete canvas;

            out.Width = outW;
            out.Height = outH;
            out.PixelsRGBA8.resize(static_cast<size_t>(outW) * outH * 4u);
            std::memcpy(out.PixelsRGBA8.data(), buffer.data(), out.PixelsRGBA8.size());
            return true;
        }

        std::string FormatSvgColor(const UIColor& c)
        {
            char buf[32];
            const int r = static_cast<int>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f + 0.5f);
            const int g = static_cast<int>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f + 0.5f);
            const int b = static_cast<int>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f + 0.5f);
            std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", r, g, b);
            return buf;
        }
#endif
    }

    bool UISvg::RasterizePathData(std::string_view pathD, const glm::vec4& viewBox,
                                  const UIColor& fillColor, const UIColor& strokeColor,
                                  float strokeWidth, uint32_t targetW, uint32_t targetH,
                                  UISvgImage& out, bool evenOdd)
    {
        if (pathD.empty() || targetW == 0 || targetH == 0)
            return false;
#ifdef NOXUI_HAS_THORVG
        if (EnsureThorVGInitialized())
        {
            const float vbW = std::max(1e-3f, viewBox.z);
            const float vbH = std::max(1e-3f, viewBox.w);
            std::ostringstream xml;
            xml << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << targetW << "\" height=\"" << targetH
                << "\" viewBox=\"" << viewBox.x << " " << viewBox.y << " " << vbW << " " << vbH << "\">"
                << "<path d=\"" << pathD << "\"";
            if (fillColor.a > 0.001f)
                xml << " fill=\"" << FormatSvgColor(fillColor) << "\" fill-opacity=\"" << fillColor.a << "\"";
            else
                xml << " fill=\"none\"";
            if (evenOdd)
                xml << " fill-rule=\"evenodd\"";
            if (strokeColor.a > 0.001f && strokeWidth > 0.001f)
                xml << " stroke=\"" << FormatSvgColor(strokeColor) << "\" stroke-opacity=\"" << strokeColor.a
                    << "\" stroke-width=\"" << strokeWidth << "\" stroke-linecap=\"round\" stroke-linejoin=\"round\"";
            xml << " /></svg>";

            const std::string xmlStr = xml.str();
            auto* pic = tvg::Picture::gen();
            auto* canvas = tvg::SwCanvas::gen();
            if (pic && canvas &&
                pic->load(xmlStr.data(), static_cast<uint32_t>(xmlStr.size()), "svg", nullptr, true) == tvg::Result::Success)
            {
                pic->size(static_cast<float>(targetW), static_cast<float>(targetH));
                std::vector<uint32_t> buffer(static_cast<size_t>(targetW) * targetH, 0u);
                if (canvas->target(buffer.data(), targetW, targetW, targetH, tvg::ColorSpace::ABGR8888S) == tvg::Result::Success &&
                    canvas->add(pic) == tvg::Result::Success)
                {
                    canvas->draw(true);
                    canvas->sync();
                    delete canvas;
                    out.Width = targetW;
                    out.Height = targetH;
                    out.PixelsRGBA8.resize(static_cast<size_t>(targetW) * targetH * 4u);
                    std::memcpy(out.PixelsRGBA8.data(), buffer.data(), out.PixelsRGBA8.size());
                    return true;
                }
            }
            if (pic) tvg::Paint::rel(pic);
            delete canvas;
        }
#endif
        const float vbW = std::max(1e-3f, viewBox.z);
        const float vbH = std::max(1e-3f, viewBox.w);
        const float scale = std::min(static_cast<float>(targetW) / vbW, static_cast<float>(targetH) / vbH);
        const float offX = (static_cast<float>(targetW) - vbW * scale) * 0.5f - viewBox.x * scale;
        const float offY = (static_cast<float>(targetH) - vbH * scale) * 0.5f - viewBox.y * scale;
        const float tolSq = (0.35f / std::max(scale, 1e-3f)) * (0.35f / std::max(scale, 1e-3f));

        std::vector<Polyline> subpaths;
        ParsePathD(pathD, subpaths, tolSq);
        for (Polyline& pl : subpaths)
            for (glm::vec2& pt : pl.Points)
                pt = { pt.x * scale + offX, pt.y * scale + offY };

        std::vector<float> accum(static_cast<size_t>(targetW) * targetH * 4u, 0.0f);
        if (fillColor.a > 0.001f)
            RasterizeFillPolys(subpaths, evenOdd, fillColor, targetW, targetH, accum);
        if (strokeColor.a > 0.001f && strokeWidth > 0.001f)
        {
            std::vector<Polyline> strokePolys;
            BuildStrokePolys(subpaths, 0.5f * strokeWidth * scale, strokePolys);
            RasterizeFillPolys(strokePolys, false, strokeColor, targetW, targetH, accum);
        }
        FinalizeBuffer(accum, targetW, targetH, out);
        return true;
    }

    bool UISvg::RasterizeString(std::string_view svgXml, uint32_t maxDim, UISvgImage& out)
    {
        if (svgXml.empty() || maxDim == 0)
            return false;
#ifdef NOXUI_HAS_THORVG
        if (RasterizeSvgWithThorVG(svgXml, nullptr, maxDim, out))
            return true;
#endif
        glm::vec4 viewBox{ 0.0f, 0.0f, 0.0f, 0.0f };
        bool hasViewBox = false;
        float svgW = 0.0f, svgH = 0.0f;

        std::vector<SvgStyle> styleStack;
        styleStack.push_back(SvgStyle{});
        std::vector<SvgShape> shapes;

        // Lightweight streaming XML tag tokenizer
        size_t pos = 0;
        const size_t n = svgXml.size();
        while (pos < n)
        {
            const size_t lt = svgXml.find('<', pos);
            if (lt == std::string_view::npos) break;
            pos = lt + 1;
            if (pos >= n) break;

            // Comments / XML declarations / DOCTYPE
            if (svgXml[pos] == '!' && pos + 2 < n && svgXml[pos + 1] == '-' && svgXml[pos + 2] == '-')
            {
                const size_t endC = svgXml.find("-->", pos + 3);
                pos = (endC == std::string_view::npos) ? n : endC + 3;
                continue;
            }
            if (svgXml[pos] == '?' || svgXml[pos] == '!')
            {
                const size_t gt = svgXml.find('>', pos);
                pos = (gt == std::string_view::npos) ? n : gt + 1;
                continue;
            }
            // Closing tag
            if (svgXml[pos] == '/')
            {
                const size_t gt = svgXml.find('>', pos);
                std::string closeTag = LowerStr(TrimSV(svgXml.substr(pos + 1, (gt == std::string_view::npos ? n : gt) - (pos + 1))));
                if ((closeTag == "g" || closeTag == "svg") && styleStack.size() > 1)
                    styleStack.pop_back();
                pos = (gt == std::string_view::npos) ? n : gt + 1;
                continue;
            }

            // Read tag name
            size_t tagEnd = pos;
            while (tagEnd < n && !std::isspace(static_cast<unsigned char>(svgXml[tagEnd])) && svgXml[tagEnd] != '>' && svgXml[tagEnd] != '/')
                ++tagEnd;
            const std::string tag = LowerStr(svgXml.substr(pos, tagEnd - pos));
            pos = tagEnd;

            // Parse attributes until '>'
            std::unordered_map<std::string, std::string_view> attrs;
            bool selfClosing = false;
            while (pos < n)
            {
                while (pos < n && std::isspace(static_cast<unsigned char>(svgXml[pos]))) ++pos;
                if (pos >= n) break;
                if (svgXml[pos] == '/')
                {
                    selfClosing = true;
                    ++pos;
                    if (pos < n && svgXml[pos] == '>') ++pos;
                    break;
                }
                if (svgXml[pos] == '>')
                {
                    ++pos;
                    break;
                }
                const size_t kStart = pos;
                while (pos < n && svgXml[pos] != '=' && !std::isspace(static_cast<unsigned char>(svgXml[pos])) && svgXml[pos] != '>')
                    ++pos;
                const std::string key = LowerStr(svgXml.substr(kStart, pos - kStart));
                while (pos < n && std::isspace(static_cast<unsigned char>(svgXml[pos]))) ++pos;
                if (pos < n && svgXml[pos] == '=')
                {
                    ++pos;
                    while (pos < n && std::isspace(static_cast<unsigned char>(svgXml[pos]))) ++pos;
                    if (pos < n && (svgXml[pos] == '"' || svgXml[pos] == '\''))
                    {
                        const char q = svgXml[pos++];
                        const size_t vStart = pos;
                        while (pos < n && svgXml[pos] != q) ++pos;
                        attrs[key] = svgXml.substr(vStart, pos - vStart);
                        if (pos < n) ++pos;
                    }
                }
            }

            // Compute inherited style for this element
            SvgStyle cur = styleStack.back();
            for (const char* k : { "fill", "stroke", "stroke-width", "stroke-linecap", "stroke-linejoin", "opacity", "fill-opacity", "stroke-opacity",
                                   "fill-rule", "transform", "style" })
            {
                if (auto it = attrs.find(k); it != attrs.end())
                    ApplyStyleKeyVal(cur, k, it->second);
            }

            if (tag == "svg")
            {
                if (auto it = attrs.find("width"); it != attrs.end()) svgW = ParseLengthPx(it->second, 0.0f);
                if (auto it = attrs.find("height"); it != attrs.end()) svgH = ParseLengthPx(it->second, 0.0f);
                if (auto it = attrs.find("viewbox"); it != attrs.end())
                {
                    const char* vp = it->second.data();
                    const char* ve = vp + it->second.size();
                    float vx = 0, vy = 0, vw = 0, vh = 0;
                    if (ParseSvgFloat(vp, ve, vx) && ParseSvgFloat(vp, ve, vy) &&
                        ParseSvgFloat(vp, ve, vw) && ParseSvgFloat(vp, ve, vh) && vw > 0 && vh > 0)
                    {
                        viewBox = { vx, vy, vw, vh };
                        hasViewBox = true;
                    }
                }
                if (!selfClosing)
                    styleStack.push_back(cur);
                continue;
            }
            if (tag == "g")
            {
                if (!selfClosing)
                    styleStack.push_back(cur);
                continue;
            }
            if (tag == "defs" || tag == "style" || tag == "title" || tag == "desc" || tag == "metadata")
                continue;

            const float approxScale = (hasViewBox && viewBox.z > 0.0f) ? (static_cast<float>(maxDim) / std::max(viewBox.z, viewBox.w)) : 1.0f;
            const float tolSq = (0.35f / std::max(approxScale, 0.05f)) * (0.35f / std::max(approxScale, 0.05f));

            SvgShape shape;
            shape.Style = cur;
            if (tag == "path")
            {
                if (auto it = attrs.find("d"); it != attrs.end())
                    ParsePathD(it->second, shape.Subpaths, tolSq);
            }
            else if (tag == "polygon" || tag == "polyline")
            {
                if (auto it = attrs.find("points"); it != attrs.end())
                {
                    const char* pp = it->second.data();
                    const char* pe = pp + it->second.size();
                    Polyline pl;
                    pl.Closed = (tag == "polygon");
                    float x = 0, y = 0;
                    while (ParseSvgFloat(pp, pe, x) && ParseSvgFloat(pp, pe, y))
                        pl.Points.push_back({ x, y });
                    if (pl.Points.size() >= 2)
                        shape.Subpaths.push_back(std::move(pl));
                }
            }
            else if (tag == "rect")
            {
                const float x = attrs.count("x") ? ParseLengthPx(attrs["x"]) : 0.0f;
                const float y = attrs.count("y") ? ParseLengthPx(attrs["y"]) : 0.0f;
                const float w = attrs.count("width") ? ParseLengthPx(attrs["width"]) : 0.0f;
                const float h = attrs.count("height") ? ParseLengthPx(attrs["height"]) : 0.0f;
                // rx / ry: rounded corners (a missing one takes the other's value; each at most half the side).
                float rx = attrs.count("rx") ? ParseLengthPx(attrs["rx"]) : -1.0f;
                float ry = attrs.count("ry") ? ParseLengthPx(attrs["ry"]) : -1.0f;
                if (rx < 0.0f) rx = std::max(ry, 0.0f);
                if (ry < 0.0f) ry = rx;
                rx = std::min(rx, w * 0.5f);
                ry = std::min(ry, h * 0.5f);
                if (w > 0.0f && h > 0.0f)
                {
                    Polyline pl;
                    pl.Closed = true;
                    if (rx <= 0.0f || ry <= 0.0f)
                    {
                        pl.Points = { { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } };
                    }
                    else
                    {
                        // Corners clockwise from the top right, each a quarter ellipse (centre, start angle).
                        constexpr int kCornerSegs = 12;
                        const glm::vec2 centres[4] = { { x + w - rx, y + ry }, { x + w - rx, y + h - ry }, { x + rx, y + h - ry }, { x + rx, y + ry } };
                        const float starts[4] = { -0.5f * kPi, 0.0f, 0.5f * kPi, kPi };
                        for (int c = 0; c < 4; ++c)
                            for (int k = 0; k <= kCornerSegs; ++k)
                            {
                                const float ang = starts[c] + 0.5f * kPi * static_cast<float>(k) / static_cast<float>(kCornerSegs);
                                pl.Points.push_back({ centres[c].x + rx * std::cos(ang), centres[c].y + ry * std::sin(ang) });
                            }
                    }
                    shape.Subpaths.push_back(std::move(pl));
                }
            }
            else if (tag == "circle" || tag == "ellipse")
            {
                const float cx = attrs.count("cx") ? ParseLengthPx(attrs["cx"]) : 0.0f;
                const float cy = attrs.count("cy") ? ParseLengthPx(attrs["cy"]) : 0.0f;
                const float rx = (tag == "circle")
                    ? (attrs.count("r") ? ParseLengthPx(attrs["r"]) : 0.0f)
                    : (attrs.count("rx") ? ParseLengthPx(attrs["rx"]) : 0.0f);
                const float ry = (tag == "circle")
                    ? rx
                    : (attrs.count("ry") ? ParseLengthPx(attrs["ry"]) : rx);
                if (rx > 0.0f && ry > 0.0f)
                {
                    Polyline pl;
                    pl.Closed = true;
                    constexpr int kSegs = 48;
                    pl.Points.reserve(kSegs);
                    for (int i = 0; i < kSegs; ++i)
                    {
                        const float ang = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(kSegs);
                        pl.Points.push_back({ cx + rx * std::cos(ang), cy + ry * std::sin(ang) });
                    }
                    shape.Subpaths.push_back(std::move(pl));
                }
            }
            else if (tag == "line")
            {
                const float x1 = attrs.count("x1") ? ParseLengthPx(attrs["x1"]) : 0.0f;
                const float y1 = attrs.count("y1") ? ParseLengthPx(attrs["y1"]) : 0.0f;
                const float x2 = attrs.count("x2") ? ParseLengthPx(attrs["x2"]) : 0.0f;
                const float y2 = attrs.count("y2") ? ParseLengthPx(attrs["y2"]) : 0.0f;
                Polyline pl;
                pl.Closed = false;
                pl.Points = { { x1, y1 }, { x2, y2 } };
                shape.Subpaths.push_back(std::move(pl));
            }

            if (!shape.Subpaths.empty())
                shapes.push_back(std::move(shape));
        }

        if (!hasViewBox)
        {
            if (svgW > 0.0f && svgH > 0.0f)
                viewBox = { 0.0f, 0.0f, svgW, svgH };
            else
                viewBox = { 0.0f, 0.0f, 256.0f, 256.0f };
        }

        const float vbW = std::max(1.0f, viewBox.z);
        const float vbH = std::max(1.0f, viewBox.w);
        const float aspect = vbW / vbH;
        uint32_t outW = maxDim, outH = maxDim;
        if (aspect >= 1.0f)
            outH = std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(maxDim) / aspect)));
        else
            outW = std::max(1u, static_cast<uint32_t>(std::lround(static_cast<float>(maxDim) * aspect)));

        const float scale = std::min(static_cast<float>(outW) / vbW, static_cast<float>(outH) / vbH);
        const float offX = (static_cast<float>(outW) - vbW * scale) * 0.5f - viewBox.x * scale;
        const float offY = (static_cast<float>(outH) - vbH * scale) * 0.5f - viewBox.y * scale;

        std::vector<float> accum(static_cast<size_t>(outW) * outH * 4u, 0.0f);
        for (SvgShape& sh : shapes)
        {
            for (Polyline& pl : sh.Subpaths)
            {
                for (glm::vec2& pt : pl.Points)
                {
                    const glm::vec2 tp = sh.Style.Transform.Apply(pt);
                    pt = { tp.x * scale + offX, tp.y * scale + offY };
                }
            }
            if (sh.Style.HasFill)
            {
                UIColor fc = sh.Style.Fill;
                fc.a *= sh.Style.Opacity * sh.Style.FillOpacity;
                RasterizeFillPolys(sh.Subpaths, sh.Style.EvenOdd, fc, outW, outH, accum);
            }
            if (sh.Style.HasStroke && sh.Style.StrokeWidth > 0.001f)
            {
                UIColor sc = sh.Style.Stroke;
                sc.a *= sh.Style.Opacity * sh.Style.StrokeOpacity;
                std::vector<Polyline> strokePolys;
                BuildStrokePolys(sh.Subpaths, 0.5f * sh.Style.StrokeWidth * scale, strokePolys, sh.Style.LineCap, sh.Style.LineJoin);
                RasterizeFillPolys(strokePolys, false, sc, outW, outH, accum);
            }
        }

        FinalizeBuffer(accum, outW, outH, out);
        return true;
    }

    bool UISvg::RasterizeFile(const std::filesystem::path& path, uint32_t maxDim, UISvgImage& out)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string content = ss.str();
#ifdef NOXUI_HAS_THORVG
        const std::string rpath = path.parent_path().string();
        if (RasterizeSvgWithThorVG(content, rpath.empty() ? nullptr : rpath.c_str(), maxDim, out))
            return true;
#endif
        return RasterizeString(content, maxDim, out);
    }
}
