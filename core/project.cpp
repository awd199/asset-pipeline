#include "asset.hpp"

#include <utf8proc.h>
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <set>
#include <stdexcept>

namespace asset {
namespace {

bool reserved(std::string_view name) {
    static constexpr std::string_view names[] = {
        ".", "prototype", "constructor", "__proto__", "toString", "valueOf", "toLocaleString",
        "hasOwnProperty", "isPrototypeOf", "propertyIsEnumerable", "__defineGetter__",
        "__defineSetter__", "__lookupGetter__", "__lookupSetter__"
    };
    return name.empty() || std::find(std::begin(names), std::end(names), name) != std::end(names);
}

bool allowed(utf8proc_int32_t cp) {
    auto type = utf8proc_category(cp);
    return (type >= UTF8PROC_CATEGORY_LU && type <= UTF8PROC_CATEGORY_NO) ||
           (cp < 128 && std::string_view(" _.()-").find(char(cp)) != std::string_view::npos);
}

// Version 1 counts the name limit in UTF-16 units, including on Unix.
template<class F>
bool visitName(std::string_view text, F accept) {
    int units = 0;
    while (!text.empty()) {
        utf8proc_int32_t cp;
        auto n = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data()),
                                  text.size(), &cp);
        if (n <= 0) return false;
        units += cp > 0xffff ? 2 : 1;
        if (units > 80 || !accept(cp, text.substr(0, n))) return false;
        text.remove_prefix(n);
    }
    return true;
}

int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

} // namespace

bool validName(std::string_view value) {
    return !reserved(value) && value.front() != ' ' && value.back() != ' ' &&
           value.find("..") == std::string_view::npos &&
           visitName(value, [](auto cp, auto) { return allowed(cp); });
}

std::string normalizeName(const std::string& value) {
    std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> normalized(
        utf8proc_NFC(reinterpret_cast<const utf8proc_uint8_t*>(value.c_str())), std::free);
    if (!normalized) throw std::runtime_error("Cannot normalize name");
    return reinterpret_cast<const char*>(normalized.get());
}

std::string nameFromFile(const std::filesystem::path& path) {
    auto stem = path.stem().u8string();
    std::string name;
    visitName({reinterpret_cast<const char*>(stem.data()), stem.size()}, [&](auto cp, auto bytes) {
        if (!allowed(cp) || cp == ' ') {
            if (!name.empty() && name.back() != ' ') name += ' ';
        } else if (cp != '.' || name.empty() || name.back() != '.') {
            name += bytes;
        }
        return true;
    });
    if (!name.empty() && name.back() == ' ') name.pop_back();
    return reserved(name) ? "Imported model" : name;
}

bool validColor(std::string_view value) {
    return value.size() == 7 && value[0] == '#' &&
           std::all_of(value.begin() + 1, value.end(), [](char c) { return hex(c) >= 0; });
}

std::array<std::uint8_t, 3> parseColor(std::string_view value) {
    if (!validColor(value)) throw std::runtime_error("Invalid #RRGGBB color");
    std::array<std::uint8_t, 3> rgb;
    for (int i = 0; i < 3; ++i) rgb[i] = 16 * hex(value[1+2*i]) + hex(value[2+2*i]);
    return rgb;
}

Json readProject(std::string_view text) {
    if (text.size() > maxInputBytes) throw std::runtime_error("Projects must not exceed 16 MiB.");
    if (text.find('\0') != text.npos) throw std::runtime_error("Invalid NUL in project.");
    using Event = Json::parse_event_t;
    std::vector<std::set<std::string>> frames;
    // Check decoded keys before the DOM can overwrite an earlier value.
    return Json::parse(text, [&](int depth, Event event, Json& token) {
        if (event == Event::object_start || event == Event::array_start) {
            if (depth >= 20) throw std::runtime_error("Project nesting exceeds 20 levels.");
            frames.emplace_back();
        } else if (event == Event::key) {
            const auto& key = token.get_ref<const std::string&>();
            if (!frames.back().insert(key).second)
                throw std::runtime_error("Duplicate JSON key: " + key.substr(0, 80));
            // No schema object is wider than the material table. Bound ordered-map lookups.
            if (frames.back().size() > 64)
                throw std::runtime_error("Project objects may contain at most 64 fields.");
        } else if (event == Event::object_end || event == Event::array_end) {
            frames.pop_back();
        }
        return true;
    });
}

std::string serialize(const Json& project) {
    // Keep one material or part per line, even for dense indexed meshes.
    auto rows = [](const Json& items) {
        std::string result;
        for (const auto& [key, value] : items.items()) {
            if (!result.empty()) result += ",\n";
            result += "    ";
            if (items.is_object()) result += Json(key).dump() + ": ";
            result += value.dump();
        }
        return result;
    };
    auto text = "{\n  \"version\": 1,\n  \"name\": " + project.at("name").dump() +
                ",\n  \"materials\": {\n" + rows(project.at("materials")) +
                "\n  },\n  \"parts\": [\n" + rows(project.at("parts")) + "\n  ]\n}\n";
    if (text.size() <= maxInputBytes) return text;
    text = project.dump();
    if (text.size() > maxInputBytes)
        throw std::runtime_error("Generated JSON exceeds 16 MiB. Simplify the mesh so it can be reopened.");
    if (text.size() < maxInputBytes) text += '\n';
    return text;
}

} // namespace asset
