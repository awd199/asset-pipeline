#include <cstdio>
#include <string>
#include <string_view>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Exercise both Windows launchers on runners where OpenSCAD is not installed.
int wmain(int argc, wchar_t** argv) {
    if (argc != 5 || std::wstring_view(argv[1]) != L"--hardwarnings" ||
        std::wstring_view(argv[2]) != L"-o") return 2;
    if (std::wstring_view(argv[0]).ends_with(L"local.exe")) {
        // CP1252 bytes from OpenSCAD 2021.01, or UTF-8 on other locales.
        std::fputs(GetACP() == 1252 ? "R\xe1" "dio a\xe7\xe3o.scad, line 1"
                                   : "Rádio ação.scad, line 1", stderr);
    } else if (std::wstring_view(argv[0]).ends_with(L".com")) {
        std::puts("syntax error on line 1");
    } else {
        // Both streams exceed the pipe capacity. stderr must win, without a partial character.
        std::puts(std::string(128 * 1024, 'x').c_str());
        std::string detail;
        for (int i = 0; i < 32768; ++i) detail += "á日";
        std::fputs(detail.c_str(), stderr);
    }
    return 1;
}
