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
#include <QStyle>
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
    "Live Console",
    "Players",
    "Performance",
    "Plugins & Add-ons",
    "Server Config",
    "World & Backups",
    "Settings"
};
constexpr const char *icons[] = {
    "dashboard",
    "servers",
    "console",
    "players",
    "performance",
    "content",
    "configuration",
    "worlds",
    "settings"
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
        // Phoenix v2.0 solid Endstone Purple gradient active pill with soft outer bloom.
        if (theme_.gradients) {
            QColor glow = theme_.accent;
            glow.setAlpha(theme_.light ? 42 : 76);
            painter.setPen(Qt::NoPen);
            painter.setBrush(glow);
            painter.drawRoundedRect(bounds.adjusted(-1.5, -1.0, 1.5, 1.5), design::radius::md + 2, design::radius::md + 2);
            QLinearGradient grad(bounds.topLeft(), bounds.bottomRight());
            grad.setColorAt(0.0, AnimationEngine::lerpColor(theme_.accent, QColor("#C77DFF"), 0.24));
            grad.setColorAt(1.0, AnimationEngine::lerpColor(theme_.accent, QColor("#5A189A"), 0.34));
            painter.setBrush(grad);
        } else {
            painter.setBrush(theme_.accent);
        }
        QColor border = AnimationEngine::lerpColor(theme_.accent, QColor("#FFFFFF"), 0.28);
        border.setAlpha(150);
        painter.setPen(QPen(border, 1.0));
        painter.drawRoundedRect(bounds, design::radius::md, design::radius::md);

        // Specular top edge sheen
        painter.setPen(QPen(QColor(255, 255, 255, theme_.light ? 90 : 48), 1.0));
        painter.drawLine(QPointF(bounds.left() + 10.0, bounds.top() + 1.0),
                         QPointF(bounds.right() - 10.0, bounds.top() + 1.0));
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

    void setBadgeText(const QString &badge)
    {
        if (badgeText_ == badge) return;
        badgeText_ = badge;
        update();
    }

    void setAppearance(const Theme &theme, bool selected, const QString &iconName, bool animated)
    {
        theme_ = theme;
        selected_ = selected;
        const QColor nextText = selected ? QColor("#FFFFFF") : theme.text;
        const QColor nextIcon = selected ? QColor("#FFFFFF") : theme.muted;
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
            int rightReserve = 8;
            if (!badgeText_.isEmpty() && width() >= 150) {
                QFont bf = font();
                bf.setPixelSize(10);
                bf.setWeight(QFont::Bold);
                const QFontMetrics bfm(bf);
                const int bw = bfm.horizontalAdvance(badgeText_) + 12;
                const int bh = 18;
                const QRectF badgeRect(rtl ? 8.0 : (width() - bw - 8.0), (height() - bh) * 0.5, bw, bh);
                QColor bFill = selected_ ? QColor(255, 255, 255, 42) : theme_.inset;
                QColor bBorder = selected_ ? QColor(255, 255, 255, 80) : theme_.border;
                bFill.setAlphaF(static_cast<float>(bFill.alphaF() * labelAlpha));
                bBorder.setAlphaF(static_cast<float>(bBorder.alphaF() * labelAlpha));
                painter.setBrush(bFill);
                painter.setPen(QPen(bBorder, 1.0));
                painter.drawRoundedRect(badgeRect, bh * 0.5, bh * 0.5);
                QColor bText = selected_ ? QColor("#FFFFFF") : theme_.muted;
                bText.setAlphaF(static_cast<float>(labelAlpha));
                painter.setPen(bText);
                painter.setFont(bf);
                painter.drawText(badgeRect, Qt::AlignCenter, badgeText_);
                rightReserve = bw + 14;
                painter.setPen(fg);
                painter.setFont(font());
            }
            const QRect textRect = rtl
                ? rect().adjusted(rightReserve, 0, -41, 0)
                : rect().adjusted(41, 0, -rightReserve, 0);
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
    QString badgeText_;
    bool selected_ = false;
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
    layout->setContentsMargins(12, 14, 12, 14);
    layout->setSpacing(4);

    // Phoenix v2.0 Brand Header (icon + title + version badge + collapse toggle)
    brandWrap_ = new QWidget(contents_);
    auto *brandRow = new QHBoxLayout(brandWrap_);
    brandRow->setContentsMargins(2, 0, 0, 0);
    brandRow->setSpacing(9);
    brandLogo_ = label({}, nullptr, brandWrap_);
    brandLogo_->setFixedSize(32, 32);
    brandRow->addWidget(brandLogo_, 0, Qt::AlignVCenter);
    auto *brandTextCol = new QVBoxLayout;
    brandTextCol->setContentsMargins(0, 0, 0, 0);
    brandTextCol->setSpacing(0);
    brandTitle_ = label(tr("Endstone Manager"), "brand", brandWrap_);
    brandTitle_->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 800;"));
    brandVersion_ = label(QStringLiteral("v2.0.0 - Ender Dragon Redesign"), "caption", brandWrap_);
    brandVersion_->setStyleSheet(QStringLiteral("font-size: 9px; font-weight: 600;"));
    brandVersion_->setWordWrap(true);
    brandTextCol->addWidget(brandTitle_);
    brandTextCol->addWidget(brandVersion_);
    brandRow->addLayout(brandTextCol, 1);
    toggle_ = iconButton(QStringLiteral("chevron"), tr("Collapse sidebar"), theme_.muted);
    toggle_->setParent(brandWrap_);
    toggle_->setObjectName(QStringLiteral("sidebarToggle"));
    connect(toggle_, &QToolButton::clicked, this, [this] { setExpanded(!expanded_, true); });
    brandRow->addWidget(toggle_, 0, Qt::AlignVCenter);
    layout->addWidget(brandWrap_);
    layout->addSpacing(8);

    // Custom-painted animated Active Server mini-card (hover/press glow & subtle scale, no arrow)
    class ActiveServerMiniCard final : public QFrame {
    public:
        explicit ActiveServerMiniCard(QWidget *parent = nullptr) : QFrame(parent)
        {
            setObjectName(QStringLiteral("phoenixActiveServerMini"));
            setAttribute(Qt::WA_Hover, true);
            setCursor(Qt::PointingHandCursor);
        }
        void setOnline(bool online, const Theme &theme)
        {
            online_ = online;
            theme_ = theme;
            update();
        }
    protected:
        void enterEvent(QEnterEvent *e) override
        {
            QFrame::enterEvent(e);
            AnimationEngine::instance().animateScalar(this, QStringLiteral("miniHover"), hover_, 1.0,
                MotionController::Scope::MicroInteraction, 170, [this](double v) { hover_ = v; update(); });
        }
        void leaveEvent(QEvent *e) override
        {
            QFrame::leaveEvent(e);
            AnimationEngine::instance().animateScalar(this, QStringLiteral("miniHover"), hover_, 0.0,
                MotionController::Scope::MicroInteraction, 190, [this](double v) { hover_ = v; update(); });
            AnimationEngine::instance().animateScalar(this, QStringLiteral("miniPress"), press_, 0.0,
                MotionController::Scope::MicroInteraction, 120, [this](double v) { press_ = v; update(); });
        }
        void mousePressEvent(QMouseEvent *e) override
        {
            if (e->button() == Qt::LeftButton)
                AnimationEngine::instance().animateScalar(this, QStringLiteral("miniPress"), press_, 1.0,
                    MotionController::Scope::MicroInteraction, 100, [this](double v) { press_ = v; update(); });
            QFrame::mousePressEvent(e);
        }
        void mouseReleaseEvent(QMouseEvent *e) override
        {
            AnimationEngine::instance().animateScalar(this, QStringLiteral("miniPress"), press_, 0.0,
                MotionController::Scope::MicroInteraction, 140, [this](double v) { press_ = v; update(); });
            QFrame::mouseReleaseEvent(e);
        }
        void paintEvent(QPaintEvent *) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing);
            if (press_ > 0.005) {
                const double sc = 1.0 - 0.028 * press_;
                p.translate(width() * 0.5, height() * 0.5);
                p.scale(sc, sc);
                p.translate(-width() * 0.5, -height() * 0.5);
            }
            const bool isOnline = property("online").toBool();
            const bool light = palette().color(QPalette::Window).lightnessF() > 0.5;
            const QRectF b = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
            const QColor baseBorder = isOnline ? QColor(34, 197, 94, light ? 185 : 175)
                : (light ? QColor("#D7DCE8") : QColor("#343E60"));
            const QColor targetBorder = palette().color(QPalette::Highlight).isValid()
                ? palette().color(QPalette::Highlight) : QColor("#9D4EDD");
            // Multi-layer inset neon glow halo (always subtly visible when online, bright on hover)
            const double glowStrength = std::max(isOnline ? (light ? 0.25 : 0.42) : (light ? 0.0 : 0.14), hover_);
            if (glowStrength > 0.02) {
                const QColor glowCol = AnimationEngine::lerpColor(baseBorder, targetBorder, hover_);
                for (int layer = 3; layer >= 1; --layer) {
                    QColor ring = glowCol;
                    ring.setAlpha(static_cast<int>((light ? 65 : 120) * glowStrength / (layer + 1)));
                    p.setBrush(Qt::NoBrush);
                    p.setPen(QPen(ring, layer * 2.0));
                    p.drawRoundedRect(b.adjusted(-layer * 0.4, -layer * 0.4, layer * 0.4, layer * 0.4),
                                      11.0 + layer * 0.4, 11.0 + layer * 0.4);
                }
            }
            QLinearGradient bg(b.topLeft(), b.bottomRight());
            const QColor darkC1 = AnimationEngine::lerpColor(QColor("#1E243B"), QColor("#283150"), hover_);
            const QColor lightC1 = AnimationEngine::lerpColor(QColor("#FFFFFF"), QColor("#F3F4F8"), hover_);
            const QColor c0 = isOnline
                ? AnimationEngine::lerpColor(QColor(34, 197, 94, light ? 28 : 42), QColor(157, 78, 221, light ? 36 : 84), hover_)
                : AnimationEngine::lerpColor(QColor(157, 78, 221, light ? 14 : 36), QColor(157, 78, 221, light ? 32 : 84), hover_);
            const QColor c1 = light ? lightC1 : darkC1;
            bg.setColorAt(0.0, c0);
            bg.setColorAt(1.0, c1);
            p.setBrush(bg);
            p.setPen(QPen(AnimationEngine::lerpColor(baseBorder, targetBorder, hover_), 1.5));
            p.drawRoundedRect(b, 11.0, 11.0);
            p.setPen(QPen(light ? QColor(255, 255, 255, 190) : QColor(255, 255, 255, static_cast<int>(22 + 30 * hover_)), 1.0));
            p.drawLine(QPointF(b.left() + 12.0, b.top() + 1.0), QPointF(b.right() - 12.0, b.top() + 1.0));
        }
    private:
        bool online_ = false;
        Theme theme_ = Theme::make(false);
        double hover_ = 0.0;
        double press_ = 0.0;
    };

    // Brand header without Workspace button (Item 2)
    workspacePill_ = nullptr;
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

    // Bottom Anchor: Persistent Active Server mini-card ONLY (no arrow, no User Account card).
    quickSwitchLabel_ = label(tr("Active Server:"), "caption", contents_);
    layout->addWidget(quickSwitchLabel_);
    auto *miniCard = new ActiveServerMiniCard(contents_);
    miniCard->setOnline(false, theme_);
    miniCard->installEventFilter(this);
    serverCard_ = miniCard;
    auto *server = new QHBoxLayout(serverCard_);
    server->setContentsMargins(10, 9, 10, 9);
    server->setSpacing(9);
    auto *tile = panel("iconTile", serverCard_);
    tile->setFixedSize(30, 30);
    tile->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *tileLayout = new QHBoxLayout(tile);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    serverIcon_ = label({}, nullptr, tile);
    serverIcon_->setAttribute(Qt::WA_TransparentForMouseEvents);
    tileLayout->addWidget(serverIcon_, 0, Qt::AlignCenter);
    server->addWidget(tile, 0, Qt::AlignVCenter);
    serverTextGroup_ = new QWidget(serverCard_);
    serverTextGroup_->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *serverLabels = new QVBoxLayout(serverTextGroup_);
    serverLabels->setContentsMargins(0, 0, 0, 0);
    serverLabels->setSpacing(2);
    serverName_ = label(tr("No server selected"), "smallStrong", serverTextGroup_);
    serverName_->setMaximumWidth(148);
    serverLabels->addWidget(serverName_);
    auto *statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->setSpacing(5);
    auto *dot = new StatusDot(serverTextGroup_);
    dot->setFixedSize(10, 10);
    serverDot_ = dot;
    serverStatus_ = label(tr("Offline"), "caption", serverTextGroup_);
    serverPing_ = label({}, "caption", serverTextGroup_);
    serverPing_->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700;"));
    statusRow->addWidget(dot);
    statusRow->addWidget(serverStatus_);
    statusRow->addStretch();
    statusRow->addWidget(serverPing_);
    serverLabels->addLayout(statusRow);
    server->addWidget(serverTextGroup_, 1);
    switcher_ = nullptr;
    layout->addWidget(serverCard_);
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

    if (brandTitle_) brandTitle_->setVisible(expanded);
    if (brandVersion_) brandVersion_->setVisible(expanded);
    if (workspacePill_) workspacePill_->setVisible(expanded);
    if (quickSwitchLabel_) quickSwitchLabel_->setVisible(expanded);
    if (serverTextGroup_) serverTextGroup_->setVisible(expanded);
    if (switcher_) switcher_->setVisible(expanded);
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
        AnimationSpringConfig cfg;
        cfg.stiffness = 380.0;
        cfg.damping = 30.0;
        cfg.mass = 0.95;
        engine.animateSpring(
            indicator_, QStringLiteral("indicatorGeo"), 0.0, 1.0,
            MotionController::Scope::TabIndicator,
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
            },
            0.0, cfg);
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
    const QPixmap appIcon = QPixmap(QStringLiteral(":/branding/icon_64.png"))
        .scaled(30, 30, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (brandLogo_ && !appIcon.isNull())
        brandLogo_->setPixmap(appIcon);
    if (workspacePill_) {
        workspacePill_->setIcon(interfaceIcon(QStringLiteral("home"), theme.muted, 15));
    }
    auto icon = bundledArtwork(QStringLiteral(":/artwork/server_default.png"), {24, 24}, devicePixelRatioF());
    serverIcon_->setPixmap(icon.isNull() ? interfaceIcon(QStringLiteral("servers"), theme.accent).pixmap(QSize(18, 18), devicePixelRatioF()) : icon);
    if (switcher_)
        switcher_->setIcon(interfaceIcon(QStringLiteral("chevron-down"), theme.muted, 14));
    if (quickSwitchLabel_) {
        const QColor capColor = theme.light ? theme.text : theme.muted;
        quickSwitchLabel_->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; font-weight: 700; padding-top: 2px;").arg(capColor.name()));
    }
    setExpanded(expanded_, false);
    select(selected_);
}

