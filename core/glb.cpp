#include "asset.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <set>
#include <stdexcept>

namespace asset {
namespace {

constexpr int floats = 5126, bytes = 5121, shorts = 5123, ints = 5125;
constexpr int vertices = 34962, elements = 34963;

[[noreturn]] void fail(const std::string& message) {
    throw std::invalid_argument("GLB: " + message);
}

bool blank(const std::string& name) {
    return name.find_first_not_of(" \t\r\n\f\v") == std::string::npos;
}

double factor(double x, std::string_view field) {
    if (!(x >= 0 && x <= 1)) fail(std::string(field) + " outside the range 0 to 1.");
    return x;
}

double linear(std::uint8_t channel) {
    double s = channel / 255.0;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
}

Json pbrMaterial(const std::string& name, const Material& m) {
    if (blank(name) || !validColor(m.color)) fail("Missing material or invalid color for " + name + ".");
    auto [r, g, b] = parseColor(m.color);
    return {{"name", name}, {"pbrMetallicRoughness", {
        {"baseColorFactor", {linear(r), linear(g), linear(b), 1}},
        {"metallicFactor", factor(m.metallic, name + ".metallic")},
        {"roughnessFactor", factor(m.roughness, name + ".roughness")}
    }}};
}

// Math.round breaks ties toward +infinity. Math.imul uses the low 32 bits.
std::uint32_t grid(double coordinate) {
    double x = coordinate * 10000;
    if (!std::isfinite(x)) return 0;
    double rounded = std::floor(x);
    if (x - rounded >= 0.5) ++rounded;
    if (std::abs(rounded) >= 0x1p32) rounded = std::fmod(rounded, 0x1p32);
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(rounded));
}

// GLB stores integer fields and IEEE 754 binary32 components little-endian.
void put(Bytes& out, std::uint32_t value, int width = 4) {
    for (int i = 0; i < width; ++i)
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

void putFloat(Bytes& out, float value) {
    put(out, std::bit_cast<std::uint32_t>(value));
}

Bytes pack(const Json& doc, const Bytes& data) {
    std::string json = doc.dump();
    while (json.size() % 4) json += ' ';
    const std::uint64_t size = 28ull + json.size() + data.size();
    if (size > UINT32_MAX) fail("File exceeds 4 GiB.");
    Bytes out;
    out.reserve(size);
    put(out, 0x46546c67); // glTF
    put(out, 2);
    put(out, size);
    put(out, json.size());
    put(out, 0x4e4f534a); // JSON
    out.insert(out.end(), json.begin(), json.end());
    put(out, data.size());
    put(out, 0x004e4942); // BIN
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

// Compare geometric normals at the stored precision, without an arbitrary area cutoff.
void checkFaces(const Part& part, const std::vector<Vec>& stored, int level) {
    const auto& t = part.indices;
    for (std::size_t i = 0; i < t.size(); i += 3) {
        auto normal = [&](const std::vector<Vec>& p) {
            return faceNormal(p[t[i]], p[t[i + 1]], p[t[i + 2]]);
        };
        Vec before = normal(part.positions), after = normal(stored);
        if (dot(before, after) > 0) continue;
        auto where = "LOD " + std::to_string(level) + ", part \"" + part.name
                   + "\", triangle " + std::to_string(i / 3 + 1);
        if (before == Vec{}) fail(where + " is degenerate before export.");
        fail(where + (after == Vec{} ? " collapses" : " changes orientation") +
             " in float32. Split the part, increase small details or reduce subdivisions.");
    }
}

} // namespace

std::uint8_t vertexShade(const Vec& position, double wear) {
    if (!wear) return 255;
    factor(wear, "wear");
    std::uint32_t h = grid(position[0]) * 73856093u ^ grid(position[1]) * 19349663u
                    ^ grid(position[2]) * 83492791u;
    h = (h ^ (h >> 16)) * 0x45d9f3bu;
    double shade = (h >> 29) / 7.0;
    return static_cast<std::uint8_t>(255 - std::round(72 * wear * shade));
}

Bytes exportGLB(const Model& model, int level) {
    if (blank(model.name)) fail("Missing model name.");
    if (model.parts.empty() || model.parts.size() > maxParts)
        fail("Expected 1 to " + std::to_string(maxParts) + " parts.");

    Json scene = {{"name", model.name}, {"nodes", Json::array()}};
    Json doc = {
        {"asset", {{"version", "2.0"}, {"generator", "asset-pipeline"}}}, {"scene", 0},
        {"scenes", Json::array({scene})}, {"nodes", Json::array()}, {"meshes", Json::array()},
        {"materials", Json::array()}, {"buffers", Json::array()},
        {"bufferViews", Json::array()}, {"accessors", Json::array()}
    };
    Bytes data;
    std::size_t offset = 0, triangles = 0;
    std::map<std::string, std::size_t> used;
    std::set<std::string> names;

    // Each accessor occupies one whole buffer view. Padding belongs to neither view.
    auto accessor = [&](int target, int component, const char* type, std::size_t count,
                        const Json& extra = Json::object()) {
        auto id = doc["accessors"].size();
        doc["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", offset},
                                      {"byteLength", data.size() - offset}, {"target", target}});
        Json acc = {{"bufferView", id}, {"componentType", component}, {"type", type}, {"count", count}};
        acc.update(extra);
        doc["accessors"].push_back(std::move(acc));
        while (data.size() % 4) data.push_back(0);
        offset = data.size();
        return id;
    };

