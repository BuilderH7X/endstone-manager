#include "ui/components/Sidebar.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Artwork.hpp"
#include "ui/components/Controls.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QCoreApplication>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr int expandedWidth = design::components::sidebarExpandedWidth;
constexpr int collapsedWidth = design::components::sidebarCollapsedWidth;
constexpr int rowHeight = design::components::sidebarRowHeight;

constexpr const char *titles[] = {
    "Dashboard",
    "Servers",
    "Console",
    "Players",
    "Performance",
    "Content",
    "Configuration",
    "Worlds & Backups"
};
constexpr const char *icons[] = {
    "dashboard",
    "servers",
    "console",
    "players",
    "performance",
    "content",
    "configuration",
    "worlds"
};
static_assert(std::size(titles) == static_cast<int>(Page::Count));
static_assert(std::size(icons) == std::size(titles));

/**
 * @brief Lightweight custom-painted active navigation highlight pill.
 *
 * Replaces per-theme stylesheet painting with a rounded selection fill and crisp
 * 3 px accent edge bar that respects RTL and Dark/Light semantic tokens.
 */
class SidebarIndicator final : public QWidget {
public:
    explicit SidebarIndicator(QWidget *parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("sidebarSelectionIndicator"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    void setAppearance(const Theme &theme)
    {
        theme_ = theme;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (theme_.gradients) {
            QLinearGradient grad(bounds.topLeft(), bounds.topRight());
            grad.setColorAt(0.0, theme_.selection);
            QColor fade = theme_.selection;
            fade.setAlpha(40);
            grad.setColorAt(1.0, fade);
            painter.setBrush(grad);
        } else {
            painter.setBrush(theme_.selection);
        }
        QColor border = theme_.accent;
        border.setAlpha(theme_.light ? 140 : 165);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(bounds, design::radius::md, design::radius::md);

        // Crisp 3 px Fluent accent capsule on the leading edge with subtle soft glow (RTL-aware).
        const bool rtl = layoutDirection() == Qt::RightToLeft;
        const qreal barX = rtl ? (bounds.right() - 4.5) : (bounds.left() + 1.5);
        const qreal barH = qMax(12.0, bounds.height() - 12.0);
        const qreal barY = bounds.top() + (bounds.height() - barH) / 2.0;
        painter.setPen(Qt::NoPen);
        if (theme_.gradients) {
            QColor glow = theme_.accent;
            glow.setAlpha(theme_.light ? 42 : 70);
            painter.setBrush(glow);
            painter.drawRoundedRect(QRectF(barX - 1.5, barY - 1.5, 6.0, barH + 3.0), 3.0, 3.0);
        }
        painter.setBrush(theme_.accent);
        painter.drawRoundedRect(QRectF(barX, barY, 3.0, barH), design::radius::indicator, design::radius::indicator);
    }

private:
    Theme theme_ = Theme::make(false);
};

class NavigationButton final : public QToolButton {
public:
    explicit NavigationButton(QWidget *parent = nullptr) : QToolButton(parent)
    {
    }

    void setExpandProgress(double progress)
    {
        const double clamped = std::clamp(progress, 0.0, 1.0);
        if (std::abs(expandProgress_ - clamped) < 0.002)
            return;
        expandProgress_ = clamped;
        update();
    }

    void setCompact(bool compact)
    {
        if (compact_ == compact)
            return;
        compact_ = compact;
        expandProgress_ = compact ? 0.0 : 1.0;
        update();
    }

    void setAppearance(const Theme &theme, bool selected, const QString &iconName, bool animated)
    {
        theme_ = theme;
        const QColor nextText = selected ? theme.accent : theme.text;
        const QColor nextIcon = selected ? theme.accent : theme.muted;
        const bool textChanged = (textColor_ != nextText);
        const bool iconChanged = (iconColor_ != nextIcon || icon().isNull());
        if (!textChanged && !iconChanged)
            return;

        if (iconChanged) {
            iconColor_ = nextIcon;
            setIcon(interfaceIcon(iconName, nextIcon, 20));
        }
        if (textChanged) {
            if (animated && isVisible() && currentTextColor_.isValid()
                && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
                AnimationEngine::instance().animateColor(
                    this, QStringLiteral("navText"), currentTextColor_, nextText,
                    MotionController::Scope::MicroInteraction, design::motion::navigationHover().durationMs,
                    [this](const QColor &c) {
                        currentTextColor_ = c;
                        update();
                    });
            } else {
                AnimationEngine::instance().cancel(this, QStringLiteral("navText"));
                currentTextColor_ = nextText;
            }
            textColor_ = nextText;
        }
        update();
    }

protected:
    void enterEvent(QEnterEvent *event) override
    {
        QToolButton::enterEvent(event);
        animateHover(1.0);
    }

    void leaveEvent(QEvent *event) override
    {
        QToolButton::leaveEvent(event);
        animateHover(0.0);
        animatePress(0.0);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        QToolButton::mousePressEvent(event);
        if (event->button() == Qt::LeftButton)
            animatePress(1.0);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        QToolButton::mouseReleaseEvent(event);
        animatePress(0.0);
    }

    void hideEvent(QHideEvent *event) override
    {
        AnimationEngine::instance().stopForTarget(this);
        hoverAmount_ = 0.0;
        pressAmount_ = 0.0;
        currentTextColor_ = textColor_;
        QToolButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        if (hoverAmount_ > 0.01 || pressAmount_ > 0.01 || isDown()) {
            QColor tint = isDown() || pressAmount_ > 0.01
                ? (theme_.pressed.isValid() ? theme_.pressed : theme_.hover)
                : theme_.hover;
            const double strength = std::max(hoverAmount_ * 0.55, (isDown() ? 0.8 : pressAmount_ * 0.8));
            tint.setAlpha(std::clamp(static_cast<int>(strength * (theme_.light ? 165 : 135)), 0, 220));
            painter.setPen(Qt::NoPen);
            painter.setBrush(tint);
            painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), design::radius::md, design::radius::md);
        }
        if (hasFocus()) {
            const QColor focusCol = theme_.focus.isValid() ? theme_.focus : theme_.accent;
            painter.setPen(QPen(focusCol, design::components::focusRingWidth));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(rect().adjusted(2, 2, -2, -2), design::radius::md - 1, design::radius::md - 1);
        }

        const bool rtl = layoutDirection() == Qt::RightToLeft;
        const int centeredX = (width() - 20) / 2;
        const int expandedX = rtl ? (width() - 30) : 10;
        const double iconX = centeredX + (expandedX - centeredX) * expandProgress_;
        const double iconScale = 1.0 + 0.10 * hoverAmount_ - 0.04 * pressAmount_;
        if (std::abs(iconScale - 1.0) > 0.005) {
            painter.save();
            painter.translate(iconX + 10.0, height() * 0.5);
            painter.scale(iconScale, iconScale);
            icon().paint(&painter, -10, -10, 20, 20);
            painter.restore();
        } else {
            icon().paint(&painter, static_cast<int>(std::lround(iconX)), (height() - 20) / 2, 20, 20);
        }

        const double labelAlpha = std::clamp((expandProgress_ - 0.35) / 0.65, 0.0, 1.0);
        if (labelAlpha > 0.01 && width() >= 96) {
            QColor fg = currentTextColor_.isValid() ? currentTextColor_ : textColor_;
            fg.setAlphaF(static_cast<float>(labelAlpha));
            painter.setPen(fg);
            painter.setFont(font());
            const QRect textRect = rtl ? rect().adjusted(8, 0, -41, 0) : rect().adjusted(41, 0, -6, 0);
            painter.drawText(textRect, Qt::AlignVCenter | (rtl ? Qt::AlignRight : Qt::AlignLeft), text());
        }
    }

private:
    void animateHover(double target)
    {
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("navHover"), hoverAmount_, target,
            MotionController::Scope::MicroInteraction, design::motion::navigationHover().durationMs,
            [this](double v) {
                hoverAmount_ = v;
                update();
            });
    }

    void animatePress(double target)
    {
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("navPress"), pressAmount_, target,
            MotionController::Scope::MicroInteraction, design::motion::button().durationMs,
            [this](double v) {
                pressAmount_ = v;
                update();
            });
    }

    Theme theme_ = Theme::make(false);
    QColor textColor_;
    QColor currentTextColor_;
    QColor iconColor_;
    double hoverAmount_ = 0.0;
    double pressAmount_ = 0.0;
    double expandProgress_ = 1.0;
    bool compact_ = false;
};

} // namespace

