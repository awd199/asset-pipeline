#include "check.hpp"
#include "cli.hpp"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <random>
#include <set>
#include <zlib.h>

namespace fs = std::filesystem;
using namespace asset;

namespace {

struct Temp {
    fs::path path = fs::current_path() / ("test output " + std::to_string(std::random_device{}()));
    Temp() { CHECK(fs::create_directory(path)); }
    ~Temp() { std::error_code error; fs::remove_all(path, error); }
};

std::string readFile(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    CHECK(stream);
    return {std::istreambuf_iterator<char>(stream), {}};
}

std::uint32_t topology(const Bytes& file) {
    auto jsonSize = std::uint32_t(file.at(12)) | std::uint32_t(file.at(13)) << 8 |
                    std::uint32_t(file.at(14)) << 16 | std::uint32_t(file.at(15)) << 24;
    CHECK(28ull + jsonSize <= file.size());
    auto doc = Json::parse(file.begin() + 20, file.begin() + 20 + jsonSize);
    uLong crc = 0;
    for (const auto& view : doc.at("bufferViews")) {
        if (view.at("target") != 34963) continue;
        auto start = 28ull + jsonSize + view.at("byteOffset").get<std::size_t>();
        auto length = view.at("byteLength").get<unsigned>();
        CHECK(start + length <= file.size());
        crc = crc32(crc, file.data() + start, length);
    }
    return crc;
}

// Counts and checksums of the concatenated index buffers from 0.2.0 (f6cedb6).
// Coordinate and color tolerances must never hide topology changes.
struct Level {
    std::size_t triangles, vertices;
    std::uint32_t indices;
};

void roundTrip(const fs::path& input, const fs::path& output, const std::vector<Level>& expected) {
    convert(input, output, false);
    rejects([&] { convert(input, output, false); }, "already exists");
    const auto project = readProject(readFile(output / "project.json"));
    CHECK(project == readProject(readFile(input)));
    const auto info = Json::parse(readFile(output / "manifest.json"));
    CHECK(info.at("name") == project.at("name"));
    CHECK(info.at("parts") == project.at("parts").size());
    std::set<std::string> used;
    for (const auto& part : project.at("parts")) used.insert(part.at("material").get<std::string>());
    CHECK(info.at("materials") == used.size());
    CHECK(info.at("lods").size() == expected.size());
    CHECK(std::size_t(std::distance(fs::directory_iterator(output), {})) == 2 + expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        auto model = generate(project, i);
        CHECK(model.hasLod == (expected.size() > 1));
        if (input.stem() == "robot") {
            // The glove lands within one double-precision step of a wear-grid boundary.
            const auto& glove = model.parts.at(11);
            const auto& copper = model.materials.at(glove.material);
            CHECK(glove.name == "Glove L");
            CHECK(vertexShade(glove.positions.at(i ? 18 : 100), copper.wear) == 242);
        }
        const auto& item = info.at("lods").at(i);
        CHECK(item.at("level") == i);
        CHECK(item.at("file") == (i ? "model-low.glb" : "model.glb"));
        CHECK(item.at("triangles") == expected[i].triangles);
        CHECK(item.at("vertices") == expected[i].vertices);
        CHECK(item.at("dimensions").get<Vec>() == difference(model.bounds.max, model.bounds.min));
        auto data = readFile(output / item.at("file").get<std::string>());
        const Bytes file(data.begin(), data.end());
        CHECK(file == exportGLB(model, i));
        CHECK(topology(file) == expected[i].indices);
    }
}

} // namespace

void testCLI(const fs::path& examples) {
    Temp temp;
    const auto& root = temp.path;
    roundTrip(examples / "stool.json", root / "with spaces", {{2048,1226,0x42bf6bb8}, {704,458,0x219c67ed}});
    roundTrip(examples / "radio.json", root / "radio", {{23036,16602,0x26b7a7f5}, {8540,7754,0xa26169b8}});
    roundTrip(examples / "robot.json", root / "robot", {{15436,9364,0xf685ee6d}, {4908,3444,0xaf65965c}});
    roundTrip(examples / "star.json", root / "star", {{1296,3888,0x1893808b}});

    const auto off = root / u8"Placa 02 (aço).off";
    const auto out = root / "result";
    std::ofstream(off) << "OFF 3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2 255 0 0\n";
    convert(off, out, false);
    CHECK(readFile(out / "source.off") == readFile(off));
    auto text = readFile(out / "project.json");
    CHECK(text.ends_with('\n') && readProject(text).at("name") == "Placa 02 (aço)");

    const auto bad = root / "invalid.json", dest = root / "new" / "nested" / "failed";
    std::ofstream(bad) << R"({"version":1})";
    rejects([&] { convert(bad, dest, false); }, "$.name");
    CHECK(!fs::exists(root / "new"));
    const auto broken = root / "broken.off";
    std::ofstream(broken) << "OFF 3 1 0\n";
    rejects([&] { convert(broken, dest, false); }, "OFF");
    CHECK(!fs::exists(root / "new"));
    std::ofstream(bad) << R"({"version":1,"name":"Test","materials":{"M":{"color":"#123456"}},
        "parts":[{"name":"Trim","material":"M","shape":"box","size":[1,1,1],"bevel":1e-6,"segments":32}]})";
    rejects([&] { convert(bad, dest, true); }, "LOD 0, part \"Trim\", triangle");
    CHECK(!fs::exists(root / "new"));
    for (const auto& entry : fs::directory_iterator(root))
        CHECK(!entry.path().filename().u8string().starts_with(u8".asset-"));
    convert(examples / "stool.json", dest, false);
    CHECK(fs::is_regular_file(dest / "model.glb"));
    rejects([&] { convert(bad, dest.parent_path() / "other", false); }, "LOD 0");
    CHECK(fs::is_regular_file(dest / "model.glb"));
}

