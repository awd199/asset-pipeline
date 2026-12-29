#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <zlib.h>

namespace preview {

namespace fs = std::filesystem;
using Byte = std::uint8_t;
constexpr int maxTriangles = 80'000;

struct Vec3 {
    float x = 0, y = 0, z = 0;

    float operator[](int axis) const { return axis == 0 ? x : axis == 1 ? y : z; }
    Vec3 operator+(Vec3 v) const { return {x + v.x, y + v.y, z + v.z}; }
    Vec3 operator-(Vec3 v) const { return {x - v.x, y - v.y, z - v.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator*(Vec3 v) const { return {x * v.x, y * v.y, z * v.z}; }
};

inline Vec3 splat(float x) { return {x, x, x}; }

inline Vec3 minimum(Vec3 a, Vec3 b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}

inline Vec3 maximum(Vec3 a, Vec3 b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }

inline Vec3 normalize(Vec3 v) {
    return v * (1.0f / std::sqrt(std::max(1e-24f, dot(v, v))));
}

struct Material {
    Vec3 base;
    float metallic, roughness;
};

struct Triangle {
    Material material;
    Vec3 points[3], normals[3];
    float colorFactors[3];
    Vec3 edge1, edge2;

    Vec3 normal(Vec3 weights) const {
        Vec3 n = normals[0] * weights.x + normals[1] * weights.y + normals[2] * weights.z;
        return normalize(dot(n, n) > 1e-12f ? n : cross(edge1, edge2));
    }

    Vec3 color(Vec3 weights) const {
        // GLB COLOR_0 carries a linear grayscale multiplier at each vertex.
        return material.base * (colorFactors[0] * weights.x + colorFactors[1] * weights.y +
                                colorFactors[2] * weights.z);
    }
};

// Reads the whitespace-separated MESH2 format written by src/render.js.
class MeshReader {
    std::ifstream stream;
    std::string field;

    std::string_view token() {
        stream.width(95);
        if (!(stream >> field)) throw std::runtime_error("Incomplete mesh");
        int next = stream.peek();
        if (next != std::char_traits<char>::eof() && !std::isspace(next))
            throw std::runtime_error("Field too long");
        return field;
    }

    float linearChannel() {
        float x = factor();
        return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
    }

public:
    explicit MeshReader(const fs::path& path) : stream(path, std::ios::binary) {
        if (!stream) throw std::runtime_error("Cannot read mesh");
        if (token() != "MESH2") throw std::runtime_error("Unknown mesh format");
    }

    template<class T>
    T number(T minimum, T maximum) {
        auto s = token();
        T value{};
        const char* end = s.data() + s.size();
        auto result = std::from_chars(s.data(), end, value);
        if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(value) ||
            value < minimum || value > maximum) {
            throw std::runtime_error("Invalid or out-of-range number in mesh");
        }
        return value;
    }

    float factor() { return static_cast<float>(number(0.0, 1.0)); }

    Material material() {
        return {{linearChannel(), linearChannel(), linearChannel()}, factor(), factor()};
    }

    Vec3 normal() {
        Vec3 n{number(-1.01f, 1.01f), number(-1.01f, 1.01f), number(-1.01f, 1.01f)};
        if (std::abs(length(n) - 1) > 0.01f) throw std::runtime_error("Expected unit normal");
        return normalize(n);
    }

    void finish() {
        stream >> std::ws;
        if (stream.bad() || !stream.eof()) throw std::runtime_error("Trailing data in mesh");
    }
};

struct Node {
    Vec3 lower = splat(1e8f), upper = splat(-1e8f);
    int left = -1, right = -1;
    int start = 0, end = 0;

    bool intersects(Vec3 origin, Vec3 inverse, float distance) const {
        Vec3 a = (lower - origin) * inverse;
        Vec3 b = (upper - origin) * inverse;
        Vec3 nearPoint = minimum(a, b);
        Vec3 farPoint = maximum(a, b);
        float entry = std::max({0.0f, nearPoint.x, nearPoint.y, nearPoint.z});
        float exit = std::min({distance, farPoint.x, farPoint.y, farPoint.z});
        return entry <= exit;
    }
};

struct Hit {
    float distance;
    int triangle = -1;
    Vec3 weights{};
};

// Triangles centered on the origin, scaled to a unit cube and indexed by a median-split BVH.
class Scene {
    std::vector<int> order;
    std::vector<Node> nodes;

    int buildTree(int start, int end) {
        int root = static_cast<int>(nodes.size());
        nodes.emplace_back();
        Node node;
        for (int i = start; i < end; ++i) {
            for (Vec3 p : triangles[order[i]].points) {
                node.lower = minimum(node.lower, p);
                node.upper = maximum(node.upper, p);
            }
        }
        node.lower = node.lower - splat(0.000005f);
        node.upper = node.upper + splat(0.000005f);

        if (end - start <= 6) {
            node.start = start;
            node.end = end;
        } else {
            Vec3 size = node.upper - node.lower;
            int axis = size.x >= size.y && size.x >= size.z ? 0 : (size.y > size.z ? 1 : 2);
            auto centroidSum = [&](int index) {
                const auto& p = triangles[index].points;
                return p[0][axis] + p[1][axis] + p[2][axis];
            };
            int middle = (start + end) / 2;
            std::nth_element(order.begin() + start, order.begin() + middle, order.begin() + end,
                             [&](int a, int b) { return centroidSum(a) < centroidSum(b); });
            node.left = buildTree(start, middle);
            node.right = buildTree(middle, end);
        }
        nodes[root] = node;
        return root;
    }

public:
    std::vector<Triangle> triangles;
    Vec3 dimensions;

