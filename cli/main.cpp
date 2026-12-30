#include "cli.hpp"

#include <iostream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {
// Leave the caller's code page alone. Redirected streams carry UTF-8 bytes.
void printLine(std::ostream& stream, const std::string& text) {
#ifdef _WIN32
    HANDLE output = GetStdHandle(&stream == &std::cerr ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(output, &mode)) {
        int length = static_cast<int>(text.size());
        std::wstring wide(length, L'\0');
        int used = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, wide.data(), length);
        wide.resize(used);
        wide += L"\r\n";
        DWORD written;
        if (WriteConsoleW(output, wide.data(), static_cast<DWORD>(wide.size()), &written, nullptr))
            return;
    }
#endif
    stream << text << '\n';
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    namespace fs = std::filesystem;
    constexpr auto usage = "Usage: asset-pipeline <input> <output> [--png]\n";
    if (argc == 1 || (argc == 2 && (fs::path(argv[1]) == "-h" || fs::path(argv[1]) == "--help"))) {
        std::cout << usage
                  << "  <input>   JSON project, OFF mesh or OpenSCAD file\n"
                  << "  <output>  New directory for the GLB, project and manifest\n"
                  << "  --png     Render a 900 x 900 preview\n";
        return 0;
    }
    if (argc < 3 || argc > 4 || fs::path(argv[2]).u8string().starts_with(u8"--") ||
        (argc == 4 && fs::path(argv[3]) != "--png")) {
        std::cerr << usage;
        return 1;
    }
    printLine(std::cout, asset::convert(argv[1], argv[2], argc == 4));
    return 0;
} catch (const std::exception& e) {
    printLine(std::cerr, e.what());
    return 1;
}
