// SPDX-FileCopyrightText: 2026 Dot
// SPDX-License-Identifier: BSD-3-Clause

#include "storewindow.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/desktop_entry.h"
#include "base/event_loop.h"
#include "base/file.h"
#include "base/i18n.h"
#include "base/paths.h"
#include "base/process.h"
#include "ui/button.h"
#include "ui/event.h"
#include "ui/header_button.h"
#include "ui/image_view.h"
#include "ui/keys.h"
#include "ui/navigation_buttons.h"
#include "ui/color_id.h"
#include "ui/color_provider.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/progress_bar.h"
#include "ui/scroll_view.h"
#include "ui/search_field.h"
#include "ui/theme.h"
#include "ui/window_controls.h"
#include "ui/window_header.h"
#include "views.h"

using namespace dot::ui;
using dot::i18n::tr;
using dot::store::App;
using dot::store::Apps;

namespace store {

static constexpr double kHeaderHeight = 52;
static constexpr double kSidebarWidth = 232;

static ColorRecipe secondaryText()
{
    return withAlpha(ColorId::Text, 0.62);
}

// Runs after the current event: a button's callback may not destroy that button.
static void later(std::function<void()> task)
{
    if (dot::base::EventLoop* loop = dot::base::EventLoop::current())
        loop->post(std::move(task));
    else
        task();
}

// Back and forward in the header, at the content's start and on the window buttons' line,
// as in Settings.
class HeaderBar : public View
{
public:
    HeaderBar()
    {
        navigation = addChild<NavigationButtons>();
        navigation->back()->setName("store:back");
        navigation->forward()->setName("store:forward");
    }

    NavigationButtons* navigation;

protected:
    void layout() override
    {
        const SizeF plate = navigation->sizeHint();
        const auto* header = static_cast<const WindowHeader*>(parent());
        const double top = std::round(header->buttonsTop() - (plate.height - window_controls::kButton) / 2);
        navigation->setGeometry({kSidebarWidth + top, top, plate.width, plate.height});
    }
};

class StoreWindow::Root : public View
{
public:
    Root()
    {
        header = addChild<WindowHeader>(kHeaderHeight);
        header->setContentUnderButtons(true);
        auto content = std::make_unique<HeaderBar>();
        bar = content.get();
        header->setContentView(std::move(content));
        // The sidebar runs under the header, which keeps the window buttons over it.
        sidebar = addChild<Card>(ColorRecipe(ColorId::Background), 0);
        sidebar->setMargins({14, kHeaderHeight + 4, 14, 16});
        sidebar->setSpacing(10);
        search = sidebar->addChild<SearchField>(tr("Search"));
        search->setLayoutHints({.fillWidth = true});
        navigation = sidebar->addChild<Column>();
        navigation->setSpacing(2);
        navigation->setLayoutHints({.fillWidth = true});
        sidebar->addStretch();
        footer = addLabel(sidebar, tr("No account needed. Applications come from Arch Linux and from their own "
                                      "developers, chosen by Dot; they install, update and go away here. Dot "
                                      "itself updates in Settings."),
                          11.5, 400, secondaryText(), true);
        scroll = addChild<ScrollView>();
        raiseChild(header);
        scroll->setScrollDirections(false, true);
    }