QString pageTitle(Page page)
{
    const int idx = static_cast<int>(page);
    if (idx < 0 || idx >= static_cast<int>(Page::Count))
        return {};
    return QCoreApplication::translate("Navigation", titles[idx]);
}

QString pageIcon(Page page)
{
    const int idx = static_cast<int>(page);
    if (idx < 0 || idx >= static_cast<int>(Page::Count))
        return {};
    return QString::fromLatin1(icons[idx]);
}

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent), contents_(new QWidget(this)), indicator_(new SidebarIndicator(contents_))
{
    setObjectName(QStringLiteral("sidebar"));
    setAttribute(Qt::WA_StyledBackground);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    expanded_ = !QSettings().value(QStringLiteral("sidebar/compact"), false).toBool();
    const int initialWidth = expanded_ ? expandedWidth : collapsedWidth;
    setFixedWidth(initialWidth);
    contents_->setFixedWidth(initialWidth - 1);
    artwork_ = new ArtworkBackdrop(QStringLiteral(":/artwork/sidebar_voxel_cave.jpg"), true, contents_);
    artwork_->setAttribute(Qt::WA_TransparentForMouseEvents);
    indicator_->hide();
    indicator_->lower();
    artwork_->lower();

    auto *layout = new QVBoxLayout(contents_);
    layout->setContentsMargins(11, 10, 11, 12);
    layout->setSpacing(4);
    toggle_ = iconButton(QStringLiteral("chevron"), tr("Collapse sidebar"), theme_.muted);
    toggle_->setParent(contents_);
    toggle_->setObjectName(QStringLiteral("sidebarToggle"));
    connect(toggle_, &QToolButton::clicked, this, [this] { setExpanded(!expanded_, true); });
    auto *header = new QHBoxLayout;
    header->addWidget(toggle_);
    workspaceLabel_ = label(tr("Workspace"), "caption", contents_);
    header->addWidget(workspaceLabel_);
    header->addStretch();
    layout->addLayout(header);
    layout->addSpacing(8);
    for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
        const auto page = static_cast<Page>(i);
        auto *button = new NavigationButton(contents_);
        buttons_[i] = button;
        button->setObjectName(pageIcon(page) + QStringLiteral("Nav"));
        button->setText(pageTitle(page));
        button->setAccessibleName(pageTitle(page));
        button->setFixedHeight(rowHeight);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setCheckable(true);
        button->setAutoExclusive(true);
        button->installEventFilter(this);
        connect(button, &QToolButton::clicked, this, [this, page] {
            if (pageRequested)
                pageRequested(page);
        });
        layout->addWidget(button);
    }
    layout->addStretch();

    quickSwitchLabel_ = label(tr("Active Server"), "caption", contents_);
    layout->addWidget(quickSwitchLabel_);
    serverCard_ = panel("serverCard", contents_);
    serverCard_->setCursor(Qt::PointingHandCursor);
    serverCard_->installEventFilter(this);
    auto *server = new QHBoxLayout(serverCard_);
    server->setContentsMargins(5, 5, 5, 5);
    server->setSpacing(8);
    auto *tile = panel("iconTile", serverCard_);
    tile->setFixedSize(28, 28);
    auto *tileLayout = new QHBoxLayout(tile);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    serverIcon_ = label({}, nullptr, tile);
    tileLayout->addWidget(serverIcon_, 0, Qt::AlignCenter);
    server->addWidget(tile);
    serverTextGroup_ = new QWidget(serverCard_);
    auto *serverLabels = new QVBoxLayout(serverTextGroup_);
    serverLabels->setContentsMargins(0, 0, 0, 0);
    serverLabels->setSpacing(1);
    serverName_ = label(tr("No server selected"), "smallStrong", serverTextGroup_);
    serverName_->setMaximumWidth(108);
    serverLabels->addWidget(serverName_);
    serverStatus_ = label(tr("Offline"), "caption", serverTextGroup_);
    serverLabels->addWidget(serverStatus_);
    server->addWidget(serverTextGroup_, 1);
    switcher_ = iconButton(QStringLiteral("chevron-down"), tr("Switch managed server"), theme_.muted);
    switcher_->setParent(serverCard_);
    switcher_->setObjectName(QStringLiteral("serverSwitcherButton"));
    connect(switcher_, &QToolButton::clicked, this, [this] {
        if (serverRequested) serverRequested(switcher_->mapToGlobal(QPoint(0, switcher_->height())));
    });
    server->addWidget(switcher_);
    layout->addWidget(serverCard_);

    settingsButton_ = new QPushButton(tr("Settings & Tools").replace(QLatin1Char('&'), QLatin1String("&&")), contents_);
    settingsButton_->setObjectName(QStringLiteral("sidebarSettingsButton"));
    settingsButton_->setCursor(Qt::PointingHandCursor);
    settingsButton_->setFocusPolicy(Qt::StrongFocus);
    settingsButton_->setIconSize(QSize(16, 16));
    settingsButton_->setAccessibleName(tr("Settings & Tools"));
    connect(settingsButton_, &QPushButton::clicked, this, [this] {
        if (settingsRequested)
            settingsRequested(settingsButton_->mapToGlobal(QPoint(0, 0)));
    });
    layout->addWidget(settingsButton_);
    setAppearance(theme_, true);
}

