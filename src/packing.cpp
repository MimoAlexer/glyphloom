#include "glyphloom.hpp"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <tuple>

namespace loom {
namespace {

struct Point { int x, y; };

class Shelf {
    int width, cursor = 0, row = 0, bottom = 0;
public:
    explicit Shelf(int w) : width(w) {}
    Point place(int w, int h) {
        if (cursor + w > width) {
            cursor = 0;
            row = bottom;
        }
        Point origin{cursor, row};
        cursor += w;
        bottom = std::max(bottom, row + h);
        return origin;
    }
};

// One height per column. For a run [x,x+w), support is its maximum and
// cavity area is support*w - sum. The monotone queue holds indices of
// decreasing heights, so the full scan takes O(page width), even for wide
// glyphs. Each column index enters and leaves the queue at most once.
class Skyline {
    int width;
    std::vector<int> columns, queue;
public:
    explicit Skyline(int w) : width(w), columns(w, 0), queue(w) {}
    Point place(int w, int h) {
        int first = 0, last = 0;
        std::int64_t sum = 0;
        auto best = std::make_tuple(std::numeric_limits<int>::max(), std::int64_t(0), 0);
        for (int end = 0; end < width; ++end) {
            const int x = end - w + 1;
            if (x > 0) sum -= columns[x - 1];
            sum += columns[end];
            while (first < last && queue[first] < x) ++first;
            while (first < last && columns[queue[last - 1]] <= columns[end]) --last;
            queue[last++] = end;
            if (x < 0) continue;
            const int y = columns[queue[first]];
            best = std::min(best, std::make_tuple(y, std::int64_t(y) * w - sum, x));
        }
        const int y = std::get<0>(best), x = std::get<2>(best);
        std::fill(columns.begin() + x, columns.begin() + x + w, y + h);
        return {x, y};
    }
};

template<class Packer>
Layout place_sorted(const Font& font, const std::vector<const Glyph*>& order,
                    int width, int padding, Method method) {
    Packer packer(width);
    Layout result{font.lines, width, 0, padding, method, {}};
    for (const Glyph* glyph : order) {
        const Image& img = glyph->bitmap;
        const int w = img.w + 2 * padding, h = img.h + 2 * padding;
        const Point point = packer.place(w, h);
        result.entries.push_back({glyph->metric, {point.x + padding, point.y + padding, img.w, img.h}});
        result.height = std::max(result.height, point.y + h);
    }
    std::sort(result.entries.begin(), result.entries.end(),
              [](const Entry& a, const Entry& b) { return a.metric.code < b.metric.code; });
    return result;
}

std::map<Code, const Glyph*> by_code(const Font& font) {
    std::map<Code, const Glyph*> index;
    for (const auto& g : font.glyphs) index.emplace(g.metric.code, &g);
    return index;
}
void check_size(const Layout& layout, int max_height) {
    if (max_height < 1 || max_height > max_side) throw Error("invalid max height");
    if (layout.height > max_height)
        throw Error("layout needs height " + std::to_string(layout.height) +
                    ", exceeds maximum " + std::to_string(max_height) + " (raise the limit, reduce padding or try a wider page)");
    if (std::int64_t(layout.width) * layout.height > max_pixels)
        throw Error("layout exceeds the page limit of 64 Mi pixels");
}

} // namespace

Layout arrange(const Font& font, int width, int padding, Method method) {
    check_font(font);
    if (width < 1 || width > max_side) throw Error("invalid page width");
    if (padding < 0 || padding > max_padding) throw Error("invalid padding");
    std::vector<const Glyph*> order;
    for (const auto& glyph : font.glyphs) {
        if (glyph.bitmap.w + 2 * padding > width)
            throw Error(code_name(glyph.metric.code) + " needs width " +
                        std::to_string(glyph.bitmap.w + 2 * padding) + " including padding");
        order.push_back(&glyph);
    }
    std::sort(order.begin(), order.end(), [](const Glyph* a, const Glyph* b) {
        if (a->bitmap.h != b->bitmap.h) return a->bitmap.h > b->bitmap.h;
        if (a->bitmap.w != b->bitmap.w) return a->bitmap.w > b->bitmap.w;
        return a->metric.code < b->metric.code;
    });
    if (method == Method::shelf)
        return place_sorted<Shelf>(font, order, width, padding, Method::shelf);
    auto skyline = place_sorted<Skyline>(font, order, width, padding, Method::skyline);
    if (method == Method::automatic) {
        auto shelf = place_sorted<Shelf>(font, order, width, padding, Method::shelf);
        if (shelf.height < skyline.height) return shelf;
    }
    return skyline;
}

Atlas pack(const Font& font, int width, int padding, Method method, int max_height) {
    auto layout = arrange(font, width, padding, method);
    check_size(layout, max_height);
    Image image(width, layout.height);
    const auto index = by_code(font);
    for (const auto& entry : layout.entries) {
        const auto& img = index.at(entry.metric.code)->bitmap;
        const Rect b = entry.box;
        for (int y = 0; y < b.h; ++y)
            std::copy_n(img.pixels.data() + y * b.w, b.w, &image.at(b.x, b.y + y));
    }
    return {std::move(layout), std::move(image)};
}

void validate(const Atlas& atlas, const Font* source) {
    const auto& l = atlas.layout;
    check_lines(l.lines);
    const int p = l.padding;
    if (l.width < 1 || l.width > max_side || l.height < 1 || l.height > max_side ||
        std::int64_t(l.width) * l.height > max_pixels ||
        atlas.image.w != l.width || atlas.image.h != l.height ||
        atlas.image.pixels.size() != std::size_t(l.width) * l.height)
        throw Error("atlas dimensions disagree with the image or exceed limits");
    if (l.method == Method::automatic || p < 0 || p > max_padding ||
        l.entries.empty() || l.entries.size() > max_glyphs)
        throw Error("invalid atlas metadata");
    std::map<Code, const Glyph*> index;
    if (source) {
        check_font(*source);
        if (source->lines.height != l.lines.height || source->lines.baseline != l.lines.baseline ||
            source->glyphs.size() != l.entries.size()) throw Error("source font header mismatch");
        index = by_code(*source);
    }
    // This validator deliberately does not rely on either placement algorithm.
    // Occupancy distinguishes zero-valued glyph pixels from unclaimed space.
    enum : Byte { empty, border, content };
    std::vector<Byte> occupied(atlas.image.pixels.size(), empty);
    int bottom = 0;
    Code previous = 0;
    bool first = true;
    for (const auto& entry : l.entries) {
        const auto m = entry.metric;
        check_metric(l.lines, m);
        const auto label = code_name(m.code);
        if (!first && m.code <= previous) throw Error("duplicate or unsorted codepoint " + label);
        first = false;
        previous = m.code;
        const auto b = entry.box;
        if (b.w < 1 || b.h < 1 || b.x < p || b.y < p || b.x > l.width || b.y > l.height ||
            b.w > l.width - p - b.x || b.h > l.height - p - b.y)
            throw Error("padded rectangle out of bounds for " + label);
        bottom = std::max(bottom, b.y + b.h + p);
        const Image* original = nullptr;
        if (source) {
            auto found = index.find(m.code);
            if (found == index.end()) throw Error("missing source glyph " + label);
            const Glyph& g = *found->second;
            if (m.left != g.metric.left || m.top != g.metric.top || m.advance != g.metric.advance ||
                b.w != g.bitmap.w || b.h != g.bitmap.h) throw Error("source metrics mismatch for " + label);
            original = &g.bitmap;
        }
        for (int y = b.y - p; y < b.y + b.h + p; ++y) {
            for (int x = b.x - p; x < b.x + b.w + p; ++x) {
                const auto i = std::size_t(y) * l.width + x;
                if (occupied[i] != empty) throw Error("padded rectangle overlap at " + label);
                bool inside = x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
                occupied[i] = inside ? content : border;
                if (inside && original && atlas.image.pixels[i] != original->at(x - b.x, y - b.y))
                    throw Error("source pixels mismatch for " + label);
            }
        }
    }
    if (bottom != l.height) throw Error("atlas height includes unused trailing rows");
    for (std::size_t i = 0; i < occupied.size(); ++i)
        if (occupied[i] != content && atlas.image.pixels[i] != 0)
            throw Error("nonzero sample in padding or unused space");
}

Font unpack(const Atlas& atlas) {
    validate(atlas);
    Font font{atlas.layout.lines, {}};
    for (const auto& e : atlas.layout.entries) {
        const auto b = e.box;
        Image img(b.w, b.h);
        for (int y = 0; y < b.h; ++y) {
            const auto row = atlas.image.pixels.begin() + (b.y + y) * atlas.layout.width + b.x;
            std::copy_n(row, b.w, &img.at(0, y));
        }
        font.glyphs.push_back({e.metric, std::move(img)});
    }
    return font;
}

std::string comparison(const Font& font, int width, int padding) {
    std::ostringstream out;
    out << "method\tglyphs\twidth\tpadding\theight\ttexels\tbitmap_texels\tpadded_texels"
           "\tbitmap_pct\tpadded_pct\tfits\n" << std::fixed << std::setprecision(2);
    for (Method method : {Method::shelf, Method::skyline}) {
        const auto layout = arrange(font, width, padding, method);
        std::int64_t bitmap = 0, reserved = 0;
        for (const auto& entry : layout.entries) {
            const auto b = entry.box;
            bitmap += std::int64_t(b.w) * b.h;
            reserved += std::int64_t(b.w + 2 * padding) * (b.h + 2 * padding);
        }
        const auto total = std::int64_t(width) * layout.height;
        out << method_name(method) << '\t' << layout.entries.size() << '\t' << width << '\t'
            << padding << '\t' << layout.height << '\t' << total << '\t' << bitmap << '\t'
            << reserved << '\t' << 100.0 * bitmap / total << '\t' << 100.0 * reserved / total
            << '\t' << (layout.height <= max_side && total <= max_pixels ? "yes" : "no") << '\n';
    }
    return out.str();
}
} // namespace loom
