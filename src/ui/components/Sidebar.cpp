#include "ui/components/Sidebar.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QCoreApplication>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace {
constexpr int expandedWidth = 220;
constexpr int collapsedWidth = 62;
constexpr int rowHeight = 35;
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

class NavigationButton final : public QToolButton {
public:
    explicit NavigationButton(QWidget *parent = nullptr) : QToolButton(parent)
    {
        hoverAnim_.setDuration(design::motion::hoverMs);
        hoverAnim_.setEasingCurve(design::motion::standardEase);
        connect(&hoverAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            hoverAmount_ = v.toDouble();
            update();
        });
    }

    void setCompact(bool compact)
    {
        if (compact_ == compact)
            return;
        compact_ = compact;
        update();
    }

    void setAppearance(const Theme &theme, bool selected, const QString &iconName)
    {
        const QColor nextText = selected ? theme.accent : theme.text;
        const QColor nextIcon = selected ? theme.accent : theme.muted;
        if (textColor_ == nextText && iconColor_ == nextIcon && !icon().isNull())
            return;
        textColor_ = nextText;
        iconColor_ = nextIcon;
        setIcon(interfaceIcon(iconName, nextIcon, 20));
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
    }

    void hideEvent(QHideEvent *event) override
    {
        hoverAnim_.stop();
        hoverAmount_ = 0.0;
        QToolButton::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (hoverAmount_ > 0.01 || isDown()) {
            QColor tint = palette().color(QPalette::WindowText);
            tint.setAlpha(isDown() ? 24 : static_cast<int>(15 * hoverAmount_));
            painter.setPen(Qt::NoPen);
            painter.setBrush(tint);
            painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 8, 8);
        }
        if (hasFocus()) {
            painter.setPen(QPen(textColor_, 1, Qt::DashLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(rect().adjusted(2, 2, -2, -2), 7, 7);
        }
        const bool rtl = layoutDirection() == Qt::RightToLeft;
        if (compact_ || width() < 96) {
            icon().paint(&painter, (width() - 20) / 2, (height() - 20) / 2, 20, 20);
            return;
        }
        const int iconX = rtl ? width() - 30 : 10;
        icon().paint(&painter, iconX, (height() - 20) / 2, 20, 20);
        painter.setPen(textColor_);
        painter.setFont(font());
        const QRect textRect = rtl ? rect().adjusted(8, 0, -41, 0) : rect().adjusted(41, 0, -6, 0);
        painter.drawText(textRect, Qt::AlignVCenter | (rtl ? Qt::AlignRight : Qt::AlignLeft), text());
    }

private:
    void animateHover(double target)
    {
        hoverAnim_.stop();
        auto &motion = MotionController::instance();
        const int dur = motion.effectiveDuration(design::motion::hoverMs, MotionController::Scope::MicroInteraction);
        if (dur > 0 && motion.shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
            hoverAnim_.setDuration(dur);
            hoverAnim_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::MicroInteraction));
            hoverAnim_.setStartValue(hoverAmount_);
            hoverAnim_.setEndValue(target);
            motion.trackAnimation(&hoverAnim_);
            hoverAnim_.start();
        } else {
            hoverAmount_ = target;
            update();
        }
    }

    QColor textColor_;
    QColor iconColor_;
    QVariantAnimation hoverAnim_;
    double hoverAmount_ = 0.0;
    bool compact_ = false;
};
}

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