void Sidebar::applySidebarWidth(int w)
{
    setFixedWidth(w);
    contents_->setFixedWidth(qMax(1, w - 1));
    artwork_->setGeometry(contents_->rect());
    const double progress = static_cast<double>(w - collapsedWidth) / qMax(1, expandedWidth - collapsedWidth);
    for (auto *button : buttons_) {
        if (button)
            static_cast<NavigationButton *>(button)->setExpandProgress(progress);
    }
    if (indicatorPlaced_) {
        auto *activeBtn = buttons_[static_cast<int>(selected_)];
        if (activeBtn && activeBtn->isVisible()) {
            const QRect g = activeBtn->geometry();
            if (!AnimationEngine::instance().isRunning(indicator_, QStringLiteral("indicatorGeo")))
                indicator_->setGeometry(g);
        }
    }
}

void Sidebar::syncCollapseControls(bool expanded)
{
    const QString description = expanded ? tr("Collapse sidebar") : tr("Expand sidebar");
    toggle_->setToolTip(description);
    toggle_->setAccessibleName(description);
    QPixmap arrow = interfaceIcon(QStringLiteral("chevron"), theme_.muted).pixmap(QSize(18, 18), devicePixelRatioF());
    const bool rtl = layoutDirection() == Qt::RightToLeft;
    if (expanded == rtl)
        arrow = arrow.transformed(QTransform().rotate(180));
    toggle_->setIcon(QIcon(arrow));

    if (workspaceLabel_) workspaceLabel_->setVisible(expanded);
    if (quickSwitchLabel_) quickSwitchLabel_->setVisible(expanded);
    if (serverTextGroup_) serverTextGroup_->setVisible(expanded);
    if (switcher_) switcher_->setVisible(expanded);
    if (settingsButton_) {
        const QString settingsTitle = tr("Settings & Tools");
        settingsButton_->setText(expanded ? QString(settingsTitle).replace(QLatin1Char('&'), QLatin1String("&&")) : QString{});
        settingsButton_->setToolTip(expanded ? tr("Preferences, themes, updates and diagnostics") : settingsTitle);
    }
    for (auto *button : buttons_) {
        button->setToolTip(expanded ? QString{} : button->text());
    }
}

