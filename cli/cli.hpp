#pragma once

#include <filesystem>
#include <string>

namespace asset {

struct Model;
void renderPreview(const Model& model, const std::filesystem::path& output);
void runOpenSCAD(const std::filesystem::path& input, const std::filesystem::path& output);
std::string convert(const std::filesystem::path& input, const std::filesystem::path& output, bool png);

} // namespace asset
