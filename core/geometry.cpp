#include "asset.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace asset {
namespace {

using Materials = std::map<std::string, Material>;
using Index = std::uint32_t;
using Matrix = std::array<Vec, 3>;
using std::numbers::pi;

// UCRT's double sin(pi/4) can cross a wear-grid rounding boundary. Evaluate
// the angle at extended precision where available, then store a double.
double sine(double angle) { return static_cast<double>(std::sin(static_cast<long double>(angle))); }
double cosine(double angle) { return static_cast<double>(std::cos(static_cast<long double>(angle))); }

[[noreturn]] void fail(const std::string& path, const std::string& reason) {
    throw std::runtime_error(path + ": " + reason);
}

const Json& field(const Json& object, const char* key) {
    static const Json missing = nullptr;
    const auto it = object.find(key);
    return it == object.end() ? missing : *it;
}

void fields(const Json& object, const std::string& path, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object()) fail(path, "expected a JSON object");
    for (auto it = object.begin(); it != object.end(); ++it)
        if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end())
            fail(path + "." + it.key().substr(0, 80), "unknown field");
}

const std::string& name(const Json& value, const std::string& path) {
    if (!value.is_string() || !validName(value.get_ref<const std::string&>()))
        fail(path, "invalid name (use 1 to 80 characters, no paths or special symbols)");
    return value.get_ref<const std::string&>();
}

std::string element(const std::string& path, std::size_t i) {
    return path + "[" + std::to_string(i) + "]";
}

double number(const Json& value, const std::string& path, double low, double high,
              std::size_t index = std::string::npos) {
    if (value.is_number()) {
        const double n = value.get<double>();
        if (std::isfinite(n) && n >= low && n <= high) return n;
    }
    fail(index == std::string::npos ? path : element(path, index),
         "expected a finite number between " + Json(low).dump() + " and " + Json(high).dump());
}

Vec vector3(const Json& value, const std::string& path, double low, double high) {
    if (!value.is_array() || value.size() != 3) fail(path, "expected an [x,y,z] vector");
    Vec result{};
    for (int i = 0; i < 3; ++i) result[i] = number(value[i], path, low, high, i);
    return result;
}

Materials readMaterials(const Json& input) {
    if (!input.is_object()) fail("$.materials", "expected a JSON object");
    if (input.empty() || input.size() > 64) fail("$.materials", "use 1 to 64 materials");
    Materials result;
    for (const auto& [key, mat] : input.items()) {
        if (!validName(key)) fail("$.materials", "invalid name");
        const auto path = "$.materials." + key;
        fields(mat, path, {"color", "metallic", "roughness", "wear"});
        const auto& color = field(mat, "color");
        if (!color.is_string() || !validColor(color.get_ref<const std::string&>()))
            fail(path + ".color", "expected a #rrggbb color");
        Material m{color.get<std::string>()};
        if (mat.contains("metallic")) m.metallic = number(mat.at("metallic"), path + ".metallic", 0, 1);
        if (mat.contains("roughness")) m.roughness = number(mat.at("roughness"), path + ".roughness", 0, 1);
        if (mat.contains("wear")) m.wear = number(mat.at("wear"), path + ".wear", 0, 1);
        result.emplace(key, std::move(m));
    }
    return result;
}

struct Detail {
    int n = 0, steps = 0, bands = 0;
    std::size_t triangles = 0, vertices = 0;
};

struct Spec {
    std::string name, material, shape;
    Vec position{}, rotation{}, size{};
    double bevel = 0;
    std::array<Detail, 2> levels{};
    std::vector<Vec> positions;
    std::vector<Index> indices;
};

void readMesh(Spec& spec, const Json& part, const std::string& path) {
    const auto& p = field(part, "positions");
    const auto& ids = field(part, "indices");
    const auto posPath = path + ".positions", idxPath = path + ".indices";
    if (!p.is_array() || p.size() < 9 || p.size() > 3 * maxVertices || p.size() % 3)
        fail(posPath, "use 3 to " + std::to_string(maxVertices) + " XYZ vertices");
    if (!ids.is_array() || ids.empty() || ids.size() > 3 * maxTriangles || ids.size() % 3)
        fail(idxPath, "use 1 to " + std::to_string(maxTriangles) + " triangles");
    spec.positions.resize(p.size() / 3);
    for (std::size_t i = 0; i < p.size(); ++i)
        spec.positions[i / 3][i % 3] = number(p[i], posPath, -maxCoordinate, maxCoordinate, i);
    spec.indices.reserve(ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const double id = ids[i].is_number() ? ids[i].get<double>() : -1;
        if (!std::isfinite(id) || id < 0 || id >= spec.positions.size() || std::trunc(id) != id)
            fail(element(idxPath, i), "invalid vertex index");
        spec.indices.push_back(static_cast<Index>(id));
        if (i % 3 == 2) {
            const auto at = [&](std::size_t j) -> const Vec& { return spec.positions[spec.indices[j]]; };
            if (faceNormal(at(i - 2), at(i - 1), at(i)) == Vec{})
                fail(element(idxPath, i - 2), "degenerate face");
        }
    }
    for (auto& lod : spec.levels) {
        lod.triangles = ids.size() / 3;
        lod.vertices = ids.size();
    }
}

