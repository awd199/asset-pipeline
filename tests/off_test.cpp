#include "asset.hpp"
#include "check.hpp"

#include <cmath>
#include <iomanip>
#include <locale>
#include <numbers>
#include <set>
#include <sstream>

namespace {
using namespace asset;

std::string replaceOnce(std::string text, const std::string& before, const std::string& after) {
    return text.replace(text.find(before), before.size(), after);
}

Json scene(const Json& part) {
    return {{"version", 1}, {"name", "Plate"}, {"materials", {{"Base", {{"color", "#abc123"}}}}},
            {"parts", Json::array({part})}};
}

void checkWinding(const Json& part) {
    const auto full = generate(scene(part));
    const auto low = generate(scene(part), 1);
    CHECK(full.triangles == part["indices"].size() / 3);
    CHECK(!full.hasLod && !low.hasLod && full.triangles == low.triangles);
    CHECK(full.parts.size() == 1 && low.parts.size() == 1);
    const auto& mesh = full.parts.front();
    CHECK(mesh.positions == low.parts[0].positions);
    CHECK(mesh.normals == low.parts[0].normals);
    CHECK(mesh.indices == low.parts[0].indices);
    CHECK(mesh.positions.size() == 3 * full.triangles && mesh.normals.size() == mesh.positions.size());
    for (std::size_t i = 0; i < mesh.positions.size(); i += 3) {
        const auto& normal = mesh.normals[i];
        CHECK(std::abs(dot(normal, normal) - 1) < 1e-10);
        CHECK(normal == mesh.normals[i+1] && normal == mesh.normals[i+2]);
        CHECK(dot(normal, faceNormal(mesh.positions[i], mesh.positions[i+1], mesh.positions[i+2])) > 0);
    }
}

} // namespace

