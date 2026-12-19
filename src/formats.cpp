#include "glyphloom.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>

namespace loom {
namespace {
constexpr auto source_columns = "codepoint\tadvance\tleft\ttop\tfile";
constexpr auto atlas_columns = "codepoint\tx\ty\twidth\theight\tadvance\tleft\ttop";
constexpr auto atlas_header = "width\theight\tpadding\tline_height\tbaseline\tmethod\tcount";
constexpr auto source_header = "line_height\tbaseline\tcount";

bool scalar(Code c) { return c <= 0x10ffff && (c < 0xd800 || c > 0xdfff); }

std::ifstream input(const fs::path& path, std::uintmax_t limit) {
    if (!fs::is_regular_file(path)) throw Error("expected a file at " + path.string());
    if (fs::file_size(path) > limit) throw Error("file too large: " + path.string());
    std::ifstream in(path, std::ios::binary);
    if (!in) throw Error("cannot read " + path.string());
    return in;
}

// P5 has one separator after maxval. Consuming arbitrary whitespace here
// would eat valid samples such as LF, space, or '#'.
bool space(int c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}
void skip_separators(std::istream& in) {
    for (;;) {
        if (space(in.peek())) in.get();
        else if (in.peek() == '#') {
            int c;
            do { c = in.get(); } while (c != EOF && c != '\r' && c != '\n');
        }
        else return;
    }
}
std::string pgm_token(std::istream& in) {
    skip_separators(in);
    std::string token;
    while (in.peek() != EOF && !space(in.peek()) && in.peek() != '#') {
        if (token.size() >= 32) throw Error("oversized PGM field");
        token += char(in.get());
    }
    if (token.empty()) throw Error("truncated PGM");
    return token;
}

class Table {
    std::ifstream in;
    std::string path;
    int line = 0;
    std::string next() {
        std::string value;
        ++line;
        if (!std::getline(in, value)) throw Error(path + ": missing line " + std::to_string(line));
        if (!value.empty() && value.back() == '\r') value.pop_back();
        if (value.size() > 4096 || value.find('\0') != std::string::npos)
            throw Error(path + ": invalid line " + std::to_string(line));
        return value;
    }
public:
    explicit Table(const fs::path& p) : in(input(p, 4 * 1024 * 1024)), path(p.string()) {}
    void expect(const std::string& expected) {
        if (next() != expected)
            throw Error(path + ": expected '" + expected + "' at line " + std::to_string(line));
    }
    std::vector<std::string> fields(std::size_t count) {
        std::string row = next();
        std::vector<std::string> result;
        std::size_t start = 0;
        for (;;) {
            auto stop = row.find('\t', start);
            result.push_back(row.substr(start, stop - start));
            if (stop == std::string::npos) break;
            start = stop + 1;
        }
        if (result.size() != count)
            throw Error(path + ": wrong column count at line " + std::to_string(line));
        return result;
    }
    void finish() {
        if (in.peek() != EOF) throw Error(path + ": unexpected extra rows");
        if (in.bad()) throw Error(path + ": read failed");
    }
};

Metric metric_from(const std::vector<std::string>& row, std::size_t start) {
    return {parse_code(row[0]), decimal(row[start], 0, max_side, "advance"),
            decimal(row[start + 1], -max_side, max_side, "left bearing"),
            decimal(row[start + 2], -max_side, max_side, "top bearing")};
}
void append_metrics(std::ostream& out, Metric metric) {
    out << '\t' << metric.advance << '\t' << metric.left << '\t' << metric.top;
}
std::string bitmap_filename(Code code) {
    return "g-" + code_name(code).substr(2) + ".pgm";
}

} // namespace

Image::Image(int width, int height) : w(width), h(height) {
    if (w < 1 || h < 1 || w > max_side || h > max_side || std::int64_t(w) * h > max_pixels)
        throw Error("image exceeds limits or has a zero dimension");
    pixels.resize(std::size_t(w) * h, 0);
}

int decimal(const std::string& token, int lo, int hi, const std::string& label) {
    int value = 0;
    auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() ||
        value < lo || value > hi)
        throw Error("expected " + label + " in [" + std::to_string(lo) + ", " +
                    std::to_string(hi) + "], got '" + token + "'");
    return value;
}

std::string code_name(Code code) {
    std::ostringstream text;
    text << "U+" << std::setfill('0') << std::setw(4) << std::uppercase << std::hex << code;
    return text.str();
}

