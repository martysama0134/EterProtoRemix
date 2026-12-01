// Script steps, one per line; '#' starts a comment line. Coordinates are client pixels, the same as
// the screenshot's. Paths are relative to the script's folder.
//
//   key ctrl+shift+s     a key with optional ctrl/shift/alt: a-z, 0-9, f1-f12, enter, escape, tab, space,
//                        backspace, delete, insert, up, down, left, right, home, end, pageup, pagedown
//   type some text       UTF-8 text typed into the focused field
//   clip some\ttext      puts text on the clipboard (\t a tab, \n a line break); the run has its own clipboard
//   click X Y            left click; also dclick (double), rclick (right) and move
//   click shift X Y      a click with ctrl / shift / alt held (ctrl+shift too)
//   scroll N             mouse wheel steps, positive is up
//   size W H             the window's client area resized to W x H (narrow or short windows)
//   frames N             render N frames
//   wait MS              let real time pass (frames keep running)
//   shot out.png         PNG of the next frame
//   exec COMMAND         run a command line hidden (cmd /c) and wait; a non-zero exit fails the run
//   pick PATH            the answer of the next folder or file dialog (it is not shown)
//   drop PATH            a file or folder dropped on the window
//   close                the window's close button (the unsaved-changes prompt still applies)
#include "Automation.h"
#include "App.h"

#include <eterproto/File.h>

#include <imgui.h>

#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>
#include <thread>

namespace eterproto::gui {
namespace {

using Microsoft::WRL::ComPtr;

// The clipboard of a scripted run.
std::string& RunClipboard()
{
    static std::string text;
    return text;
}

// Frames each input step waits, so ImGui's event queue can spread presses and releases over frames.
constexpr int kSettleFrames = 4;
// A script that runs this long is stuck (about 5 minutes at full speed with 5 ms pauses).
constexpr std::size_t kMaxFrames = 60000;

std::string Lower(std::string text)
{
    for (auto& c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string Trim(const std::string& text)
{
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return {};
    return text.substr(begin, text.find_last_not_of(" \t\r\n") - begin + 1);
}

std::filesystem::path FromUtf8(const std::string& text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::optional<long long> Number(const std::string& text)
{
    long long value = 0;
    const auto* const end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc() || ptr != end)
        return std::nullopt;
    return value;
}

std::optional<int> KeyNamed(const std::string& name)
{
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z')
        return ImGuiKey_A + (name[0] - 'a');
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9')
        return ImGuiKey_0 + (name[0] - '0');
    if (name.size() >= 2 && name[0] == 'f')
        if (const auto n = Number(name.substr(1)); n && *n >= 1 && *n <= 12)
            return ImGuiKey_F1 + static_cast<int>(*n - 1);
    static const std::pair<const char*, ImGuiKey> kNamed[] = {
        { "enter", ImGuiKey_Enter }, { "escape", ImGuiKey_Escape }, { "tab", ImGuiKey_Tab }, { "space", ImGuiKey_Space },
        { "backspace", ImGuiKey_Backspace }, { "delete", ImGuiKey_Delete }, { "insert", ImGuiKey_Insert },
        { "up", ImGuiKey_UpArrow }, { "down", ImGuiKey_DownArrow }, { "left", ImGuiKey_LeftArrow }, { "right", ImGuiKey_RightArrow },
        { "home", ImGuiKey_Home }, { "end", ImGuiKey_End }, { "pageup", ImGuiKey_PageUp }, { "pagedown", ImGuiKey_PageDown },
    };
    for (const auto& [text, key] : kNamed)
        if (name == text)
            return key;
    return std::nullopt;
}

// Copies the back buffer (R8G8B8A8) to a 24-bit PNG.
void SaveBackBuffer(IDXGISwapChain* swapChain, ID3D11Device* device, ID3D11DeviceContext* context, const std::filesystem::path& path)
{
    ComPtr<ID3D11Texture2D> back;
    if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&back))))
        throw std::runtime_error("no back buffer");
    D3D11_TEXTURE2D_DESC desc{};
    back->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging)))
        throw std::runtime_error("cannot create a staging texture");
    context->CopyResource(staging.Get(), back.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        throw std::runtime_error("cannot read the back buffer");
    const UINT stride = (desc.Width * 3 + 3) & ~3u;
    std::vector<BYTE> pixels(static_cast<std::size_t>(stride) * desc.Height);
    for (UINT y = 0; y < desc.Height; ++y)
    {
        const auto* const in = static_cast<const BYTE*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
        auto* const out = pixels.data() + static_cast<std::size_t>(y) * stride;
        for (UINT x = 0; x < desc.Width; ++x)
        {
            out[x * 3 + 0] = in[x * 4 + 2];
            out[x * 3 + 1] = in[x * 4 + 1];
            out[x * 3 + 2] = in[x * 4 + 0];
        }
    }
    context->Unmap(staging.Get(), 0);

    std::error_code ignored;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ignored);
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    auto format = GUID_WICPixelFormat24bppBGR;
    const auto ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        && SUCCEEDED(factory->CreateStream(&stream))
        && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
        && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
        && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
        && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr))
        && SUCCEEDED(frame->Initialize(nullptr))
        && SUCCEEDED(frame->SetSize(desc.Width, desc.Height))
        && SUCCEEDED(frame->SetPixelFormat(&format)) && format == GUID_WICPixelFormat24bppBGR
        && SUCCEEDED(frame->WritePixels(desc.Height, stride, static_cast<UINT>(pixels.size()), pixels.data()))
        && SUCCEEDED(frame->Commit())
        && SUCCEEDED(encoder->Commit());
    if (!ok)
        throw std::runtime_error("cannot write " + PathToUtf8(path));
}