void testPreview(const fs::path& examples) {
    Temp temp;
    auto radio = temp.path / "radio";
    convert(examples / "radio.json", radio, true);
    CHECK(readFile(radio / "preview.png").starts_with(
        std::string("\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\3\x84\0\0\3\x84", 24)));
    CHECK(fs::is_regular_file(radio / "model.glb"));
    CHECK(std::distance(fs::directory_iterator(radio), {}) == 5);

    // The back-facing red triangle must not hide the blue one behind it.
    auto source = temp.path / "visibility.json";
    std::ofstream(source) << R"({
        "version":1, "name":"Visibility", "materials":{"Red":{"color":"#ff0000"},"Blue":{"color":"#0000ff"}},
        "parts":[
          {"name":"Back","shape":"mesh","material":"Red","positions":[-1,-1,0,1,-1,0,0,1,0],"indices":[0,2,1],"position":[0,0,0.1]},
          {"name":"Front","shape":"mesh","material":"Blue","positions":[-1,-1,0,1,-1,0,0,1,0],"indices":[0,1,2]},
          {"name":"Ring","shape":"torus","material":"Red","size":[1,0.25,1],"position":[-2,0,0],"rotation":[0,90,0]},
          {"name":"Pin","shape":"cylinder","material":"Blue","size":[1,1,1],"bevel":0.2,"position":[2,0,0],"rotation":[0,180,90]}
        ]})";
    convert(source, temp.path / "visible", true);
    auto png = readFile(temp.path / "visible/preview.png");
    CHECK(png.substr(37, 4) == "IDAT");
    unsigned compressed = 0;
    for (int i = 33; i < 37; ++i) compressed = (compressed << 8) + std::uint8_t(png[i]);
    CHECK(41ull + compressed <= png.size());
    constexpr int stride = 900 * 3 + 1;
    Bytes rows(900 * stride);
    uLongf size = rows.size();
    CHECK(uncompress(rows.data(), &size, reinterpret_cast<const Bytef*>(png.data()+41), compressed) == Z_OK);
    CHECK(size == rows.size() && rows[450 * stride] == 1);
    std::uint8_t rgb[3]{};
    for (int i = 0; i <= 450; ++i)
        for (int k = 0; k < 3; ++k) rgb[k] += rows[450 * stride + 1 + i * 3 + k];
    CHECK(rgb[2] > rgb[0] + 40 && rgb[2] > rgb[1] + 40);
}

void testOpenSCAD() {
    Temp temp;
    const auto file = temp.path / "cube & test.scad";
    const auto bad = temp.path / "new" / "bad";
    rejects([&] { convert(file, bad, false); }, "SCAD file not found");
    auto solid = [&](const char* source, const char* label, int vertices, int triangles, Vec dimensions) {
        std::ofstream(file) << source;
        auto output = temp.path / label;
        convert(file, output, false);
        auto project = readProject(readFile(output / "project.json"));
        CHECK(project == fromOFF(readFile(output / "source.off"), "cube test"));
        CHECK(project["parts"][0]["positions"].size() == std::size_t(3 * vertices));
        const auto model = generate(project);
        CHECK(!model.hasLod && int(model.triangles) == triangles);
        CHECK(difference(model.bounds.max, model.bounds.min) == dimensions);
        const auto& part = model.parts.at(0);
        for (std::size_t i = 0; i < part.indices.size(); i += 3) {
            const auto& p = part.positions;
            auto normal = faceNormal(p[i], p[i+1], p[i+2]);
            CHECK(dot(normal, p[i]) > 0 && dot(normal, part.normals[i]) > 0);
        }
        convert(output / "project.json", output / "rebuild", false);
        CHECK(readFile(output / "model.glb") == readFile(output / "rebuild/model.glb"));
    };
    solid("cube([2,3,4],center=true);", "cube", 8, 12, {2,4,3});
    solid("cylinder(h=3,r=1,center=true,$fn=32);", "cylinder", 64, 124, {2,3,2});
    std::ofstream(file) << "cube([2,);";
#ifdef _WIN32
    rejects([&] { convert(file, bad, false); }, "line 1");
#else
    rejects([&] { convert(file, bad, false); }, "OpenSCAD failed");
#endif
    CHECK(!fs::exists(temp.path / "new"));
    fs::resize_file(file, maxInputBytes + 1);
    rejects([&] { convert(file, bad, false); }, "16 MiB");
    std::ofstream(file) << "cube(1);";
    // This suite runs in a dedicated test process.
#ifdef _WIN32
    _wputenv_s(L"OPENSCAD", (temp.path / "missing.exe").c_str());
#else
    setenv("OPENSCAD", (temp.path / "missing").c_str(), 1);
#endif
    rejects([&] { convert(file, bad, false); }, "OpenSCAD not found");
    CHECK(!fs::exists(temp.path / "new"));
}
