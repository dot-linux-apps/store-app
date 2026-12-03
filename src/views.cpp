// SPDX-FileCopyrightText: 2026 Dot
// SPDX-License-Identifier: BSD-3-Clause

#include "views.h"

#include "ui/color_id.h"
#include "ui/color_provider.h"
#include "ui/painter.h"
#include "ui/theme.h"

using namespace dot::ui;

namespace store {

Card::Card(ColorRecipe fill, double radius)
    : m_fill(std::move(fill))
    , m_radius(radius)
{
}

void Card::setFill(ColorRecipe fill)
{
    m_fill = std::move(fill);
    requestPaint();
}

void Card::paint(Painter& painter)
{
    painter.fillRoundedRect(localRect(), m_radius, m_fill.resolve());
}

PressableRow::PressableRow() = default;

void PressableRow::setSelected(bool selected)
{
    if (m_selected == selected)
        return;
    m_selected = selected;
    requestPaint();
}

void PressableRow::paint(Painter& painter)
{
    const Theme& theme = Theme::current();
    if (m_selected)
        painter.fillRoundedRect(localRect(), theme.smallRadius, color(ColorId::Highlight).withAlpha(0.16));
    else if (m_pressed)
        painter.fillRoundedRect(localRect(), theme.smallRadius, color(ColorId::ItemPressed));
    else if (m_hovered)
        painter.fillRoundedRect(localRect(), theme.smallRadius, color(ColorId::Text).withAlpha(0.05));
}

void PressableRow::pointerEnter()
{
    m_hovered = true;
    requestPaint();
}

void PressableRow::pointerLeave()
{
    m_hovered = false;
    m_pressed = false;
    requestPaint();
}

void PressableRow::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left)
        return;
    m_pressed = true;
    requestPaint();
}

void PressableRow::pointerRelease(const PointerEvent& event)
{
    const bool click = m_pressed && localRect().contains(event.position);
    m_pressed = false;
    requestPaint();
    if (click && onClicked) {
        // A copy: the callback may rebuild the page this row is on.
        auto callback = onClicked;
        callback();
    }
}

AppIcon::AppIcon(double size, const std::string& name)
    : m_size(size)
{
    m_image = addChild<ImageView>();
    m_image->setFillMode(ImageView::FillMode::PreserveAspectFit);
    m_image->setSmooth(true);
    m_image->setVisible(false);
    m_letter = addChild<Label>(name.empty() ? std::string("?") : name.substr(0, 1));
    m_letter->setFontSize(size * 0.42);
    m_letter->setWeight(700);
    m_letter->setColor(ColorRecipe(Color::rgb(0xFFFFFF)));
    m_letter->setTextAlignment(Label::TextAlignment::Center);
    m_letter->setVerticallyCentered(true);
    setLayoutHints({.preferredWidth = size, .preferredHeight = size});
}

void AppIcon::setPath(const std::string& path)
{
    m_hasImage = !path.empty();
    if (m_hasImage)
        m_image->setSource(path);
    m_image->setVisible(m_hasImage);
    m_letter->setVisible(!m_hasImage);
    requestPaint();
}

void AppIcon::layout()
{
    m_image->setGeometry(localRect());
    m_letter->setGeometry(localRect());
}

void AppIcon::paint(Painter& painter)
{
    if (!m_hasImage)
        painter.fillRoundedRect(localRect(), m_size * 0.24, Color::rgb(0x3A4150));
}

Label* addLabel(View* parent, const std::string& text, double size, int weight, std::optional<ColorRecipe> color,
                bool wrap)
{
    Label* label = parent->addChild<Label>(text);
    label->setFontSize(size);
    if (weight != 400)
        label->setWeight(weight);
    if (color)
        label->setColor(*color);
    if (wrap) {
        label->setWrap(true);
        label->setLayoutHints({.fillWidth = true});
    } else {
        label->setElide(Label::Elide::Right);
    }
    return label;
}

} // namespace store
