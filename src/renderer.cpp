#include "glyphloom.hpp"

#include <algorithm>
#include <map>

namespace loom {

std::vector<Code> decode_utf8(const std::string& text) {
    std::vector<Code> result;
    std::size_t i = 0;
    while (i < text.size()) {
        auto start = i;
        auto invalid = [=]() {
            return Error("invalid UTF-8 at byte " + std::to_string(start));
        };
        const Byte head = Byte(text[i++]);
        Code c, minimum;
        int more;
        if (head < 0x80) { c = head; minimum = 0; more = 0; }
        else if (head >= 0xc2 && head <= 0xdf) { c = head & 31; minimum = 0x80; more = 1; }
        else if (head >= 0xe0 && head <= 0xef) { c = head & 15; minimum = 0x800; more = 2; }
        else if (head >= 0xf0 && head <= 0xf4) { c = head & 7; minimum = 0x10000; more = 3; }
        else throw invalid();
        while (more--) {
            if (i == text.size()) throw invalid();
            const Byte b = Byte(text[i++]);
            if ((b & 0xc0) != 0x80) throw invalid();
            c = (c << 6) | (b & 0x3f);
        }
        if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) throw invalid();
        result.push_back(c);
    }
    return result;
}

Image render(const Atlas& atlas, const std::string& text, int scale) {
    using Coord = std::int64_t;
    if (scale < 1 || scale > 16) throw Error("render scale must be 1 to 16");
    if (text.empty() || text.size() > 65536) throw Error("text must be 1 to 65536 UTF-8 bytes");
    std::map<Code, const Entry*> index;
    for (const auto& e : atlas.layout.entries) index.emplace(e.metric.code, &e);
    struct Blit { Rect src; Coord x, y; };
    std::vector<Blit> blits;
    const auto lines = atlas.layout.lines;
    Coord pen = 0, row = 0, left = 0, top = 0, right = 0, bottom = lines.height;
    Coord work = 0;
    const auto codes = decode_utf8(text);
    // Measure pen advances and ink bounds separately. Negative bearings,
    // overhangs, descenders and trailing spaces all contribute to the canvas.
    for (std::size_t i = 0; i < codes.size(); ++i) {
        const auto c = codes[i];
        if (c == '\r' && i + 1 < codes.size() && codes[i + 1] == '\n') continue;
        if (c == '\n') {
            row += lines.height;
            pen = 0;
            bottom = std::max(bottom, row + lines.height);
            continue;
        }
        auto it = index.find(c);
        if (it == index.end()) throw Error("no glyph for " + code_name(c));
        const auto& e = *it->second;
        const auto x = pen + e.metric.left;
        const auto y = row + lines.baseline - e.metric.top;
        blits.push_back({e.box, x, y});
        pen += e.metric.advance;
        left = std::min(left, x);
        top = std::min(top, y);
        right = std::max({right, pen, x + e.box.w});
        bottom = std::max(bottom, y + e.box.h);
        work += Coord(e.box.w) * e.box.h * scale * scale;
        if (work > 4 * max_pixels) throw Error("too many samples to composite");
    }
    const Coord w = std::max<Coord>(1, right - left) * scale, h = (bottom - top) * scale;
    if (w > max_side || h > max_side || w * h > max_pixels) throw Error("render exceeds image limits");
    Image image{int(w), int(h)};
    for (const auto& op : blits) {
        const auto b = op.src;
        int dx = int(op.x - left) * scale, dy = int(op.y - top) * scale;
        for (int y = 0; y < b.h * scale; ++y)
            for (int x = 0; x < b.w * scale; ++x) {
                const Byte ink = atlas.image.at(b.x + x / scale, b.y + y / scale);
                auto& dst = image.at(dx + x, dy + y);
                dst = std::max(dst, ink);
            }
    }
    return image;
}

} // namespace loom
