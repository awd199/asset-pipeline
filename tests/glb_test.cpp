#include "check.hpp"

#include <bit>
#include <cmath>

namespace {
using namespace asset;

struct Decoded {
    Json doc;
    std::vector<std::vector<double>> data;

    explicit Decoded(const Bytes& file) {
        auto read = [&](std::size_t start, int width = 4) {
            std::uint32_t value = 0;
            for (int i = 0; i < width; ++i)
                value |= std::uint32_t(file.at(start + i)) << (8 * i);
            return value;
        };
        CHECK(read(0) == 0x46546c67 && read(4) == 2);
        CHECK(read(8) == file.size() && file.size() % 4 == 0);
        std::size_t bin = 20ull + read(12);
        CHECK(bin > 20 && bin % 4 == 0 && bin + 8 <= file.size());
        CHECK(read(16) == 0x4e4f534a && read(bin + 4) == 0x004e4942);
        auto end = bin;
        while (end > 20 && file[end - 1] == ' ') --end;
        CHECK(bin - end < 4 && file[end - 1] == '}');
        doc = Json::parse(file.begin() + 20, file.begin() + end);
        CHECK(doc.at("asset").at("version") == "2.0");
        const auto bytes = read(bin);
        bin += 8;
        CHECK(bytes == file.size() - bin);
        CHECK(doc.at("buffers") == Json::array({{{"byteLength", bytes}}}));

        end = 0;
        auto padding = [&](std::size_t next) {
            CHECK(next >= end && next - end < 4 && next % 4 == 0);
            while (end < next) CHECK(file.at(bin + end++) == 0);
        };
        for (const auto& view : doc.at("bufferViews")) {
            CHECK(view.at("buffer") == 0);
            padding(view.at("byteOffset").get<std::size_t>());
            auto size = view.at("byteLength").get<std::size_t>();
            CHECK(size > 0 && size <= bytes - end);
            end += size;
        }
        padding(bytes);
        for (const auto& acc : doc.at("accessors")) {
            const auto& view = doc.at("bufferViews").at(acc.at("bufferView").get<std::size_t>());
            int type = acc.at("componentType");
            CHECK(type == 5121 || type == 5123 || type == 5125 || type == 5126);
            int width = type == 5121 ? 1 : type == 5123 ? 2 : 4;
            const auto& shape = acc.at("type");
            CHECK(shape == "SCALAR" || shape == "VEC3" || shape == "VEC4");
            int components = shape == "VEC3" ? 3 : shape == "VEC4" ? 4 : 1;
            CHECK(view.at("target") == (components == 1 ? 34963 : 34962));
            CHECK(acc.value("byteOffset", 0) == 0);
            auto count = acc.at("count").get<std::size_t>() * components;
            CHECK(view.at("byteLength") == count * width);
            auto start = bin + view.at("byteOffset").get<std::size_t>();
            auto& values = data.emplace_back();
            values.reserve(count);
            for (std::size_t j = 0; j < count; ++j) {
                auto raw = read(start + j * width, width);
                values.push_back(type == 5126 ? std::bit_cast<float>(raw) : double(raw));
            }
        }
    }