void Sidebar::select(Page page)
{
    const int idx = static_cast<int>(page);
    if (idx < 0 || idx >= static_cast<int>(Page::Count))
        return;
    selected_ = page;
    auto *button = buttons_[idx];
    button->setChecked(true);
    for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
        const auto item = static_cast<Page>(i);
        static_cast<NavigationButton *>(buttons_[i])->setAppearance(theme_, item == page, pageIcon(item), animated_);
    }

    auto &engine = AnimationEngine::instance();
    const QRect target = button->geometry();
    if (!button->isVisible()) {
        engine.cancel(indicator_, QStringLiteral("indicatorGeo"));
        indicator_->hide();
        indicatorPlaced_ = false;
        return;
    }

    auto &motion = MotionController::instance();
    const int indDur = motion.effectiveDuration(design::motion::sidebarIndicatorMs, MotionController::Scope::TabIndicator);
    if (!animated_ || !indicatorPlaced_ || indDur <= 0 || !motion.isMotionEnabled(MotionController::Scope::TabIndicator)) {
        engine.cancel(indicator_, QStringLiteral("indicatorGeo"));
        indicator_->setGeometry(target);
    } else if (indicator_->geometry() != target) {
        const QRect start = indicator_->geometry();
        engine.animateScalar(
            indicator_, QStringLiteral("indicatorGeo"), 0.0, 1.0,
            MotionController::Scope::TabIndicator, indDur,
            [this, start, target](double t) {
                const QRect r(
                    qRound(start.x() + (target.x() - start.x()) * t),
                    qRound(start.y() + (target.y() - start.y()) * t),
                    qRound(start.width() + (target.width() - start.width()) * t),
                    qRound(start.height() + (target.height() - start.height()) * t));
                indicator_->setGeometry(r);
            },
            [this, target] {
                if (buttons_[static_cast<int>(selected_)] && buttons_[static_cast<int>(selected_)]->isVisible())
                    indicator_->setGeometry(buttons_[static_cast<int>(selected_)]->geometry());
                else
                    indicator_->setGeometry(target);
            });
    }
    indicatorPlaced_ = true;
    indicator_->show();
}