Sidebar::Sidebar(QWidget *parent) : QWidget(parent), contents_(new QWidget(this)),
    indicator_(new QWidget(contents_)), widthAnimation_(this, "minimumWidth"),
    indicatorAnimation_(indicator_, "geometry")
{
    setObjectName("sidebar");
    setAttribute(Qt::WA_StyledBackground);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    expanded_ = !QSettings().value("sidebar/compact", false).toBool();
    const int initialWidth = expanded_ ? expandedWidth : collapsedWidth;
    setFixedWidth(initialWidth);
    contents_->setFixedWidth(initialWidth - 1);
    artwork_ = new ArtworkBackdrop(":/artwork/sidebar_voxel_cave.jpg", true, contents_);
    artwork_->setAttribute(Qt::WA_TransparentForMouseEvents);
    indicator_->setObjectName("sidebarSelectionIndicator");
    indicator_->setAttribute(Qt::WA_TransparentForMouseEvents);
    indicator_->hide();
    indicator_->lower();
    artwork_->lower();
    indicatorAnimation_.setDuration(200);
    indicatorAnimation_.setEasingCurve(QEasingCurve::OutCubic);
    widthAnimation_.setDuration(245);
    widthAnimation_.setEasingCurve(QEasingCurve::InOutCubic);
    connect(&widthAnimation_, &QPropertyAnimation::valueChanged, this, [this](const QVariant &value) {
        const int w = value.toInt();
        setFixedWidth(w);
        contents_->setFixedWidth(qMax(1, w - 1));
        artwork_->setGeometry(contents_->rect());
    });
    connect(&widthAnimation_, &QPropertyAnimation::finished, this, [this] {
        contents_->setFixedWidth(qMax(1, width() - 1));
        artwork_->setGeometry(contents_->rect());
        select(selected_);
    });

    auto *layout = new QVBoxLayout(contents_);
    layout->setContentsMargins(11, 10, 11, 12);
    layout->setSpacing(4);
    toggle_ = iconButton("chevron", tr("Collapse sidebar"), theme_.muted);
    toggle_->setObjectName("sidebarToggle");
    connect(toggle_, &QToolButton::clicked, this, [this] { setExpanded(!expanded_, true); });
    auto *header = new QHBoxLayout;
    header->addWidget(toggle_);
    workspaceLabel_ = label(tr("Workspace"), "caption");
    header->addWidget(workspaceLabel_);
    header->addStretch();
    layout->addLayout(header);
    layout->addSpacing(8);
    for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
        const auto page = static_cast<Page>(i);
        auto *button = new NavigationButton;
        buttons_[i] = button;
        button->setObjectName(pageIcon(page) + "Nav");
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

    quickSwitchLabel_ = label(tr("Active Server"), "caption");
    layout->addWidget(quickSwitchLabel_);
    serverCard_ = panel("serverCard");
    serverCard_->setCursor(Qt::PointingHandCursor);
    serverCard_->installEventFilter(this);
    auto *server = new QHBoxLayout(serverCard_);
    server->setContentsMargins(5, 5, 5, 5);
    server->setSpacing(8);
    auto *tile = panel("iconTile");
    tile->setFixedSize(28, 28);
    auto *tileLayout = new QHBoxLayout(tile);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    serverIcon_ = label({});
    tileLayout->addWidget(serverIcon_, 0, Qt::AlignCenter);
    server->addWidget(tile);
    serverTextGroup_ = new QWidget;
    auto *serverLabels = new QVBoxLayout(serverTextGroup_);
    serverLabels->setContentsMargins(0, 0, 0, 0);
    serverLabels->setSpacing(1);
    serverName_ = label(tr("No server selected"), "smallStrong");
    serverName_->setMaximumWidth(108);
    serverLabels->addWidget(serverName_);
    serverStatus_ = label(tr("Offline"), "caption");
    serverLabels->addWidget(serverStatus_);
    server->addWidget(serverTextGroup_, 1);
    switcher_ = iconButton("chevron", tr("Switch managed server"), theme_.muted);
    switcher_->setObjectName("serverSwitcherButton");
    connect(switcher_, &QToolButton::clicked, this, [this] {
        if (serverRequested) serverRequested(switcher_->mapToGlobal(QPoint(0, switcher_->height())));
    });
    server->addWidget(switcher_);
    layout->addWidget(serverCard_);

    settingsButton_ = new QPushButton(tr("Settings & Tools").replace(QLatin1Char('&'), QLatin1String("&&")), this);
    settingsButton_->setObjectName("sidebarSettingsButton");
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
        static_cast<NavigationButton *>(buttons_[i])->setAppearance(theme_, item == page, pageIcon(item));
    }
    const QRect target = button->geometry();
    indicatorAnimation_.stop();
    if (!button->isVisible()) {
        indicator_->hide();
        indicatorPlaced_ = false;
        return;
    }
    auto &motion = MotionController::instance();
    const int indDur = motion.effectiveDuration(design::motion::sidebarIndicatorMs, MotionController::Scope::TabIndicator);
    if (!animated_ || !indicatorPlaced_ || indDur <= 0 || !motion.isMotionEnabled(MotionController::Scope::TabIndicator)) {
        indicator_->setGeometry(target);
    } else if (indicator_->geometry() != target) {
        indicatorAnimation_.setDuration(indDur);
        indicatorAnimation_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::TabIndicator));
        indicatorAnimation_.setStartValue(indicator_->geometry());
        indicatorAnimation_.setEndValue(target);
        motion.trackAnimation(&indicatorAnimation_);
        indicatorAnimation_.start();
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
    if (persist)
        QSettings().setValue("sidebar/compact", !expanded);
    widthAnimation_.stop();
    const int target = expanded ? expandedWidth : collapsedWidth;
    auto &motion = MotionController::instance();
    const int widthDur = motion.effectiveDuration(design::motion::sidebarWidthMs, MotionController::Scope::Sidebar);
    if (animated_ && widthDur > 0 && motion.isMotionEnabled(MotionController::Scope::Sidebar) && width() != target) {
        widthAnimation_.setDuration(widthDur);
        widthAnimation_.setStartValue(width());
        widthAnimation_.setEndValue(target);
        motion.trackAnimation(&widthAnimation_);
        widthAnimation_.start();
    } else {
        setFixedWidth(target);
        contents_->setFixedWidth(target - 1);
        contents_->setFixedHeight(height());
        artwork_->setGeometry(contents_->rect());
    }

    const QString description = expanded ? tr("Collapse sidebar") : tr("Expand sidebar");
    toggle_->setToolTip(description);
    toggle_->setAccessibleName(description);
    QPixmap arrow = interfaceIcon("chevron", theme_.muted).pixmap(QSize(18, 18), devicePixelRatioF());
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
        auto *nav = static_cast<NavigationButton *>(button);
        nav->setCompact(!expanded);
        button->setToolTip(expanded ? QString{} : button->text());
    }
}

