// Win32 + Direct3D 11 host for the editor, after Dear ImGui's example_win32_directx11.
#include "App.h"
#include "Automation.h"
#include "Fonts.h"
#include "Settings.h"
#include "Theme.h"

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <imgui_internal.h>

#include <d3d11.h>
#include <shellapi.h>
#include <windows.h>

#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swapChain = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
bool g_occluded = false;
bool g_systemThemeChanged = false;   // Windows switched light / dark (WM_SETTINGCHANGE "ImmersiveColorSet")
UINT g_resizeWidth = 0;
UINT g_resizeHeight = 0;
eterproto::gui::App* g_app = nullptr;

void CreateRenderTarget()
{
    ID3D11Texture2D* backBuffer = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (backBuffer)
    {
        g_device->CreateRenderTargetView(backBuffer, nullptr, &g_target);
        backBuffer->Release();
    }
}

void CleanupRenderTarget()
{
    if (g_target)
    {
        g_target->Release();
        g_target = nullptr;
    }
}

bool CreateDevice(HWND window)
{
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferDesc.RefreshRate.Numerator = 60;
    desc.BufferDesc.RefreshRate.Denominator = 1;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL level{};
    auto result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &desc, &g_swapChain, &g_device, &level, &g_context);
    if (result == DXGI_ERROR_UNSUPPORTED)
        result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &desc, &g_swapChain, &g_device, &level, &g_context);
    if (FAILED(result))
        return false;
    CreateRenderTarget();
    return true;
}

void CleanupDevice()
{
    CleanupRenderTarget();
    if (g_swapChain)
        g_swapChain->Release();
    if (g_context)
        g_context->Release();
    if (g_device)
        g_device->Release();
    g_swapChain = nullptr;
    g_context = nullptr;
    g_device = nullptr;
}

// Closes whatever windows and stacks the throwing frame left open, without ImGui's debug asserts.
void RecoverFrame(const ImGuiErrorRecoveryState& recovery)
{
    auto& io = ImGui::GetIO();
    const auto enableAssert = io.ConfigErrorRecoveryEnableAssert;
    io.ConfigErrorRecoveryEnableAssert = false;
    ImGui::ErrorRecoveryTryToRecoverState(&recovery);
    io.ConfigErrorRecoveryEnableAssert = enableAssert;
}

LRESULT WINAPI WndProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(window, msg, wParam, lParam))
        return true;
    switch (msg)
    {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED)
            return 0;
        g_resizeWidth = LOWORD(lParam);
        g_resizeHeight = HIWORD(lParam);
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU)
            return 0;
        break;
    case WM_CLOSE:
        if (g_app && !g_app->RequestClose())
            return 0;
        break;
    case WM_DROPFILES:
    {
        // Files and folders dropped on the window open on the next frame.
        const auto drop = reinterpret_cast<HDROP>(wParam);
        const auto count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i)
        {
            std::wstring path(DragQueryFileW(drop, i, nullptr, 0) + 1, L'\0');
            path.resize(DragQueryFileW(drop, i, path.data(), static_cast<UINT>(path.size())));
            eterproto::gui::QueueDrop(std::filesystem::path(path));
        }
        DragFinish(drop);
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (lParam && lstrcmpW(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0)
            g_systemThemeChanged = true;
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, wParam, lParam);
}

// eterproto-gui [folder or file] [--automate script.txt [--size WxH]]
struct Arguments
{
    std::filesystem::path folder;
    std::filesystem::path script;   // non-empty: a hidden test run (see Automation.cpp)
    int width = 1400;
    int height = 860;
};