int RunHidden(const std::string& command)
{
    auto line = L"cmd.exe /d /c " + FromUtf8(command).wstring();
    STARTUPINFOW startup{ sizeof(startup) };
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
        throw std::runtime_error("cannot start cmd.exe");
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

}

Automation::Automation(const std::filesystem::path& script)
    : dir_(script.parent_path())
{
    auto logPath = script;
    logPath += L".log";
    log_.open(logPath, std::ios::binary | std::ios::trunc);
    try
    {
        Parse(script);
        Log("script: " + PathToUtf8(script) + " (" + std::to_string(steps_.size()) + " steps)");
    }
    catch (const std::exception& error)
    {
        Fail(error.what());
    }
}

void Automation::Parse(const std::filesystem::path& script)
{
    const auto content = ReadFile(script);
    if (!content)
        throw std::runtime_error("cannot read " + PathToUtf8(script));
    // Notepad and PowerShell may start the file with a UTF-8 byte order mark.
    std::istringstream lines(content->starts_with("\xEF\xBB\xBF") ? content->substr(3) : *content);
    std::string raw;
    std::size_t number = 0;
    while (std::getline(lines, raw))
    {
        ++number;
        const auto text = Trim(raw);
        if (text.empty() || text[0] == '#')
            continue;
        Step step;
        step.line = number;
        step.text = text;
        const auto space = text.find_first_of(" \t");
        step.command = Lower(text.substr(0, space));
        step.rest = space == std::string::npos ? std::string() : Trim(text.substr(space));
        const auto bad = [&](const std::string& why) {
            return std::runtime_error("line " + std::to_string(number) + ": " + why + ": " + text);
        };
        std::istringstream words(step.rest);
        std::vector<std::string> args;
        for (std::string word; words >> word;)
            args.push_back(word);

        if (step.command == "key")
        {
            if (args.size() != 1)
                throw bad("expected one key like ctrl+s");
            std::string part;
            std::istringstream chord(Lower(args[0]));
            std::vector<std::string> parts;
            while (std::getline(chord, part, '+'))
                parts.push_back(part);
            for (std::size_t i = 0; i + 1 < parts.size(); ++i)
            {
                if (parts[i] == "ctrl")
                    step.mods |= ImGuiMod_Ctrl;
                else if (parts[i] == "shift")
                    step.mods |= ImGuiMod_Shift;
                else if (parts[i] == "alt")
                    step.mods |= ImGuiMod_Alt;
                else
                    throw bad("unknown modifier \"" + parts[i] + "\"");
            }
            const auto key = parts.empty() ? std::nullopt : KeyNamed(parts.back());
            if (!key)
                throw bad("unknown key");
            step.key = *key;
        }
        else if (step.command == "click" || step.command == "dclick" || step.command == "rclick" || step.command == "move")
        {
            if (args.size() == 3)
            {
                std::string part;
                std::istringstream chord(Lower(args[0]));
                while (std::getline(chord, part, '+'))
                {
                    if (part == "ctrl")
                        step.mods |= ImGuiMod_Ctrl;
                    else if (part == "shift")
                        step.mods |= ImGuiMod_Shift;
                    else if (part == "alt")
                        step.mods |= ImGuiMod_Alt;
                    else
                        throw bad("unknown modifier \"" + part + "\"");
                }
                args.erase(args.begin());
            }
            const auto x = args.size() == 2 ? Number(args[0]) : std::nullopt;
            const auto y = args.size() == 2 ? Number(args[1]) : std::nullopt;
            if (!x || !y)
                throw bad("expected [ctrl|shift|alt] X Y");
            step.x = static_cast<float>(*x);
            step.y = static_cast<float>(*y);
        }
        else if (step.command == "size")
        {
            const auto w = args.size() == 2 ? Number(args[0]) : std::nullopt;
            const auto h = args.size() == 2 ? Number(args[1]) : std::nullopt;
            if (!w || !h || *w < 200 || *h < 200)
                throw bad("expected W H, each 200 or more");
            step.x = static_cast<float>(*w);
            step.y = static_cast<float>(*h);
        }
        else if (step.command == "scroll" || step.command == "frames" || step.command == "wait")
        {
            const auto n = args.size() == 1 ? Number(args[0]) : std::nullopt;
            if (!n || (step.command != "scroll" && *n < 0))
                throw bad("expected a number");
            step.number = *n;
        }
        else if (step.command == "shot")
        {
            if (step.rest.empty())
                throw bad("expected a file name");
            step.path = dir_ / FromUtf8(step.rest);
        }
        else if (step.command == "pick" || step.command == "drop")
        {
            if (step.rest.empty())
                throw bad("expected a path");
            step.path = dir_ / FromUtf8(step.rest);
        }
        else if (step.command == "type" || step.command == "exec")
        {
            if (step.rest.empty())
                throw bad("expected text");
        }
        else if (step.command == "clip")
        {
            std::string text;
            for (std::size_t i = 0; i < step.rest.size(); ++i)
            {
                if (step.rest[i] == '\\' && i + 1 < step.rest.size() && (step.rest[i + 1] == 't' || step.rest[i + 1] == 'n'))
                    text += step.rest[++i] == 't' ? '\t' : '\n';
                else
                    text += step.rest[i];
            }
            step.rest = std::move(text);
        }
        else if (step.command != "close")
            throw bad("unknown step");
        steps_.push_back(std::move(step));
    }
}