void Sidebar::setPageAvailable(Page page, bool available)
{
    const int idx = static_cast<int>(page);
    if (idx < 0 || idx >= static_cast<int>(Page::Count))
        return;
    buttons_[idx]->setVisible(available);
    contents_->layout()->activate();
    indicatorPlaced_ = false;
    select(selected_);
}

void Sidebar::setExpanded(bool expanded, bool persist)
{
    expanded_ = expanded;
    if (persist) {
        QSettings s;
        s.setValue(QStringLiteral("sidebar/compact"), !expanded);
        s.sync();
    }

    const int target = expanded ? expandedWidth : collapsedWidth;
    auto &engine = AnimationEngine::instance();
    auto &motion = MotionController::instance();
    const int widthDur = motion.effectiveDuration(design::motion::sidebarToggle().durationMs, MotionController::Scope::Sidebar);

    if (animated_ && widthDur > 0 && motion.isMotionEnabled(MotionController::Scope::Sidebar) && width() != target) {
        // Hide labels during collapse immediately to prevent text clipping mid-flight; reveal smoothly when expanding.
        if (!expanded)
            syncCollapseControls(false);
        else {
            const QString desc = tr("Collapse sidebar");
            toggle_->setToolTip(desc);
            toggle_->setAccessibleName(desc);
            for (auto *button : buttons_)
                button->setToolTip(QString{});
        }

        const int startW = width();
        engine.animateScalar(
            this, QStringLiteral("sidebarWidth"), static_cast<double>(startW), static_cast<double>(target),
            MotionController::Scope::Sidebar, widthDur,
            [this](double w) {
                applySidebarWidth(static_cast<int>(std::lround(w)));
            },
            [this, expanded, target] {
                applySidebarWidth(target);
                syncCollapseControls(expanded);
                for (auto *button : buttons_)
                    static_cast<NavigationButton *>(button)->setCompact(!expanded);
                if (contents_->layout())
                    contents_->layout()->activate();
                select(selected_);
            });
    } else {
        engine.cancel(this, QStringLiteral("sidebarWidth"));
        applySidebarWidth(target);
        contents_->setFixedHeight(height());
        syncCollapseControls(expanded);
        for (auto *button : buttons_)
            static_cast<NavigationButton *>(button)->setCompact(!expanded);
        if (contents_->layout())
            contents_->layout()->activate();
        select(selected_);
    }
}

