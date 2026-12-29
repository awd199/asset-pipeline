#include "renderer.hpp"

#include <iostream>
#include <iterator>
#include <numbers>

namespace preview {

float saturate(float value) { return std::clamp(value, 0.0f, 1.0f); }

float smoothstep(float low, float high, float value) {
    float t = saturate((value - low) / (high - low));
    return t * t * (3 - 2 * t);
}

Vec3 mix(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }

unsigned hash32(unsigned value) {
    value ^= value >> 16;
    value *= 0x7feb352d;
    value ^= value >> 15;
    value *= 0x846ca68b;
    value ^= value >> 16;
    return value;
}

float random01(unsigned seed) { return (hash32(seed) >> 8) / 16777216.0f; }

struct Camera {
    Vec3 position, forward, right, up;
    float width = 0;

    explicit Camera(Vec3 extent) {
        forward = -normalize({0.60f, 0.43f, 1});
        right = normalize(cross(forward, {0, 1, 0}));
        up = cross(right, forward);
        position = -forward * 4;

        // Fit all eight corners of the centered bounds into the square frame.
        for (int i = 0; i < 8; ++i) {
            Vec3 corner = extent * Vec3{i & 1 ? 0.5f : -0.5f, i & 2 ? 0.5f : -0.5f,
                                        i & 4 ? 0.5f : -0.5f};
            float radius = std::max(std::abs(dot(corner, right)), std::abs(dot(corner, up)));
            float offset = radius / dot(corner - position, forward);
            width = std::max(width, 2.4f * offset);
        }
    }

