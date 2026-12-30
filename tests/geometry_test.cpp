#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
using namespace asset;

Json part(const std::string& shape, const Json& options = Json::object()) {
    Json result = {{"name", shape}, {"shape", shape}, {"material", "steel"}, {"size", {4, 1, 3}}};
    result.update(options);
    return result;
}

Json scene(Json::initializer_list_t parts) {
    return {{"version", 1}, {"name", "Radio 3D"}, {"materials", {{"steel", {{"color", "#9DAabb"}}}}},
            {"parts", Json::array(parts)}};
}

double length(const Vec& v) {
    return std::hypot(v[0], v[1], v[2]);
}

void checkSolid(const Model& model) {
    Bounds bounds;
    std::size_t triangles = 0;
    for (const auto& p : model.parts) {
        CHECK(p.positions.size() == p.normals.size());
        CHECK(p.indices.size() % 3 == 0);
        for (const auto& v : p.positions) {
            for (double x : v) CHECK(std::isfinite(x));
            bounds.include(v);
        }
        for (const auto& n : p.normals) CHECK(std::abs(length(n) - 1) < 1e-12);
        for (auto id : p.indices) CHECK(id < p.positions.size());
        double volume = 0;
        for (std::size_t i = 0; i < p.indices.size(); i += 3) {
            const auto a = p.indices[i], b = p.indices[i + 1], c = p.indices[i + 2];
            const auto normal = faceNormal(p.positions[a], p.positions[b], p.positions[c]);
            for (auto id : {a, b, c}) CHECK(dot(normal, p.normals[id]) > 0);
            volume += dot(p.positions[a], normal) / 6;
        }
        CHECK(volume > 0);
        triangles += p.indices.size() / 3;
    }
    CHECK(model.bounds.min == bounds.min && model.bounds.max == bounds.max);
    CHECK(model.triangles == triangles);
}

void primitives() {
    const auto input = scene({part("box")});
    const auto box = generate(input);
    const auto& steel = box.materials.at("steel");
    CHECK(steel.color == "#9DAabb" && steel.metallic == 0 && steel.roughness == 0.6 && steel.wear == 0);
    CHECK(box.bounds.min == Vec{-2, -0.5, -1.5} && box.bounds.max == Vec{2, 0.5, 1.5});
    CHECK(box.triangles == 12 && !box.hasLod && !generate(input, 1).hasLod);
    CHECK(input == scene({part("box")}));
    checkSolid(box);

    const auto turned = generate(scene({part("box", {{"rotation", {90, 90, 0}}, {"position", {5, 6, 7}}})}));
    CHECK(length(difference(turned.bounds.min, {4.5, 4.5, 5})) < 1e-12);
    CHECK(length(difference(turned.bounds.max, {5.5, 7.5, 9})) < 1e-12);

    const auto rounded = generate(scene({part("box", {{"bevel", 0.1}}), part("cylinder", {{"bevel", 0.1}})}));
    for (const auto& p : rounded.parts) {
        const auto smooth = [](const Vec& n) {
            for (double x : n) if (std::abs(x) > 0.1 && std::abs(x) < 0.9) return true;
            return false;
        };
        CHECK(std::any_of(p.normals.begin(), p.normals.end(), smooth));
    }
    checkSolid(rounded);
    for (const auto* shape : {"sphere", "cylinder", "cone"})
        checkSolid(generate(scene({part(shape, {{"size", {1, 2, 3}}, {"segments", 3}})})));

    for (int segments : {3, 7, 12, 32, 61}) {
        Json opts = {{"segments", segments}, {"position", {-4, 1, 3}}, {"rotation", {37, -142, 25}}};
        auto rotated = scene({});
        for (const auto* shape : {"box", "cylinder", "sphere", "torus", "cone"})
            rotated["parts"].push_back(part(shape, opts));
        for (const auto* shape : {"box", "cylinder"}) {
            opts["name"] = std::string("rounded ") + shape;
            opts["bevel"] = 0.3;
            rotated["parts"].push_back(part(shape, opts));
        }
        const auto full = generate(rotated), low = generate(rotated, 1);
        checkSolid(full);
        checkSolid(low);
        CHECK(low.triangles < full.triangles && full.hasLod && low.hasLod);
    }
    // Circular rings retain odd subdivision counts; ellipses round up to four.
    const auto circle = scene({part("cone", {{"size", {1, 2, 1}}, {"segments", 9.0}})});
    CHECK(generate(circle).triangles == 18 && generate(circle, 1).triangles == 16);
    CHECK(generate(scene({part("cone", {{"segments", 9}})})).triangles == 24);
}