void Sidebar::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    static_cast<SidebarIndicator *>(indicator_)->setAppearance(theme);
    const QSettings settings;
    artwork_->setAppearance(theme, settings.value(QStringLiteral("appearance/artwork"), true).toBool()
        && settings.value(QStringLiteral("appearance/sidebarArtwork"), true).toBool()
        && !settings.value(QStringLiteral("appearance/lowResource"), false).toBool());
    auto icon = bundledArtwork(QStringLiteral(":/artwork/server_default.png"), {23, 23}, devicePixelRatioF());
    serverIcon_->setPixmap(icon.isNull() ? interfaceIcon(QStringLiteral("servers"), theme.accent).pixmap(QSize(17, 17), devicePixelRatioF()) : icon);
    switcher_->setIcon(interfaceIcon(QStringLiteral("chevron-down"), theme.muted, 16));
    if (settingsButton_)
        settingsButton_->setIcon(interfaceIcon(QStringLiteral("settings"), theme.accent));
    if (quickSwitchLabel_) {
        const QColor capColor = theme.light ? theme.text : theme.muted;
        quickSwitchLabel_->setStyleSheet(QStringLiteral("color: %1; font-weight: 700; padding-top: 2px;").arg(capColor.name()));
    }
    setExpanded(expanded_, false);
    select(selected_);
}

void Sidebar::setServerStatus(const QString &name, const QString &status)
{
    serverName_->setTextFormat(Qt::PlainText);
    serverName_->setText(serverName_->fontMetrics().elidedText(name, Qt::ElideRight, 108));
    serverName_->setToolTip(name);
    serverStatus_->setText(status);
    if (serverCard_)
        serverCard_->setToolTip(status.isEmpty() ? name : QStringLiteral("%1 — %2").arg(name, status));
}

bool Sidebar::eventFilter(QObject *watched, QEvent *event)
{
    auto *selectedButton = buttons_[static_cast<int>(selected_)];
    if (watched == selectedButton) {
        const auto type = event->type();
        if (type == QEvent::Hide) {
            AnimationEngine::instance().cancel(indicator_, QStringLiteral("indicatorGeo"));
            indicator_->hide();
            indicatorPlaced_ = false;
        } else if (type == QEvent::Show || (selectedButton->isVisible()
                   && (type == QEvent::Move || type == QEvent::Resize))) {
            // A layout pass can move the selected row without changing the selected page.
            AnimationEngine::instance().cancel(indicator_, QStringLiteral("indicatorGeo"));
            indicator_->setGeometry(selectedButton->geometry());
            indicator_->show();
            indicatorPlaced_ = true;
        }
    }
    if (watched == serverCard_ && event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && serverRequested) {
            serverRequested(serverCard_->mapToGlobal(QPoint(serverCard_->width(), 0)));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void Sidebar::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down) {
        const int delta = event->key() == Qt::Key_Up ? -1 : 1;
        int current = -1;
        for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
            if (buttons_[i]->hasFocus()) {
                current = i;
                break;
            }
        }
        if (current < 0)
            current = static_cast<int>(selected_);
        for (int step = 1; step <= static_cast<int>(Page::Count); ++step) {
            const int next = (current + delta * step + static_cast<int>(Page::Count)) % static_cast<int>(Page::Count);
            if (buttons_[next]->isVisible() && buttons_[next]->isEnabled()) {
                buttons_[next]->setFocus();
                event->accept();
                return;
            }
        }
    }
    QWidget::keyPressEvent(event);
}

void Sidebar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    artwork_->setGeometry(contents_->rect());
    if (contents_->height() != height()) {
        contents_->setFixedHeight(height());
        select(selected_);
    }
}

void Sidebar::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().cancel(this, QStringLiteral("sidebarWidth"));
    AnimationEngine::instance().cancel(indicator_, QStringLiteral("indicatorGeo"));
    QWidget::hideEvent(event);
}
