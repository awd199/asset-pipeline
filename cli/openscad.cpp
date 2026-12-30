#include "cli.hpp"

#include <cstdlib>
#include <stdexcept>
#ifdef _WIN32
#include <algorithm>
#include <memory>
#include <string_view>
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <chrono>
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
extern char** environ;
#endif

namespace asset {
namespace fs = std::filesystem;

constexpr auto missing = "OpenSCAD not found. Install it or set OPENSCAD to the executable path.";
constexpr auto timeout = "OpenSCAD timed out after 60 seconds.";

#ifdef _WIN32
namespace {

struct Close {
    void operator()(HANDLE h) const { CloseHandle(h); }
};
using Handle = std::unique_ptr<void, Close>;

fs::path onPath(const fs::path& name) {
    const auto* path = _wgetenv(L"PATH");
    if (!path || !*path) return {};
    DWORD size = SearchPathW(path, name.c_str(), nullptr, 0, nullptr, nullptr);
    if (!size) return {};
    std::wstring found(size, L'\0');
    DWORD count = SearchPathW(path, name.c_str(), nullptr, size, found.data(), nullptr);
    if (!count || count >= size) return {};
    found.resize(count);
    return found;
}

fs::path openSCADProgram() {
    const auto* configured = _wgetenv(L"OPENSCAD");
    if (configured && *configured) {
        if (std::wstring_view(configured).find(L'"') != std::wstring_view::npos)
            throw std::runtime_error("Invalid OPENSCAD path. Specify the executable without quotes or arguments.");
        fs::path program(configured);
        if (program.has_parent_path()) return fs::absolute(program);
        if (auto file = onPath(program); !file.empty()) return file;
        if (!program.has_extension()) {
            for (auto suffix : {L".com", L".exe"})
                if (auto file = onPath(program.native() + suffix); !file.empty()) return file;
        }
        throw std::runtime_error(missing);
    }

    // The .com launcher forwards the command-line diagnostics from OpenSCAD.
    for (auto name : {L"openscad.com", L"openscad.exe"}) {
        auto installed = fs::path(L"C:/Program Files/OpenSCAD") / name;
        std::error_code ec;
        if (fs::is_regular_file(installed, ec)) return installed;
        if (auto file = onPath(name); !file.empty()) return file;
    }
    throw std::runtime_error(missing);
}

class Diagnostics {
    static constexpr std::size_t limit = 1200;
    Handle reader;
    std::string text;

    static std::string_view prefix(std::string_view message) {
        // Count UTF-8 code points so the last multibyte character stays complete.
        std::size_t characters = 0;
        for (std::size_t i = 0; i < message.size(); ++i)
            if ((message[i] & 0xc0) != 0x80 && ++characters > limit)
                return message.substr(0, i);
        return message;
    }

public:
    Handle writer;

    explicit Diagnostics(SECURITY_ATTRIBUTES& inherit) {
        HANDLE r, w;
        if (!CreatePipe(&r, &w, &inherit, 0))
            throw std::runtime_error("Cannot capture OpenSCAD errors.");
        reader.reset(r);
        writer.reset(w);
        if (!SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0))
            throw std::runtime_error("Cannot configure the OpenSCAD pipe.");
        text.reserve(4 * limit);
    }

    // Continue draining after the limit so a verbose child cannot block on a full pipe.
    bool drain() {
        DWORD ready = 0, count = 0;
        if (!PeekNamedPipe(reader.get(), nullptr, 0, nullptr, &ready, nullptr) || !ready) return false;
        char bytes[4096];
        if (!ReadFile(reader.get(), bytes, std::min<DWORD>(ready, sizeof(bytes)), &count, nullptr) ||
            !count) return false;
        text.append(bytes, std::min<std::size_t>(count, 4 * limit - text.size()));
        return true;
    }