Detail subdivisions(const Spec& p, int segments, bool low) {
    Detail d;
    int n = low ? std::min(segments, std::max(8, (segments + 1) / 2)) : segments;
    // Include both extrema on each ellipse axis, even at the coarsest detail.
    if (p.shape != "box" && p.size[0] != p.size[2]) n = 4 * ((n + 3) / 4);
    d.n = n;
    if (p.bevel != 0)
        d.steps = p.shape == "box" ? (low ? (segments + 3) / 4 : (segments + 1) / 2) : (n + 11) / 12;
    d.bands = p.shape == "torus" ? 4 * ((n + 11) / 12) : 2 * ((n + 3) / 4);
    if (p.shape == "box") {
        const int side = 2 * d.steps + 2;
        d.triangles = 12 * (side - 1) * (side - 1);
        d.vertices = 6 * side * side;
    } else if (p.shape == "cylinder") {
        d.triangles = 4 * n * (d.steps + 1);
        d.vertices = 2 * n * (d.steps + 2) + 2;
    } else if (p.shape == "sphere") {
        d.triangles = 2 * n * (d.bands - 1);
        d.vertices = n * (d.bands - 1) + 2;
    } else if (p.shape == "cone") {
        d.triangles = 2 * n;
        d.vertices = 3 * n + 1;
    } else {
        d.triangles = 2 * n * d.bands;
        d.vertices = n * d.bands;
    }
    return d;
}

Spec prepare(const Json& part, const std::string& path, const Materials& materials) {
    Spec p;
    const auto& shape = field(part, "shape");
    if (shape == "mesh")
        fields(part, path, {"name", "material", "shape", "position", "rotation", "positions", "indices"});
    else
        fields(part, path, {"name", "material", "shape", "position", "rotation", "size", "segments", "bevel"});
    p.name = name(field(part, "name"), path + ".name");
    p.material = name(field(part, "material"), path + ".material");
    if (!materials.contains(p.material)) fail(path + ".material", "unknown material");
    if (part.contains("position"))
        p.position = vector3(part.at("position"), path + ".position", -maxCoordinate, maxCoordinate);
    if (part.contains("rotation"))
        p.rotation = vector3(part.at("rotation"), path + ".rotation", -3600, 3600);
    if (shape != "mesh" && shape != "box" && shape != "cylinder" &&
        shape != "sphere" && shape != "cone" && shape != "torus") fail(path + ".shape", "unknown shape");
    p.shape = shape.get<std::string>();
    if (p.shape == "mesh") {
        readMesh(p, part, path);
        return p;
    }
    p.size = vector3(field(part, "size"), path + ".size", 0.001, maxCoordinate);
    const double segments = part.contains("segments") ? number(part.at("segments"), path + ".segments", 3, 128)
                                                       : (p.shape == "box" ? 3 : 32);
    if (std::trunc(segments) != segments) fail(path + ".segments", "expected an integer");
    const double limit = std::min({p.size[0], p.size[1], p.size[2]}) / 2;
    if (part.contains("bevel")) p.bevel = number(part.at("bevel"), path + ".bevel", 0, limit);
    if (p.bevel && p.shape != "box" && p.shape != "cylinder")
        fail(path + ".bevel", "only box and cylinder support bevels");
    if (p.bevel && (p.bevel < 1e-7 || limit - p.bevel < 1e-7))
        fail(path + ".bevel", "allow a 0.0000001 gap between zero, the radius and half the smallest dimension");
    if (p.shape == "torus" && std::min(p.size[0], p.size[2]) - 2 * p.size[1] < 1e-7)
        fail(path + ".size", "twice the cross-section diameter (Y) must be less than both X and Z");
    for (int i = 0; i < 2; ++i) p.levels[i] = subdivisions(p, static_cast<int>(segments), i == 1);
    return p;
}

