#include "app/application.h"

#include "app/app_config.h"
#include "gui/main_window.h"
#include "utilities/logger.h"
#include "utilities/path_utils.h"

#include <commctrl.h>
#include <objbase.h>

#include <exception>
#include <string>

namespace soniclite {

Application::Application(HINSTANCE instance) : instance_(instance) {}

Application::~Application() {
    main_window_.reset();
    ShutdownCom();
}

bool Application::InitializeCommonControls() const {
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS;
    return InitCommonControlsEx(&icc) != FALSE;
}

bool Application::InitializeCom() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(hr)) {
        com_initialized_ = true;
        return true;
    }
    return hr == RPC_E_CHANGED_MODE;
}

void Application::ShutdownCom() {
    if (com_initialized_) {
        CoUninitialize();
        com_initialized_ = false;
    }
}

int Application::Run(int show_cmd) {
    Logger::Instance().Initialize(GetLogsDirectory() / L"soniclite.log");
    const auto& info = GetBuildInfo();
    Logger::Instance().Info(L"=== SonicLite Converter startup: v" + std::wstring(info.version) +
                            L" [" + std::wstring(info.architecture) + L", " +
                            std::wstring(info.compiler) + L" " + std::wstring(info.build_type) + L"] ===");

    try {
        if (!InitializeCom()) {
            Logger::Instance().Error(L"COM initialization failed.");
            MessageBoxW(nullptr,
                        L"Failed to initialize Windows COM subsystem.",
                        L"SonicLite Converter",
                        MB_OK | MB_ICONERROR);
            return 1;
        }

        if (!InitializeCommonControls()) {
            Logger::Instance().Error(L"Common Controls initialization failed.");
            MessageBoxW(nullptr,
                        L"Failed to initialize Windows Common Controls.",
                        L"SonicLite Converter",
                        MB_OK | MB_ICONERROR);
            return 1;
        }

        main_window_ = std::make_unique<MainWindow>(instance_);
        if (!main_window_->Create(show_cmd)) {
            Logger::Instance().Error(L"Failed to create main window.");
            MessageBoxW(nullptr,
                        L"Failed to create the SonicLite Converter main window.",
                        L"SonicLite Converter",
                        MB_OK | MB_ICONERROR);
            return 1;
        }

        MSG msg{};
        BOOL ret = 0;
        while ((ret = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
            if (ret == -1) {
                Logger::Instance().Error(L"Win32 message loop returned error (-1).");
                return 1;
            }
            if (main_window_->GetHandle() == nullptr || !IsDialogMessageW(main_window_->GetHandle(), &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        Logger::Instance().Info(L"=== SonicLite Converter shutdown cleanly (exit code " +
                                std::to_wstring(static_cast<int>(msg.wParam)) + L") ===");
        return static_cast<int>(msg.wParam);
    } catch (const std::exception& ex) {
        Logger::Instance().Error(L"Unhandled exception: " + Utf8ToWide(ex.what()));
        MessageBoxW(nullptr,
                    L"An unexpected error occurred in SonicLite Converter. Technical details were written to the diagnostic log.",
                    L"SonicLite Converter — Unexpected Error",
                    MB_OK | MB_ICONERROR);
        return 1;
    } catch (...) {
        Logger::Instance().Error(L"Unhandled unknown exception.");
        MessageBoxW(nullptr,
                    L"An unexpected error occurred in SonicLite Converter. Technical details were written to the diagnostic log.",
                    L"SonicLite Converter — Unexpected Error",
                    MB_OK | MB_ICONERROR);
        return 1;
    }
}

} // namespace soniclite