void Automation::BeforeFrame(HWND window)
{
    if (done_)
        return;
    if (++frames_ > kMaxFrames)
    {
        Fail("gave up after " + std::to_string(kMaxFrames) + " frames");
        return;
    }
    // The run's own clipboard: copy and paste in a scenario never touch the user's.
    if (!clipboardSet_)
    {
        clipboardSet_ = true;
        auto& platform = ImGui::GetPlatformIO();
        platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) { RunClipboard() = text ? text : ""; };
        platform.Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* { return RunClipboard().c_str(); };
    }
    // Real time passes between frames so time-based behaviour (double clicks, tooltips) stays plausible.
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (shot_)
        return;
    if (waitFrames_ > 0)
    {
        --waitFrames_;
        return;
    }
    if (waitUntil_)
    {
        if (std::chrono::steady_clock::now() < *waitUntil_)
            return;
        waitUntil_.reset();
    }
    while (next_ < steps_.size())
    {
        const auto& step = steps_[next_++];
        Log("line " + std::to_string(step.line) + ": " + step.text);
        try
        {
            Run(step, window);
        }
        catch (const std::exception& error)
        {
            Fail("line " + std::to_string(step.line) + ": " + error.what());
        }
        if (done_ || waitFrames_ > 0 || waitUntil_ || shot_)
            return;
    }
    Log("done");
    done_ = true;
}