    for (const Part& part : model.parts) {
        const auto& name = part.name;
        const auto& indices = part.indices;
        const auto n = part.positions.size();
        if (!n) fail("Invalid XYZ positions.");
        if (blank(name)) fail("Missing part name.");
        if (!names.insert(normalizeName(name)).second) fail("Duplicate part name: " + name);
        auto found = model.materials.find(part.material);
        if (found == model.materials.end()) fail("Unknown material in " + name + ".");
        const auto& material = found->second;
        auto [it, first] = used.emplace(part.material, used.size());
        if (first) doc["materials"].push_back(pbrMaterial(part.material, material));
        if (part.normals.size() != n) fail("Normal count mismatch in " + name + ".");
        if (indices.empty() || indices.size() % 3) fail("Invalid triangles in " + name + ".");
        triangles += indices.size() / 3;
        if (triangles > maxTriangles) fail("Mesh exceeds " + std::to_string(maxTriangles) + " triangles.");
        const auto [lo, hi] = std::minmax_element(indices.begin(), indices.end());
        if (*hi >= n) fail("Invalid index in " + name + ".");
        if (n > (UINT32_MAX - data.size()) / 28) fail("File exceeds 4 GiB.");

        Bounds world, local;
        Vec pivot;
        for (const auto& p : part.positions) {
            for (double x : p)
                if (!(std::abs(x) <= std::numeric_limits<float>::max())) fail("Invalid position in " + name + ".");
            world.include(p);
        }
        for (int k = 0; k < 3; ++k) pivot[k] = (world.min[k] + world.max[k]) / 2;
        std::vector<Vec> stored(n);
        for (std::size_t i = 0; i < n; ++i) {
            for (int k = 0; k < 3; ++k) {
                float v = static_cast<float>(part.positions[i][k] - pivot[k]);
                stored[i][k] = v;
                putFloat(data, v);
            }
            local.include(stored[i]);
        }
        checkFaces(part, stored, level);
        auto position = accessor(vertices, floats, "VEC3", n, {{"min", local.min}, {"max", local.max}});

        for (const auto& normal : part.normals) {
            double length = std::sqrt(dot(normal, normal));
            if (!(length > 0 && std::isfinite(length))) fail("Invalid normal in " + name + ".");
            for (double x : normal) putFloat(data, static_cast<float>(x / length));
        }
        auto normal = accessor(vertices, floats, "VEC3", n);
        for (const auto& p : part.positions) {
            auto shade = vertexShade(p, material.wear); // Before shifting the pivot.
            data.insert(data.end(), {shade, shade, shade, 255});
        }
        auto color = accessor(vertices, bytes, "VEC4", n, {{"normalized", true}});

        // The maximum unsigned short is reserved for primitive restart.
        bool narrow = *hi < 65535;
        for (auto index : indices) put(data, index, narrow ? 2 : 4);
        auto index = accessor(elements, narrow ? shorts : ints, "SCALAR", indices.size(),
                              {{"min", {*lo}}, {"max", {*hi}}});
        Json attributes = {{"POSITION", position}, {"NORMAL", normal}, {"COLOR_0", color}};
        Json primitive = {{"attributes", attributes}, {"material", it->second}, {"mode", 4}, {"indices", index}};
        auto id = doc["nodes"].size();
        doc["meshes"].push_back({{"name", name}, {"primitives", Json::array({primitive})}});
        doc["scenes"][0]["nodes"].push_back(id);
        doc["nodes"].push_back({{"name", name}, {"mesh", id}, {"translation", pivot}});
    }
    doc["buffers"].push_back({{"byteLength", data.size()}});
    return pack(doc, data);
}

} // namespace asset
