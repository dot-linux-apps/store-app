// SPDX-FileCopyrightText: 2026 Dot
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <map>
#include <string>
#include <vector>

#include "base/signal.h"
#include "dot/store/apps.h"
#include "dot/store/catalog.h"
#include "ui/window.h"

namespace dot::ui {
class Button;
class Column;
class Label;
class ProgressBar;
class ScrollView;
class SearchField;
class View;
} // namespace dot::ui

namespace store {

class AppIcon;
class PressableRow;

// The Dot Store (ADR 0010): the catalogue Dot curates, and the applications installed
// from it, which install, update and go away here. Dot itself updates in Settings.
class StoreWindow
{
public:
    StoreWindow();
    ~StoreWindow();

    dot::ui::Window& window() { return m_window; }
    // Opens an application's page once the catalogue is there (dot-store --app ID).
    void openAppWhenReady(const std::string& id);

private:
    class Root;

    struct Page
    {
        enum Kind { Discover, Category, Search, Updates, Installed, App } kind = Discover;
        std::string argument;
        bool operator==(const Page&) const = default;
    };

    // Buttons and progress that follow an application's state without a rebuild.
    struct Action
    {
        std::string package;
        dot::ui::Button* button = nullptr;
        dot::ui::ProgressBar* progress = nullptr;
        dot::ui::Label* status = nullptr;
        // The main button follows the state (Get, Open, Update); another is only
        // disabled while a transaction runs.
        bool main = true;
    };

    void show(const Page& page, bool remember = true);
    void back();
    void forward();
    void updateNavigation();
    void rebuild();
    void buildSidebar();
    void markSidebar();
    void refreshActions();
    void updateBadge();
    void watchCatalogue();

    void buildDiscover(dot::ui::Column* page);
    void buildList(dot::ui::Column* page, const std::string& title, const std::vector<const dot::store::App*>& apps,
                   const std::string& empty);
    void buildUpdates(dot::ui::Column* page);
    void buildInstalled(dot::ui::Column* page);
    void buildApp(dot::ui::Column* page, const dot::store::App& app);
    void buildMessage(dot::ui::Column* page, const std::string& title, const std::string& text);

    void addAppRow(dot::ui::View* parent, const dot::store::App& app);
    AppIcon* addIcon(dot::ui::View* parent, const dot::store::App& app, double size);
    dot::ui::Button* addAction(dot::ui::View* parent, const dot::store::App& app);
    void act(const dot::store::App& app);
    void open(const dot::store::App& app);
    void openSoftwareUpdate();

    std::string text(const dot::store::Text& value) const;
    const dot::store::App* appOfPackage(const std::string& package) const;

    dot::ui::Window m_window;
    Root* m_root = nullptr;
    dot::store::CatalogSource m_source;
    dot::store::Apps m_apps;
    std::string m_language;

    Page m_page;
    std::vector<Page> m_history;
    std::vector<Page> m_forwardHistory;
    std::string m_pendingApp;
    std::vector<std::string> m_watched;
    // The outcome of the last transaction, shown on its application's page.
    std::string m_messagePackage;
    std::string m_message;

    std::vector<Action> m_actions;
    std::map<std::string, std::vector<AppIcon*>> m_icons;
    std::vector<std::pair<Page, PressableRow*>> m_navigation;
    dot::ui::Label* m_updatesBadge = nullptr;
    // The application page waiting for its screenshot.
    std::string m_shotApp;

    std::vector<dot::base::Subscription> m_subscriptions;
};

} // namespace store
