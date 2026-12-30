#include "asset.hpp"
#include "cli.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <fstream>
#include <random>
#include <set>
#include <stdexcept>
#if defined(__linux__) || defined(__APPLE__)
#include <fcntl.h>
#include <stdio.h>
#endif

namespace asset {
namespace fs = std::filesystem;
namespace {

struct Staging {
    fs::path path;

    explicit Staging(fs::path parent) {
        // Stay on the destination filesystem without creating missing parents
        // until all inputs, GLBs and the optional preview have succeeded.
        while (parent.has_relative_path() && !fs::exists(parent))
            parent = parent.parent_path();
        std::random_device random;
        for (int i = 0; i < 10; ++i) {
            path = parent / (".asset-" + std::to_string(random()) + "-" + std::to_string(random()));
            if (fs::create_directory(path)) return;
        }
        throw std::runtime_error("Cannot create a staging directory.");
    }

    ~Staging() {
        std::error_code ignored;
        if (!path.empty()) fs::remove_all(path, ignored);
    }

    void publish(const fs::path& destination) {
        // Prefer an atomic no-replace operation where the filesystem provides it.
#ifdef __linux__
        if (renameat2(AT_FDCWD, path.c_str(), AT_FDCWD, destination.c_str(), RENAME_NOREPLACE)) {
            // WSL's Windows mounts can reject RENAME_NOREPLACE even on a recent kernel.
            if (errno != EINVAL && errno != EOPNOTSUPP && errno != ENOSYS)
                throw std::system_error(errno, std::generic_category(), "Cannot publish output");
            if (fs::exists(fs::symlink_status(destination)))
                throw std::runtime_error("Output directory already exists.");
            fs::rename(path, destination);
        }
#elif defined(__APPLE__)
        if (renamex_np(path.c_str(), destination.c_str(), RENAME_EXCL))
            throw std::system_error(errno, std::generic_category(), "Cannot publish output");
#else
        fs::rename(path, destination);
#endif
        path.clear();
    }
};

std::string read(const fs::path& path) {
    auto size = fs::file_size(path);
    if (size > maxInputBytes) throw std::runtime_error("Input must be a file of up to 16 MiB.");
    std::ifstream stream(path, std::ios::binary);
    std::string text(size, '\0');
    if (!stream.read(text.data(), size) || stream.peek() != std::char_traits<char>::eof() || stream.bad())
        throw std::runtime_error("Cannot read input file.");
    return text;
}

template<class T>
void save(const fs::path& path, const T& data) {
    std::ofstream stream(path, std::ios::binary);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    stream.write(reinterpret_cast<const char*>(data.data()), data.size());
    stream.close();
}

Json writeLevel(const fs::path& directory, const Model& model, int level) {
    auto file = level == 0 ? "model.glb" : "model-low.glb";
    save(directory / file, exportGLB(model, level));
    std::size_t vertices = 0;
    for (const auto& part : model.parts) vertices += part.positions.size();
    return {{"level", level}, {"file", file}, {"triangles", model.triangles}, {"vertices", vertices},
            {"dimensions", difference(model.bounds.max, model.bounds.min)}};
}

} // namespace

std::string convert(const fs::path& input, const fs::path& output, bool png) {
    if (output.empty()) throw std::runtime_error("Expected an output directory.");
    auto dest = fs::absolute(output);
    if (!dest.has_filename()) dest = dest.parent_path();
    if (fs::exists(fs::symlink_status(dest)))
        throw std::runtime_error("Output directory already exists. Choose a new path.");

    auto ext = input.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    if (ext != u8".scad" && ext != u8".json" && ext != u8".off")
        throw std::runtime_error("Expected a JSON, OFF or SCAD file.");
    if (!fs::is_regular_file(input))
        throw std::runtime_error(ext == u8".scad" ? "SCAD file not found." : "Input file not found.");
    if (fs::file_size(input) > maxInputBytes)
        throw std::runtime_error("Input must be a file of up to 16 MiB.");

    Staging staging(dest.parent_path());
    const auto& dir = staging.path;
    Json project;
    if (ext == u8".json") {
        project = readProject(read(input));
    } else {
        const auto off = dir / "source.off";
        if (ext == u8".scad") {
            runOpenSCAD(fs::absolute(input), off);
            if (!fs::is_regular_file(fs::symlink_status(off)) || !fs::file_size(off))
                throw std::runtime_error("OpenSCAD did not generate an OFF file.");
        } else {
            save(off, read(input));
        }
        project = fromOFF(read(off), nameFromFile(input));
    }
    auto model = generate(project);
    save(dir / "project.json", serialize(project));
    auto lods = Json::array({writeLevel(dir, model, 0)});
    if (model.hasLod) lods.push_back(writeLevel(dir, generate(project, 1), 1));
    std::set<std::string> used;
    for (const auto& part : model.parts) used.insert(part.material);
    Json manifest = {{"name", model.name}, {"parts", model.parts.size()},
                     {"materials", used.size()}, {"lods", lods}};
    save(dir / "manifest.json", manifest.dump(2) + '\n');
    if (png) renderPreview(model, dir / "preview.png");
    auto summary = model.name + " | " + std::to_string(model.triangles);
    if (model.hasLod) summary += " / " + lods[1]["triangles"].dump();
    auto path = output.u8string();
    summary += " triangles | ";
    summary.append(reinterpret_cast<const char*>(path.data()), path.size());
    fs::create_directories(dest.parent_path());
    staging.publish(dest);
    return summary;
}

} // namespace asset