void Automation::Run(const Step& step, HWND window)
{
    auto& io = ImGui::GetIO();
    const auto& c = step.command;
    if (c == "key")
    {
        for (const auto mod : { ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt })
            if (step.mods & mod)
                io.AddKeyEvent(mod, true);
        io.AddKeyEvent(static_cast<ImGuiKey>(step.key), true);
        io.AddKeyEvent(static_cast<ImGuiKey>(step.key), false);
        for (const auto mod : { ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt })
            if (step.mods & mod)
                io.AddKeyEvent(mod, false);
        waitFrames_ = kSettleFrames;
    }
    else if (c == "type")
    {
        io.AddInputCharactersUTF8(step.rest.c_str());
        waitFrames_ = kSettleFrames;
    }
    else if (c == "clip")
        ImGui::SetClipboardText(step.rest.c_str());
    else if (c == "click" || c == "dclick" || c == "rclick" || c == "move")
    {
        io.AddMousePosEvent(step.x, step.y);
        const auto button = c == "rclick" ? ImGuiMouseButton_Right : ImGuiMouseButton_Left;
        const auto clicks = c == "move" ? 0 : c == "dclick" ? 2 : 1;
        for (const auto mod : { ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt })
            if (step.mods & mod)
                io.AddKeyEvent(mod, true);
        for (int i = 0; i < clicks; ++i)
        {
            io.AddMouseButtonEvent(button, true);
            io.AddMouseButtonEvent(button, false);
        }
        for (const auto mod : { ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt })
            if (step.mods & mod)
                io.AddKeyEvent(mod, false);
        waitFrames_ = kSettleFrames;
    }
    else if (c == "scroll")
    {
        io.AddMouseWheelEvent(0.0f, static_cast<float>(step.number));
        waitFrames_ = kSettleFrames;
    }
    else if (c == "size")
    {
        // The client area asked for: the frame and the menu of the OS window come on top.
        RECT rect{ 0, 0, static_cast<LONG>(step.x), static_cast<LONG>(step.y) };
        AdjustWindowRectEx(&rect, static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE)), FALSE, static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE)));
        SetWindowPos(window, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        waitFrames_ = kSettleFrames;
    }
    else if (c == "frames")
        waitFrames_ = static_cast<int>(step.number);
    else if (c == "wait")
        waitUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(step.number);
    else if (c == "shot")
        shot_ = step.path;
    else if (c == "exec")
    {
        const auto code = RunHidden(step.rest);
        if (code != 0)
            throw std::runtime_error("exit code " + std::to_string(code));
    }
    else if (c == "pick")
        QueuePick(step.path);
    else if (c == "drop")
    {
        QueueDrop(step.path);
        waitFrames_ = kSettleFrames;
    }
    else if (c == "close")
    {
        PostMessageW(window, WM_CLOSE, 0, 0);
        waitFrames_ = kSettleFrames;
    }
}

void Automation::AfterRender(IDXGISwapChain* swapChain, ID3D11Device* device, ID3D11DeviceContext* context)
{
    if (!shot_ || done_)
        return;
    try
    {
        SaveBackBuffer(swapChain, device, context, *shot_);
        Log("  saved " + PathToUtf8(*shot_));
    }
    catch (const std::exception& error)
    {
        Fail(error.what());
    }
    shot_.reset();
}

void Automation::NoteAppError(const std::string& message)
{
    Log("  app error: " + message);
}

int Automation::Finish()
{
    if (!done_)
    {
        if (next_ >= steps_.size())
            Log("window closed; done");
        else
            Fail("the window closed before the script ended");
        done_ = true;
    }
    log_.flush();
    return exitCode_;
}

void Automation::Fail(const std::string& message)
{
    Log("error: " + message);
    done_ = true;
    exitCode_ = 1;
}

void Automation::Log(const std::string& text)
{
    log_ << text << '\n';
    log_.flush();
}

}
