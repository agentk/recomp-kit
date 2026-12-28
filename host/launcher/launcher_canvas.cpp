// launcher_canvas.cpp - see launcher_canvas.h.
#include "launcher_canvas.h"

#include <algorithm>

#include "../../runtime/gdi32_truetype.h"

namespace launcher {
namespace {
// The launcher runs before the guest. Share its bundled fonts and coverage
// cache, with identical advances for measuring, wrapping and drawing.
struct Font {
    const gdi::TrueTypeFace *face;
    double scale;
    explicit Font(int size)
        : face(gdi::truetype_windows_substitute("Segoe UI", 600)),
          scale(gdi::truetype_scale(face, -7 * std::max(1, size))) {}
    static uint32_t code(char ch) {
        return ch >= 32 && ch < 127 ? uint32_t(ch) : uint32_t('?');
    }
    int advance(char ch) const {
        return gdi::truetype_advance(face, scale, code(ch));
    }
};
} // namespace

void Canvas::resize(int w, int h, bool bgra) {
    w_ = std::max(0, w);
    h_ = std::max(0, h);
    bgra_ = bgra;
    px_.assign(size_t(w_) * size_t(h_) * 4, 0);
}

void Canvas::put(int x, int y, Color c) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_)
        return;
    uint8_t *p = &px_[(size_t(y) * size_t(w_) + size_t(x)) * 4];
    const uint8_t r = bgra_ ? c.b : c.r, b = bgra_ ? c.r : c.b;
    if (c.a == 255) {
        p[0] = r;
        p[1] = c.g;
        p[2] = b;
        p[3] = 255;
        return;
    }
    const int a = c.a, na = 255 - a;
    p[0] = uint8_t((r * a + p[0] * na) / 255);
    p[1] = uint8_t((c.g * a + p[1] * na) / 255);
    p[2] = uint8_t((b * a + p[2] * na) / 255);
    p[3] = 255;
}

void Canvas::clear(Color c) {
    fill({0, 0, w_, h_}, {c.r, c.g, c.b, 255});
}

void Canvas::fill(Rect r, Color c) {
    const int x0 = std::max(0, r.x), y0 = std::max(0, r.y);
    const int x1 = std::min(w_, r.x + r.w), y1 = std::min(h_, r.y + r.h);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            put(x, y, c);
}

void Canvas::frame(Rect r, int t, Color c) {
    fill({r.x, r.y, r.w, t}, c);
    fill({r.x, r.y + r.h - t, r.w, t}, c);
    fill({r.x, r.y + t, t, r.h - 2 * t}, c);
    fill({r.x + r.w - t, r.y + t, t, r.h - 2 * t}, c);
}

int Canvas::text_width(const std::string &s, int size) {
    const Font font(size);
    int width = 0;
    for (char ch : s)
        width += font.advance(ch);
    return width;
}

int Canvas::text(int x, int y, const std::string &s, int size, Color c) {
    const Font font(size);
    const auto metrics = gdi::truetype_metrics(font.face, font.scale);
    const int baseline = y + (text_height(size) - metrics.height) / 2 + metrics.ascent;
    int pen = x;
    for (char ch : s) {
        if (pen < w_) {
            const auto &glyph = gdi::truetype_glyph(font.face, font.scale, Font::code(ch));
            for (int row = 0; row < glyph.h; ++row)
                for (int col = 0; col < glyph.w; ++col) {
                    const auto alpha = glyph.coverage[size_t(row * glyph.w + col)];
                    if (alpha)
                        put(pen + glyph.x + col, baseline + glyph.y + row,
                            {c.r, c.g, c.b, uint8_t((alpha * c.a + 127) / 255)});
                }
        }
        pen += font.advance(ch);
    }
    return pen - x;
}

std::vector<std::string> Canvas::wrap(const std::string &s, int width, int size) {
    const Font font(size);
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= s.size()) {
        size_t newline = s.find('\n', start);
        std::string para =
            s.substr(start, newline == std::string::npos ? std::string::npos : newline - start);
        while (!para.empty()) {
            size_t per_line = 0;
            int used = 0;
            for (char ch : para) {
                used += font.advance(ch);
                if (used > width && per_line != 0)
                    break;
                ++per_line;
            }
            if (per_line == para.size())
                break;
            size_t cut = para.rfind(' ', per_line);
            if (cut == std::string::npos || cut == 0) {
                // A path: after a slash rather than inside a name.
                const size_t slash = para.rfind('/', per_line - 1);
                cut = slash != std::string::npos && slash > 0 ? slash + 1 : per_line;
            }
            lines.push_back(para.substr(0, cut));
            para = para.substr(cut + (para[cut] == ' ' ? 1 : 0));
        }
        lines.push_back(para);
        if (newline == std::string::npos)
            break;
        start = newline + 1;
    }
    return lines;
}

int Canvas::paragraph(int x, int y, int width, const std::string &s, int size, Color c) {
    const std::vector<std::string> lines = wrap(s, width, size);
    const int line_h = text_height(size) + size * 3;
    for (size_t i = 0; i < lines.size(); ++i)
        text(x, y + int(i) * line_h, lines[i], size, c);
    return int(lines.size()) * line_h;
}

} // namespace launcher
