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

NoticeTone toneForSeverity(alerts::AlertSeverity s)
{
    switch (s) {
    case alerts::AlertSeverity::Critical: return NoticeTone::Error;
    case alerts::AlertSeverity::Warning:  return NoticeTone::Warning;
    case alerts::AlertSeverity::Success:  return NoticeTone::Accent;
    case alerts::AlertSeverity::Info:     return NoticeTone::Info;
    }
    return NoticeTone::Info;
}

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
    case alerts::AlertTarget::Dashboard:     return QStringLiteral("Open Dashboard");
    case alerts::AlertTarget::Console:       return QStringLiteral("Open Console");
    case alerts::AlertTarget::Performance:   return QStringLiteral("View Performance");
    case alerts::AlertTarget::Players:       return QStringLiteral("Open Players");
    case alerts::AlertTarget::Backups:       return QStringLiteral("Open Backups");
    case alerts::AlertTarget::Configuration: return QStringLiteral("Open Config");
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
              QWidget *parent = nullptr)
        : QFrame(parent), theme_(theme), severity_(rec.severity), active_(rec.state == alerts::AlertState::Active), read_(rec.read)
    {
        setObjectName(QStringLiteral("notificationCard"));
        setAttribute(Qt::WA_StyledBackground, false);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(14, 10, 12, 10);
        root->setSpacing(6);

        // Top row: Severity badge + Category + Server + State + Timestamp
        auto *meta = new QHBoxLayout;
        meta->setSpacing(6);
        auto *sevBadge = new StatusBadge(alerts::severityLabel(rec.severity), toneForSeverity(rec.severity), this);
        sevBadge->setAppearance(theme_);
        meta->addWidget(sevBadge);

        auto *catLbl = label(alerts::categoryLabel(rec.category), "caption", this);
        meta->addWidget(catLbl);

        if (!rec.serverName.isEmpty()) {
            meta->addWidget(label(QStringLiteral("· %1").arg(rec.serverName), "caption", this));
        }
        if (rec.occurrenceCount > 1) {
            meta->addWidget(label(QStringLiteral("×%1").arg(rec.occurrenceCount), "caption", this));
        }
        meta->addStretch(1);

        QString stateText = rec.state == alerts::AlertState::Active
            ? (rec.acknowledged ? QStringLiteral("Ack") : QStringLiteral("Active"))
            : QStringLiteral("Resolved");
        if (!rec.read)
            stateText = QStringLiteral("• ") + stateText;
        meta->addWidget(label(stateText, "caption", this));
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

        // Timestamp line (keeps action row spacious with zero clipping)
        const QString ts = rec.lastSeenUtc.toLocalTime().toString(QStringLiteral("MMM d, HH:mm:ss"));
        QString deliveryNote = ts;
        if (rec.desktopDelivered)
            deliveryNote += QStringLiteral(" · OS notified");
        else if (!rec.lastDeliveryError.isEmpty())
            deliveryNote += QStringLiteral(" · In-app only");
        auto *tsLbl = label(deliveryNote, "caption", this);
        if (!rec.lastDeliveryError.isEmpty())
            tsLbl->setToolTip(rec.lastDeliveryError);
        root->addWidget(tsLbl);

        // Actions row
        auto *footer = new QHBoxLayout;
        footer->setSpacing(4);
        footer->addStretch(1);

        const QString id = rec.id;
        const QString navLabel = actionLabelFor(rec.target);
        if (!navLabel.isEmpty()) {
            auto *go = new ActionButton(navLabel);
            go->setVariant(ActionButton::Variant::Subtle);
            go->setAppearance(theme_, true);
            go->setFixedHeight(26);
            QObject::connect(go, &QPushButton::clicked, &service, [&service, id, target = rec.target, sec = rec.targetSection] {
                service.markRead(id, true);
                service.requestNavigation(target, sec);
            });
            footer->addWidget(go);
        }

        if (rec.state == alerts::AlertState::Active && !rec.acknowledged) {
            auto *ack = new ActionButton(QStringLiteral("Ack"));
            ack->setVariant(ActionButton::Variant::Secondary);
            ack->setAppearance(theme_, true);
            ack->setFixedHeight(26);
            ack->setToolTip(QStringLiteral("Acknowledge alert (does not mark the condition resolved)"));
            QObject::connect(ack, &QPushButton::clicked, &service, [&service, id] { service.acknowledge(id); });
            footer->addWidget(ack);
        }

        auto *readBtn = new ActionButton(rec.read ? QStringLiteral("Unread") : QStringLiteral("Read"));
        readBtn->setVariant(ActionButton::Variant::Subtle);
        readBtn->setAppearance(theme_, true);
        readBtn->setFixedHeight(26);
        QObject::connect(readBtn, &QPushButton::clicked, &service, [&service, id, nextRead = !rec.read] {
            service.markRead(id, nextRead);
        });
        footer->addWidget(readBtn);

        if (rec.state == alerts::AlertState::Resolved) {
            auto *rm = new ActionButton(QStringLiteral("Dismiss"));
            rm->setVariant(ActionButton::Variant::Subtle);
            rm->setAppearance(theme_, true);
            rm->setFixedHeight(26);
            QObject::connect(rm, &QPushButton::clicked, &service, [&service, id] { service.removeResolved(id); });
            footer->addWidget(rm);
        }

        root->addLayout(footer);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor bg = read_ ? theme_.card : theme_.elevatedSurface;
        if (active_ && severity_ == alerts::AlertSeverity::Critical) {
            QColor tint = theme_.error;
            tint.setAlpha(theme_.light ? 22 : 30);
            bg = AnimationEngine::lerpColor(bg, tint, 0.55);
        }
        p.setBrush(bg);
        p.setPen(QPen(read_ ? theme_.border : theme_.accent, read_ ? 1.0 : 1.1));
        p.drawRoundedRect(r, design::radius::md, design::radius::md);

        // Leading 3 px semantic severity stripe (shape + color cue, RTL-aware).
        const QColor stripe = active_ ? colorForSeverity(severity_, theme_) : theme_.muted;
        const bool rtl = layoutDirection() == Qt::RightToLeft;
        const qreal sx = rtl ? (r.right() - 4.0) : (r.left() + 1.5);
        p.setPen(Qt::NoPen);
        p.setBrush(stripe);
        p.drawRoundedRect(QRectF(sx, r.top() + 8.0, 3.0, std::max(12.0, r.height() - 16.0)), 1.5, 1.5);
    }

