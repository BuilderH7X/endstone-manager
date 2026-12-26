#include "ui/components/NotificationCenter.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QComboBox>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kFilterImportant = 100;

QColor colorForSeverity(alerts::AlertSeverity s, const Theme &theme)
{
    switch (s) {
    case alerts::AlertSeverity::Critical: return theme.error;
    case alerts::AlertSeverity::Warning:  return theme.warning;
    case alerts::AlertSeverity::Success:  return theme.success;
    case alerts::AlertSeverity::Info:     return theme.info;
    }
    return theme.accent;
}

QString actionLabelFor(alerts::AlertTarget target)
{
    switch (target) {
    case alerts::AlertTarget::Dashboard:     return QStringLiteral("Open");
    case alerts::AlertTarget::Console:       return QStringLiteral("Console");
    case alerts::AlertTarget::Performance:   return QStringLiteral("Performance");
    case alerts::AlertTarget::Players:       return QStringLiteral("Players");
    case alerts::AlertTarget::Backups:       return QStringLiteral("Backups");
    case alerts::AlertTarget::Configuration: return QStringLiteral("Config");
    case alerts::AlertTarget::Diagnostics:   return QStringLiteral("Diagnostics");
    case alerts::AlertTarget::Settings:      return QStringLiteral("Settings");
    case alerts::AlertTarget::None:          break;
    }
    return {};
}

