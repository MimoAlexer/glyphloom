#include "glyphloom.hpp"

#include <iostream>
#include <map>

namespace {
using namespace loom;
constexpr auto usage = R"(Glyphloom 1.0.0  |  Deterministic monochrome glyph atlases

Usage
  glyphloom demo DIR
  glyphloom generate DIR [--scale N]
  glyphloom pack SOURCE.tsv DIR [--width W] [--padding P] [--method auto|skyline|shelf]
                                [--max-height H]
  glyphloom compare SOURCE.tsv [--width W] [--padding P]
  glyphloom verify DIR [--source SOURCE.tsv]
  glyphloom unpack DIR NEW_DIR
  glyphloom render DIR OUT.pgm --text UTF8 [--scale N]
  glyphloom --help | --version

Use new output paths under existing parents. Generate creates glyphs.tsv
and 100 PGM files. Pack creates atlas.tsv and atlas.pgm. Compare prints TSV.
Verify checks geometry and empty space. Add --source for pixels and metrics.

Defaults: width 128, padding 1 per side, method auto, max height 16384.
Auto uses the shorter layout, preferring skyline on ties.
Scale 1..16 (generate 2, render 1). Padding 0..1024. Sides 1..16384.

Example
  glyphloom generate font
  glyphloom pack font/glyphs.tsv page --width 128 --padding 1
  glyphloom verify page --source font/glyphs.tsv
  glyphloom render page hello.pgm --text "Hello, atlas!" --scale 3
)";

struct Usage : Error { using Error::Error; };

class Options {
    std::map<std::string, std::string> values;
public:
    Options(int argc, char** argv, int first) {
        if (argc < first) throw Usage("missing positional argument");
        for (int i = 2; i < first; ++i)
            if (std::string(argv[i]).rfind("--", 0) == 0) throw Usage("expected a path before options");
        for (int i = first; i < argc; i += 2) {
            std::string key = argv[i];
            if (key.rfind("--", 0) != 0 || i + 1 >= argc)
                throw Usage("expected --option value, got '" + key + "'");
            if (!values.emplace(key, argv[i + 1]).second) throw Usage("duplicate option " + key);
        }
    }
    std::string take(const std::string& key, const std::string& fallback) {
        auto it = values.find(key);
        if (it == values.end()) return fallback;
        std::string value = it->second;
        values.erase(it);
        if (value.empty()) throw Usage("empty value for " + key);
        return value;
    }
    int number(const std::string& key, int fallback, int lo, int hi) {
        try { return decimal(take(key, std::to_string(fallback)), lo, hi, key); }
        catch (const Error& e) { throw Usage(e.what()); }
    }
    void finish() const {
        if (!values.empty()) throw Usage("unexpected option " + values.begin()->first);
    }
};

void summary(const Layout& l) {
    std::cout << l.entries.size() << " glyphs, " << l.width << "x" << l.height
              << ", padding " << l.padding << ", " << method_name(l.method) << '\n';
}

void run(int argc, char** argv) {
    if (argc < 2) throw Usage("missing command");
    const std::string command = argv[1];
    if (command == "--help" || command == "-h" || command == "--version") {
        if (argc != 2) throw Usage("unexpected arguments");
        std::cout << (command == "--version" ? "glyphloom 1.0.0\n" : usage);
    } else if (command == "generate") {
        Options options(argc, argv, 3);
        const int scale = options.number("--scale", 2, 1, 16);
        options.finish();
        const auto font = fixtures(scale);
        write_source(argv[2], font);
        std::cout << "Generated " << font.glyphs.size() << " glyphs in " << argv[2] << '\n';
    } else if (command == "pack" || command == "compare") {
        Options options(argc, argv, command == "pack" ? 4 : 3);
        const int width = options.number("--width", 128, 1, max_side);
        const int padding = options.number("--padding", 1, 0, max_padding);
        if (command == "compare") {
            options.finish();
            std::cout << comparison(read_source(argv[2]), width, padding);
        } else {
            const int limit = options.number("--max-height", max_side, 1, max_side);
            Method method;
            try { method = parse_method(options.take("--method", "auto")); }
            catch (const Error& e) { throw Usage(e.what()); }
            options.finish();
            const auto font = read_source(argv[2]);
            const auto atlas = pack(font, width, padding, method, limit);
            write_atlas(argv[3], atlas);
            summary(atlas.layout);
        }
    } else if (command == "verify") {
        Options options(argc, argv, 3);
        const auto source = options.take("--source", "");
        options.finish();
        const auto atlas = read_atlas(argv[2]);
        if (!source.empty()) {
            const auto font = read_source(source);
            validate(atlas, &font);
            std::cout << "Verified geometry, pixels and metrics: ";
        } else {
            std::cout << "Verified geometry and blank space: ";
        }
        summary(atlas.layout);
    } else if (command == "unpack") {
        Options(argc, argv, 4).finish();
        const auto font = unpack(read_atlas(argv[2]));
        write_source(argv[3], font);
        std::cout << "Extracted " << font.glyphs.size() << " glyphs to " << argv[3] << '\n';
    } else if (command == "render") {
        Options options(argc, argv, 4);
        const auto text = options.take("--text", "");
        if (text.empty()) throw Usage("render needs --text UTF8");
        const int scale = options.number("--scale", 1, 1, 16);
        options.finish();
        const auto image = render(read_atlas(argv[2]), text, scale);
        write_pgm(argv[3], image);
        std::cout << "Rendered " << image.w << "x" << image.h << " to " << argv[3] << '\n';
    } else if (command == "demo") {
        Options(argc, argv, 3).finish();
        demo(argv[2]);
        std::cout << "Wrote and verified demo in " << argv[2] << '\n';
    } else throw Usage("unknown command '" + command + "'");
}
} // namespace

int main(int argc, char** argv) {
    try {
        run(argc, argv);
        if (!std::cout.flush()) throw Error("cannot write to standard output");
        return 0;
    } catch (const Usage& e) {
        std::cerr << "glyphloom: " << e.what() << "\nTry 'glyphloom --help'.\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "glyphloom: " << e.what() << '\n';
        return 1;
    }
}