    const Json& primitive(std::size_t i = 0) const {
        return doc.at("meshes").at(i).at("primitives").at(0);
    }
};

Model fixture() {
    Model model;
    model.name = "Lamp \xf0\x9f\xaa\x94";
    model.materials = {{"steel", {"#800AFF", 0.9, 0.2, 0.8}}, {"black", {"#000000", 0, 1, 0}}};
    Part board{"Board", "steel", {{1, -2, 3}, {4.3, -2, 3}, {1, 5, 3}},
               {{0, 0, 1}, {0, 0, 1}, {0, 0, 2}}, {0, 1, 2}};
    model.parts = {board, board, board};
    auto& base = model.parts[1];
    base.name = "Base";
    base.material = "black";
    for (auto& p : base.positions)
        for (double& v : p) v -= 5;
    model.parts[2].name = "Cover";
    model.triangles = 3;
    return model;
}

void checkScene() {
    const auto model = fixture();
    auto glb = exportGLB(model);
    CHECK(glb == exportGLB(model));
    const Decoded file(glb);
    const auto& doc = file.doc;
    CHECK(doc.at("scene") == 0 && doc.at("scenes").size() == 1);
    CHECK(doc.at("scenes")[0].at("name") == model.name);
    CHECK(doc.at("scenes")[0].at("nodes") == Json::array({0, 1, 2}));
    CHECK(doc.at("nodes").size() == 3 && doc.at("meshes").size() == 3);
    CHECK(doc.at("materials").size() == 2);
    const auto& steel = doc.at("materials")[0].at("pbrMetallicRoughness");
    auto rgb = steel.at("baseColorFactor").get<std::array<double, 4>>();
    CHECK(std::abs(rgb[0] - 0.2158605001) < 1e-9);
    CHECK(std::abs(rgb[1] - 10.0 / 255 / 12.92) < 1e-9);
    CHECK(rgb[2] == 1 && rgb[3] == 1);
    CHECK(steel.at("metallicFactor") == 0.9 && steel.at("roughnessFactor") == 0.2);
    const auto& black = doc.at("materials")[1].at("pbrMetallicRoughness");
    CHECK(black.at("baseColorFactor") == Json::array({0, 0, 0, 1}));
    CHECK(black.at("metallicFactor") == 0 && black.at("roughnessFactor") == 1);
    const auto& acc = doc.at("accessors");
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const auto& part = model.parts[i];
        const auto& node = doc.at("nodes")[i];
        const auto& prim = file.primitive(i);
        CHECK(node.at("mesh") == i && node.at("name") == part.name);
        CHECK(doc.at("meshes")[i].at("name") == part.name && prim.at("mode") == 4);
        CHECK(doc.at("materials").at(prim.at("material").get<std::size_t>()).at("name") == part.material);
        const auto& attr = prim.at("attributes");
        std::size_t pos = attr.at("POSITION"), norm = attr.at("NORMAL"), color = attr.at("COLOR_0");
        std::size_t index = prim.at("indices");
        CHECK(acc.at(pos).at("componentType") == 5126 && acc.at(norm).at("componentType") == 5126);
        CHECK(acc.at(color).at("normalized") == true && acc.at(color).at("type") == "VEC4");
        CHECK(acc.at(color).at("componentType") == 5121 && acc.at(index).at("componentType") == 5123);
        CHECK(file.data.at(index) == std::vector<double>{0, 1, 2});
        CHECK(file.data.at(norm) == std::vector<double>{0, 0, 1, 0, 0, 1, 0, 0, 1});
        auto pivot = node.at("translation").get<Vec>();
        Bounds local;
        for (std::size_t j = 0; j < part.positions.size(); ++j) {
            Vec value;
            for (int k = 0; k < 3; ++k) {
                value[k] = file.data.at(pos).at(j * 3 + k);
                CHECK(std::abs(value[k] + pivot[k] - part.positions[j][k]) < 1e-6);
                int expected = i == 1 ? 255 : std::array{230, 197, 214}[j];
                CHECK(file.data.at(color).at(j * 4 + k) == expected);
            }
            CHECK(file.data.at(color).at(j * 4 + 3) == 255);
            local.include(value);
        }
        CHECK(acc.at(pos).at("min") == Json(local.min) && acc.at(pos).at("max") == Json(local.max));
        for (int k = 0; k < 3; ++k) CHECK(std::abs(local.min[k] + local.max[k]) < 1e-6);
    }
    // Reference values from the JS implementation, including negative ties and wrapping.
    CHECK(vertexShade({-0.00005, 0.00005, -0.00015}, 1) == 224);
    CHECK(vertexShade({-0.00015, -0.00025, 0.00035}, 1) == 234);
    CHECK(vertexShade({1e20, -1e20, 0}, 1) == 234);
    CHECK(vertexShade({214748.3648, -214748.3649, 0}, 1) == 193);
    CHECK(vertexShade({0.000049999999999999996, 0, 0}, 1) == 255);
    CHECK(vertexShade({1, -2, 3}, 0) == 255);
}