class AlertCard final : public QFrame {
public:
    AlertCard(const alerts::AlertRecord &rec,
              const Theme &theme,
              alerts::NotificationService &service,
              std::function<void(const alerts::AlertRecord &)> onDismiss,
              QWidget *parent = nullptr)
        : QFrame(parent),
          theme_(theme),
          severity_(rec.severity),
          active_(rec.state == alerts::AlertState::Active),
          read_(rec.read),
          id_(rec.id),
          service_(service)
    {
        setObjectName(QStringLiteral("notificationCard"));
        setAttribute(Qt::WA_StyledBackground, false);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        setCursor(Qt::PointingHandCursor);
        setToolTip(rec.read ? QString{} : QStringLiteral("Click to mark as read"));

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(14, 10, 10, 10);
        root->setSpacing(4);

        // Top meta row: subtle severity dot/label + category/server + timestamp + compact × dismiss
        auto *meta = new QHBoxLayout;
        meta->setSpacing(6);

        QString metaText = alerts::categoryLabel(rec.category);
        if (!rec.serverName.isEmpty())
            metaText += QStringLiteral(" · ") + rec.serverName;
        if (rec.occurrenceCount > 1)
            metaText += QStringLiteral(" · ×%1").arg(rec.occurrenceCount);
        if (rec.state == alerts::AlertState::Resolved)
            metaText += QStringLiteral(" · Resolved");
        auto *metaLbl = label(metaText, "caption", this);
        meta->addWidget(metaLbl, 1);

        const QString ts = rec.lastSeenUtc.toLocalTime().toString(QStringLiteral("HH:mm"));
        auto *tsLbl = label(rec.read ? ts : (QStringLiteral("● ") + ts), "caption", this);
        tsLbl->setToolTip(rec.lastSeenUtc.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                          + (rec.desktopDelivered ? QStringLiteral(" · OS notified") : QStringLiteral(" · In-app")));
        meta->addWidget(tsLbl);

        auto *dismissBtn = new ActionButton(QStringLiteral("×"));
        dismissBtn->setObjectName(QStringLiteral("dismissNotificationBtn"));
        dismissBtn->setAccessibleName(QStringLiteral("Dismiss notification"));
        dismissBtn->setToolTip(QStringLiteral("Dismiss this notification (Undo available)"));
        dismissBtn->setVariant(ActionButton::Variant::Subtle);
        dismissBtn->setAppearance(theme_, true);
        dismissBtn->setFixedSize(24, 24);
        QObject::connect(dismissBtn, &QPushButton::clicked, this, [rec, onDismiss = std::move(onDismiss)] {
            if (onDismiss) onDismiss(rec);
        });
        meta->addWidget(dismissBtn);
        root->addLayout(meta);

        // Title + Description
        auto *title = label(rec.title, "cardTitle", this);
        title->setWordWrap(true);
        root->addWidget(title);

        if (!rec.description.isEmpty()) {
            auto *desc = label(rec.description, "muted", this);
            desc->setWordWrap(true);
            root->addWidget(desc);
        }

        // At most one compact contextual action button (keeps cards calm & uncluttered)
        const QString navLabel = actionLabelFor(rec.target);
        if (!navLabel.isEmpty()) {
            auto *footer = new QHBoxLayout;
            footer->setContentsMargins(0, 2, 0, 0);
            footer->addStretch(1);
            auto *go = new ActionButton(navLabel);
            go->setVariant(ActionButton::Variant::Subtle);
            go->setAppearance(theme_, true);
            go->setFixedHeight(24);
            const QString id = rec.id;
            QObject::connect(go, &QPushButton::clicked, &service_, [&service = service_, id, target = rec.target, sec = rec.targetSection] {
                service.markRead(id, true);
                service.requestNavigation(target, sec);
            });
            footer->addWidget(go);
            root->addLayout(footer);
        }
    }

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->pos()) && !read_) {
            read_ = true;
            service_.markRead(id_, true);
            update();
        }
        QFrame::mouseReleaseEvent(event);
    }

    void enterEvent(QEnterEvent *event) override
    {
        hovered_ = true;
        update();
        QFrame::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        hovered_ = false;
        update();
        QFrame::leaveEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor bg = read_ ? theme_.card : theme_.elevatedSurface;
        if (hovered_)
            bg = AnimationEngine::lerpColor(bg, theme_.hover, 0.45);
        if (active_ && severity_ == alerts::AlertSeverity::Critical) {
            QColor tint = theme_.error;
            tint.setAlpha(theme_.light ? 18 : 26);
            bg = AnimationEngine::lerpColor(bg, tint, 0.55);
        }
        p.setBrush(bg);
        p.setPen(QPen(read_ ? theme_.border : AnimationEngine::lerpColor(theme_.border, theme_.accent, 0.55), 1.0));
        p.drawRoundedRect(r, design::radius::md, design::radius::md);

        // Leading 3 px semantic severity stripe (quiet visual hierarchy, RTL-aware).
        const QColor stripe = active_ ? colorForSeverity(severity_, theme_) : theme_.muted;
        const bool rtl = layoutDirection() == Qt::RightToLeft;
        const qreal sx = rtl ? (r.right() - 4.0) : (r.left() + 1.5);
        p.setPen(Qt::NoPen);
        p.setBrush(stripe);
        p.drawRoundedRect(QRectF(sx, r.top() + 9.0, 3.0, std::max(12.0, r.height() - 18.0)), 1.5, 1.5);
    }

private:
    Theme theme_;
    alerts::AlertSeverity severity_;
    bool active_ = false;
    bool read_ = false;
    bool hovered_ = false;
    QString id_;
    alerts::NotificationService &service_;
};

} // namespace

NotificationBellButton::NotificationBellButton(QWidget *parent)
    : QToolButton(parent)
{
    setObjectName(QStringLiteral("notificationBellButton"));
    setAccessibleName(QStringLiteral("Notifications"));
    setToolTip(QStringLiteral("Notifications"));
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setFixedSize(40, 32);
}

void NotificationBellButton::setAppearance(const Theme &theme)
{
    theme_ = theme;
    setIcon(interfaceIcon(QStringLiteral("clock"), theme_.muted, 17));
    update();
}

