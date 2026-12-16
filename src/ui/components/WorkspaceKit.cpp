#include "ui/components/WorkspaceKit.hpp"
#include "ui/components/Controls.hpp"

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QVBoxLayout>

namespace {
QString escapeButtonText(QString text)
{
    static const QRegularExpression singleAmpersand(QStringLiteral("&(?!&)"));
    return text.replace(singleAmpersand, QStringLiteral("&&"));
}

const char *toneName(NoticeTone tone)
{
    switch (tone) {
    case NoticeTone::Info: return "info";
    case NoticeTone::Accent: return "accent";
    case NoticeTone::Warning: return "warning";
    case NoticeTone::Error: return "error";
    case NoticeTone::Muted:
    default: return "muted";
    }
}

QColor toneColor(NoticeTone tone, const Theme &theme)
{
    switch (tone) {
    case NoticeTone::Info: return theme.info;
    case NoticeTone::Accent: return theme.accent;
    case NoticeTone::Warning: return theme.warning;
    case NoticeTone::Error: return theme.error;
    case NoticeTone::Muted:
    default: return theme.muted;
    }
}

void repolish(QWidget *widget)
{
    if (!widget) return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}
}

StatusBadge::StatusBadge(const QString &text, NoticeTone tone, QWidget *parent)
    : QLabel(text, parent), tone_(tone), hasText_(!text.isEmpty())
{
    setObjectName("statusBadge");
    setTextFormat(Qt::PlainText);
    setAlignment(Qt::AlignCenter);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    // Never call setVisible(true) while parentless: Qt on Windows creates a flashing native HWND.
    if (!hasText_)
        hide();
    applyStyle();
}

void StatusBadge::setBadge(const QString &text, NoticeTone tone)
{
    tone_ = tone;
    hasText_ = !text.isEmpty();
    setText(text);
    if (!hasText_)
        hide();
    else if (parentWidget())
        setVisible(true);
    applyStyle();
}

void StatusBadge::changeEvent(QEvent *event)
{
    QLabel::changeEvent(event);
    if (event->type() == QEvent::ParentChange && parentWidget())
        setVisible(hasText_);
}

void StatusBadge::setAppearance(const Theme &theme)
{
    theme_ = theme;
    applyStyle();
}

void StatusBadge::applyStyle()
{
    const QColor color = toneColor(tone_, theme_);
    QColor fill = color;
    const bool light = theme_.background.lightnessF() > 0.5;
    fill.setAlpha(light ? 26 : 34);
    QColor border = color;
    border.setAlpha(light ? 115 : 130);
    setStyleSheet(QString("QLabel#statusBadge { background: %1; color: %2; border: 1px solid %3; "
                          "border-radius: 10px; padding: 2px 9px; font-size: 11px; font-weight: 600; }")
        .arg(fill.name(QColor::HexArgb), color.name(), border.name(QColor::HexArgb)));
}

PageHeader::PageHeader(const QString &title, const QString &subtitle, QWidget *parent) : QFrame(parent)
{
    setObjectName("workspaceHeader");
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 2, 0, 6);
    outer->setSpacing(12);

    auto *left = new QVBoxLayout;
    left->setSpacing(3);
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(10);
    title_ = label(title, "heading", this);
    badge_ = new StatusBadge({}, NoticeTone::Muted, this);
    titleRow->addWidget(title_);
    titleRow->addWidget(badge_);
    titleRow->addStretch();
    left->addLayout(titleRow);

    subtitle_ = label(subtitle, "caption", this);
    subtitle_->setWordWrap(true);
    subtitle_->setVisible(!subtitle.isEmpty());
    left->addWidget(subtitle_);
    outer->addLayout(left, 1);

    actions_ = new QHBoxLayout;
    actions_->setSpacing(8);
    outer->addLayout(actions_);
}

void PageHeader::setTitle(const QString &title) { title_->setText(title); }

void PageHeader::setSubtitle(const QString &subtitle)
{
    subtitle_->setText(subtitle);
    subtitle_->setVisible(!subtitle.isEmpty());
}