Arguments ParseArguments()
{
    Arguments args;
    int argc = 0;
    auto** const argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return args;
    for (int i = 1; i < argc; ++i)
    {
        const std::wstring arg = argv[i];
        if (arg == L"--automate" && i + 1 < argc)
            args.script = argv[++i];
        else if (arg == L"--size" && i + 1 < argc)
        {
            int width = 0;
            int height = 0;
            if (swscanf_s(argv[++i], L"%dx%d", &width, &height) == 2 && width >= 320 && height >= 240)
            {
                args.width = width;
                args.height = height;
            }
        }
        else
            args.folder = arg;
    }
    LocalFree(argv);
    return args;
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ImGui_ImplWin32_EnableDpiAwareness();
    const auto scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY));
    const auto args = ParseArguments();
    std::optional<eterproto::gui::Automation> automation;
    if (!args.script.empty())
    {
        // A test run keeps its hands off the user's settings, imgui.ini and screen.
        eterproto::gui::Settings::DisableStorage();
        automation.emplace(std::filesystem::absolute(args.script));
    }
    auto settings = eterproto::gui::Settings::Load();
    if (automation)
    {
        RECT rect{ 0, 0, args.width, args.height };
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
        settings.width = rect.right - rect.left;
        settings.height = rect.bottom - rect.top;
    }

    // Icon 1 comes from resources/eterproto.rc.in; LoadImage picks the size each slot needs.
    const auto icon = [instance](int metric) {
        const int size = GetSystemMetrics(metric);
        return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
    };
    const WNDCLASSEXW windowClass = { sizeof(windowClass), CS_CLASSDC, WndProc, 0, 0, instance, icon(SM_CXICON), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"EterProtoGui", icon(SM_CXSMICON) };
    RegisterClassExW(&windowClass);
    const auto window = CreateWindowW(windowClass.lpszClassName, L"EterProto ReMIX GUI", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, settings.width, settings.height, nullptr, nullptr, instance, nullptr);
    DragAcceptFiles(window, TRUE);
    if (!CreateDevice(window))
    {
        CleanupDevice();
        MessageBoxW(nullptr, L"Direct3D 11 is not available.", L"EterProto ReMIX GUI", MB_ICONERROR);
        return 1;
    }
    if (!automation)
    {
        ShowWindow(window, settings.maximized ? SW_SHOWMAXIMIZED : SW_SHOWDEFAULT);
        UpdateWindow(window);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    std::string iniPath;
    if (!eterproto::gui::Settings::Folder().empty())
    {
        std::error_code ignored;
        std::filesystem::create_directories(eterproto::gui::Settings::Folder(), ignored);
        iniPath = eterproto::PathToUtf8(eterproto::gui::Settings::Folder() / L"imgui.ini");
    }
    io.IniFilename = iniPath.empty() ? nullptr : iniPath.c_str();
    // A removed theme's id becomes its successor's (the old default auto), so the menus show the theme in use.
    settings.theme = eterproto::app::NormalizeThemeId(settings.theme);
    // Test runs keep one theme whatever the default: the scenarios' coordinates follow its font's text widths.
    if (automation)
        settings.theme = "jade";
    const auto& theme = eterproto::app::ResolveTheme(settings.theme, eterproto::gui::SystemPrefersLight());
    eterproto::gui::ApplyTheme(theme);
    eterproto::gui::ApplyStyleSizes();
    ImGui::GetStyle().ScaleAllSizes(scale);
    eterproto::gui::LoadFonts(io, scale, theme.font);
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(g_device, g_context);

    {
        eterproto::gui::App app(settings, window);
        g_app = &app;

        if (!args.folder.empty() && !(automation && automation->Done()))
            app.OpenPath(args.folder);

        std::string lastError;
        auto done = automation && automation->Done();
        while (!done)
        {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                if (msg.message == WM_QUIT)
                    done = true;
            }
            if (done)
                break;
            // The hidden window of a test run counts as occluded; it renders anyway.
            if (!automation && g_occluded && g_swapChain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED)
            {
                Sleep(10);
                continue;
            }
            g_occluded = false;
            if (g_resizeWidth != 0 && g_resizeHeight != 0)
            {
                CleanupRenderTarget();
                g_swapChain->ResizeBuffers(0, g_resizeWidth, g_resizeHeight, DXGI_FORMAT_UNKNOWN, 0);
                g_resizeWidth = g_resizeHeight = 0;
                CreateRenderTarget();
            }

            if (automation)
                automation->BeforeFrame(window);
            if (g_systemThemeChanged)
            {
                g_systemThemeChanged = false;
                app.FollowSystemTheme();
            }
            // A theme with another font: new atlas, and the renderer makes its texture again in NewFrame.
            if (eterproto::gui::ReloadFontsIfRequested(io))
                ImGui_ImplDX11_InvalidateDeviceObjects();
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
            // Last resort: a frame that throws must not take the open edits down with it.
            ImGuiErrorRecoveryState recovery;
            ImGui::ErrorRecoveryStoreState(&recovery);
            try
            {
                app.Frame();
            }
            catch (const std::exception& error)
            {
                RecoverFrame(recovery);
                app.ShowError(std::string("Unexpected error: ") + error.what() + "\n\nYour edits are still open. Check them, then save.");
            }
            catch (...)
            {
                RecoverFrame(recovery);
                app.ShowError("Unexpected error.\n\nYour edits are still open. Check them, then save.");
            }
            ImGui::Render();
            const float clear[4] = { 0.06f, 0.06f, 0.06f, 1.0f };
            g_context->OMSetRenderTargets(1, &g_target, nullptr);
            g_context->ClearRenderTargetView(g_target, clear);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            if (automation)
            {
                if (app.ErrorText() != lastError)
                {
                    lastError = app.ErrorText();
                    if (!lastError.empty())
                        automation->NoteAppError(lastError);
                }
                automation->AfterRender(g_swapChain, g_device, g_context);
                done = automation->Done();
                continue;
            }
            g_occluded = g_swapChain->Present(1, 0) == DXGI_STATUS_OCCLUDED;
        }
        g_app = nullptr;
    }

    if (automation)
    {
        // Nothing of a test run is kept: no settings, no window placement.
        const auto code = automation->Finish();
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        CleanupDevice();
        if (IsWindow(window))
            DestroyWindow(window);
        UnregisterClassW(windowClass.lpszClassName, windowClass.hInstance);
        CoUninitialize();
        return code;
    }

    WINDOWPLACEMENT placement{ sizeof(placement) };
    if (IsWindow(window) && GetWindowPlacement(window, &placement))
    {
        settings.maximized = placement.showCmd == SW_SHOWMAXIMIZED;
        settings.width = placement.rcNormalPosition.right - placement.rcNormalPosition.left;
        settings.height = placement.rcNormalPosition.bottom - placement.rcNormalPosition.top;
    }
    settings.Save();

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDevice();
    if (IsWindow(window))
        DestroyWindow(window);
    UnregisterClassW(windowClass.lpszClassName, windowClass.hInstance);
    CoUninitialize();
    return 0;
}
