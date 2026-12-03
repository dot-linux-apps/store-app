// SPDX-FileCopyrightText: 2026 Dot
// SPDX-License-Identifier: BSD-3-Clause

#include <cstdio>
#include <string>

#include "base/i18n.h"
#include "storewindow.h"
#include "ui/application.h"

using namespace dot;

int main(int argc, char** argv)
{
    std::string app;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "-h" || argument == "--help") {
            std::printf("Usage: %s [--app ID]\nDot Store\n\n"
                        "  --app ID       Opens the page of an application of the catalogue.\n"
                        "  -v, --version  Displays version information.\n",
                        argv[0]);
            return 0;
        }
        if (argument == "-v" || argument == "--version") {
            std::printf("dot-store %s\n", STORE_VERSION);
            return 0;
        }
        if (argument == "--app" && i + 1 < argc) {
            app = argv[++i];
            continue;
        }
        std::fprintf(stderr, "Unknown option '%s'.\n", argument.c_str());
        return 1;
    }

    ui::Application application(argc, argv);
    application.setApplicationId("dot-store");
    i18n::setDomain("dot-store");

    ::store::StoreWindow window;
    if (!app.empty())
        window.openAppWhenReady(app);
    window.window().show();
    return application.run();
}