void PageHeader::setContextBadge(const QString &text, NoticeTone tone)
{
    badge_->setToolTip(text);
    const QString compact = text.size() > 36 ? text.left(33) + QStringLiteral("…") : text;
    badge_->setBadge(compact, tone);
    badge_->setMaximumWidth(280);
}

void PageHeader::addAction(QWidget *widget)
{
    if (widget) actions_->addWidget(widget);
}

void PageHeader::setAppearance(const Theme &theme)
{
    badge_->setAppearance(theme);
}

SectionTabs::SectionTabs(QWidget *parent) : QWidget(parent)
{
    setObjectName("sectionTabsBar");
    setFocusPolicy(Qt::StrongFocus);
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(0, 0, 0, 2);
    layout_->setSpacing(6);
    layout_->addStretch();
}

int SectionTabs::addTab(const QString &id, const QString &title, const QString &icon, const QString &tooltip)
{
    auto *button = new QPushButton(escapeButtonText(title), this);
    button->setAccessibleName(title);
    button->setObjectName("sectionTab");
    button->setProperty("sectionId", id);
    button->setProperty("activeTab", false);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setIconSize(QSize(15, 15));
    if (!tooltip.isEmpty()) button->setToolTip(tooltip);
    if (!icon.isEmpty()) button->setIcon(interfaceIcon(icon, theme_.muted));
    const int insertAt = tabs_.size();
    layout_->insertWidget(insertAt, button);
    tabs_.append({id, icon, button});
    connect(button, &QPushButton::clicked, this, [this, id] { setCurrentId(id, true); });
    return insertAt;
}

void SectionTabs::setCurrentId(const QString &id, bool notify)
{
    if (id.isEmpty()) return;
    bool found = false;
    for (const auto &tab : tabs_) {
        if (tab.id == id && tab.button->isEnabled()) {
            found = true;
            break;
        }
    }
    if (!found) return;
    const bool changed = currentId_ != id;
    currentId_ = id;
    for (const auto &tab : tabs_) {
        const bool active = tab.id == currentId_;
        tab.button->setProperty("activeTab", active);
        if (!tab.iconName.isEmpty())
            tab.button->setIcon(interfaceIcon(tab.iconName, active ? theme_.accent : theme_.muted));
        repolish(tab.button);
    }
    if (notify && changed && currentChanged)
        currentChanged(currentId_);
}

QString SectionTabs::currentId() const { return currentId_; }

void SectionTabs::setTabVisible(const QString &id, bool visible)
{
    for (const auto &tab : tabs_) {
        if (tab.id == id) tab.button->setVisible(visible);
    }
}

void SectionTabs::setTabEnabled(const QString &id, bool enabled)
{
    for (const auto &tab : tabs_) {
        if (tab.id == id) tab.button->setEnabled(enabled);
    }
}

void SectionTabs::setAppearance(const Theme &theme)
{
    theme_ = theme;
    for (const auto &tab : tabs_) {
        const bool active = tab.id == currentId_;
        if (!tab.iconName.isEmpty())
            tab.button->setIcon(interfaceIcon(tab.iconName, active ? theme.accent : theme.muted));
        repolish(tab.button);
    }
}

