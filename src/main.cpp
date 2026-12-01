#include "app/application.h"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance,
                    HINSTANCE prev_instance,
                    PWSTR cmd_line,
                    int show_cmd) {
    (void)prev_instance;
    (void)cmd_line;

    soniclite::Application app(instance);
    return app.Run(show_cmd);
}