    WindowHeader* header;
    HeaderBar* bar;
    Card* sidebar;
    SearchField* search;
    Column* navigation;
    Label* footer;
    ScrollView* scroll;

protected:
    void layout() override
    {
        const double width = geometry().width;
        const double height = geometry().height;
        header->setGeometry({0, 0, width, kHeaderHeight});
        sidebar->setGeometry({0, 0, kSidebarWidth, height});
        scroll->setGeometry({kSidebarWidth, kHeaderHeight, std::max(0.0, width - kSidebarWidth),
                             std::max(0.0, height - kHeaderHeight)});
    }
};

StoreWindow::StoreWindow()
    : m_language(dot::base::DesktopEntry::displayLanguage())
{
    m_window.setTitle(tr("Store"));
    m_window.resize({1120, 760});
    m_window.setMinimumSize({760, 520});
    m_window.setBackgroundColor(ColorRecipe(ColorId::SecondBackground));
    auto root = std::make_unique<Root>();
    m_root = root.get();
    m_window.setContentView(std::move(root));

    m_root->bar->navigation->back()->onClicked = [this] { later([this] { back(); }); };
    m_root->bar->navigation->forward()->onClicked = [this] { later([this] { forward(); }); };
    m_window.addShortcut(AltModifier, key::Left, [this] { later([this] { back(); }); });
    m_window.addShortcut(AltModifier, key::Right, [this] { later([this] { forward(); }); });
    updateNavigation();

    m_root->search->onTextChanged = [this] {
        const std::string query = m_root->search->text();
        if (query.empty())
            show(m_history.empty() ? Page{} : m_history.back(), false);
        else
            show({Page::Search, query}, m_page.kind != Page::Search);
    };

    m_subscriptions.push_back(m_source.changed.connect([this] {
        watchCatalogue();
        buildSidebar();
        if (!m_pendingApp.empty() && m_source.catalog() && m_source.catalog()->find(m_pendingApp)) {
            show({Page::App, std::exchange(m_pendingApp, {})});
            return;
        }
        rebuild();
    }));
    m_subscriptions.push_back(m_source.refreshFinished.connect([this](bool ok) {
        if (!ok && !m_source.catalog())
            rebuild();
    }));
    m_subscriptions.push_back(m_source.iconReady.connect([this](std::string id) {
        const auto it = m_icons.find(id);
        const App* app = m_source.catalog() ? m_source.catalog()->find(id) : nullptr;
        if (it == m_icons.end() || !app)
            return;
        for (AppIcon* icon : it->second)
            icon->setPath(m_source.iconPath(*app));
    }));
    m_subscriptions.push_back(m_source.screenshotReady.connect([this](std::string id) {
        if (m_page.kind == Page::App && m_page.argument == id && id == m_shotApp)
            rebuild();
    }));
    m_subscriptions.push_back(m_apps.changed.connect([this] { refreshActions(); }));
    m_subscriptions.push_back(m_apps.loadFinished.connect([this](bool) {
        updateBadge();
        if (m_page.kind == Page::Updates || m_page.kind == Page::Installed || m_page.kind == Page::App)
            rebuild();
        else
            refreshActions();
    }));
    m_subscriptions.push_back(m_apps.finished.connect([this](std::string package, Apps::Result result) {
        m_messagePackage = package;
        switch (result) {
        case Apps::Result::Done:
            m_message.clear();
            break;
        case Apps::Result::WaitsForSystem:
            m_message = tr("This needs a newer system first. Update Dot in Settings > Software Update, "
                           "then come back.");
            break;
        case Apps::Result::Failed:
            m_message = m_apps.error().empty() ? std::string(tr("It did not work.")) : m_apps.error();
            break;
        case Apps::Result::Cancelled:
        case Apps::Result::NotAuthorized:
            m_message.clear();
            break;
        }
        if (m_page.kind == Page::App || m_page.kind == Page::Installed)
            rebuild();
    }));

    m_source.loadCached();
    watchCatalogue();
    buildSidebar();
    rebuild();
    m_source.refresh();
    m_apps.load(false);
}

// The catalogue's packages are what the store asks dot-update about, so that an application
// installed some other way shows as installed too.
void StoreWindow::watchCatalogue()
{
    if (!m_source.catalog())
        return;
    std::vector<std::string> packages;
    for (const App& app : m_source.catalog()->apps())
        packages.push_back(app.package);
    const bool changed = packages != m_watched;
    m_watched = packages;
    m_apps.setWatched(std::move(packages));
    if (changed && m_apps.isLoaded() && !m_apps.isLoading() && !m_apps.isBusy())
        m_apps.load(false);
}

StoreWindow::~StoreWindow() = default;

void StoreWindow::openAppWhenReady(const std::string& id)
{
    if (m_source.catalog() && m_source.catalog()->find(id))
        show({Page::App, id});
    else
        m_pendingApp = id;
}

std::string StoreWindow::text(const dot::store::Text& value) const
{
    return value.in(m_language);
}

const App* StoreWindow::appOfPackage(const std::string& package) const
{
    return m_source.catalog() ? m_source.catalog()->findPackage(package) : nullptr;
}

void StoreWindow::show(const Page& page, bool remember)
{
    if (remember && !(page == m_page)) {
        if (m_page.kind != Page::Search)
            m_history.push_back(m_page);
        m_forwardHistory.clear();
    }
    if (m_history.size() > 50)
        m_history.erase(m_history.begin());
    m_page = page;
    if (page.kind != Page::Search && !m_root->search->text().empty())
        m_root->search->setText({});
    if (page.kind != Page::App)
        m_message.clear();
    markSidebar();
    rebuild();
    updateNavigation();
}

void StoreWindow::back()
{
    if (m_history.empty())
        return;
    const Page previous = m_history.back();
    m_history.pop_back();
    if (m_page.kind != Page::Search)
        m_forwardHistory.push_back(m_page);
    show(previous, false);
}

void StoreWindow::forward()
{
    if (m_forwardHistory.empty())
        return;
    const Page next = m_forwardHistory.back();
    m_forwardHistory.pop_back();
    m_history.push_back(m_page);
    show(next, false);
}

void StoreWindow::updateNavigation()
{
    m_root->bar->navigation->back()->setEnabled(!m_history.empty());
    m_root->bar->navigation->forward()->setEnabled(!m_forwardHistory.empty());
}

void StoreWindow::buildSidebar()
{
    Column* nav = m_root->navigation;
    while (!nav->children().empty())
        nav->takeChild(nav->children().back().get());
    m_navigation.clear();
    m_updatesBadge = nullptr;

    auto entry = [&](const Page& page, const std::string& label) {
        auto* row = nav->addChild<PressableRow>();
        row->setMargins({10, 7, 10, 7});
        row->setSpacing(8);
        row->setLayoutHints({.fillWidth = true});
        Label* name = addLabel(row, label, 13.5, 500);
        name->setLayoutHints({.fillWidth = true});
        row->onClicked = [this, page] { later([this, page] { show(page); }); };
        if (page.kind == Page::Installed)
            row->setName("store:installed");
        m_navigation.push_back({page, row});
        return row;
    };
    entry({Page::Discover, {}}, tr("Discover"));
    if (const dot::store::Catalog* catalog = m_source.catalog()) {
        for (const dot::store::Category& category : catalog->categories()) {
            PressableRow* row = entry({Page::Category, category.id}, text(category.name));
            addLabel(row, std::to_string(catalog->inCategory(category.id).size()), 12, 400, secondaryText());
        }
    }
    nav->addChild<View>()->setLayoutHints({.preferredHeight = 10});
    PressableRow* updates = entry({Page::Updates, {}}, tr("Updates"));
    m_updatesBadge = addLabel(updates, {}, 12, 600, ColorRecipe(ColorId::Highlight));
    entry({Page::Installed, {}}, tr("Installed"));
    updateBadge();
    markSidebar();
}

void StoreWindow::markSidebar()
{
    Page current = m_page;
    if (current.kind == Page::App || current.kind == Page::Search)
        current = {};
    for (auto& [page, row] : m_navigation)
        row->setSelected(page == current && m_page.kind != Page::Search && m_page.kind != Page::App);
}

void StoreWindow::updateBadge()
{
    if (!m_updatesBadge)
        return;
    const size_t count = m_apps.updates().size();
    m_updatesBadge->setText(count ? std::to_string(count) : std::string());
}

void StoreWindow::rebuild()
{
    m_actions.clear();
    m_icons.clear();
    m_shotApp.clear();
    auto* page = m_root->scroll->setContent<Column>();
    page->setMargins({36, 24, 36, 40});
    page->setSpacing(22);
    m_root->scroll->setScrollPosition({0, 0});

    const dot::store::Catalog* catalog = m_source.catalog();
    if (!catalog) {
        if (m_source.isRefreshing() || m_source.error().empty()) {
            buildMessage(page, tr("Loading the store"), tr("The list of applications is being downloaded."));
        } else {
            buildMessage(page, tr("The store cannot be reached"),
                         tr("Check the connection to the internet, then try again."));
            auto* retry = page->addChild<Button>(tr("Try Again"));
            retry->onClicked = [this] { later([this] { m_source.refresh(); rebuild(); }); };
        }
        return;
    }

    switch (m_page.kind) {
    case Page::Discover:
        buildDiscover(page);
        break;
    case Page::Category: {
        const dot::store::Category* found = nullptr;
        for (const auto& category : catalog->categories())
            if (category.id == m_page.argument)
                found = &category;
        buildList(page, found ? text(found->name) : m_page.argument, catalog->inCategory(m_page.argument),
                  tr("Nothing here yet."));
        break;
    }
    case Page::Search:
        buildList(page, tr("Results"), catalog->search(m_page.argument),
                  tr("No application matches. Only applications Dot has chosen are in the store."));
        break;
    case Page::Updates:
        buildUpdates(page);
        break;
    case Page::Installed:
        buildInstalled(page);
        break;
    case Page::App:
        if (const App* app = catalog->find(m_page.argument))
            buildApp(page, *app);
        else
            buildMessage(page, tr("Not in the store"), tr("This application is no longer in the catalogue."));
        break;
    }
    refreshActions();
}

void StoreWindow::buildMessage(Column* page, const std::string& title, const std::string& body)
{
    addLabel(page, title, 22, 700);
    addLabel(page, body, 14, 400, secondaryText(), true);
}

void StoreWindow::buildDiscover(Column* page)
{
    const dot::store::Catalog& catalog = *m_source.catalog();
    Row* heading = page->addChild<Row>();
    heading->setLayoutHints({.fillWidth = true});
    addLabel(heading, tr("Discover"), 28, 700)->setLayoutHints({.fillWidth = true});
    addLabel(heading, tr("Chosen by Dot"), 13, 400, secondaryText());

    for (const dot::store::Featured& featured : catalog.featured()) {
        const App* app = catalog.find(featured.app);
        auto* card = page->addChild<Card>(ColorRecipe(Color::rgb(0x1F3B7A)), 18);
        card->setLayoutHints({.fillWidth = true});
        card->setMargins({28, 26, 28, 26});
        Row* row = card->addChild<Row>();
        row->setSpacing(22);
        row->setLayoutHints({.fillWidth = true});
        addIcon(row, *app, 88);
        Column* texts = row->addChild<Column>();
        texts->setSpacing(8);
        texts->setLayoutHints({.fillWidth = true});
        addLabel(texts, text(app->name), 12.5, 600, ColorRecipe(Color::rgb(0xC9D6F5)));
        addLabel(texts, text(featured.title), 24, 700, ColorRecipe(Color::rgb(0xFFFFFF)), true);
        addLabel(texts, text(featured.text), 14, 400, ColorRecipe(Color::rgb(0xE3E9F8)), true);
        Row* buttons = texts->addChild<Row>();
        buttons->setSpacing(10);
        addAction(buttons, *app);
        auto* more = buttons->addChild<Button>(tr("Details"));
        const std::string id = app->id;
        more->onClicked = [this, id] { later([this, id] { show({Page::App, id}); }); };
    }

    for (const dot::store::Row& row : catalog.rows()) {
        addLabel(page, text(row.title), 19, 700);
        auto* grid = page->addChild<Grid>(2);
        grid->setColumnSpacing(28);
        grid->setRowSpacing(4);
        grid->setLayoutHints({.fillWidth = true});
        for (const std::string& id : row.apps)
            if (const App* app = catalog.find(id))
                addAppRow(grid, *app);
    }
}

void StoreWindow::buildList(Column* page, const std::string& title, const std::vector<const App*>& apps,
                            const std::string& empty)
{
    addLabel(page, title, 28, 700);
    if (apps.empty()) {
        addLabel(page, empty, 14, 400, secondaryText(), true);
        return;
    }
    auto* grid = page->addChild<Grid>(2);
    grid->setColumnSpacing(28);
    grid->setRowSpacing(4);
    grid->setLayoutHints({.fillWidth = true});
    for (const App* app : apps)
        addAppRow(grid, *app);
}

void StoreWindow::buildUpdates(Column* page)
{
    Row* heading = page->addChild<Row>();
    heading->setLayoutHints({.fillWidth = true});
    heading->setSpacing(12);
    addLabel(heading, tr("Updates"), 28, 700)->setLayoutHints({.fillWidth = true});
    auto* check = heading->addChild<Button>(m_apps.isLoading() ? tr("Checking…") : tr("Check Now"));
    check->setEnabled(!m_apps.isLoading() && !m_apps.isBusy());
    check->onClicked = [this] { later([this] { m_apps.load(true); rebuild(); }); };
    addLabel(page, tr("Updates of the applications installed from the store. Dot itself updates in "
                      "Settings > Software Update."),
             13.5, 400, secondaryText(), true);

    if (!m_apps.isLoaded()) {
        addLabel(page, m_apps.error().empty() ? std::string(tr("Looking for updates…")) : m_apps.error(), 14, 400,
                 secondaryText(), true);
        return;
    }
    if (m_apps.updates().empty()) {
        addLabel(page, tr("Every application from the store is up to date."), 15, 500);
        return;
    }
    bool waiting = false;
    for (const dot::store::AppUpdate& update : m_apps.updates()) {
        auto* card = page->addChild<Card>(ColorRecipe(ColorId::Background), 12);
        card->setLayoutHints({.fillWidth = true});
        card->setMargins({16, 12, 16, 12});
        Row* row = card->addChild<Row>();
        row->setSpacing(14);
        row->setLayoutHints({.fillWidth = true});
        const App* app = appOfPackage(update.package);
        if (app)
            addIcon(row, *app, 44);
        Column* texts = row->addChild<Column>();
        texts->setLayoutHints({.fillWidth = true});
        addLabel(texts, app ? text(app->name) : update.package, 15, 600);
        addLabel(texts, tr("Version") + std::string(" ") + update.version, 12.5, 400, secondaryText());
        if (!update.ready) {
            waiting = true;
            addLabel(texts, tr("Waits for a system update"), 12.5, 500, ColorRecipe(ColorId::DestructiveAction));
        }
        if (app)
            addAction(row, *app);
    }
    if (waiting) {
        auto* settings = page->addChild<Button>(tr("Open Software Update"));
        settings->onClicked = [this] { openSoftwareUpdate(); };
    }
}

void StoreWindow::buildInstalled(Column* page)
{
    addLabel(page, tr("Installed"), 28, 700);
    if (!m_apps.isLoaded()) {
        addLabel(page, m_apps.error().empty() ? std::string(tr("Loading…")) : m_apps.error(), 14, 400,
                 secondaryText(), true);
        return;
    }
    if (m_apps.installed().empty()) {
        addLabel(page, tr("Nothing installed from the store yet."), 15, 500);
        return;
    }
    for (const dot::store::InstalledApp& installed : m_apps.installed()) {
        auto* card = page->addChild<Card>(ColorRecipe(ColorId::Background), 12);
        card->setLayoutHints({.fillWidth = true});
        card->setMargins({16, 12, 16, 12});
        Row* row = card->addChild<Row>();
        row->setSpacing(14);
        row->setLayoutHints({.fillWidth = true});
        const App* app = appOfPackage(installed.package);
        if (app)
            addIcon(row, *app, 44);
        Column* texts = row->addChild<Column>();
        texts->setLayoutHints({.fillWidth = true});
        addLabel(texts, app ? text(app->name) : installed.package, 15, 600);
        addLabel(texts, tr("Version") + std::string(" ") + installed.version, 12.5, 400, secondaryText());
        if (app) {
            addAction(row, *app);
            const std::string id = app->id;
            auto* details = row->addChild<Button>(tr("Details"));
            details->onClicked = [this, id] { later([this, id] { show({Page::App, id}); }); };
        }
        // Also for an application the catalogue does not list (taken over from the user).
        const std::string package = installed.package;
        auto* remove = row->addChild<Button>(tr("Remove"));
        remove->setName("store:remove:" + package);
        remove->onClicked = [this, package] { later([this, package] { m_apps.remove(package); }); };
        m_actions.push_back({package, remove, nullptr, nullptr, false});
        if (m_messagePackage == package && !m_message.empty())
            addLabel(card, m_message, 13, 500, std::nullopt, true);
    }
}

void StoreWindow::buildApp(Column* page, const App& app)
{
    Row* header = page->addChild<Row>();
    header->setSpacing(24);
    header->setLayoutHints({.fillWidth = true});
    addIcon(header, app, 112);
    Column* titles = header->addChild<Column>();
    titles->setSpacing(6);
    titles->setLayoutHints({.fillWidth = true});
    addLabel(titles, text(app.name), 30, 700);
    addLabel(titles, text(app.summary), 15, 400, secondaryText(), true);
    if (!app.developer.empty())
        addLabel(titles, app.developer, 12.5, 400, secondaryText());
    Row* buttons = titles->addChild<Row>();
    buttons->setSpacing(10);
    addAction(buttons, app)->setName("store:action");
    Action& action = m_actions.back();
    action.progress = buttons->addChild<ProgressBar>();
    action.progress->setLayoutHints({.alignment = Alignment::Center, .preferredWidth = 160});
    action.status = addLabel(buttons, {}, 12.5, 400, secondaryText());
    if (m_apps.isInstalled(app.package)) {
        auto* remove = buttons->addChild<Button>(tr("Remove"));
        remove->setName("store:remove");
        const std::string package = app.package;
        remove->onClicked = [this, package] { later([this, package] { m_apps.remove(package); }); };
        m_actions.push_back({package, remove, nullptr, nullptr, false});
    }
    if (m_apps.isBusy() && m_apps.busyPackage() == app.package && m_apps.canCancel()) {
        auto* cancel = buttons->addChild<Button>(tr("Cancel"));
        cancel->onClicked = [this] { m_apps.cancel(); };
    }

    if (const dot::store::Presence* presence = m_apps.presenceOf(app.package);
        presence && presence->origin != dot::store::Presence::Origin::Store) {
        auto* card = page->addChild<Card>(ColorRecipe(ColorId::Background), 10);
        card->setLayoutHints({.fillWidth = true});
        card->setMargins({16, 12, 16, 12});
        card->setSpacing(10);
        if (presence->origin == dot::store::Presence::Origin::User) {
            addLabel(card, tr("Installed on this computer outside the store. Let the store manage it to "
                              "update and remove it here; nothing is downloaded again."),
                     13.5, 400, std::nullopt, true);
            auto* manage = card->addChild<Button>(tr("Manage in Store"));
            manage->setName("store:adopt");
            const std::string package = app.package;
            manage->onClicked = [this, package] { later([this, package] { m_apps.install(package); }); };
            m_actions.push_back({package, manage, nullptr, nullptr, false});
        } else {
            addLabel(card, tr("Part of Dot. It updates with the system in Settings > Software Update."), 13.5, 400,
                     std::nullopt, true);
        }
    }

    if (m_messagePackage == app.package && !m_message.empty()) {
        auto* card = page->addChild<Card>(ColorRecipe(ColorId::Background), 10);
        card->setLayoutHints({.fillWidth = true});
        card->setMargins({16, 12, 16, 12});
        addLabel(card, m_message, 13.5, 500, std::nullopt, true);
        if (m_message.find("Settings") != std::string::npos || m_message.find("Pengaturan") != std::string::npos) {
            auto* settings = card->addChild<Button>(tr("Open Software Update"));
            settings->onClicked = [this] { openSoftwareUpdate(); };
        }
    }

    if (!app.note.empty()) {
        auto* note = page->addChild<Card>(ColorRecipe(Color::rgb(0xFFF1DE)), 10);
        note->setLayoutHints({.fillWidth = true});
        note->setMargins({16, 12, 16, 12});
        addLabel(note, text(app.note), 13.5, 400, ColorRecipe(Color::rgb(0x6B4300)), true);
    }

    if (!app.screenshots.empty()) {
        const std::string path = m_source.screenshotPath(app);
        m_shotApp = app.id;
        if (path.empty()) {
            m_source.fetchScreenshot(app);
        } else {
            const dot::store::Screenshot& shot = app.screenshots.front();
            auto* image = page->addChild<ImageView>(path);
            image->setFillMode(ImageView::FillMode::PreserveAspectFit);
            image->setSmooth(true);
            image->setCornerRadius(12);
            const double width = 760;
            const double height = shot.width > 0 && shot.height > 0 ? width * shot.height / shot.width : width * 0.62;
            image->setLayoutHints({.preferredWidth = width, .preferredHeight = height});
            if (!shot.caption.empty())
                addLabel(page, text(shot.caption), 12.5, 400, secondaryText(), true);
        }
    }

    const auto& description = app.description(m_language);
    if (!description.empty()) {
        addLabel(page, tr("About"), 19, 700);
        for (const dot::store::Block& block : description) {
            if (!block.paragraph.empty()) {
                addLabel(page, block.paragraph, 14, 400, std::nullopt, true);
                continue;
            }
            Column* list = page->addChild<Column>();
            list->setSpacing(4);
            list->setLayoutHints({.fillWidth = true});
            for (const std::string& item : block.items)
                addLabel(list, "•  " + item, 14, 400, std::nullopt, true);
        }
    }

    addLabel(page, tr("Information"), 19, 700);
    auto* info = page->addChild<Grid>(2);
    info->setColumnSpacing(24);
    info->setRowSpacing(8);
    auto fact = [&](const std::string& name, const std::string& value) {
        if (value.empty())
            return;
        addLabel(info, name, 13.5, 400, secondaryText());
        addLabel(info, value, 13.5, 400, std::nullopt, true);
    };
    fact(tr("Source"), app.repo == "dot-apps" ? std::string(tr("Its developer, signed and checked by Dot"))
                                              : std::string(tr("Arch Linux")) + " (" + app.repo + ")");
    fact(tr("Package"), app.package);
    if (const dot::store::Presence* presence = m_apps.presenceOf(app.package))
        fact(tr("Installed"), presence->version);
    if (const auto* update = m_apps.updateOf(app.package))
        fact(tr("Update"), update->version);
    fact(tr("Licence"), app.proprietary ? app.licence + " · " + tr("Proprietary") : app.licence);
    fact(tr("Updates"), tr("Here, in the store, one application at a time"));
    fact(tr("Website"), app.homepage);
}

AppIcon* StoreWindow::addIcon(View* parent, const App& app, double size)
{
    auto* icon = parent->addChild<AppIcon>(size, text(app.name));
    const std::string path = m_source.iconPath(app);
    if (!path.empty())
        icon->setPath(path);
    else
        m_source.fetchIcon(app);
    m_icons[app.id].push_back(icon);
    return icon;
}

void StoreWindow::addAppRow(View* parent, const App& app)
{
    auto* row = parent->addChild<PressableRow>();
    row->setMargins({8, 8, 8, 8});
    row->setSpacing(14);
    row->setLayoutHints({.fillWidth = true});
    const std::string id = app.id;
    row->onClicked = [this, id] { later([this, id] { show({Page::App, id}); }); };
    addIcon(row, app, 52);
    Column* texts = row->addChild<Column>();
    texts->setSpacing(2);
    texts->setLayoutHints({.fillWidth = true});
    addLabel(texts, text(app.name), 15, 600);
    addLabel(texts, text(app.summary), 12.5, 400, secondaryText());
    if (app.proprietary)
        addLabel(texts, tr("Proprietary"), 11, 600, ColorRecipe(Color::rgb(0x8A4B00)));
    addAction(row, app);
}

Button* StoreWindow::addAction(View* parent, const App& app)
{
    auto* button = parent->addChild<Button>();
    const std::string package = app.package;
    const std::string id = app.id;
    button->onClicked = [this, id] {
        later([this, id] {
            if (const App* found = m_source.catalog() ? m_source.catalog()->find(id) : nullptr)
                act(*found);
        });
    };
    m_actions.push_back({package, button, nullptr, nullptr});
    return button;
}

void StoreWindow::refreshActions()
{
    for (const Action& action : m_actions) {
        const bool busyHere = m_apps.isBusy() && m_apps.busyPackage() == action.package;
        const dot::store::AppUpdate* update = m_apps.updateOf(action.package);
        std::string label;
        bool enabled = m_apps.isLoaded() && !m_apps.isBusy();
        if (busyHere) {
            switch (m_apps.action()) {
            case Apps::Action::Installing:
                label = tr("Installing…");
                break;
            case Apps::Action::Updating:
                label = tr("Updating…");
                break;
            default:
                label = tr("Removing…");
                break;
            }
            enabled = false;
        } else if (!m_apps.isLoaded()) {
            label = tr("Get");
        } else if (update && update->ready) {
            label = tr("Update");
        } else if (update) {
            label = tr("Waits for System");
            enabled = false;
        } else if (m_apps.isInstalled(action.package) || m_apps.presenceOf(action.package)) {
            label = tr("Open");
            enabled = true;
        } else {
            label = tr("Get");
        }
        if (action.button && action.main) {
            action.button->setText(label);
            action.button->setEnabled(enabled);
        } else if (action.button) {
            action.button->setEnabled(m_apps.isLoaded() && !m_apps.isBusy());
        }
        if (action.progress) {
            action.progress->setVisible(busyHere);
            if (busyHere) {
                action.progress->setIndeterminate(m_apps.progress() < 0);
                action.progress->setValue(std::max(0, m_apps.progress()) / 100.0);
            }
        }
        if (action.status) {
            std::string status;
            if (busyHere)
                status = m_apps.phase() == Apps::Phase::Downloading ? tr("Downloading") : tr("Installing");
            action.status->setText(status);
        }
    }
}

void StoreWindow::act(const App& app)
{
    if (m_apps.isBusy() || !m_apps.isLoaded())
        return;
    m_messagePackage.clear();
    m_message.clear();
    if (const auto* update = m_apps.updateOf(app.package)) {
        if (update->ready)
            m_apps.update(app.package);
        return;
    }
    if (m_apps.isInstalled(app.package) || m_apps.presenceOf(app.package))
        open(app);
    else
        m_apps.install(app.package);
}

void StoreWindow::open(const App& app)
{
    std::vector<std::string> directories{dot::base::paths::dataHome()};
    for (const std::string& directory : dot::base::paths::dataDirectories())
        directories.push_back(directory);
    const std::string id = app.desktopId.empty() ? app.package + ".desktop" : app.desktopId;
    for (const std::string& directory : directories) {
        const std::string path = directory + "/applications/" + id;
        const std::optional<std::string> contents = dot::base::file::read(path);
        if (!contents)
            continue;
        const std::optional<dot::base::DesktopEntry> entry = dot::base::DesktopEntry::parse(id, path, *contents);
        if (!entry)
            continue;
        std::vector<std::string> command = entry->command();
        if (command.empty())
            continue;
        const std::string program = command.front();
        command.erase(command.begin());
        dot::base::Process::startDetached(program, command);
        return;
    }
    m_messagePackage = app.package;
    m_message = tr("This application has no window to open; it runs in a terminal.");
    if (m_page.kind == Page::App)
        rebuild();
}

void StoreWindow::openSoftwareUpdate()
{
    dot::base::Process::startDetached("dot-settings", {"-m", "softwareupdate"});
}

} // namespace store
