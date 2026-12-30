#include "asset.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <locale>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace asset {
namespace {

using Index = std::uint32_t;
using Triangle = std::array<Index, 3>;

struct Mesh {
    std::vector<Vec> points;
    std::vector<Triangle> faces;
};

double length(const Vec& v) {
    return std::hypot(v[0], v[1], v[2]);
}

class Reader {
    std::string_view remaining;
    std::size_t line = 0;
    std::vector<std::string_view> fields;
    std::istringstream number;

    [[noreturn]] void fail(const std::string& reason) const {
        throw std::runtime_error("OFF, line " + std::to_string(line) + ": " + reason);
    }

    void row(std::size_t limit = 4096) {
        constexpr auto space = " \t\r\v\f";
        fields.clear();
        while (fields.empty() && !remaining.empty()) {
            ++line;
            auto data = remaining.substr(0, remaining.find('\n'));
            if (data.size() > limit) fail("line too long");
            remaining.remove_prefix(std::min(remaining.size(), data.size() + 1));
            data = data.substr(0, data.find('#'));
            auto start = data.find_first_not_of(space);
            while (start != std::string_view::npos) {
                const auto end = data.find_first_of(space, start);
                fields.push_back(data.substr(start, end - start));
                start = data.find_first_not_of(space, end);
            }
        }
    }

    Index integer(std::string_view token, const char* label, Index low, Index high) const {
        Index value{};
        const auto end = token.data() + token.size();
        const auto [ptr, ec] = std::from_chars(token.data(), end, value);
        if (ec != std::errc{} || ptr != end || value < low || value > high)
            fail(std::string(label) + " outside the range " + std::to_string(low) +
                 " to " + std::to_string(high));
        return value;
    }

    // Classic decimal syntax also works on libc++ without floating-point from_chars.
    double decimal(std::string_view token) {
        // Some streams accept hexadecimal inputs such as 0xf as a double.
        if (token.find_first_not_of("0123456789+-.eE") != std::string_view::npos)
            return std::numeric_limits<double>::quiet_NaN();
        number.clear();
        number.str(std::string(token));
        double value{};
        if (!(number >> value) || !number.eof() || !std::isfinite(value))
            return std::numeric_limits<double>::quiet_NaN();
        return value;
    }

    double coordinate(std::string_view token) {
        const auto value = decimal(token);
        if (!std::isfinite(value) || std::abs(value) > maxCoordinate)
            fail("invalid coordinate or value outside the allowed range");
        return value;
    }

    bool validColor(std::size_t start) {
        const auto count = fields.size() - start;
        if (count != 3 && count != 4) return false;
        bool normalized = true, bytes = true;
        for (auto i = start; i < fields.size(); ++i) {
            const double c = decimal(fields[i]);
            normalized &= c >= 0 && c <= 1;
            bytes &= c >= 0 && c <= 255 && std::trunc(c) == c;
        }
        return normalized || bytes;
    }

    void triangulate(Mesh& mesh, std::vector<Index>& ring) const {
        const auto& p = mesh.points;
        const auto n = ring.size();
        // Choose the same fan origin regardless of the original numbering.
        const auto pivot = std::min_element(ring.begin(), ring.end(),
            [&](Index a, Index b) { return p[a] < p[b]; });
        std::rotate(ring.begin(), pivot, ring.end());
        std::vector<Vec> v(n);
        Vec normal{};
        double span = 0;
        for (std::size_t i = 1; i < n; ++i) {
            v[i] = difference(p[ring[i]], p[ring[0]]);
            span = std::max(span, length(v[i]));
            const Vec area = cross(v[i-1], v[i]);
            for (int k = 0; k < 3; ++k) normal[k] += area[k];
        }
        const double area = length(normal);
        if (!area) fail("self-intersecting or degenerate face");
        // OpenSCAD rounds coordinates in decimal OFF exports.
        for (const auto& point : v)
            if (std::abs(dot(point, normal)) > span * area * 1e-5) fail("non-planar face");

        // Test corner convexity and monotone fan rays to rule out star polygons.
        auto positive = [&](const Vec& a, const Vec& b) { return dot(cross(a, b), normal) > 0; };
        for (std::size_t i = 0; i < n; ++i) {
            const auto& prev = v[(i + n - 1) % n];
            const auto& cur = v[i];
            const auto& next = v[(i + 1) % n];
            if (!positive(difference(cur, prev), difference(next, cur)) ||
                (i >= 2 && (!positive(v[1], cur) || !positive(prev, cur))))
                fail("concave, self-intersecting or degenerate face. Use strictly convex planar faces");
        }
        for (std::size_t i = 2; i < n; ++i)
            mesh.faces.push_back({ring[0], ring[i-1], ring[i]});
    }

public:
    explicit Reader(std::string_view text) : remaining(text) {
        if (text.size() > maxInputBytes) throw std::runtime_error("OFF: expected at most 16 MiB of text");
        if (remaining.starts_with("\xef\xbb\xbf")) remaining.remove_prefix(3);
        number.imbue(std::locale::classic());
    }

