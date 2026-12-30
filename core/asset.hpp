#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace asset {

using Json = nlohmann::ordered_json;
using Vec = std::array<double, 3>;
using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t maxTriangles = 80000;
constexpr std::size_t maxVertices = 3 * maxTriangles;
constexpr std::size_t maxParts = 256;
constexpr std::size_t maxInputBytes = 16 * 1024 * 1024;
constexpr double maxCoordinate = 1000;

struct Bounds {
    static constexpr double inf = std::numeric_limits<double>::infinity();
    Vec min{inf, inf, inf}, max{-inf, -inf, -inf};
    void include(const Vec& point) {
        for (int i = 0; i < 3; ++i) {
            min[i] = std::min(min[i], point[i]);
            max[i] = std::max(max[i], point[i]);
        }
    }
};

struct Material {
    std::string color;
    double metallic = 0, roughness = 0.6, wear = 0;
};

struct Part {
    std::string name, material;
    std::vector<Vec> positions, normals;
    std::vector<std::uint32_t> indices;
};

struct Model {
    std::string name;
    std::map<std::string, Material> materials;
    std::vector<Part> parts;
    std::size_t triangles = 0;
    Bounds bounds;
    bool hasLod = false;
};

inline Vec difference(const Vec& a, const Vec& b) {
    return {a[0]-b[0], a[1]-b[1], a[2]-b[2]};
}

inline Vec cross(const Vec& a, const Vec& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}

inline double dot(const Vec& a, const Vec& b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

inline Vec faceNormal(const Vec& a, const Vec& b, const Vec& c) {
    return cross(difference(b, a), difference(c, a));
}

bool validName(std::string_view value);
std::string normalizeName(const std::string& value);
bool validColor(std::string_view value);
std::array<std::uint8_t, 3> parseColor(std::string_view value);
Json readProject(std::string_view text);
std::string serialize(const Json& project);
std::string nameFromFile(const std::filesystem::path& path);
Json readOFF(std::string_view text);
Json fromOFF(std::string_view text, const std::string& name = "Imported model");
Model generate(const Json& scene, int level = 0);
std::uint8_t vertexShade(const Vec& position, double wear);
Bytes exportGLB(const Model& model, int level = 0);

} // namespace asset