// Fixed axes, X then Y then Z. Preserve the original order of arithmetic.
Matrix rotationMatrix(const Vec& degrees) {
    const double x = degrees[0] * pi / 180, y = degrees[1] * pi / 180, z = degrees[2] * pi / 180;
    const double a = cosine(x), b = cosine(y), c = cosine(z);
    const double u = sine(x), v = sine(y), w = sine(z);
    return {{{b * c, u * v * c - a * w, a * v * c + u * w},
             {b * w, u * v * w + a * c, a * v * w - u * c},
             {-v, u * b, a * b}}};
}

// Project a grid on each face onto the rectangular core expanded by the bevel.
void box(const Spec& p, const Detail& d, const auto& vertex, std::vector<Index>& indices) {
    Vec core = p.size;
    for (auto& x : core) x = x / 2 - p.bevel;
    const int steps = d.steps, side = 2 * steps + 2;
    const auto slope = [steps](int i) {
        return steps ? (i - steps - (i > steps)) / double(steps) : 0.0;
    };
    for (int axis = 0; axis < 3; ++axis) {
        for (int sign : {-1, 1}) {
            const int u = (axis + (sign > 0 ? 1 : 2)) % 3, v = 3 - axis - u;
            Vec center{}, normal{};
            center[axis] = sign * core[axis];
            normal[axis] = sign;
            for (int j = 0; j < side; ++j) {
                center[v] = j <= steps ? -core[v] : core[v];
                normal[v] = slope(j);
                for (int i = 0; i < side; ++i) {
                    center[u] = i <= steps ? -core[u] : core[u];
                    normal[u] = slope(i);
                    const double r = p.bevel / std::hypot(normal[0], normal[1], normal[2]);
                    Vec point = center;
                    for (int k = 0; k < 3; ++k) point[k] += normal[k] * r;
                    const Index k = vertex(point, normal);
                    if (i && j)
                        indices.insert(indices.end(), {k - side - 1, k - side, k, k - side - 1, k, k - 1});
                }
            }
        }
    }
}

void revolution(const Spec& p, const Detail& d, const auto& vertex, std::vector<Index>& indices) {
    const double rx = p.size[0] / 2, h = p.size[1] / 2, rz = p.size[2] / 2;
    const Index n = d.n;
    const auto ring = [&](const auto& sample) {
        Index first = 0;
        for (Index i = 0; i < n; ++i) {
            const double angle = 2 * pi * i / n;
            const Index k = sample(cosine(angle), sine(angle));
            if (i == 0) first = k;
        }
        return first;
    };
    const auto join = [&](Index a, Index b) {
        for (Index i = 0; i < n; ++i) {
            const Index j = (i + 1) % n;
            indices.insert(indices.end(), {a + i, b + i, b + j, a + i, b + j, a + j});
        }
    };
    const auto fan = [&](Index start, double sign) {
        const Index pole = vertex({0, sign * h, 0}, {0, sign, 0});
        for (Index i = 0; i < n; ++i) {
            Index a = start + i, b = start + (i + 1) % n;
            if (sign > 0) std::swap(a, b);
            indices.insert(indices.end(), {pole, a, b});
        }
    };
    const auto cap = [&](double sign) {
        const auto start = ring([&](double c, double s) {
            return vertex({(rx - p.bevel) * c, sign * h, (rz - p.bevel) * s}, {0, sign, 0});
        });
        fan(start, sign);
    };
    // Tangent cross product gives the correct normal on elliptical rings.
    const auto arc = [&](double radius, double centerY, double angle) {
        const double c = cosine(angle), s = sine(angle);
        const double a = rx - radius + radius * c, b = rz - radius + radius * c;
        return ring([&](double u, double v) {
            return vertex({a * u, centerY + radius * s, b * v},
                          {b * u * c, (b * u * u + a * v * v) * s, a * v * c});
        });
    };
    Index first = 0, last = 0;
    bool started = false;
    const auto append = [&](Index start) {
        if (started) join(last, start);
        else first = start;
        last = start;
        started = true;
    };
    if (p.shape == "sphere") {
        for (int j = 1; j < d.bands; ++j) {
            const double lat = pi * (double(j) / d.bands - 0.5);
            const double c = cosine(lat), s = sine(lat);
            append(ring([&](double u, double v) {
                return vertex({rx * c * u, h * s, rz * c * v}, {c * u / rx, s / h, c * v / rz});
            }));
        }
        fan(first, -1);
        fan(last, 1);
    } else if (p.shape == "torus") {
        for (int j = 0; j < d.bands; ++j) append(arc(h, 0, 2 * pi * j / d.bands));
        join(last, first);
    } else if (p.shape == "cone") {
        cap(-1);
        const Index start = ring([&](double u, double v) {
            return vertex({rx * u, -h, rz * v}, {u / rx, 1 / (2 * h), v / rz});
        });
        for (Index i = 0; i < n; ++i) {
            const double angle = 2 * pi * (i + 0.5) / n;
            const Index tip = vertex({0, h, 0}, {cosine(angle) / rx, 1 / (2 * h), sine(angle) / rz});
            indices.insert(indices.end(), {start + i, tip, start + (i + 1) % n});
        }
    } else {
        cap(-1);
        const int denominator = 2 * std::max(1, d.steps);
        for (double i = -double(d.steps); i <= 0; ++i)
            append(arc(p.bevel, p.bevel - h, i * pi / denominator));
        for (int i = 0; i <= d.steps; ++i)
            append(arc(p.bevel, h - p.bevel, i * pi / denominator));
        cap(1);
    }
}