void SectionTabs::keyPressEvent(QKeyEvent *event)
{
    if (tabs_.isEmpty()) {
        QWidget::keyPressEvent(event);
        return;
    }
    const bool rtl = layoutDirection() == Qt::RightToLeft;
    int step = 0;
    if (event->key() == Qt::Key_Right) step = rtl ? -1 : 1;
    else if (event->key() == Qt::Key_Left) step = rtl ? 1 : -1;
    if (step == 0) {
        QWidget::keyPressEvent(event);
        return;
    }
    int current = 0;
    for (int i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].id == currentId_) {
            current = i;
            break;
        }
    }
    for (int offset = 1; offset <= tabs_.size(); ++offset) {
        const int idx = (current + step * offset + tabs_.size()) % tabs_.size();
        if (tabs_[idx].button->isVisible() && tabs_[idx].button->isEnabled()) {
            setCurrentId(tabs_[idx].id, true);
            tabs_[idx].button->setFocus();
            event->accept();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

ContentCard::ContentCard(const QString &title, const QString &description, QWidget *parent) : QFrame(parent)
{
    setObjectName("card");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    title_ = label(title, "section", this);
    title_->setWordWrap(true);
    badge_ = new StatusBadge({}, NoticeTone::Muted, this);
    header->addWidget(title_, 1);
    header->addWidget(badge_);
    layout->addLayout(header);

    description_ = label(description, "caption", this);
    description_->setWordWrap(true);
    description_->setVisible(!description.isEmpty());
    layout->addWidget(description_);

    metadata_ = label({}, "muted", this);
    metadata_->setWordWrap(true);
    metadata_->hide();
    layout->addWidget(metadata_);

    actions_ = new QHBoxLayout;
    actions_->setSpacing(8);
    actions_->addStretch();
    layout->addLayout(actions_);
}

void ContentCard::setTitle(const QString &title) { title_->setText(title); }

void ContentCard::setDescription(const QString &description)
{
    description_->setText(description);
    description_->setVisible(!description.isEmpty());
}

void ContentCard::setBadge(const QString &text, NoticeTone tone)
{
    badge_->setBadge(text, tone);
}

void ContentCard::setMetadata(const QString &text)
{
    metadata_->setText(text);
    metadata_->setVisible(!text.isEmpty());
}

void ContentCard::addAction(QWidget *widget)
{
    if (widget) actions_->insertWidget(qMax(0, actions_->count() - 1), widget);
}

void ContentCard::setAppearance(const Theme &theme)
{
    badge_->setAppearance(theme);
}

EmptyState::EmptyState(const QString &icon, const QString &title, const QString &description, QWidget *parent)
    : QFrame(parent), iconName_(icon)
{
    setObjectName("emptyStateCard");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(8);
    layout->addStretch();

    icon_ = label({});
    icon_->setAlignment(Qt::AlignCenter);
    layout->addWidget(icon_);

    title_ = label(title, "section");
    title_->setAlignment(Qt::AlignCenter);
    title_->setWordWrap(true);
    layout->addWidget(title_);

    description_ = label(description, "caption");
    description_->setAlignment(Qt::AlignCenter);
    description_->setWordWrap(true);
    layout->addWidget(description_);

    actionSlot_ = new QHBoxLayout;
    actionSlot_->addStretch();
    actionSlot_->addStretch();
    layout->addLayout(actionSlot_);
    layout->addStretch();
    setAppearance(theme_, false);
}

void EmptyState::setState(const QString &icon, const QString &title, const QString &description)
{
    iconName_ = icon;
    title_->setText(title);
    description_->setText(description);
    setAppearance(theme_, false);
}

ActionButton *EmptyState::setPrimaryAction(const QString &text, const QString &icon, std::function<void()> callback)
{
    clearPrimaryAction();
    action_ = new ActionButton(text, icon, true);
    action_->setAppearance(theme_, false);
    if (callback) connect(action_, &QPushButton::clicked, this, std::move(callback));
    actionSlot_->insertWidget(1, action_);
    return action_;
}

void EmptyState::clearPrimaryAction()
{
    if (!action_) return;
    actionSlot_->removeWidget(action_);
    action_->deleteLater();
    action_ = nullptr;
}

void EmptyState::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    icon_->setPixmap(interfaceIcon(iconName_, theme.accent).pixmap(QSize(28, 28), devicePixelRatioF()));
    if (action_) action_->setAppearance(theme, animated);
}

SettingsRow::SettingsRow(const QString &title, const QString &explanation, QWidget *control, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 4, 0, 4);
    layout->setSpacing(14);

    auto *text = new QVBoxLayout;
    text->setSpacing(2);
    auto *heading = label(title, "smallStrong", this);
    heading->setWordWrap(true);
    text->addWidget(heading);
    if (!explanation.isEmpty()) {
        auto *hint = label(explanation, "caption", this);
        hint->setWordWrap(true);
        text->addWidget(hint);
    }
    layout->addLayout(text, 1);
    if (control) layout->addWidget(control, 0, Qt::AlignVCenter);
}