Code parse_code(const std::string& token) {
    if (token.size() < 6 || token.size() > 8 || token.substr(0, 2) != "U+")
        throw Error("expected U+ followed by 4 to 6 hex digits, got '" + token + "'");
    Code value = 0;
    auto parsed = std::from_chars(token.data() + 2, token.data() + token.size(), value, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() || !scalar(value))
        throw Error("invalid Unicode scalar: " + token);
    return value;
}

std::string method_name(Method method) {
    if (method == Method::shelf) return "shelf";
    if (method == Method::skyline) return "skyline";
    return "auto";
}
Method parse_method(const std::string& token) {
    if (token == "shelf") return Method::shelf;
    if (token == "skyline") return Method::skyline;
    if (token == "auto") return Method::automatic;
    throw Error("unknown packing method: " + token);
}

void check_lines(Lines lines) {
    if (lines.height < 1 || lines.height > max_side || lines.baseline < 0 ||
        lines.baseline > lines.height)
        throw Error("baseline must be within the line height");
}
void check_metric(Lines lines, Metric metric) {
    check_lines(lines);
    if (!scalar(metric.code) || metric.advance < 0 || metric.advance > max_side ||
        metric.left < -max_side || metric.left > max_side ||
        metric.top < -max_side || metric.top > max_side)
        throw Error("invalid metrics for " + code_name(metric.code));
}
void check_font(const Font& font) {
    check_lines(font.lines);
    if (font.glyphs.empty() || font.glyphs.size() > max_glyphs) throw Error("invalid glyph count");
    std::set<Code> seen;
    std::int64_t area = 0;
    for (const auto& glyph : font.glyphs) {
        check_metric(font.lines, glyph.metric);
        if (!seen.insert(glyph.metric.code).second)
            throw Error("duplicate codepoint " + code_name(glyph.metric.code));
        const Image& img = glyph.bitmap;
        if (img.w < 1 || img.h < 1 || img.w > max_side || img.h > max_side ||
            img.pixels.size() != std::size_t(img.w) * img.h)
            throw Error("invalid bitmap for " + code_name(glyph.metric.code));
        area += std::int64_t(img.w) * img.h;
        if (area > max_pixels) throw Error("combined glyph bitmaps exceed 64 Mi pixels");
    }
}

void new_directory(const fs::path& path) {
    if (!fs::create_directory(path))
        throw Error("output directory already exists: " + path.string());
}

void write_file(const fs::path& path, const std::string& bytes) {
    // C11 exclusive creation also protects an existing dangling symlink.
    std::FILE* out = std::fopen(path.string().c_str(), "wbx");
    if (!out) {
        const int cause = errno;
        throw Error("cannot create " + path.string() + ": " + std::strerror(cause));
    }
    bool ok = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
    if (std::fclose(out) != 0 || !ok) throw Error("write failed: " + path.string());
}

Image read_pgm(const fs::path& path) {
    try {
        auto in = input(path, 6 * max_pixels + 65536);
        const auto magic = pgm_token(in);
        if (magic != "P5" && magic != "P2") throw Error("expected P5 or P2 PGM");
        int w = decimal(pgm_token(in), 1, max_side, "image width");
        int h = decimal(pgm_token(in), 1, max_side, "image height");
        if (pgm_token(in) != "255") throw Error("expected PGM maxval 255");
        Image image(w, h);
        if (magic == "P5") {
            int sep = in.get();
            if (!space(sep)) throw Error("missing P5 raster separator");
            if (sep == '\r' && in.peek() == '\n') in.get();
            const auto n = std::streamsize(image.pixels.size());
            in.read(reinterpret_cast<char*>(image.pixels.data()), n);
            if (in.gcount() != n) throw Error("truncated P5 raster");
        } else {
            for (Byte& pixel : image.pixels)
                pixel = Byte(decimal(pgm_token(in), 0, 255, "gray sample"));
            skip_separators(in);
        }
        if (in.peek() != EOF || in.bad()) throw Error("unexpected data after PGM raster");
        return image;
    } catch (const Error& e) {
        throw Error(path.string() + ": " + e.what());
    }
}

void write_pgm(const fs::path& path, const Image& image) {
    std::string data = "P5\n" + std::to_string(image.w) + " " + std::to_string(image.h) + "\n255\n";
    data.append(reinterpret_cast<const char*>(image.pixels.data()), image.pixels.size());
    write_file(path, data);
}