void Sidebar::setServerStatus(const QString &name, const QString &status, bool online, const QString &pingText)
{
    serverName_->setTextFormat(Qt::PlainText);
    serverName_->setText(serverName_->fontMetrics().elidedText(name, Qt::ElideRight, 118));
    serverName_->setToolTip(name);
    serverStatus_->setText(status);
    if (serverDot_)
        static_cast<StatusDot *>(serverDot_)->setStatus(online ? theme_.success : theme_.muted, online && animated_);
    if (serverPing_ && lastPingStr_ != pingText + (online ? QStringLiteral("|1") : QStringLiteral("|0"))) {
        lastPingStr_ = pingText + (online ? QStringLiteral("|1") : QStringLiteral("|0"));
        serverPing_->setText(pingText);
        serverPing_->setStyleSheet(QStringLiteral("color: %1; font-size: 10px; font-weight: 700;")
            .arg((online ? theme_.success : theme_.muted).name()));
        serverPing_->setVisible(!pingText.isEmpty());
    }
    if (serverCard_) {
        serverCard_->setProperty("online", online);
        serverCard_->setToolTip(status.isEmpty() ? name : QStringLiteral("%1 — %2").arg(name, status));
        const int onlineInt = online ? 1 : 0;
        if (lastMiniOnline_ != onlineInt) {
            lastMiniOnline_ = onlineInt;
            serverCard_->update();
        }
    }
}

void Sidebar::setPlayerCountBadge(int online, int maxPlayers)
{
    auto *btn = static_cast<NavigationButton *>(buttons_[static_cast<int>(Page::Players)]);
    if (!btn) return;
    if (maxPlayers > 0)
        btn->setBadgeText(QStringLiteral("%1/%2").arg(online).arg(maxPlayers));
    else
        btn->setBadgeText(QString::number(qMax(0, online)));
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
            serverRequested(serverCard_->mapToGlobal(QPoint(serverCard_->width() + 6, -4)));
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