Part build(const Spec& p, const Detail& d, Bounds& bounds) {
    Part result;
    result.name = p.name;
    result.material = p.material;
    result.positions.reserve(d.vertices);
    result.normals.reserve(d.vertices);
    result.indices.reserve(3 * d.triangles);
    const Matrix m = rotationMatrix(p.rotation);
    const auto vertex = [&](const Vec& point, const Vec& normal) {
        const auto index = static_cast<Index>(result.positions.size());
        const double length = std::hypot(normal[0], normal[1], normal[2]);
        Vec v{}, n{};
        for (int k = 0; k < 3; ++k) {
            v[k] = p.position[k] + m[k][0] * point[0] + m[k][1] * point[1] + m[k][2] * point[2];
            n[k] = dot(m[k], normal) / length;
        }
        result.positions.push_back(v);
        result.normals.push_back(n);
        bounds.include(v);
        return index;
    };
    if (p.shape == "mesh") {
        // Each imported triangle has one flat normal, even at a shared vertex.
        const auto at = [&](std::size_t j) -> const Vec& { return p.positions[p.indices[j]]; };
        for (std::size_t i = 0; i < p.indices.size(); i += 3) {
            const Vec normal = faceNormal(at(i), at(i + 1), at(i + 2));
            for (std::size_t j = i; j < i + 3; ++j)
                result.indices.push_back(vertex(at(j), normal));
        }
    } else if (p.shape == "box") box(p, d, vertex, result.indices);
    else revolution(p, d, vertex, result.indices);
    return result;
}

} // namespace

Model generate(const Json& scene, int level) {
    if (level != 0 && level != 1) fail("level", "use 0 or 1");
    fields(scene, "$", {"version", "name", "materials", "parts"});
    const auto& version = field(scene, "version");
    if (!version.is_number() || version.get<double>() != 1) fail("$.version", "expected version 1");
    Model model;
    model.name = name(field(scene, "name"), "$.name");
    model.materials = readMaterials(field(scene, "materials"));
    const auto& parts = field(scene, "parts");
    if (!parts.is_array() || parts.empty() || parts.size() > maxParts)
        fail("$.parts", "use 1 to " + std::to_string(maxParts) + " parts");

    // Check the entire triangle budget before tessellating any part.
    std::map<std::string, std::string> names;
    std::vector<Spec> specs;
    specs.reserve(parts.size());
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto path = element("$.parts", i);
        const Spec& p = specs.emplace_back(prepare(parts[i], path, model.materials));
        const auto [it, inserted] = names.emplace(normalizeName(p.name), path);
        if (!inserted) fail(path + ".name", "name \"" + p.name + "\" already used in " + it->second + ".name");
        model.triangles += p.levels[level].triangles;
        if (model.triangles > maxTriangles) fail(path, "scene exceeds " + std::to_string(maxTriangles) + " triangles");
        if (p.levels[1].triangles < p.levels[0].triangles) model.hasLod = true;
    }
    model.parts.reserve(specs.size());
    for (const auto& spec : specs) model.parts.push_back(build(spec, spec.levels[level], model.bounds));
    return model;
}

} // namespace asset
