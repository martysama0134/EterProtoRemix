#pragma once

#include <windows.h>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

struct IDXGISwapChain;
struct ID3D11Device;
struct ID3D11DeviceContext;

namespace eterproto::gui {

// Drives the GUI from a script, for tests: input goes straight into ImGui and screenshots come from
// the back buffer, so the hidden window never takes the real mouse, keyboard or focus.
// The step list is in Automation.cpp; progress and errors go to <script>.log.
class Automation
{
public:
    // A script that can't be read or has a bad step ends the run at once (Done(), exit code 1).
    explicit Automation(const std::filesystem::path& script);

    // Queues this frame's input; call before ImGui::NewFrame.
    void BeforeFrame(HWND window);
    // Saves a pending screenshot of the frame just rendered; call before Present.
    void AfterRender(IDXGISwapChain* swapChain, ID3D11Device* device, ID3D11DeviceContext* context);
    // Logs a message the app put in its error modal.
    void NoteAppError(const std::string& message);
    bool Done() const noexcept { return done_; }
    // 0 when every step ran (the last one may close the window), 1 otherwise.
    int Finish();

private:
    struct Step
    {
        std::size_t line = 0;
        std::string text;      // the line as written, for the log
        std::string command;
        std::string rest;      // everything after the command
        int mods = 0;          // key: ImGuiMod_ flags
        int key = 0;           // key: ImGuiKey
        float x = 0;
        float y = 0;
        long long number = 0;  // frames, wait (ms), scroll
        std::filesystem::path path;
    };

    void Parse(const std::filesystem::path& script);
    void Run(const Step& step, HWND window);
    void Fail(const std::string& message);
    void Log(const std::string& text);

    std::ofstream log_;
    std::filesystem::path dir_;
    std::vector<Step> steps_;
    std::size_t next_ = 0;
    std::size_t frames_ = 0;
    int waitFrames_ = 0;
    std::optional<std::chrono::steady_clock::time_point> waitUntil_;
    std::optional<std::filesystem::path> shot_;
    bool done_ = false;
    bool clipboardSet_ = false;
    int exitCode_ = 0;
};

}