void testOFF() {
    using namespace asset;
    const std::string src = "OFF 4 2 0\n0 0 0\n1 0 0\n0 1 0\n0 0 1\n3 0 1 2\n3 0 3 1\n";
    const auto part = readOFF(src);
    CHECK(part == Json({{"name", "Model"}, {"material", "Base"}, {"shape", "mesh"},
                        {"positions", {0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 1, 0}},
                        {"indices", {0, 1, 2, 0, 3, 1}}}));
    CHECK(readOFF(replaceOnce(replaceOnce(src, "OFF ", "\xef\xbb\xbfOFF\r\n# comment\r\n"),
                              "1 0 0", "1e0 0 0 # X")) == part);
    CHECK(readOFF(replaceOnce(src, "1 0 0", "+1. .0 0E-1")) == part);
    const auto project = fromOFF(src);
    CHECK(project["name"] == "Imported model");
    CHECK(fromOFF(src, "Plate")["name"] == "Plate");
    CHECK(project["materials"]["Base"] == Json({{"color", "#dfa33d"}, {"metallic", 0.52},
                                               {"roughness", 0.33}, {"wear", 0.14}}));
    CHECK(project == fromOFF("OFF 4 2 0\n0 0 1\n0 1 0\n1 0 0\n0 0 0\n3 0 2 3\n3 2 1 3\n"));
    CHECK(project != fromOFF(replaceOnce(src, "3 0 1 2", "3 0 2 1")));

    const std::string header = "OFF 5 2 0\n0 0 0\n0 0 0\n1 0 0\n1 1 0\n1 0 1\n";
    const auto a = fromOFF(header + "3 0 2 3\n3 1 4 2\n");
    CHECK(a == fromOFF(header + "3 0 4 2\n3 1 2 3\n"));
    CHECK(a != fromOFF(header + "3 2 1 3\n3 2 0 4\n"));
    CHECK(a["parts"][0]["indices"].get<std::set<int>>().size() == 5);

    checkWinding(part);
    const auto flat = generate(scene(part));
    CHECK(flat.triangles == 2);
    CHECK(flat.parts[0].normals == std::vector<Vec>{{0, 1, 0}, {0, 1, 0}, {0, 1, 0},
                                                    {0, 0, -1}, {0, 0, -1}, {0, 0, -1}});
    CHECK(flat.parts[0].indices == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5});
    auto moved = part;
    moved["rotation"] = {90, 0, 0};
    moved["position"] = {2, 3, 4};
    const auto bounds = generate(scene(moved)).bounds;
    CHECK(bounds.min == Vec{2, 3, 4} && bounds.max == Vec{3, 4, 5});

    const std::string rectangle = "OFF 4 1 0\n0 0 0\n2 0 0\n2 1 0\n0 1 0\n";
    const auto quad = rectangle + "4 0 1 2 3";
    const std::string pentagon = "OFF 5 1 0\n0 0 0\n2 0 0\n3 1 0\n1 3 0\n-1 1 0\n";
    CHECK(readOFF(quad)["indices"] == Json::array({3, 0, 1, 3, 1, 2}));
    CHECK(readOFF(rectangle + "4 2 3 0 1") == readOFF(quad));
    CHECK(readOFF(rectangle + "4 0 3 2 1")["indices"] == Json::array({3, 2, 1, 3, 1, 0}));
    CHECK(fromOFF("OFF 4 1 0\n2 0 0\n0 1 0\n2 1 0\n0 0 0\n4 0 2 1 3") == fromOFF(quad));
    CHECK(readOFF(pentagon + "5 0 1 2 3 4")["indices"].size() == 9);
    checkWinding(readOFF(quad));
    checkWinding(readOFF(rectangle + "4 0 3 2 1"));
    checkWinding(readOFF(pentagon + "5 0 1 2 3 4"));
    auto invalid = [](const std::string& text, std::string_view reason = "OFF") {
        rejects([&] { readOFF(text); }, reason);
    };
    invalid(replaceOnce(quad, "2 1 0", "2 1 1"), "non-planar");
    invalid(rectangle + "4 0 2 1 3", "self-intersecting");
    invalid(rectangle + "4 0 1 1 3", "degenerate");
    invalid(rectangle + "4 0 1 2", "number of indices");
    invalid(pentagon + "5 0 2 4 1 3", "self-intersecting");
    invalid(replaceOnce(pentagon, "3 1 0", "0.5 1 0") + "5 0 1 2 3 4", "concave");

    CHECK(readOFF(replaceOnce(replaceOnce(src, "3 0 1 2", "3 0 1 2 255 0 0"),
                              "3 0 3 1", "3 0 3 1 0 0.5 1 1")) == part);
    for (auto color : {"0 red 1", "0 0", "256 0 0", "1 0 0 -1", "0 0.5 255", "0xf 0 0"})
        invalid(quad + " " + color, "face color");

    invalid(replaceOnce(quad, "4 1 0", "4 80000 0"), "80000 triangles");
    auto maxFaces = replaceOnce(rectangle, "4 1 0", "4 40000 0");
    for (int i = 0; i < 40000; ++i) maxFaces += "4 0 1 2 3\n";
    CHECK(readOFF(maxFaces)["indices"].size() == 240000);

    constexpr int sides = 1200;
    std::ostringstream disk;
    disk.imbue(std::locale::classic());
    disk << std::setprecision(17) << "OFF " << sides << " 1 0\n";
    for (int i = 0; i < sides; ++i) {
        const auto angle = 2 * std::numbers::pi * i / sides;
        disk << std::cos(angle) << ' ' << std::sin(angle) << " 0\n";
    }
    disk << sides;
    for (int i = 0; i < sides; ++i) disk << ' ' << i;
    CHECK(readOFF(disk.str())["indices"].size() == 3 * (sides - 2));

    for (auto bad : {"", "COFF", "OFF 240001 1 0", "OFF 3 80001 0", "OFF -3 2 0"})
        invalid(bad);
    for (auto face : {"4 0 1 2 3", "3 0 1 4", "3 0 -1 2", "3 0 1 1"})
        invalid(replaceOnce(src, "3 0 1 2", face));
    invalid(replaceOnce(src, "0 1 0", "2 0 0"));
    for (auto bad : {"NaN 0 0", "1e999 0 0", "0xf 0 0", "-0X1p0 0 0", "1001 0 0", "1e 0 0"})
        invalid(replaceOnce(src, "1 0 0", bad), "invalid coordinate");
    invalid(src.substr(0, src.size() - 3));
    invalid(src + "console.log(1)");
    invalid(std::string(4097, ' ') + src, "line too long");
    invalid(std::string(maxInputBytes + 1, ' '), "16 MiB");
}
