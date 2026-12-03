// SPDX-FileCopyrightText: 2026 Dot
// SPDX-License-Identifier: BSD-3-Clause
//
// Drives the store without a compositor through a real install and removal:
//   store-scenario APP-ID PACKAGE OUT-PREFIX
// DOT_UPDATE must name a dot-update that may change the system (a test machine), such as
// a script running `sudo dot-update "$@"`. Writes OUT-PREFIX-installed.png.

#include <cstdio>
#include <cstdlib>
#include <string>

#include "base/i18n.h"
#include "storewindow.h"
#include "ui/application.h"
#include "ui/image.h"
#include "ui/test_driver.h"
#include "ui/view.h"
#include "ui/theme.h"

using namespace dot;
using namespace std::chrono_literals;

int main(int argc, char** argv)
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s APP-ID PACKAGE OUT-PREFIX\n", argv[0]);
        return 2;
    }
    const std::string package = argv[2];
    ui::Application application(argc, argv, ui::Application::Platform::Headless);
    i18n::setDomain("dot-store");
    ui::Theme::setCurrent(ui::Theme::light());
    ::store::StoreWindow window;
    window.window().setScale(1.5);
    window.openAppWhenReady(argv[1]);
    window.window().show();
    int failures = 0;
    ui::TestDriver driver(window.window(), [&](const std::string& message) {
        std::fprintf(stderr, "driver: %s\n", message.c_str());
        ++failures;
    });
    auto step = [&](const char* what, bool ok) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
        if (!ok)
            ++failures;
        return ok;
    };
    auto installed = [&] { return std::system(("pacman -Q " + package + " >/dev/null 2>&1").c_str()) == 0; };

    auto enabled = [&](const char* name) {
        const auto views = driver.findAll<ui::View>(name);
        return views.size() == 1 && views.front()->isEnabled();
    };
    if (!step("the page offers Get", ui::TestDriver::waitFor(
                  [&] { return enabled("store:action") && driver.text("store:action") == "Get"; }, 30s)))
        return 1;
    driver.click("store:action");
    step("installing shows progress or ends", ui::TestDriver::waitFor(
             [&] { return driver.showsText("Installing…") || driver.showsText("Open"); }, 20s));
    step("Get became Open", ui::TestDriver::waitFor(
             [&] { return enabled("store:action") && driver.text("store:action") == "Open"; }, 180s));
    step("the package is installed", installed());
    step("Remove is offered", ui::TestDriver::waitFor([&] { return enabled("store:remove"); }, 10s));
    window.window().grab().savePng(std::string(argv[3]) + "-installed.png");
    driver.click("store:remove");
    step("Open became Get again", ui::TestDriver::waitFor(
             [&] { return enabled("store:action") && driver.text("store:action") == "Get"
                          && driver.findAll<ui::View>("store:remove").empty(); }, 120s));
    step("the package is gone", !installed());

    // Again, removed from the Installed page this time.
    driver.click("store:action");
    step("installed again", ui::TestDriver::waitFor(
             [&] { return enabled("store:action") && driver.text("store:action") == "Open"; }, 180s) && installed());
    const std::string removeRow = "store:remove:" + package;
    driver.click("store:installed");
    step("the Installed page offers Remove", ui::TestDriver::waitFor([&] { return enabled(removeRow.c_str()); }, 10s));
    window.window().grab().savePng(std::string(argv[3]) + "-installed-page.png");
    driver.click(removeRow);
    step("its row went", ui::TestDriver::waitFor(
             [&] { return driver.findAll<ui::View>(removeRow).empty(); }, 120s));
    step("the package is gone again", !installed());
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures ? 1 : 0;
}