    std::string detail() {
        while (text.size() < 4 * limit && drain()) {}
        std::erase(text, '\r');
        auto start = text.find_first_not_of(" \t\n");
        if (start == text.npos) return {};
        auto bytes = std::string_view(text).substr(start, text.find_last_not_of(" \t\n") + 1 - start);
        auto part = prefix(bytes);
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, part.data(), part.size(), nullptr, 0))
            return std::string(part);

        // Older OpenSCAD builds report paths in the system ANSI code page.
        std::wstring wide(bytes.size(), L'\0');
        int n = MultiByteToWideChar(CP_ACP, 0, bytes.data(), bytes.size(), wide.data(), wide.size());
        std::string utf8(3 * n, '\0');
        int used = WideCharToMultiByte(CP_UTF8, 0, wide.data(), n, utf8.data(), utf8.size(), nullptr, nullptr);
        utf8.resize(used);
        return std::string(prefix(utf8));
    }
};

} // namespace
#endif

// Launch directly, without interpreting file names as shell commands.
void runOpenSCAD(const fs::path& input, const fs::path& output) {
#ifdef _WIN32
    const auto program = openSCADProgram();
    auto command = L"\"" + program.native() + L"\" --hardwarnings -o \"" +
                   output.native() + L"\" \"" + input.native() + L"\"";
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    // Some releases of openscad.com forward the executable's stderr to stdout.
    Diagnostics errors(inherit), messages(inherit);
    auto nullDevice = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  &inherit, OPEN_EXISTING, 0, nullptr);
    if (nullDevice == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open the null device.");
    Handle sink(nullDevice);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = sink.get();
    startup.hStdOutput = messages.writer.get();
    startup.hStdError = errors.writer.get();
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &child)) {
        auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            throw std::runtime_error(missing);
        throw std::runtime_error("Cannot start OpenSCAD. Windows error " + std::to_string(error) + ".");
    }
    Handle process(child.hProcess);
    CloseHandle(child.hThread);
    errors.writer.reset();
    messages.writer.reset();
    auto deadline = GetTickCount64() + 60000;
    DWORD result;
    do {
        bool received = errors.drain();
        received |= messages.drain();
        result = WaitForSingleObject(process.get(), received ? 0 : 10);
    } while (result == WAIT_TIMEOUT && GetTickCount64() < deadline);
    if (result != WAIT_OBJECT_0) {
        TerminateProcess(process.get(), 1);
        WaitForSingleObject(process.get(), 5000);
        throw std::runtime_error(result == WAIT_TIMEOUT ? timeout : "Cannot wait for OpenSCAD.");
    }
    DWORD status;
    if (!GetExitCodeProcess(process.get(), &status) || status != 0) {
        auto detail = errors.detail();
        if (detail.empty()) detail = messages.detail();
        if (detail.empty()) throw std::runtime_error("OpenSCAD failed.");
        throw std::runtime_error("OpenSCAD failed: " + detail);
    }
#else
    const char* configured = std::getenv("OPENSCAD");
    std::string program = configured && *configured ? configured : "openscad";
    auto in = input.string(), out = output.string();
    char warnings[] = "--hardwarnings", flag[] = "-o";
    char* args[] = {program.data(), warnings, flag, out.data(), in.data(), nullptr};
    pid_t pid;
    const int error = posix_spawnp(&pid, program.c_str(), nullptr, nullptr, args, environ);
    if (error) throw std::runtime_error(error == ENOENT ? missing : "Cannot start OpenSCAD.");

    using namespace std::chrono;
    auto deadline = steady_clock::now() + seconds(60);
    int status;
    for (;;) {
        auto done = waitpid(pid, &status, WNOHANG);
        if (done == pid) break;
        if (done < 0 && errno != EINTR) throw std::runtime_error("Cannot wait for OpenSCAD.");
        if (steady_clock::now() >= deadline) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            throw std::runtime_error(timeout);
        }
        std::this_thread::sleep_for(milliseconds(20));
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status)) throw std::runtime_error("OpenSCAD failed.");
#endif
}

} // namespace asset