Font read_source(const fs::path& manifest) {
    Table table(manifest);
    table.expect("glyphloom-source\t1");
    table.expect(source_header);
    const auto header = table.fields(3);
    Font font{{decimal(header[0], 1, max_side, "line height"),
               decimal(header[1], 0, max_side, "baseline")}, {}};
    check_lines(font.lines);
    int count = decimal(header[2], 1, max_glyphs, "glyph count");
    table.expect(source_columns);
    std::int64_t area = 0;
    for (int i = 0; i < count; ++i) {
        auto row = table.fields(5);
        Metric metric = metric_from(row, 1);
        const auto& file = row[4];
        if (file.empty() || file == "." || file == ".." ||
            file.find_first_of("/\\:") != std::string::npos)
            throw Error("expected a local bitmap filename for " + row[0]);
        fs::path path = manifest.parent_path() / file;
        if (fs::is_symlink(path)) throw Error("bitmap must be a regular file: " + file);
        auto bitmap = read_pgm(path);
        area += std::int64_t(bitmap.w) * bitmap.h;
        if (area > max_pixels) throw Error("combined glyph bitmaps exceed 64 Mi pixels");
        font.glyphs.push_back({metric, std::move(bitmap)});
    }
    table.finish();
    check_font(font);
    std::sort(font.glyphs.begin(), font.glyphs.end(),
              [](const Glyph& a, const Glyph& b) { return a.metric.code < b.metric.code; });
    return font;
}

void write_source(const fs::path& directory, const Font& font) {
    check_font(font);
    new_directory(directory);
    std::ostringstream table;
    table << "glyphloom-source\t1\n" << source_header << '\n' << font.lines.height << '\t'
          << font.lines.baseline << '\t' << font.glyphs.size() << '\n' << source_columns << '\n';
    for (const auto& glyph : font.glyphs) {
        const auto file = bitmap_filename(glyph.metric.code);
        table << code_name(glyph.metric.code);
        append_metrics(table, glyph.metric);
        table << '\t' << file << '\n';
        write_pgm(directory / file, glyph.bitmap);
    }
    write_file(directory / "glyphs.tsv", table.str());
}

Atlas read_atlas(const fs::path& directory) {
    Table table(directory / "atlas.tsv");
    table.expect("glyphloom-atlas\t1");
    table.expect(atlas_header);
    const auto info = table.fields(7);
    Layout layout{{decimal(info[3], 1, max_side, "line height"),
                   decimal(info[4], 0, max_side, "baseline")},
                  decimal(info[0], 1, max_side, "atlas width"),
                  decimal(info[1], 1, max_side, "atlas height"),
                  decimal(info[2], 0, max_padding, "padding"), parse_method(info[5]), {}};
    const int count = decimal(info[6], 1, max_glyphs, "glyph count");
    table.expect(atlas_columns);
    for (int i = 0; i < count; ++i) {
        const auto row = table.fields(8);
        layout.entries.push_back({metric_from(row, 5),
            {decimal(row[1], 0, max_side, "x"), decimal(row[2], 0, max_side, "y"),
             decimal(row[3], 1, max_side, "width"), decimal(row[4], 1, max_side, "height")}});
    }
    table.finish();
    Atlas atlas{std::move(layout), read_pgm(directory / "atlas.pgm")};
    validate(atlas);
    return atlas;
}

void write_atlas(const fs::path& directory, const Atlas& atlas) {
    validate(atlas);
    new_directory(directory);
    const auto& layout = atlas.layout;
    std::ostringstream table;
    table << "glyphloom-atlas\t1\n" << atlas_header << '\n' << layout.width << '\t'
          << layout.height << '\t' << layout.padding << '\t' << layout.lines.height << '\t'
          << layout.lines.baseline << '\t' << method_name(layout.method) << '\t'
          << layout.entries.size() << '\n' << atlas_columns << '\n';
    for (const auto& entry : layout.entries) {
        const auto& b = entry.box;
        table << code_name(entry.metric.code) << '\t' << b.x << '\t' << b.y << '\t'
              << b.w << '\t' << b.h;
        append_metrics(table, entry.metric);
        table << '\n';
    }
    write_pgm(directory / "atlas.pgm", atlas.image);
    write_file(directory / "atlas.tsv", table.str());
}
} // namespace loom
