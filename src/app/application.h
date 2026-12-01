#pragma once

#include <windows.h>

#include <memory>

namespace soniclite {

class MainWindow;

class Application {
public:
    explicit Application(HINSTANCE instance);
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    int Run(int show_cmd);

private:
    bool InitializeCommonControls() const;
    bool InitializeCom();
    void ShutdownCom();

    HINSTANCE instance_ = nullptr;
    bool com_initialized_ = false;
    std::unique_ptr<MainWindow> main_window_;
};

} // namespace soniclite