void Sidebar::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    const auto fill = theme.gradients ? QString("qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %1,stop:1 %2)")
        .arg(theme.selection.name(), theme.sidebar.name()) : theme.selection.name();
    indicator_->setStyleSheet(QString("background: %1; border: 1px solid %2; border-radius: 7px;").arg(fill, theme.accent.name()));
    const QSettings settings;
    artwork_->setAppearance(theme, settings.value("appearance/artwork", true).toBool()
        && settings.value("appearance/sidebarArtwork", true).toBool() && !settings.value("appearance/lowResource", false).toBool());
    auto icon = bundledArtwork(":/artwork/server_default.png", {23, 23}, devicePixelRatioF());
    serverIcon_->setPixmap(icon.isNull() ? interfaceIcon("servers", theme.accent).pixmap(QSize(17, 17), devicePixelRatioF()) : icon);
    switcher_->setIcon(interfaceIcon("chevron", theme.muted));
    if (settingsButton_)
        settingsButton_->setIcon(interfaceIcon("settings", theme.accent));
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
        serverCard_->setToolTip(status.isEmpty() ? name : QString("%1 — %2").arg(name, status));
}

bool Sidebar::eventFilter(QObject *watched, QEvent *event)
{
    auto *selectedButton = buttons_[static_cast<int>(selected_)];
    if (watched == selectedButton) {
        const auto type = event->type();
        if (type == QEvent::Hide) {
            indicatorAnimation_.stop();
            indicator_->hide();
            indicatorPlaced_ = false;
        } else if (type == QEvent::Show || (selectedButton->isVisible()
                   && (type == QEvent::Move || type == QEvent::Resize))) {
            // A layout pass can move the selected row without changing the selected page.
            indicatorAnimation_.stop();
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
