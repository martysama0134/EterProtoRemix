#include "Subprocess.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <stdexcept>
#include <thread>
#include <utility>

namespace eterproto::app {
namespace {

std::wstring Widen(std::string_view text)
{
    if (text.empty())
        return {};
    const auto size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

// This process's environment with env applied, as a CreateProcessW block (NAME=value\0...\0\0).
std::wstring EnvironmentBlock(const std::vector<std::pair<std::string, std::string>>& env)
{
    if (env.empty())
        return {};
    std::vector<std::wstring> entries;
    if (auto* const strings = GetEnvironmentStringsW())
    {
        for (const auto* entry = strings; *entry; entry += wcslen(entry) + 1)
            entries.emplace_back(entry);
        FreeEnvironmentStringsW(strings);
    }
    for (const auto& [name, value] : env)
    {
        const auto prefix = Widen(name) + L"=";
        std::erase_if(entries, [&](const std::wstring& entry) { return _wcsnicmp(entry.c_str(), prefix.c_str(), prefix.size()) == 0; });
        entries.push_back(prefix + Widen(value));
    }
    std::sort(entries.begin(), entries.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    std::wstring block;
    for (const auto& entry : entries)
        block += entry + L'\0';
    return block + L'\0';
}

class Handle
{
public:
    Handle() = default;
    explicit Handle(HANDLE handle)
        : handle_(handle)
    {
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { Close(); }

    void Close()
    {
        if (handle_ && handle_ != INVALID_HANDLE_VALUE)
            CloseHandle(handle_);
        handle_ = nullptr;
    }

    HANDLE Get() const { return handle_; }

    HANDLE* Out()
    {
        Close();
        return &handle_;
    }

private:
    HANDLE handle_ = nullptr;
};

void MakePipe(Handle& read, Handle& write, bool childReads)
{
    SECURITY_ATTRIBUTES attributes{ sizeof(attributes), nullptr, TRUE };
    if (!CreatePipe(read.Out(), write.Out(), &attributes, 0))
        throw std::runtime_error("CreatePipe failed");
    SetHandleInformation(childReads ? write.Get() : read.Get(), HANDLE_FLAG_INHERIT, 0);
}

std::string Drain(HANDLE pipe)
{
    std::string text;
    char buffer[65536];
    DWORD read = 0;
    while (ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) && read > 0)
        text.append(buffer, read);
    return text;
}

}

std::string QuoteWindowsArg(std::string_view arg)
{
    if (!arg.empty() && arg.find_first_of(" \t\"") == std::string_view::npos)
        return std::string(arg);
    std::string quoted = "\"";
    std::size_t backslashes = 0;
    for (const auto c : arg)
    {
        if (c == '\\')
        {
            ++backslashes;
            continue;
        }
        quoted.append(c == '"' ? backslashes * 2 + 1 : backslashes, '\\');
        backslashes = 0;
        quoted += c;
    }
    quoted.append(backslashes * 2, '\\');
    quoted += '"';
    return quoted;
}

std::string QuotePosixArg(std::string_view arg)
{
    std::string quoted = "'";
    for (const auto c : arg)
    {
        if (c == '\'')
            quoted += "'\\''";
        else
            quoted += c;
    }
    quoted += '\'';
    return quoted;
}

std::filesystem::path ExecutablePath()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length < buffer.size())
        {
            buffer.resize(length);
            return buffer;
        }
        buffer.resize(buffer.size() * 2);
    }
}

std::filesystem::path ExecutableDir()
{
    return ExecutablePath().parent_path();
}

ProcessResult RunProcess(const std::vector<std::string>& argv, std::string_view input, const std::vector<std::pair<std::string, std::string>>& env)
{
    if (argv.empty())
        throw std::invalid_argument("empty command");

    std::string commandLine;
    for (const auto& arg : argv)
    {
        if (!commandLine.empty())
            commandLine += ' ';
        commandLine += QuoteWindowsArg(arg);
    }

    Handle inRead;
    Handle inWrite;
    Handle outRead;
    Handle outWrite;
    Handle errRead;
    Handle errWrite;
    MakePipe(inRead, inWrite, true);
    MakePipe(outRead, outWrite, false);
    MakePipe(errRead, errWrite, false);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = inRead.Get();
    startup.hStdOutput = outWrite.Get();
    startup.hStdError = errWrite.Get();

    PROCESS_INFORMATION info{};
    auto wide = Widen(commandLine);
    auto block = EnvironmentBlock(env);
    if (!CreateProcessW(nullptr, wide.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, env.empty() ? nullptr : block.data(), nullptr, &startup, &info))
        throw std::runtime_error("cannot start " + argv.front());
    const Handle process(info.hProcess);
    const Handle thread(info.hThread);
    inRead.Close();
    outWrite.Close();
    errWrite.Close();

    ProcessResult result;
    std::thread outReader([&] { result.out = Drain(outRead.Get()); });
    std::thread errReader([&] { result.err = Drain(errRead.Get()); });

    std::size_t offset = 0;
    while (offset < input.size())
    {
        DWORD written = 0;
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(input.size() - offset, 1 << 20));
        if (!WriteFile(inWrite.Get(), input.data() + offset, chunk, &written, nullptr))
            break;
        offset += written;
    }
    inWrite.Close();

    outReader.join();
    errReader.join();
    WaitForSingleObject(process.Get(), INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process.Get(), &code);
    result.exitCode = static_cast<int>(code);
    return result;
}

}
