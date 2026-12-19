#include "glyphloom.hpp"

#include <algorithm>
#include <climits>
#include <iostream>
#include <random>
#include <string>
#include <utility>

namespace {
using namespace loom;
#define CHECK(test) do { if (!(test)) throw std::runtime_error( \
    "line " + std::to_string(__LINE__) + ": " #test); } while (false)

template<class Function>
void rejects(Function call, const std::string& reason) {
    try { call(); }
    catch (const Error& e) {
        if (std::string(e.what()).find(reason) == std::string::npos)
            throw std::runtime_error("expected '" + reason + "', got '" + e.what() + "'");
        return;
    }
    throw std::runtime_error("missing rejection: " + reason);
}

Font shapes(std::initializer_list<std::pair<int, int>> sizes) {
    Font font{{12, 9}, {}};
    Code code = 'A';
    for (auto [w, h] : sizes)
        font.glyphs.push_back({{code++, w + 1, 0, h}, Image(w, h)});
    return font;
}

void priority_and_limits() {
    // At C the lowest support beats less waste. At D, equal support gives
    // wastes [8,4,0,0], so the leftmost minimum must be chosen.
    auto font = shapes({{2,7}, {1,6}, {4,5}, {3,4}});
    auto sky = pack(font, 6, 0, Method::skyline);
    CHECK(sky.layout.height == 15);
    int xs[] = {0, 2, 2, 2}, ys[] = {0, 0, 6, 11};
    for (int i = 0; i < 4; ++i) {
        CHECK(sky.layout.entries[i].box.x == xs[i]);
        CHECK(sky.layout.entries[i].box.y == ys[i]);
    }
    CHECK(arrange(font, 6, 0, Method::shelf).height == 16);
    CHECK(arrange(font, 6, 0, Method::automatic).method == Method::skyline);

    auto counter = shapes({{3,7}, {2,6}, {2,5}, {4,4}});
    CHECK(arrange(counter, 6, 0, Method::skyline).height == 15);
    auto chosen = pack(counter, 6, 0, Method::automatic, 12);
    CHECK(chosen.layout.method == Method::shelf && chosen.layout.height == 12);
    rejects([&] { pack(counter, 6, 0, Method::automatic, 11); }, "needs height 12");
    rejects([&] { pack(counter, 6, 0, Method::skyline, 14); }, "needs height 15");
    rejects([&] { pack(counter, 5, 1, Method::automatic); }, "needs width 6");

    auto equal = shapes({{1,1}, {1,1}, {1,1}, {1,1}});
    std::reverse(equal.glyphs.begin(), equal.glyphs.end());
    auto tie = pack(equal, 6, 1, Method::automatic);
    CHECK(tie.layout.method == Method::skyline && tie.layout.height == 6);
    for (int i = 0; i < 4; ++i) {
        CHECK(tie.layout.entries[i].metric.code == Code('A' + i));
        CHECK(tie.layout.entries[i].box.x == 1 + (i % 2) * 3);
        CHECK(tie.layout.entries[i].box.y == 1 + (i / 2) * 3);
    }
    equal.glyphs[0].metric.code = 'A';
    rejects([&] { arrange(equal, 6, 1, Method::shelf); }, "duplicate");
    rejects([&] { arrange(font, 6, -1, Method::shelf); }, "padding");
    rejects([&] { arrange(font, 0, 0, Method::shelf); }, "width");
    rejects([] { pack(shapes({{1,4097}}), max_side, 0, Method::automatic); }, "page limit");
    rejects([] { pack(shapes({{1,16384}}), 3, 1, Method::automatic); }, "needs height");
    rejects([] { Image invalid(INT_MAX, INT_MAX); }, "limits");
    auto one = pack(shapes({{1,1}}), 1, 0, Method::skyline);
    validate(one);
    CHECK(one.image.pixels.size() == 1);
    auto border = pack(shapes({{1,1}}), 2049, 1024, Method::skyline);
    validate(border);
    CHECK(border.layout.entries.front().box.x == 1024);
    Font many{{1, 1}, {}};
    for (Code code = 0; code < max_glyphs; ++code)
        many.glyphs.push_back({{code, 1, 0, 1}, Image(1, 1)});
    auto page = pack(many, 64, 0, Method::automatic);
    validate(page, &many);
    CHECK(page.layout.height == 64);
    many.glyphs.push_back({{0x10000, 1, 0, 1}, Image(1, 1)});
    rejects([&] { check_font(many); }, "count");
}

void damage() {
    auto font = shapes({{1,1}, {1,1}});
    const auto valid = pack(font, 7, 1, Method::shelf);
    auto atlas = valid;
    // Only padding intersects. All source samples are zero.
    atlas.layout.entries[1].box.x = 3;
    rejects([&] { validate(atlas); }, "overlap");
    atlas.layout.entries[1].box.x = 1;
    rejects([&] { validate(atlas); }, "overlap");
    atlas = valid;
    for (int bad : {INT_MIN, -1, 0, 6, INT_MAX}) {
        atlas.layout.entries[0].box.x = bad;
        rejects([&] { validate(atlas); }, "bounds");
    }
    atlas = valid;
    atlas.layout.entries[0].box.h = INT_MAX;
    rejects([&] { validate(atlas); }, "bounds");
    atlas = valid;
    atlas.image.at(6, 0) = 1;
    rejects([&] { validate(atlas); }, "unused");
    atlas = valid;
    atlas.image.at(1, 1) = 9;
    validate(atlas);
    rejects([&] { validate(atlas, &font); }, "pixels");
    atlas = valid;
    atlas.layout.entries[1].metric.left = -1;
    rejects([&] { validate(atlas, &font); }, "metrics");
    atlas.layout.entries[1].metric.code = 'A';
    rejects([&] { validate(atlas); }, "duplicate");
    atlas = valid;
    atlas.image.pixels.pop_back();
    rejects([&] { validate(atlas); }, "dimensions");
    atlas = valid;
    atlas.layout.method = Method::automatic;
    rejects([&] { validate(atlas); }, "metadata");
}

void text_and_encoding() {
    Font font{{4, 2}, {{{'A', 2, -1, 3}, Image(3, 2)}, {{0x1f4a1, 1, 0, 0}, Image(1, 1)}}};
    font.glyphs[0].bitmap.pixels = {1,2,3,4,5,6};
    font.glyphs[1].bitmap.pixels = {64};
    auto page = pack(font, 8, 1, Method::skyline);
    auto line = render(page, "AA");
    CHECK(line.w == 5 && line.h == 5);
    CHECK(line.pixels == (std::vector<Byte>{1,2,3,2,3, 4,5,6,5,6,
                                             0,0,0,0,0, 0,0,0,0,0, 0,0,0,0,0}));
    auto two = render(page, u8"A\r\n💡", 2);
    CHECK(two.w == 6 && two.h == 18);
    CHECK(two.at(2, 14) == 64 && two.at(3, 15) == 64);
    CHECK(two.pixels == render(page, u8"A\n💡", 2).pixels);
    rejects([&] { render(page, "B"); }, "U+0042");
    rejects([&] { render(page, ""); }, "text");
    rejects([&] { render(page, std::string(10000, 'A')); }, "limits");
    for (auto broken : {"\xc0\x80", "\xed\xa0\x80", "\xe0\x80\x80", "\xf4\x90\x80\x80",
                        "\xf0\x80\x80\x80", "\xce", "\xe2 \xb4", "\xff", "\x80"})
        rejects([&] { decode_utf8(broken); }, "UTF-8");
    CHECK(decode_utf8(u8"Aé★💡") == (std::vector<Code>{65, 233, 0x2605, 0x1f4a1}));
    CHECK(parse_code("U+10FFFF") == 0x10ffff);
    CHECK(code_name(0) == "U+0000");
    for (auto bad : {"U+110000", "U+DFFF", "U+00GG"}) rejects([&] { parse_code(bad); }, "scalar");
    auto generated = fixtures(2);
    CHECK(generated.glyphs.size() == 100);
    for (int i = 0; i < 95; ++i) CHECK(generated.glyphs[i].metric.code == Code(32 + i));
}

// Pairwise separation is deliberately independent of the product's raster
// occupancy check. Test zero-valued pixels and heterogeneous bearings too.
void check_generated(const Font& font, const Atlas& atlas) {
    const auto& l = atlas.layout;
    const int p = l.padding;
    int max_bottom = 0;
    CHECK(l.entries.size() == font.glyphs.size());
    for (std::size_t i = 0; i < l.entries.size(); ++i) {
        const Rect a = l.entries[i].box;
        CHECK(a.x >= p && a.y >= p);
        CHECK(a.x + a.w + p <= l.width && a.y + a.h + p <= l.height);
        max_bottom = std::max(max_bottom, a.y + a.h + p);
        for (std::size_t j = 0; j < i; ++j) {
            const Rect b = l.entries[j].box;
            CHECK(a.x + a.w + 2*p <= b.x || b.x + b.w + 2*p <= a.x ||
                  a.y + a.h + 2*p <= b.y || b.y + b.h + 2*p <= a.y);
        }
    }
    CHECK(l.height == max_bottom);
    validate(atlas, &font);
    auto extraction = unpack(atlas);
    validate(atlas, &extraction);
    auto repacked = pack(extraction, l.width, p, l.method);
    CHECK(repacked.image.pixels == atlas.image.pixels);
    for (std::size_t i = 0; i < l.entries.size(); ++i) {
        CHECK(l.entries[i].box.x == repacked.layout.entries[i].box.x);
        CHECK(l.entries[i].box.y == repacked.layout.entries[i].box.y);
    }
}

void random_fonts() {
    std::mt19937 rng(0x1427u);
    for (int trial = 0; trial < 300; ++trial) {
        const int n = 1 + int(rng() % 40), p = int(rng() % 5), width = 16 + int(rng() % 81) + 2 * p;
        Font font{{20, 15}, {}};
        for (int i = 0; i < n; ++i) {
            int w = 1 + int(rng() % 16), h = 1 + int(rng() % 16);
            Image bitmap(w, h);
            for (auto& b : bitmap.pixels) b = Byte(rng());
            font.glyphs.push_back({{Code(0x1000 + i), w + 2, int(rng() % 4) - 2, h - 1},
                                   std::move(bitmap)});
        }
        std::shuffle(font.glyphs.begin(), font.glyphs.end(), rng);
        auto shelf = pack(font, width, p, Method::shelf);
        auto sky = pack(font, width, p, Method::skyline);
        auto best = pack(font, width, p, Method::automatic);
        check_generated(font, shelf);
        check_generated(font, sky);
        const auto& expected = sky.image.h <= shelf.image.h ? sky : shelf;
        CHECK(best.layout.method == expected.layout.method);
        CHECK(best.image.pixels == expected.image.pixels);
    }
}
} // namespace

int main() {
    try {
        priority_and_limits();
        damage();
        text_and_encoding();
        random_fonts();
        std::cout << "Core checks passed, including 300 randomized fonts and 600 layout round trips\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