void checkPrecision() {
    auto model = fixture();
    model.parts.resize(1);
    auto& part = model.parts[0];
    auto triangle = [&](Vec b, Vec c) {
        part.positions = {{0, 0, 0}, b, c};
        exportGLB(model, 1);
    };
    constexpr double e = 0x1p-27;
    rejects([&] { triangle({1e-5, 0, 0}, {1000, 1, 0}); }, "LOD 1, part \"Board\", triangle 1 collapses");
    rejects([&] { triangle({5 * e, 3 * e, 0}, {1, 1, 0}); }, "collapses");
    rejects([&] { triangle({5 * e, 3 * e, 0}, {1, 0.75, 0}); }, "orientation");
    rejects([&] { triangle({1, 0, 0}, {2, 0, 0}); }, "degenerate");
    part.positions = {{999, 999, 0}, {999 + 1e-7, 999, 0}, {999, 999 + 1e-7, 0}};
    const Decoded small(exportGLB(model));
    const auto& p = small.data.at(small.primitive().at("attributes").at("POSITION").get<std::size_t>());
    CHECK(p[3] > p[0] && p[7] > p[1]);

    for (std::uint32_t last : {65534u, 65535u, 65536u}) {
        part.positions.assign(last + 1, Vec{});
        part.positions[1][0] = part.positions[last][1] = 1;
        part.normals.assign(last + 1, Vec{0, 0, 1});
        part.indices = {0, 1, last};
        const Decoded file(exportGLB(model));
        std::size_t id = file.primitive().at("indices");
        const auto& acc = file.doc.at("accessors").at(id);
        CHECK(acc.at("componentType") == (last == 65534 ? 5123 : 5125));
        CHECK(acc.at("min") == Json::array({0}) && acc.at("max") == Json::array({last}));
        CHECK(file.data.at(id) == std::vector<double>{0, 1, double(last)});
    }
}

void checkInvalid() {
    auto invalid = [](auto change, std::string_view error = "GLB:") {
        auto m = fixture();
        change(m.parts[0]);
        rejects([&] { exportGLB(m); }, error);
    };
    invalid([](Part& p) { p.name = "Base"; }, "Duplicate part name");
    invalid([](Part& p) { p.name.clear(); });
    invalid([](Part& p) { p.material = "missing"; });
    invalid([](Part& p) { p.positions.clear(); });
    invalid([](Part& p) { p.positions[0][0] = NAN; });
    invalid([](Part& p) { p.positions[0][0] = 1e45; });
    invalid([](Part& p) { p.normals.clear(); });
    invalid([](Part& p) { p.normals[2] = {}; });
    invalid([](Part& p) { p.normals[0][1] = INFINITY; });
    invalid([](Part& p) { p.indices.clear(); });
    invalid([](Part& p) { p.indices.pop_back(); });
    invalid([](Part& p) { p.indices[2] = 3; });
    invalid([](Part& p) { p.indices[2] = UINT32_MAX; });
    invalid([](Part& p) { p.indices.resize((maxTriangles + 1) * 3); });
    for (auto material : {Material{"#gfffff"}, Material{"#000000", 1.1},
                          Material{"#000000", 0, -1}, Material{"#000000", 0, 0, NAN}}) {
        auto m = fixture();
        m.materials["steel"] = material;
        rejects([&] { exportGLB(m); }, "GLB:");
    }
    auto m = fixture();
    m.parts[0].name = "Caf\xc3\xa9";
    m.parts[1].name = "Cafe\xcc\x81";
    rejects([&] { exportGLB(m); }, "Duplicate part name");
}

void checkBudgets() {
    auto m = fixture();
    auto part = m.parts.front();
    m.parts.clear();
    rejects([&] { exportGLB(m); }, "GLB:");
    m.parts.resize(maxParts + 1, part);
    rejects([&] { exportGLB(m); }, "GLB:");
    m.parts.pop_back();
    for (std::size_t i = 0; i < m.parts.size(); ++i) {
        auto& p = m.parts[i];
        p.name = "Part " + std::to_string(i);
        for (int j = 1; j < (i % 2 ? 313 : 312); ++j) p.indices.insert(p.indices.end(), {0, 1, 2});
    }
    CHECK(Decoded(exportGLB(m)).doc.at("nodes").size() == maxParts);
    auto& indices = m.parts.back().indices;
    indices.insert(indices.end(), {0, 1, 2});
    rejects([&] { exportGLB(m); }, "80000 triangles");
}
} // namespace

void testGLB() {
    checkScene();
    checkPrecision();
    checkInvalid();
    checkBudgets();
}