private:
    Theme theme_;
    alerts::AlertSeverity severity_;
    bool active_ = false;
    bool read_ = false;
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
    const bool changed = (clamped != unreadCount_ || hasCritical != hasCritical_);
    if (!changed)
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
            this, QStringLiteral("bellPulse"), 1.25, 1.0,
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

    // Crisp native vector bell glyph (no missing-icon risk).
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
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // Header
    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(label(tr("Notifications"), "section", this));
    unreadBadge_ = new StatusBadge(QStringLiteral("0"), NoticeTone::Muted, this);
    header->addWidget(unreadBadge_);
    header->addStretch(1);

    auto *settingsBtn = new ActionButton(tr("Settings"), QStringLiteral("settings"));
    settingsBtn->setVariant(ActionButton::Variant::Subtle);
    settingsBtn->setFixedHeight(28);
    connect(settingsBtn, &QPushButton::clicked, this, [this] {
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

    // Filter row
    auto *filterRow = new QHBoxLayout;
    filterRow->setSpacing(4);
    const QList<QPair<alerts::AlertFilter::Scope, QString>> defs = {
        {alerts::AlertFilter::Scope::All, tr("All")},
        {alerts::AlertFilter::Scope::Unread, tr("Unread")},
        {alerts::AlertFilter::Scope::Active, tr("Active")},
        {alerts::AlertFilter::Scope::Critical, tr("Critical")},
        {alerts::AlertFilter::Scope::Warnings, tr("Warnings")},
        {alerts::AlertFilter::Scope::Resolved, tr("Resolved")},
    };
    for (const auto &d : defs) {
        auto *btn = new ActionButton(d.second);
        btn->setFixedHeight(26);
        btn->setVariant(d.first == filter_.scope ? ActionButton::Variant::Primary : ActionButton::Variant::Subtle);
        connect(btn, &QPushButton::clicked, this, [this, scope = d.first] { setFilterScope(scope); });
        filterButtons_.push_back({d.first, btn});
        filterRow->addWidget(btn);
    }
    filterRow->addStretch(1);
    root->addLayout(filterRow);

    // Category + Bulk actions row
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

    markAllBtn_ = new ActionButton(tr("Mark all read"));
    markAllBtn_->setVariant(ActionButton::Variant::Secondary);
    markAllBtn_->setFixedHeight(28);
    connect(markAllBtn_, &QPushButton::clicked, this, [this] { service_.markAllRead(); });
    toolsRow->addWidget(markAllBtn_);

    clearBtn_ = new ActionButton(tr("Clear resolved"));
    clearBtn_->setVariant(ActionButton::Variant::Secondary);
    clearBtn_->setFixedHeight(28);
    connect(clearBtn_, &QPushButton::clicked, this, [this] { service_.clearResolved(); });
    toolsRow->addWidget(clearBtn_);
    root->addLayout(toolsRow);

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
                                 tr("No notifications match this filter. Critical server alerts, performance issues, and backups will appear here."), this);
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
    if (markAllBtn_) markAllBtn_->setAppearance(theme_, animated_);
    if (clearBtn_) clearBtn_->setAppearance(theme_, animated_);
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
    const int panelW = std::clamp(490, 340, std::max(340, parentRect.width() - 32));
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
    if (filter_.scope == scope)
        return;
    filter_.scope = scope;
    updateFilterButtons();
    rebuildList(false);
}

void NotificationCenter::updateFilterButtons()
{
    for (const auto &pair : filterButtons_) {
        pair.second->setVariant(pair.first == filter_.scope ? ActionButton::Variant::Primary : ActionButton::Variant::Subtle);
        pair.second->setAppearance(theme_, animated_);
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

    // Clear existing cards (leave trailing stretch at count-1).
    while (listLayout_->count() > 1) {
        auto *item = listLayout_->takeAt(0);
        if (item->widget()) {
            AnimationEngine::instance().stopForTarget(item->widget());
            delete item->widget();
        }
        delete item;
    }

    const auto items = service_.filteredHistory(filter_);
    renderedCount_ = items.size();
    const bool empty = items.isEmpty();
    scroll_->setVisible(!empty);
    emptyState_->setVisible(empty);

    int animIndex = 0;
    for (const auto &rec : items) {
        auto *card = new AlertCard(rec, theme_, service_, listHost_);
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
    p.setPen(QPen(theme_.border, 1.2));
    p.drawRoundedRect(r, design::radius::lg, design::radius::lg);
}
