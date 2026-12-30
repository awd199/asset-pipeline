#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fstream>
#include <string>

namespace {

// Run the probe in its own hidden console so the caller's code page never changes.
bool launch(const wchar_t* exe, std::wstring args, HANDLE screen = nullptr) {
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    info.dwFlags = screen ? STARTF_USESTDHANDLES : STARTF_USESHOWWINDOW;
    info.wShowWindow = SW_HIDE;
    info.hStdOutput = info.hStdError = screen;
    info.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION child{};
    auto command = L"\"" + std::wstring(exe) + L"\" " + args;
    if (!CreateProcessW(exe, command.data(), nullptr, nullptr, screen != nullptr,
                        screen ? 0 : CREATE_NEW_CONSOLE, nullptr, nullptr, &info, &child))
        return false;
    CloseHandle(child.hThread);
    DWORD status = 1;
    if (WaitForSingleObject(child.hProcess, 15000) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &status);
    else
        TerminateProcess(child.hProcess, 1);
    CloseHandle(child.hProcess);
    return status == 0;
}

bool checkOutput(const wchar_t* cli, unsigned page) {
    if (!SetConsoleOutputCP(page)) return false;
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE screen = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, CONSOLE_TEXTMODE_BUFFER, nullptr);
    if (screen == INVALID_HANDLE_VALUE) return false;
    auto name = L"saída" + std::to_wstring(page);
    auto expected = L"Rádio ação | 12 triangles | " + name;
    std::wstring line(64, L' ');
    DWORD count = 0;
    bool ok = launch(cli, L"input.json " + name, screen) && GetConsoleOutputCP() == page &&
              ReadConsoleOutputCharacterW(screen, line.data(), line.size(), {0, 0}, &count) &&
              line.starts_with(expected);
    if (!ok) {
        std::ofstream log("console-error.txt");
        log << "CP" << page << ", count " << count << ", last error " << GetLastError() << '\n';
        for (wchar_t ch : line) log << std::hex << unsigned(ch) << ' ';
    }
    CloseHandle(screen);
    return ok;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 2) return launch(argv[0], L"--probe \"" + std::wstring(argv[1]) + L"\"") ? 0 : 1;
    DWORD id;
    if (argc != 3 || GetConsoleProcessList(&id, 1) != 1 || id != GetCurrentProcessId()) return 2;
    if (!checkOutput(argv[2], 437)) return 3;
    if (!checkOutput(argv[2], 850)) return 4;
    return 0;
}