    explicit Scene(const fs::path& path) {
        MeshReader reader(path);
        int count = reader.number(1, maxTriangles);
        triangles.resize(count);

        // Center in double precision before scaling to render space.
        using Point = std::array<double, 3>;
        std::vector<std::array<Point, 3>> points(count);
        constexpr double limit = 1e12;
        Point lower{limit, limit, limit}, upper{-limit, -limit, -limit};
        for (int i = 0; i < count; ++i) {
            Triangle& triangle = triangles[i];
            triangle.material = reader.material();
            for (int j = 0; j < 3; ++j) {
                for (int axis = 0; axis < 3; ++axis) {
                    double value = reader.number(-limit, limit);
                    points[i][j][axis] = value;
                    lower[axis] = std::min(lower[axis], value);
                    upper[axis] = std::max(upper[axis], value);
                }
                triangle.normals[j] = reader.normal();
                triangle.colorFactors[j] = reader.factor();
            }
        }
        reader.finish();

        double side = std::max({upper[0] - lower[0], upper[1] - lower[1], upper[2] - lower[2]});
        if (side <= 0) throw std::runtime_error("Mesh has zero extent");
        auto toRenderSpace = [&](const Point& p) {
            auto coord = [&](int k) {
                return float((p[k] - lower[k]) / side - 0.5 * ((upper[k] - lower[k]) / side));
            };
            return Vec3{coord(0), coord(1), coord(2)};
        };
        dimensions = toRenderSpace(upper) * 2;
        for (int i = 0; i < count; ++i) {
            Triangle& triangle = triangles[i];
            auto& vertices = triangle.points;
            for (int j = 0; j < 3; ++j) vertices[j] = toRenderSpace(points[i][j]);
            triangle.edge1 = vertices[1] - vertices[0];
            triangle.edge2 = vertices[2] - vertices[0];
            if (length(cross(triangle.edge1, triangle.edge2)) > 1e-11f) order.push_back(i);
        }
        if (order.empty()) throw std::runtime_error("Mesh has no valid triangles");
        buildTree(0, static_cast<int>(order.size()));
    }

    // Return the closest hit, or the first one found when only occlusion matters.
    template<bool anyHit = false>
    Hit ray(Vec3 origin, Vec3 direction, float maxDistance = 100) const {
        Vec3 inverse{1.0f / (direction.x + 1e-21f),
                     1.0f / (direction.y + 1e-21f),
                     1.0f / (direction.z + 1e-21f)};
        // A median split bounds the tree depth well below 64 for maxTriangles.
        int stack[64] = {0};
        int depth = 1;
        Hit hit{maxDistance};
        while (depth > 0) {
            const Node& node = nodes[stack[--depth]];
            if (!node.intersects(origin, inverse, hit.distance)) continue;
            if (node.left != -1) {
                stack[depth++] = node.left;
                stack[depth++] = node.right;
                continue;
            }
            for (int i = node.start; i < node.end; ++i) {
                // Moller-Trumbore intersection.
                const Triangle& triangle = triangles[order[i]];
                Vec3 p = cross(direction, triangle.edge2);
                float det = dot(triangle.edge1, p);
                if (std::abs(det) < 1e-11f) continue;
                Vec3 offset = origin - triangle.points[0];
                float u = dot(offset, p) / det;
                if (u < 0 || u > 1) continue;
                Vec3 q = cross(offset, triangle.edge1);
                float v = dot(direction, q) / det;
                if (v < 0 || u + v > 1) continue;
                float distance = dot(triangle.edge2, q) / det;
                if (distance > 0.00003f && distance < hit.distance) {
                    hit = {distance, order[i], {1 - u - v, u, v}};
                    if (anyHit) return hit;
                }
            }
        }
        return hit;
    }
};

inline void writePNG(const fs::path& file, int width, int height, const std::vector<Byte>& rgb) {
    std::ofstream output(file, std::ios::binary);
    if (!output) throw std::runtime_error("Cannot open output file");

    auto writeUint32 = [&](unsigned value) {
        for (int i = 3; i >= 0; --i) output.put(char(value >> (8 * i)));
    };
    auto writeChunk = [&](const char* type, const Byte* data, unsigned size) {
        writeUint32(size);
        output.write(type, 4);
        auto crc = crc32(0, reinterpret_cast<const Byte*>(type), 4);
        if (size) {
            output.write(reinterpret_cast<const char*>(data), size);
            crc = crc32(crc, data, size);
        }
        writeUint32(crc);
    };

    writeUint32(0x89504e47);
    writeUint32(0x0d0a1a0a);
    Byte header[] = {0, 0, Byte(width >> 8), Byte(width), 0, 0, Byte(height >> 8), Byte(height),
                     8, 2, 0, 0, 0};
    writeChunk("IHDR", header, sizeof(header));

    // The PNG Sub filter stores each byte relative to the preceding pixel.
    int stride = width * 3;
    std::vector<Byte> rows((stride + 1) * height);
    for (int y = 0; y < height; ++y) {
        int offset = y * (stride + 1);
        rows[offset] = 1;
        for (int x = 0; x < stride; ++x) {
            int i = y * stride + x;
            rows[offset + 1 + x] = rgb[i] - (x >= 3 ? rgb[i - 3] : 0);
        }
    }
    uLongf size = compressBound(rows.size());
    std::vector<Byte> compressed(size);
    if (compress2(compressed.data(), &size, rows.data(), rows.size(), 3) != Z_OK)
        throw std::runtime_error("Failed to compress PNG data");
    writeChunk("IDAT", compressed.data(), size);
    writeChunk("IEND", nullptr, 0);
    output.close();
    if (!output) throw std::runtime_error("Failed to write PNG");
}

} // namespace preview