void projectValidation() {
    rejects([] { generate(scene({part("box"), part("box")})); },
            "$.parts[1].name: name \"box\" already used in $.parts[0].name");
    rejects([] {
        generate(scene({part("box", {{"name", "Caf\xC3\xA9"}}), part("box", {{"name", "Cafe\xCC\x81"}})}));
    }, "already used");
    rejects([] { generate(scene({part("box")}), 2); }, "level");

    const auto reject = [](const auto& change, const std::string& path) {
        auto input = scene({part("box")});
        change(input);
        rejects([&] { generate(input); }, path + ":");
    };
    for (const auto* key : {"version", "name", "materials", "parts"})
        reject([&](Json& s) { s.erase(key); }, std::string("$.") + key);
    for (const auto* key : {"shape", "size", "material", "name"})
        reject([&](Json& s) { s["parts"][0].erase(key); }, std::string("$.parts[0].") + key);
    const Json bad = {{"shape", "pyramid"}, {"size", nullptr}, {"material", "missing"}, {"name", "<script>"},
                      {"segments", 3.5}, {"bevel", 0.5}, {"unknown", true}};
    for (const auto& [key, value] : bad.items())
        reject([&](Json& s) { s["parts"][0][key] = value; }, "$.parts[0]." + key);
    reject([](Json& s) { s["version"] = true; }, "$.version");
    reject([](Json& s) { s["parts"][0] = nullptr; }, "$.parts[0]");
    reject([](Json& s) { s["parts"][0]["size"][2] = std::numeric_limits<double>::quiet_NaN(); },
           "$.parts[0].size[2]");
    reject([](Json& s) { s["parts"][0]["rotation"] = {0, Bounds::inf, 0}; }, "$.parts[0].rotation[1]");
    reject([](Json& s) { s["parts"][0]["position"] = {1001, 0, 0}; }, "$.parts[0].position[0]");
    reject([](Json& s) { s["parts"][0] = part("torus", {{"size", {2, 1, 3}}}); }, "$.parts[0].size");
    reject([](Json& s) { s["parts"][0] = part("sphere", {{"bevel", 0.1}}); }, "$.parts[0].bevel");
    reject([](Json& s) { s["materials"]["steel"]["color"] = "#abc"; }, "$.materials.steel.color");
    reject([](Json& s) { s["materials"]["steel"]["wear"] = -1; }, "$.materials.steel.wear");
    reject([](Json& s) { s["materials"]["steel"]["other"] = 0; }, "$.materials.steel.other");
    reject([](Json& s) { s["materials"] = {{"__proto__", {{"color", "#abcdef"}}}}; }, "$.materials");
    reject([](Json& s) { s["name"] = "../escape"; }, "$.name");
    reject([](Json& s) { s["other"] = nullptr; }, "$.other");
    reject([](Json& s) { s["parts"] = Json::array_t(257); }, "$.parts");
    reject([](Json& s) {
        for (int i = 0; i < 64; ++i) s["materials"]["m" + std::to_string(i)] = Json::object();
    }, "$.materials");
    reject([](Json& s) {
        for (int i = 0; i < 5; ++i)
            s["parts"][i] = part("sphere", {{"name", "sphere " + std::to_string(i)}, {"segments", 128}});
    }, "$.parts[4]");
}

void importedMeshValidation() {
    const Json mesh = {{"shape", "mesh"}, {"material", "steel"}, {"name", "Model"},
                       {"positions", {0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 1, 0}},
                       {"indices", {0, 1, 2, 0, 3, 1}}};
    auto input = scene({mesh});
    const auto flat = generate(input);
    CHECK(flat.triangles == 2 && !flat.hasLod);
    CHECK(flat.parts[0].indices == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5});
    CHECK(flat.parts[0].normals == std::vector<Vec>{{0, 1, 0}, {0, 1, 0}, {0, 1, 0},
                                                   {0, 0, -1}, {0, 0, -1}, {0, 0, -1}});
    CHECK(flat.parts[0].positions == generate(input, 1).parts[0].positions);
    const auto invalid = [&](const char* key, Json value) {
        input["parts"][0] = mesh;
        input["parts"][0][key] = std::move(value);
        rejects([&] { generate(input); }, std::string("$.parts[0].") + key);
    };
    invalid("size", {1, 2, 3});
    invalid("segments", 8);
    invalid("bevel", 0);
    invalid("positions", nullptr);
    invalid("positions", Json::array_t(720003));
    invalid("positions", {0, 0, 0, 1, 0, 0, 0, Bounds::inf, 0});
    invalid("indices", Json::array());
    invalid("indices", {0, 1});
    invalid("indices", {0, 0, 2});
    invalid("indices", {0, 1, -1});
    invalid("indices", {0, 1, 1.5});
    invalid("indices", {0, 1, 4});
    invalid("indices", {0, 1, true});
    invalid("indices", Json::array_t(240003));
    input["parts"][0]["positions"] = {0, 0, 0, 1, 0, 0, 2, 0, 0};
    input["parts"][0]["indices"] = {0, 1, 2};
    rejects([&] { generate(input); }, "$.parts[0].indices[0]: degenerate face");
}
} // namespace

void testGeometry() {
    primitives();
    projectValidation();
    importedMeshValidation();
}