ExpandableSection::ExpandableSection(const QString &title, bool expanded, QWidget *parent)
    : QFrame(parent), expanded_(expanded)
{
    setObjectName("card");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(8);

    toggle_ = new QPushButton(escapeButtonText(title), this);
    toggle_->setAccessibleName(title);
    toggle_->setObjectName("expandableToggle");
    toggle_->setCursor(Qt::PointingHandCursor);
    toggle_->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(toggle_);

    body_ = new QWidget(this);
    bodyLayout_ = new QVBoxLayout(body_);
    bodyLayout_->setContentsMargins(0, 4, 0, 2);
    bodyLayout_->setSpacing(8);
    body_->setVisible(expanded_);
    layout->addWidget(body_);

    connect(toggle_, &QPushButton::clicked, this, [this] { setExpanded(!expanded_); });
    setAppearance(theme_);
}

void ExpandableSection::setExpanded(bool expanded)
{
    expanded_ = expanded;
    body_->setVisible(expanded);
    setAppearance(theme_);
}

void ExpandableSection::setAppearance(const Theme &theme)
{
    theme_ = theme;
    QPixmap arrow = interfaceIcon("chevron", theme.muted).pixmap(QSize(14, 14), devicePixelRatioF());
    if (expanded_)
        arrow = arrow.transformed(QTransform().rotate(-90));
    toggle_->setIcon(QIcon(arrow));
}

InlineNotice::InlineNotice(NoticeTone tone, QWidget *parent) : QFrame(parent), tone_(tone)
{
    setObjectName("inlineNotice");
    setProperty("tone", toneName(tone));
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(12, 9, 12, 9);
    row->setSpacing(10);

    icon_ = label({});
    row->addWidget(icon_, 0, Qt::AlignTop);

    auto *text = new QVBoxLayout;
    text->setSpacing(2);
    title_ = label({}, "smallStrong");
    title_->setWordWrap(true);
    message_ = label({}, "caption");
    message_->setWordWrap(true);
    text->addWidget(title_);
    text->addWidget(message_);
    row->addLayout(text, 1);

    primary_ = new QPushButton(this);
    primary_->setObjectName("noticeAction");
    primary_->setCursor(Qt::PointingHandCursor);
    primary_->hide();
    row->addWidget(primary_);

    secondary_ = new QPushButton(this);
    secondary_->setObjectName("noticeAction");
    secondary_->setCursor(Qt::PointingHandCursor);
    secondary_->hide();
    row->addWidget(secondary_);
    setAppearance(theme_, false);
}

void InlineNotice::setNotice(NoticeTone tone, const QString &title, const QString &message)
{
    tone_ = tone;
    setProperty("tone", toneName(tone));
    title_->setText(title);
    title_->setVisible(!title.isEmpty());
    message_->setText(message);
    message_->setVisible(!message.isEmpty());
    setAppearance(theme_, false);
    repolish(this);
}

void InlineNotice::setActions(const QString &primaryText, std::function<void()> primaryCallback,
                              const QString &secondaryText, std::function<void()> secondaryCallback)
{
    primary_->disconnect();
    secondary_->disconnect();
    primary_->setText(primaryText);
    primary_->setVisible(!primaryText.isEmpty());
    if (!primaryText.isEmpty() && primaryCallback)
        connect(primary_, &QPushButton::clicked, this, std::move(primaryCallback));
    secondary_->setText(secondaryText);
    secondary_->setVisible(!secondaryText.isEmpty());
    if (!secondaryText.isEmpty() && secondaryCallback)
        connect(secondary_, &QPushButton::clicked, this, std::move(secondaryCallback));
}

void InlineNotice::clearActions()
{
    primary_->disconnect();
    secondary_->disconnect();
    primary_->hide();
    secondary_->hide();
}

void InlineNotice::setAppearance(const Theme &theme, bool)
{
    theme_ = theme;
    const QColor color = toneColor(tone_, theme);
    icon_->setPixmap(interfaceIcon("performance", color).pixmap(QSize(16, 16), devicePixelRatioF()));
    QColor fill = color;
    const bool light = theme.background.lightnessF() > 0.5;
    fill.setAlpha(light ? 22 : 28);
    QColor border = color;
    border.setAlpha(light ? 95 : 110);
    setStyleSheet(QString("QFrame#inlineNotice { background: %1; border: 1px solid %2; border-radius: 10px; }")
        .arg(fill.name(QColor::HexArgb), border.name(QColor::HexArgb)));
}
