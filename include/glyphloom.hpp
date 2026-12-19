#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace loom {
namespace fs = std::filesystem;
using Byte = std::uint8_t;
using Code = std::uint32_t;

constexpr int max_side = 16384;
constexpr int max_glyphs = 4096;
constexpr int max_padding = 1024;
constexpr std::int64_t max_pixels = 64LL * 1024 * 1024;

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

struct Image {
    int w = 0, h = 0;
    std::vector<Byte> pixels;
    Image() = default;
    Image(int width, int height);
    Byte& at(int x, int y) { return pixels[std::size_t(y) * w + x]; }
    Byte at(int x, int y) const { return pixels[std::size_t(y) * w + x]; }
};

struct Lines { int height, baseline; };
// left and top locate the ink box relative to the baseline pen. Top is positive up.
struct Metric { Code code; int advance, left, top; };
struct Glyph { Metric metric; Image bitmap; };
struct Font { Lines lines; std::vector<Glyph> glyphs; };
struct Rect { int x, y, w, h; };
struct Entry { Metric metric; Rect box; };
enum class Method { shelf, skyline, automatic };
struct Layout {
    Lines lines;
    int width, height, padding;
    Method method;
    std::vector<Entry> entries;
};
struct Atlas { Layout layout; Image image; };

int decimal(const std::string& token, int lo, int hi, const std::string& label);
std::string code_name(Code code);
Code parse_code(const std::string& token);
std::string method_name(Method method);
Method parse_method(const std::string& token);
void check_font(const Font& font);
void check_metric(Lines lines, Metric metric);
void check_lines(Lines lines);

void new_directory(const fs::path& path);
void write_file(const fs::path& path, const std::string& bytes);
Image read_pgm(const fs::path& path);
void write_pgm(const fs::path& path, const Image& image);
Font read_source(const fs::path& manifest);
void write_source(const fs::path& directory, const Font& font);
Atlas read_atlas(const fs::path& directory);
void write_atlas(const fs::path& directory, const Atlas& atlas);

Layout arrange(const Font& font, int width, int padding, Method method);
Atlas pack(const Font& font, int width, int padding, Method method, int max_height = max_side);
void validate(const Atlas& atlas, const Font* source = nullptr);
Font unpack(const Atlas& atlas);
std::string comparison(const Font& font, int width, int padding);

Font fixtures(int scale);
std::vector<Code> decode_utf8(const std::string& text);
Image render(const Atlas& atlas, const std::string& text, int scale = 1);
void demo(const fs::path& directory);
} // namespace loom