    Vec3 direction(float u, float v) const {
        return normalize(forward + (right * u + up * v) * width);
    }
};

struct Light {
    Vec3 direction, color;
    float spread, intensity;
};

const Light lights[] = {
    {normalize({-0.65f, 1, 0.72f}), {1, 0.94f, 0.88f}, 0.27f, 1.09f},
    {normalize({1, 0.52f, 0.28f}), {0.83f, 0.90f, 1}, 0.36f, 0.66f},
    {normalize({0.28f, 0.75f, -1}), {0.96f, 0.98f, 1}, 0.24f, 1.25f}
};

Vec3 sampleDirection(Vec3 axis, float spread, unsigned seed) {
    Vec3 tangent = normalize(cross(axis, std::abs(axis.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{0, 0, 1}));
    float angle = 2 * std::numbers::pi_v<float> * random01(seed);
    float radius = spread * std::sqrt(random01(seed + 1));
    Vec3 offset = tangent * std::cos(angle) + cross(axis, tangent) * std::sin(angle);
    return normalize(axis + offset * radius);
}

// Reflections from rectangular panels blur on rough materials.
Vec3 reflection(Vec3 direction, float roughness) {
    Vec3 ambient = mix(splat(0.10f), splat(0.56f), smoothstep(-0.4f, 0.9f, direction.y));
    float blur = 0.02f + roughness * roughness;
    for (const Light& light : lights) {
        Vec3 axis = light.direction;
        float facing = dot(direction, axis);
        if (facing <= 0.001f) continue;
        Vec3 x = normalize(cross(axis, {0, 1, 0}));
        Vec3 y = cross(x, axis);
        float u = std::abs(dot(direction, x)) / facing;
        float v = std::abs(dot(direction, y)) / facing;
        float glow = (1 - smoothstep(0.35f - blur, 0.35f + blur, u)) *
                     (1 - smoothstep(0.78f - blur, 0.78f + blur, v));
        ambient = ambient + light.color * (glow * 3 * light.intensity / (1 + 2 * blur));
    }
    return ambient;
}

Vec3 background(const Scene& scene, const Camera& camera, Vec3 direction, unsigned seed,
                float gradient) {
    float color = 0.57f + 0.15f * gradient;
    if (direction.y < -0.0001f) {
        float height = camera.position.y + scene.dimensions.y * 0.5f - 0.0001f;
        Vec3 point = camera.position - direction * (height / direction.y);
        if (std::abs(point.x) < 1.55f && std::abs(point.z) < 1.55f) {
            for (int i = 0; i < 4; ++i) {
                Vec3 ray = sampleDirection(normalize({-0.32f, 1, 0.29f}), 0.60f, seed + i * 17);
                if (scene.ray<Ray::Occlusion>(point, ray, 1.8f).triangle >= 0) color *= 0.916f;
            }
            Vec3 contactRay = sampleDirection({0, 1, 0}, 1.6f, seed + 91);
            if (scene.ray<Ray::Occlusion>(point, contactRay, 0.085f).triangle >= 0) color *= 0.64f;
        }
    }
    return splat(color);
}

Vec3 trace(const Scene& scene, const Camera& camera, Vec3 direction, unsigned seed, float gradient) {
    Hit hit = scene.ray<Ray::Camera>(camera.position, direction);
    if (hit.triangle < 0) return background(scene, camera, direction, seed, gradient);

    const Triangle& triangle = scene.triangles[hit.triangle];
    Vec3 point = camera.position + direction * hit.distance;
    Vec3 normal = triangle.normal(hit.weights);
    if (dot(normal, direction) > 0) normal = -normal;
    Vec3 base = triangle.color(hit.weights);
    float metallic = triangle.material.metallic;
    float roughness = triangle.material.roughness;

    Vec3 origin = point + normal * 0.00021f;
    Vec3 diffuse = splat(0.24f + 0.09f * normal.y);
    for (unsigned i = 0; i < std::size(lights); ++i) {
        const Light& light = lights[i];
        float cosine = dot(normal, light.direction);
        if (cosine <= 0) continue;
        Vec3 ray = sampleDirection(light.direction, light.spread, seed + 31 * i);
        float shadow = scene.ray<Ray::Occlusion>(origin, ray, 1.8f).triangle >= 0 ? 0.16f : 1.0f;
        diffuse = diffuse + light.color * (cosine * light.intensity * shadow);
    }
    Vec3 f0 = mix(splat(0.04f), base, metallic);
    Vec3 fresnel = mix(f0, splat(1), std::pow(1 - saturate(dot(normal, -direction)), 5.0f));
    Vec3 reflected = direction - normal * (2 * dot(direction, normal));
    float visibility = scene.ray<Ray::Occlusion>(origin, reflected, 0.75f).triangle >= 0 ? 0.29f : 1.0f;
    Vec3 specular = reflection(reflected, roughness) * fresnel * (visibility * (1 - 0.32f * roughness));
    return base * diffuse * (1 - 0.82f * metallic) + specular;
}

// Compress highlights, then convert from linear to sRGB.
Byte encodeChannel(float value) {
    float x = value / (1 + 0.57f * value);
    float srgb = x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1 / 2.4f) - 0.055f;
    return Byte(255 * saturate(srgb) + 0.5f);
}

template<class Char>
int parseSize(const Char* text) {
    int size = 0;
    for (Char c : std::basic_string_view<Char>(text)) {
        if (c < '0' || c > '9' || size > 2048) throw std::runtime_error("Invalid resolution");
        size = size * 10 + (c - '0');
    }
    if (size < 128 || size > 2048)
        throw std::runtime_error("Resolution must be between 128 and 2048 pixels");
    return size;
}

void render(const Scene& scene, const fs::path& output, int side) {
    Camera camera(scene.dimensions);
    std::vector<Byte> pixels(side * side * 3);
    #ifdef _OPENMP
    #pragma omp parallel for schedule(dynamic, 3)
    #endif
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            Vec3 color{};
            for (int i = 0; i < 4; ++i) {
                float u = (x + 0.25f + 0.5f * (i % 2)) / side - 0.5f;
                float v = 0.5f - (y + 0.25f + 0.5f * (i / 2)) / side;
                unsigned seed = hash32((x + y * side) * 4 + i);
                float gradient = 1 - smoothstep(0.01f, 0.52f, u * u + v * v);
                color = color + trace(scene, camera, camera.direction(u, v), seed, gradient);
            }
            int index = 3 * (x + side * y);
            for (int i = 0; i < 3; ++i) pixels[index + i] = encodeChannel(color[i] * 0.25f);
        }
    }
    writePNG(output, side, side, pixels);
}

} // namespace preview

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    namespace fs = std::filesystem;
    if (argc != 4) throw std::runtime_error("Usage: preview <input.mesh> <output.png> <size>");
    int side = preview::parseSize(argv[3]);
    fs::path input(argv[1]), output(argv[2]);
    if (!fs::is_regular_file(input)) throw std::runtime_error("Invalid input file");
    if (fs::exists(output) && (!fs::is_regular_file(output) || fs::equivalent(input, output)))
        throw std::runtime_error("Invalid output file");

    preview::render(preview::Scene(input), output, side);
    std::cout << "PNG " << side << "x" << side << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
}
