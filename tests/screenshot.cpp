// SPDX-FileCopyrightText: 2026 Dot
// SPDX-License-Identifier: BSD-3-Clause
//
// Renders the store without a compositor into a PNG, for documents and reviews:
//   store-screenshot OUT.png [APP-ID] [WIDTH HEIGHT]
// The catalogue comes from the network (or DOT_STORE_CATALOG_URL), the installed state
// from dot-update (or DOT_UPDATE).

#include <cstdio>
#include <cstdlib>
#include <string>

#include "base/i18n.h"
#include "storewindow.h"
#include "ui/application.h"
#include "ui/image.h"
#include "ui/theme.h"
#include "ui/test_driver.h"

using namespace dot;

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s OUT.png [APP-ID] [WIDTH HEIGHT]\n", argv[0]);
        return 2;
    }
    ui::Application application(argc, argv, ui::Application::Platform::Headless);
    i18n::setDomain("dot-store");
    const char* dark = std::getenv("STORE_DARK");
    ui::Theme::setCurrent(dark && *dark ? ui::Theme::dark() : ui::Theme::light());
    ::store::StoreWindow window;
    window.window().setScale(1.5);
    if (argc > 2 && std::string(argv[2]) != "-")
        window.openAppWhenReady(argv[2]);
    if (argc > 4)
        window.window().resize({std::atof(argv[3]), std::atof(argv[4])});
    window.window().show();
    // The catalogue, the installed state and the icons arrive in the background.
    ui::TestDriver::waitFor([] { return false; }, std::chrono::milliseconds(6000));
    window.window().grab();
    ui::TestDriver::waitFor([] { return false; }, std::chrono::milliseconds(1500));
    if (!window.window().grab().savePng(argv[1])) {
        std::fprintf(stderr, "cannot write %s\n", argv[1]);
        return 1;
    }
    return 0;
}