void NotificationBellButton::setUnreadCount(int count, bool hasCritical)
{
    const int clamped = std::max(0, count);
    if (clamped == unreadCount_ && hasCritical == hasCritical_)
        return;
    const bool grew = clamped > unreadCount_;
    unreadCount_ = clamped;
    hasCritical_ = hasCritical;
    setAccessibleName(clamped == 0
        ? QStringLiteral("Notifications (none unread)")
        : QStringLiteral("Notifications (%1 unread)").arg(clamped));
    setToolTip(accessibleName());
    if (grew && isVisible() && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("bellPulse"), 1.24, 1.0,
            MotionController::Scope::MicroInteraction, 220,
            [this](double v) { badgeScale_ = v; update(); });
    }
    update();
}

void NotificationBellButton::enterEvent(QEnterEvent *event)
{
    QToolButton::enterEvent(event);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("bellHover"), hover_, 1.0,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](double v) { hover_ = v; update(); });
}

void NotificationBellButton::leaveEvent(QEvent *event)
{
    QToolButton::leaveEvent(event);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("bellHover"), hover_, 0.0,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](double v) { hover_ = v; update(); });
}

void NotificationBellButton::mousePressEvent(QMouseEvent *event)
{
    QToolButton::mousePressEvent(event);
    if (event->button() == Qt::LeftButton) {
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("bellPress"), press_, 1.0,
            MotionController::Scope::MicroInteraction, design::motion::pressMs,
            [this](double v) { press_ = v; update(); });
    }
}

void NotificationBellButton::mouseReleaseEvent(QMouseEvent *event)
{
    QToolButton::mouseReleaseEvent(event);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("bellPress"), press_, 0.0,
        MotionController::Scope::MicroInteraction, design::motion::pressMs,
        [this](double v) { press_ = v; update(); });
}

void NotificationBellButton::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().stopForTarget(this);
    hover_ = 0.0;
    press_ = 0.0;
    badgeScale_ = 1.0;
    QToolButton::hideEvent(event);
}

void NotificationBellButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    const double bgStrength = std::max(hover_, isDown() ? 1.0 : press_);
    if (bgStrength > 0.01) {
        QColor bg = (isDown() || press_ > 0.2) ? theme_.pressed : theme_.hover;
        bg.setAlphaF(static_cast<float>(std::clamp(bgStrength * 0.85, 0.0, 0.95)));
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(bounds, design::radius::sm, design::radius::sm);
    }
    if (hasFocus()) {
        p.setPen(QPen(theme_.focus.isValid() ? theme_.focus : theme_.accent, design::components::focusRingWidth));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(bounds, design::radius::sm, design::radius::sm);
    }

    const QColor bellCol = hasCritical_ ? theme_.error : (unreadCount_ > 0 ? theme_.accent : theme_.muted);
    p.save();
    p.translate(width() / 2.0 - 1.0, height() / 2.0);
    p.setPen(QPen(bellCol, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    QPainterPath bell;
    bell.moveTo(-5.5, 4.0);
    bell.lineTo(-4.5, -1.0);
    bell.quadTo(-4.5, -6.0, 0.0, -6.0);
    bell.quadTo(4.5, -6.0, 4.5, -1.0);
    bell.lineTo(5.5, 4.0);
    bell.closeSubpath();
    p.drawPath(bell);
    p.drawArc(QRectF(-2.0, 4.0, 4.0, 3.2), 180 * 16, 180 * 16);
    p.restore();

    if (unreadCount_ > 0) {
        const QString text = unreadCount_ > 99 ? QStringLiteral("99+") : QString::number(unreadCount_);
        QFont f = font();
        f.setPixelSize(10);
        f.setBold(true);
        p.setFont(f);
        const qreal pillW = std::max<qreal>(15.0, QFontMetrics(f).horizontalAdvance(text) + 7.0) * badgeScale_;
        const qreal pillH = 15.0 * badgeScale_;
        const QRectF pill(width() - pillW - 1.0, 2.0, pillW, pillH);
        const QColor fill = hasCritical_ ? theme_.error : theme_.accent;
        p.setPen(QPen(theme_.background, 1.5));
        p.setBrush(fill);
        p.drawRoundedRect(pill, pillH / 2.0, pillH / 2.0);
        p.setPen(design::readableTextOn(fill));
        p.drawText(pill, Qt::AlignCenter, text);
    }
}

NotificationCenter::NotificationCenter(alerts::NotificationService &service, QWidget *parent)
    : QFrame(parent), service_(service)
{
    setObjectName(QStringLiteral("notificationCenterPanel"));
    setAccessibleName(QStringLiteral("Notification Center"));
    setFocusPolicy(Qt::StrongFocus);
    hide();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    // Header: Title + Unread count + Settings icon + Close icon
    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(label(tr("Notifications"), "section", this));
    unreadBadge_ = new StatusBadge(QStringLiteral("0"), NoticeTone::Muted, this);
    header->addWidget(unreadBadge_);
    header->addStretch(1);

    auto *settingsBtn = iconButton(QStringLiteral("settings"), tr("Notification settings"), theme_.muted);
    settingsBtn->setParent(this);
    settingsBtn->setFixedSize(28, 28);
    connect(settingsBtn, &QToolButton::clicked, this, [this] {
        setOpen(false, animated_);
        if (openSettingsRequested) openSettingsRequested();
    });
    header->addWidget(settingsBtn);

    auto *closeBtn = iconButton(QStringLiteral("close"), tr("Close notifications"), theme_.muted);
    closeBtn->setParent(this);
    closeBtn->setFixedSize(28, 28);
    connect(closeBtn, &QToolButton::clicked, this, [this] { setOpen(false, animated_); });
    header->addWidget(closeBtn);
    root->addLayout(header);

    // Simplified 5-pill filter row
    auto *filterRow = new QHBoxLayout;
    filterRow->setSpacing(4);
    const QList<QPair<int, QString>> defs = {
        {static_cast<int>(alerts::AlertFilter::Scope::All), tr("All")},
        {static_cast<int>(alerts::AlertFilter::Scope::Unread), tr("Unread")},
        {static_cast<int>(alerts::AlertFilter::Scope::Active), tr("Active")},
        {kFilterImportant, tr("Important")},
        {static_cast<int>(alerts::AlertFilter::Scope::Resolved), tr("Resolved")},
    };
    for (const auto &d : defs) {
        auto *btn = new ActionButton(d.second);
        btn->setFixedHeight(26);
        btn->setVariant(d.first == static_cast<int>(filter_.scope) ? ActionButton::Variant::Primary : ActionButton::Variant::Subtle);
        connect(btn, &QPushButton::clicked, this, [this, code = d.first] {
            if (code == kFilterImportant) {
                importantFilter_ = true;
                updateFilterButtons();
                rebuildList(false);
            } else {
                importantFilter_ = false;
                setFilterScope(static_cast<alerts::AlertFilter::Scope>(code));
            }
        });
        filterButtons_.push_back({d.first, btn});
        filterRow->addWidget(btn);
    }
    filterRow->addStretch(1);
    root->addLayout(filterRow);

    // Compact tools row: Category + Remove recent + Mark all read + Clear resolved
    auto *toolsRow = new QHBoxLayout;
    toolsRow->setSpacing(6);
    categoryCombo_ = new QComboBox(this);
    categoryCombo_->setAccessibleName(tr("Filter by category"));
    categoryCombo_->addItem(tr("All categories"), -1);
    for (int i = 0; i < static_cast<int>(alerts::AlertCategory::Count); ++i) {
        categoryCombo_->addItem(alerts::categoryLabel(static_cast<alerts::AlertCategory>(i)), i);
    }
    connect(categoryCombo_, &QComboBox::currentIndexChanged, this, [this] {
        const int v = categoryCombo_->currentData().toInt();
        filter_.category = v >= 0 ? std::optional(static_cast<alerts::AlertCategory>(v)) : std::nullopt;
        rebuildList(false);
    });
    toolsRow->addWidget(categoryCombo_, 1);

    removeRecentBtn_ = new ActionButton(tr("Remove recent"));
    removeRecentBtn_->setObjectName(QStringLiteral("removeRecentNotificationBtn"));
    removeRecentBtn_->setAccessibleName(tr("Remove recent notification"));
    removeRecentBtn_->setToolTip(tr("Remove the newest visible notification (Undo available)"));
    removeRecentBtn_->setVariant(ActionButton::Variant::Secondary);
    removeRecentBtn_->setFixedHeight(26);
    connect(removeRecentBtn_, &QPushButton::clicked, this, [this] { removeMostRecentVisible(); });
    toolsRow->addWidget(removeRecentBtn_);

    markAllBtn_ = new ActionButton(tr("Mark read"));
    markAllBtn_->setToolTip(tr("Mark all notifications as read"));
    markAllBtn_->setVariant(ActionButton::Variant::Subtle);
    markAllBtn_->setFixedHeight(26);
    connect(markAllBtn_, &QPushButton::clicked, this, [this] { service_.markAllRead(); });
    toolsRow->addWidget(markAllBtn_);

    clearBtn_ = new ActionButton(tr("Clear resolved"));
    clearBtn_->setToolTip(tr("Remove resolved notification history"));
    clearBtn_->setVariant(ActionButton::Variant::Subtle);
    clearBtn_->setFixedHeight(26);
    connect(clearBtn_, &QPushButton::clicked, this, [this] { service_.clearResolved(); });
    toolsRow->addWidget(clearBtn_);
    root->addLayout(toolsRow);

    // Inline Undo bar (hidden until a notification is dismissed / removed)
    undoBar_ = new QFrame(this);
    undoBar_->setObjectName(QStringLiteral("notificationUndoBar"));
    undoBar_->hide();
    auto *undoLay = new QHBoxLayout(undoBar_);
    undoLay->setContentsMargins(10, 6, 8, 6);
    undoLay->setSpacing(8);
    undoLabel_ = label({}, "smallStrong", undoBar_);
    undoLabel_->setWordWrap(false);
    undoLay->addWidget(undoLabel_, 1);
    undoBtn_ = new ActionButton(tr("Undo"));
    undoBtn_->setObjectName(QStringLiteral("notificationUndoBtn"));
    undoBtn_->setAccessibleName(tr("Undo removing notification"));
    undoBtn_->setVariant(ActionButton::Variant::Primary);
    undoBtn_->setFixedHeight(24);
    connect(undoBtn_, &QPushButton::clicked, this, [this] {
        if (lastRemoved_) {
            const auto rec = *lastRemoved_;
            lastRemoved_.reset();
            hideUndoBar(animated_);
            service_.restoreRecord(rec);
        }
    });
    undoLay->addWidget(undoBtn_);
    root->addWidget(undoBar_);

    undoTimer_.setSingleShot(true);
    undoTimer_.setInterval(7000);
    connect(&undoTimer_, &QTimer::timeout, this, [this] {
        lastRemoved_.reset();
        hideUndoBar(animated_);
    });

    // Scrollable alert list
    scroll_ = new QScrollArea(this);
    scroll_->setWidgetResizable(true);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->viewport()->setAutoFillBackground(false);
    listHost_ = new QWidget(scroll_);
    listLayout_ = new QVBoxLayout(listHost_);
    listLayout_->setContentsMargins(0, 2, 4, 2);
    listLayout_->setSpacing(8);
    listLayout_->addStretch(1);
    scroll_->setWidget(listHost_);
    root->addWidget(scroll_, 1);

    emptyState_ = new EmptyState(QStringLiteral("clock"), tr("All clear"),
                                 tr("No notifications match this filter. Server events, warnings, and updates will appear here."), this);
    root->addWidget(emptyState_);

    connect(&service_, &alerts::NotificationService::changed, this, [this] {
        if (isVisible())
            rebuildList(true);
    });

    setAppearance(theme_, true);
    rebuildList(false);
}

void NotificationCenter::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    updateFilterButtons();
    if (unreadBadge_) unreadBadge_->setAppearance(theme_);
    if (removeRecentBtn_) removeRecentBtn_->setAppearance(theme_, animated_);
    if (markAllBtn_) markAllBtn_->setAppearance(theme_, animated_);
    if (clearBtn_) clearBtn_->setAppearance(theme_, animated_);
    if (undoBtn_) undoBtn_->setAppearance(theme_, animated_);
    if (emptyState_) emptyState_->setAppearance(theme_, animated_);
    for (auto *rawBtn : findChildren<QPushButton *>()) {
        if (auto *btn = dynamic_cast<ActionButton *>(rawBtn))
            btn->setAppearance(theme_, animated_);
    }
    if (isVisible())
        rebuildList(false);
    update();
}