    Mesh read() {
        row();
        if (!fields.empty() && fields.front() == "COFF") fail("COFF vertex colors are not supported");
        if (fields.empty() || fields.front() != "OFF") fail("missing OFF signature");
        fields.erase(fields.begin());
        if (fields.empty()) row();
        if (fields.size() != 3) fail("expected vertex, face and edge counts");
        const auto vertices = integer(fields[0], "vertex count", 3, maxVertices);
        const auto faces = integer(fields[1], "face count", 1, maxTriangles);
        integer(fields[2], "edge count", 0, 3 * maxTriangles);
        Mesh mesh;
        mesh.points.reserve(vertices);
        mesh.faces.reserve(faces);
        for (Index i = 0; i < vertices; ++i) {
            row();
            if (fields.size() != 3) fail("expected three coordinates for vertex " + std::to_string(i));
            const double x = coordinate(fields[0]), y = coordinate(fields[1]), z = coordinate(fields[2]);
            mesh.points.push_back({x, z, y == 0 ? 0 : -y});
        }
        std::vector<Index> ids;
        for (Index i = 0; i < faces; ++i) {
            row(1024 * 1024);
            if (fields.empty()) fail("missing face " + std::to_string(i));
            const auto n = integer(fields[0], "vertices on face", 3, vertices);
            if (fields.size() < n + 1) fail("incorrect number of indices on face " + std::to_string(i));
            if (fields.size() > n + 1 && !validColor(n + 1))
                fail("invalid face color on face " + std::to_string(i) + ". Expected RGB or RGBA");
            if (mesh.faces.size() + (n - 2) + (faces - i - 1) > maxTriangles)
                fail("mesh exceeds " + std::to_string(maxTriangles) + " triangles");
            ids.resize(n);
            for (Index j = 0; j < n; ++j) ids[j] = integer(fields[j+1], "index", 0, vertices - 1);
            if (n > 3) {
                triangulate(mesh, ids);
            } else {
                const auto& p = mesh.points;
                if (!length(faceNormal(p[ids[0]], p[ids[1]], p[ids[2]])))
                    fail("degenerate face " + std::to_string(i));
                mesh.faces.push_back({ids[0], ids[1], ids[2]});
            }
        }
        row();
        if (!fields.empty()) fail("trailing data after the last face");
        return mesh;
    }
};

void sortMesh(Mesh& mesh) {
    const auto count = mesh.points.size();
    std::vector<Index> order(count), map(count), rank(count);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
        [&](Index a, Index b) { return mesh.points[a] < mesh.points[b]; });
    std::vector<Vec> sorted(count);
    for (Index i = 0; i < count; ++i) {
        map[order[i]] = i;
        sorted[i] = mesh.points[order[i]];
        for (double& v : sorted[i]) if (v == 0) v = 0; // Canonicalize negative zero.
        rank[i] = i && sorted[i] == sorted[i-1] ? rank[i-1] : i;
    }
    mesh.points.swap(sorted);
    for (auto& face : mesh.faces) {
        for (auto& id : face) id = map[id];
        std::rotate(face.begin(), std::min_element(face.begin(), face.end()), face.end());
    }
    auto key = [&](const Triangle& t) { return Triangle{rank[t[0]], rank[t[1]], rank[t[2]]}; };
    std::stable_sort(mesh.faces.begin(), mesh.faces.end(),
        [&](const Triangle& a, const Triangle& b) { return key(a) < key(b); });

    // Keep coincident vertices separate and number each group in order of first use.
    auto next = rank;
    std::vector<Index> ids(count, count);
    for (auto& face : mesh.faces) {
        for (auto& id : face) {
            if (ids[id] == count) ids[id] = next[rank[id]]++;
            id = ids[id];
        }
    }
}

template<class T>
Json flatten(const std::vector<T>& triples) {
    Json::array_t result;
    result.reserve(triples.size() * 3);
    for (const auto& triple : triples)
        for (const auto value : triple) result.emplace_back(value);
    return result;
}

Json part(const Mesh& mesh) {
    Json result = {{"name", "Model"}, {"material", "Base"}, {"shape", "mesh"}};
    result["positions"] = flatten(mesh.points);
    result["indices"] = flatten(mesh.faces);
    return result;
}

} // namespace

Json readOFF(std::string_view text) {
    return part(Reader(text).read());
}

Json fromOFF(std::string_view text, const std::string& name) {
    auto mesh = Reader(text).read();
    sortMesh(mesh);
    Json base = {{"color", "#dfa33d"}, {"metallic", 0.52}, {"roughness", 0.33}, {"wear", 0.14}};
    Json project = {{"version", 1}, {"name", name}, {"materials", {{"Base", base}}}};
    project["parts"] = Json::array();
    project["parts"].push_back(part(mesh));
    return project;
}

} // namespace asset
