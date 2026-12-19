#include "glyphloom.hpp"

#include <iomanip>
#include <sstream>

namespace loom {
namespace {

struct Color { Byte r, g, b; };
constexpr Color background{18, 22, 31}, ink{243, 240, 225}, quiet{168, 179, 197};
constexpr Color orange{255, 165, 102}, mint{117, 233, 188}, rule{58, 68, 84};
constexpr Color blank{33, 41, 55}, shelfCell{77, 52, 49}, skylineCell{28, 65, 67};

// A diagnostic contact sheet. Every letter on it also comes from the saved
// page. The colored rectangles mark content boxes, and black marks padding.
class Board {
    static constexpr int width = 1216, height = 1032;
    std::string rgb = std::string(width * height * 3, '\0');
    const Atlas& type;

    void fill(int x, int y, int w, int h, Color color) {
        if (x < 0 || y < 0 || x + w > width || y + h > height)
            throw Error("internal demo drawing out of bounds");
        for (int row = y; row < y + h; ++row)
            for (int col = x; col < x + w; ++col) {
                auto i = (row * width + col) * 3;
                rgb[i] = char(color.r);
                rgb[i + 1] = char(color.g);
                rgb[i + 2] = char(color.b);
            }
    }
    void label(int x, int y, const std::string& text, int scale, Color color, bool right = false) {
        const auto mask = render(type, text, scale);
        if (right) x -= mask.w;
        for (int row = 0; row < mask.h; ++row)
            for (int col = 0; col < mask.w; ++col)
                if (mask.at(col, row)) fill(x + col, y + row, 1, 1, color);
    }
    void panel(int x, const Atlas& atlas, int max_height, Color accent, Color cell,
               const std::string& name) {
        const auto& l = atlas.layout;
        const int zoom = 4, w = l.width * zoom, h = l.height * zoom;
        const int start = 232;
        fill(x, 154, 12, 28, accent);
        label(x + 28, 150, name, 2, ink);
        label(x + w, 158, std::to_string(l.width) + u8" × " + std::to_string(l.height), 1, quiet, true);
        fill(x, start, w, max_height * zoom, blank);
        fill(x, start, w, h, {8, 12, 19});
        for (const auto& e : l.entries) {
            const auto b = e.box;
            for (int v = b.y; v < b.y + b.h; ++v)
                for (int u = b.x; u < b.x + b.w; ++u)
                    fill(x + u * zoom, start + v * zoom, zoom, zoom,
                         atlas.image.at(u, v) ? accent : cell);
        }
        if (l.height < max_height) {
            const int gap = (max_height - l.height) * zoom;
            label(x + 12, start + h + (gap - 20) / 2, std::to_string(max_height - l.height) +
                  " rows saved", 1, accent);
        }
        label(x, 790, std::to_string(l.width * l.height) + " texels", 1, quiet);
        std::int64_t reserved = 0;
        for (const auto& e : l.entries)
            reserved += (e.box.w + 2 * l.padding) * (e.box.h + 2 * l.padding);
        std::ostringstream ratio;
        ratio << std::fixed << std::setprecision(2)
              << 100.0 * reserved / (l.width * l.height) << "% reserved";
        label(x + w, 790, ratio.str(), 1, quiet, true);
    }
public:
    explicit Board(const Atlas& atlas) : type(atlas) {}
    void save(const fs::path& path, const Atlas& shelf, const Atlas& skyline) {
        fill(0, 0, width, height, background);
        label(64, 36, "Glyphloom", 3, ink);
        label(1152, 36, "BITMAP ATLAS COMPARISON", 1, ink, true);
        label(1152, 70, "100 glyphs  /  1 px padding", 1, quiet, true);
        fill(64, 118, 1088, 2, rule);
        int rows = std::max(shelf.layout.height, skyline.layout.height);
        panel(64, shelf, rows, orange, shelfCell, "Shelf");
        panel(640, skyline, rows, mint, skylineCell, "Skyline");
        fill(64, 852, 1088, 2, rule);
        label(64, 882, "RENDERED FROM THE ATLAS", 1, mint);
        label(64, 925, u8"Café → Bright glyphs!  042 ★", 3, ink);
        write_file(path, "P6\n1216 1032\n255\n" + rgb);
    }
};

} // namespace

void demo(const fs::path& directory) {
    new_directory(directory);
    write_source(directory / "font", fixtures(2));
    const auto source = read_source(directory / "font" / "glyphs.tsv");
    constexpr int width = 128, padding = 1;
    write_file(directory / "comparison.tsv", comparison(source, width, padding));
    for (Method method : {Method::shelf, Method::skyline}) {
        auto path = directory / method_name(method);
        write_atlas(path, pack(source, width, padding, method));
    }
    const auto shelf = read_atlas(directory / "shelf");
    const auto skyline = read_atlas(directory / "skyline");
    validate(shelf, &source);
    validate(skyline, &source);
    const std::string sample = u8"Glyphloom 1.0\nCafé → 42 ★";
    const auto image = render(skyline, sample, 3);
    if (render(shelf, sample, 3).pixels != image.pixels) throw Error("demo renders disagree");
    write_pgm(directory / "render.pgm", image);
    write_source(directory / "extracted", unpack(skyline));
    const auto restored = read_source(directory / "extracted" / "glyphs.tsv");
    validate(skyline, &restored);
    Board(skyline).save(directory / "preview.ppm", shelf, skyline);
}
} // namespace loom