void NotificationCenter::repositionIn(const QRect &parentRect)
{
    const int panelW = std::clamp(460, 340, std::max(340, parentRect.width() - 32));
    const int panelH = std::max(320, parentRect.height() - 102);
    const int x = layoutDirection() == Qt::RightToLeft ? 16 : (parentRect.width() - panelW - 16);
    setGeometry(x, 54, panelW, panelH);
}

void NotificationCenter::setOpen(bool open, bool animated)
{
    if (open_ == open && isVisible() == open)
        return;
    open_ = open;
    if (open_) {
        AnimationEngine::instance().cancel(this, QStringLiteral("notifCenterClose"));
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
        if (qobject_cast<QGraphicsOpacityEffect *>(graphicsEffect()))
            setGraphicsEffect(nullptr);
        rebuildList(false);
        initialLoaded_ = true;
        if (parentWidget())
            repositionIn(parentWidget()->rect());
        raise();
        if (animated && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::Dialog)) {
            AnimationEngine::instance().slide(this, QPoint(0, -10), true, MotionController::Scope::Dialog,
                                              design::motion::dialogOpenMs, QStringLiteral("notifCenterOpen"));
        } else {
            show();
        }
        setFocus();
    } else {
        AnimationEngine::instance().cancel(this, QStringLiteral("notifCenterOpen"));
        AnimationEngine::instance().cancel(this, QStringLiteral("notifCenterClose"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        if (qobject_cast<QGraphicsOpacityEffect *>(graphicsEffect()))
            setGraphicsEffect(nullptr);
        hide();
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
    }
}

void NotificationCenter::setFilterScope(alerts::AlertFilter::Scope scope)
{
    if (!importantFilter_ && filter_.scope == scope)
        return;
    importantFilter_ = false;
    filter_.scope = scope;
    updateFilterButtons();
    rebuildList(false);
}

void NotificationCenter::updateFilterButtons()
{
    const int activeCode = importantFilter_ ? kFilterImportant : static_cast<int>(filter_.scope);
    for (const auto &pair : filterButtons_) {
        pair.second->setVariant(pair.first == activeCode ? ActionButton::Variant::Primary : ActionButton::Variant::Subtle);
        pair.second->setAppearance(theme_, animated_);
    }
}

QList<alerts::AlertRecord> NotificationCenter::visibleItems() const
{
    if (!importantFilter_)
        return service_.filteredHistory(filter_);
    alerts::AlertFilter f = filter_;
    f.scope = alerts::AlertFilter::Scope::All;
    QList<alerts::AlertRecord> out;
    for (const auto &rec : service_.filteredHistory(f)) {
        if (rec.severity == alerts::AlertSeverity::Critical || rec.severity == alerts::AlertSeverity::Warning)
            out.push_back(rec);
    }
    return out;
}

void NotificationCenter::removeMostRecentVisible()
{
    const auto items = visibleItems();
    if (items.isEmpty())
        return;
    if (const auto removed = service_.dismissById(items.first().id))
        showUndoFor(*removed);
}

void NotificationCenter::showUndoFor(const alerts::AlertRecord &removed)
{
    lastRemoved_ = removed;
    const QString shortTitle = removed.title.size() > 36 ? (removed.title.left(35) + QStringLiteral("…")) : removed.title;
    undoLabel_->setText(tr("Removed “%1”").arg(shortTitle));
    undoTimer_.start();
    if (!undoBar_->isVisible()) {
        undoBar_->show();
        if (animated_ && MotionController::instance().shouldAnimateWidget(undoBar_, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().fade(undoBar_, 0.0, 1.0, MotionController::Scope::MicroInteraction, 160,
                                             QStringLiteral("notifUndoIn"));
        }
    }
}

void NotificationCenter::hideUndoBar(bool animated)
{
    undoTimer_.stop();
    if (!undoBar_->isVisible())
        return;
    if (animated && MotionController::instance().shouldAnimateWidget(undoBar_, MotionController::Scope::MicroInteraction)) {
        AnimationEngine::instance().fade(undoBar_, 1.0, 0.0, MotionController::Scope::MicroInteraction, 140,
                                         QStringLiteral("notifUndoOut"), [this] {
            undoBar_->hide();
            if (qobject_cast<QGraphicsOpacityEffect *>(undoBar_->graphicsEffect()))
                undoBar_->setGraphicsEffect(nullptr);
        });
    } else {
        undoBar_->hide();
        if (qobject_cast<QGraphicsOpacityEffect *>(undoBar_->graphicsEffect()))
            undoBar_->setGraphicsEffect(nullptr);
    }
}

void NotificationCenter::rebuildList(bool animateNew)
{
    const int unread = service_.unreadCount();
    const int crit = service_.activeCriticalCount();
    unreadBadge_->setBadge(unread == 0 ? tr("0 unread") : tr("%1 unread").arg(unread),
                           crit > 0 ? NoticeTone::Error : (unread > 0 ? NoticeTone::Accent : NoticeTone::Muted));
    markAllBtn_->setEnabled(unread > 0);
    clearBtn_->setEnabled(service_.history().size() > service_.activeCount());

    while (listLayout_->count() > 1) {
        auto *item = listLayout_->takeAt(0);
        if (item->widget()) {
            AnimationEngine::instance().stopForTarget(item->widget());
            delete item->widget();
        }
        delete item;
    }

    const auto items = visibleItems();
    renderedCount_ = items.size();
    removeRecentBtn_->setEnabled(!items.isEmpty());
    const bool empty = items.isEmpty();
    scroll_->setVisible(!empty);
    emptyState_->setVisible(empty);

    int animIndex = 0;
    for (const auto &rec : items) {
        auto *card = new AlertCard(rec, theme_, service_, [this](const alerts::AlertRecord &target) {
            if (const auto removed = service_.dismissById(target.id))
                showUndoFor(*removed);
        }, listHost_);
        listLayout_->insertWidget(listLayout_->count() - 1, card);
        const bool isNew = initialLoaded_ && !seenAlertIds_.contains(rec.id);
        seenAlertIds_.insert(rec.id);
        if (animateNew && isNew && animIndex < 4 && animated_
            && MotionController::instance().shouldAnimateWidget(card, MotionController::Scope::CardEntrance)) {
            AnimationEngine::instance().fade(card, 0.0, 1.0, MotionController::Scope::CardEntrance, 180,
                                             QStringLiteral("alertCardIn"));
            ++animIndex;
        }
    }
}

void NotificationCenter::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        setOpen(false, animated_);
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

void NotificationCenter::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().cancel(this, QStringLiteral("notifCenterOpen"));
    AnimationEngine::instance().cancel(this, QStringLiteral("notifCenterClose"));
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    if (qobject_cast<QGraphicsOpacityEffect *>(graphicsEffect()))
        setGraphicsEffect(nullptr);
    QFrame::hideEvent(event);
}

void NotificationCenter::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(theme_.secondaryBackground.isValid() ? theme_.secondaryBackground : theme_.card);
    p.setPen(QPen(theme_.border, 1.1));
    p.drawRoundedRect(r, design::radius::lg, design::radius::lg);
}
