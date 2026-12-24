#include "ui/components/DashboardWidgets.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QEnterEvent>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

QColor toneAccent(NoticeTone tone, const Theme &theme)
{
    switch (tone) {
    case NoticeTone::Accent: return theme.success.isValid() ? theme.success : theme.accent;
    case NoticeTone::Info: return theme.info;
    case NoticeTone::Warning: return theme.warning;
    case NoticeTone::Error: return theme.error;
    case NoticeTone::Muted:
    default: return theme.muted;
    }
}

void clearLayout(QLayout *layout)
{
    if (!layout) return;
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (auto *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        if (auto *sub = item->layout())
            clearLayout(sub);
        delete item;
    }
}

class MiniProgressBar final : public QWidget {
public:
    explicit MiniProgressBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(4);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setStyle(const QColor &track, const QColor &fill)
    {
        track_ = track;
        fill_ = fill;
        update();
    }

    void setValue(double ratio01)
    {
        const double clamped = std::clamp(ratio01, 0.0, 1.0);
        if (std::abs(value_ - clamped) < 0.001) return;
        value_ = clamped;
        update();
    }

    double value() const { return value_; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF bounds(rect());
        p.setPen(Qt::NoPen);
        p.setBrush(track_.isValid() ? track_ : QColor(80, 80, 96, 80));
        p.drawRoundedRect(bounds, 2.0, 2.0);
        if (value_ > 0.0) {
            const qreal w = std::max(4.0, bounds.width() * value_);
            p.setBrush(fill_.isValid() ? fill_ : QColor(139, 92, 246));
            p.drawRoundedRect(QRectF(bounds.left(), bounds.top(), std::min(w, bounds.width()), bounds.height()), 2.0, 2.0);
        }
    }

private:
    QColor track_;
    QColor fill_;
    double value_ = 0.0;
};

} // namespace

// ============================================================================
// DashboardKpiCard
// ============================================================================

DashboardKpiCard::DashboardKpiCard(const QString &iconName, const QString &title,
                                   const QString &defaultDetail, QWidget *parent)
    : QFrame(parent), iconName_(iconName), currentBg_(theme_.card), currentBorder_(theme_.border)
{
    setObjectName(QStringLiteral("dashboardKpiCard"));
    setAttribute(Qt::WA_Hover, true);
    setMinimumWidth(116);
    setMinimumHeight(90);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(14, 11, 14, 11);
    col->setSpacing(4);

    auto *header = new QHBoxLayout;
    header->setSpacing(7);
    icon_ = label({}, nullptr, this);
    icon_->setFixedSize(16, 16);
    header->addWidget(icon_);
    title_ = label(title, "caption", this);
    title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(title_, 1);
    col->addLayout(header);

    value_ = label(QStringLiteral("—"), "metric", this);
    value_->setTextFormat(Qt::PlainText);
    col->addWidget(value_);

    auto *bar = new MiniProgressBar(this);
    bar->hide();
    progressTrack_ = bar;
    col->addWidget(bar);

    detail_ = label(defaultDetail, "caption", this);
    detail_->setTextFormat(Qt::PlainText);
    detail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    col->addWidget(detail_);
    col->addStretch();

    setAppearance(theme_, true);
}

QColor DashboardKpiCard::accentForTone() const
{
    return toneAccent(tone_, theme_);
}

void DashboardKpiCard::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    AnimationEngine::instance().cancel(this, QStringLiteral("kpiBg"));
    AnimationEngine::instance().cancel(this, QStringLiteral("kpiBorder"));
    currentBg_ = underMouse() && interactive_ ? theme_.hover : theme_.card;
    currentBorder_ = hasFocus() ? (theme_.focus.isValid() ? theme_.focus : theme_.accent)
        : (underMouse() && interactive_ ? AnimationEngine::lerpColor(theme_.border, accentForTone(), 0.55) : theme_.border);
    if (icon_) {
        const QColor ic = tone_ == NoticeTone::Muted ? theme_.accent : accentForTone();
        icon_->setPixmap(interfaceIcon(iconName_, ic).pixmap(QSize(15, 15), devicePixelRatioF()));
    }
    if (auto *bar = static_cast<MiniProgressBar *>(progressTrack_)) {
        bar->setStyle(theme_.border, progressColor_.isValid() ? progressColor_ : theme_.accent);
    }
    update();
}

void DashboardKpiCard::setTone(NoticeTone tone)
{
    if (tone_ == tone) return;
    tone_ = tone;
    if (icon_) {
        const QColor ic = tone_ == NoticeTone::Muted ? theme_.accent : accentForTone();
        icon_->setPixmap(interfaceIcon(iconName_, ic).pixmap(QSize(15, 15), devicePixelRatioF()));
    }
    if (!hasFocus() && !underMouse())
        currentBorder_ = theme_.border;
    update();
}

void DashboardKpiCard::setValue(const QString &value, const QString &toolTip)
{
    if (lastValue_ == value && value_ && value_->toolTip() == toolTip)
        return;
    const bool changed = !lastValue_.isEmpty() && lastValue_ != value;
    lastValue_ = value;
    if (value_) {
        if (value_->text() != value)
            value_->setText(value);
        if (value_->toolTip() != toolTip)
            value_->setToolTip(toolTip);
    }
    if (!toolTip.isEmpty() && this->toolTip() != toolTip)
        setToolTip(toolTip);
    if (changed)
        pulseValueChange();
}

void DashboardKpiCard::setDetail(const QString &detail)
{
    if (detail_ && detail_->text() != detail) {
        detail_->setText(detail);
        detail_->setToolTip(detail);
    }
}

void DashboardKpiCard::setProgress(std::optional<double> ratio01, const QColor &fillColor)
{
    auto *bar = static_cast<MiniProgressBar *>(progressTrack_);
    if (!bar) return;
    if (!ratio01) {
        if (!hasProgress_) return;
        hasProgress_ = false;
        bar->hide();
        AnimationEngine::instance().cancel(this, QStringLiteral("kpiProgress"));
        return;
    }
    const double target = std::clamp(*ratio01, 0.0, 1.0);
    const QColor desiredColor = fillColor.isValid() ? fillColor : accentForTone();
    if (hasProgress_ && qAbs(progress_ - target) < 0.001 && progressColor_ == desiredColor && !bar->isHidden())
        return;
    hasProgress_ = true;
    progressColor_ = desiredColor;
    bar->setStyle(theme_.border, progressColor_);
    if (bar->isHidden()) bar->show();
    if (animated_ && isVisible() && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::ChartOrCounter)) {
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("kpiProgress"), progress_, target,
            MotionController::Scope::ChartOrCounter, design::motion::progressMs,
            [this, bar](double v) {
                progress_ = v;
                bar->setValue(v);
            });
    } else {
        AnimationEngine::instance().cancel(this, QStringLiteral("kpiProgress"));
        progress_ = target;
        bar->setValue(target);
    }
}

void DashboardKpiCard::setInteractive(bool interactive, std::function<void()> onClick)
{
    interactive_ = interactive;
    onClick_ = std::move(onClick);
    setCursor(interactive_ ? Qt::PointingHandCursor : Qt::ArrowCursor);
    setFocusPolicy(interactive_ ? Qt::StrongFocus : Qt::NoFocus);
}

QString DashboardKpiCard::valueText() const
{
    return value_ ? value_->text() : QString{};
}

QString DashboardKpiCard::detailText() const
{
    return detail_ ? detail_->text() : QString{};
}

void DashboardKpiCard::animateSurface(bool hovered, bool pressed)
{
    const QColor baseBg = theme_.elevatedSurface.isValid() ? theme_.elevatedSurface : theme_.hover;
    const QColor targetBg = !interactive_ ? theme_.card
        : (pressed && theme_.pressed.isValid() ? AnimationEngine::lerpColor(theme_.card, theme_.pressed, 0.35)
            : (hovered ? baseBg : theme_.card));
    const QColor focusCol = theme_.focus.isValid() ? theme_.focus : theme_.accent;
    const QColor targetBorder = hasFocus() ? focusCol
        : (hovered && interactive_ ? AnimationEngine::lerpColor(theme_.border, accentForTone(), 0.55) : theme_.border);
    if (!animated_ || !isVisible()) {
        AnimationEngine::instance().cancel(this, QStringLiteral("kpiBg"));
        AnimationEngine::instance().cancel(this, QStringLiteral("kpiBorder"));
        currentBg_ = targetBg;
        currentBorder_ = targetBorder;
        update();
        return;
    }
    AnimationEngine::instance().animateColor(
        this, QStringLiteral("kpiBg"), currentBg_, targetBg,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](const QColor &c) { currentBg_ = c; update(); });
    AnimationEngine::instance().animateColor(
        this, QStringLiteral("kpiBorder"), currentBorder_, targetBorder,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](const QColor &c) { currentBorder_ = c; update(); });
}

void DashboardKpiCard::pulseValueChange()
{
    if (!animated_ || !isVisible() || hasFocus()
        || !MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::ChartOrCounter))
        return;
    const QColor pulseColor = AnimationEngine::lerpColor(theme_.border, accentForTone(), 0.72);
    const QColor settleColor = underMouse() && interactive_
        ? AnimationEngine::lerpColor(theme_.border, accentForTone(), 0.55) : theme_.border;
    currentBorder_ = pulseColor;
    update();
    AnimationEngine::instance().animateColor(
        this, QStringLiteral("kpiBorder"), pulseColor, settleColor,
        MotionController::Scope::ChartOrCounter, design::motion::counterMs,
        [this](const QColor &c) { currentBorder_ = c; update(); });
}

void DashboardKpiCard::enterEvent(QEnterEvent *event)
{
    QFrame::enterEvent(event);
    animateSurface(true, pressed_);
}

void DashboardKpiCard::leaveEvent(QEvent *event)
{
    QFrame::leaveEvent(event);
    pressed_ = false;
    animateSurface(false, false);
}

void DashboardKpiCard::mousePressEvent(QMouseEvent *event)
{
    if (interactive_ && event->button() == Qt::LeftButton) {
        pressed_ = true;
        animateSurface(true, true);
        event->accept();
        return;
    }
    QFrame::mousePressEvent(event);
}

void DashboardKpiCard::mouseReleaseEvent(QMouseEvent *event)
{
    if (interactive_ && pressed_ && event->button() == Qt::LeftButton) {
        pressed_ = false;
        const bool inside = rect().contains(event->position().toPoint());
        animateSurface(inside, false);
        if (inside && onClick_)
            onClick_();
        event->accept();
        return;
    }
    QFrame::mouseReleaseEvent(event);
}

void DashboardKpiCard::keyPressEvent(QKeyEvent *event)
{
    if (interactive_ && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)) {
        if (onClick_) onClick_();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

void DashboardKpiCard::focusInEvent(QFocusEvent *event)
{
    QFrame::focusInEvent(event);
    animateSurface(underMouse(), pressed_);
}

void DashboardKpiCard::focusOutEvent(QFocusEvent *event)
{
    QFrame::focusOutEvent(event);
    animateSurface(underMouse(), false);
}

void DashboardKpiCard::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().stopForTarget(this);
    pressed_ = false;
    currentBg_ = theme_.card;
    currentBorder_ = theme_.border;
    QFrame::hideEvent(event);
}

void DashboardKpiCard::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setBrush(currentBg_.isValid() ? currentBg_ : theme_.card);
    const qreal penWidth = hasFocus() ? design::components::focusRingWidth : 1.0;
    painter.setPen(QPen(currentBorder_.isValid() ? currentBorder_ : theme_.border, penWidth));
    painter.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);

    // Subtle status accent strip along the top-left when in Warning/Error/Healthy state.
    if (tone_ == NoticeTone::Warning || tone_ == NoticeTone::Error || tone_ == NoticeTone::Accent) {
        QColor bar = accentForTone();
        bar.setAlpha(tone_ == NoticeTone::Accent ? 150 : 215);
        painter.setPen(Qt::NoPen);
        painter.setBrush(bar);
        painter.drawRoundedRect(QRectF(bounds.left() + 14.0, bounds.top() + 1.0, 26.0, 2.5), 1.25, 1.25);
    }
}

// ============================================================================
// DashboardAlertList
// ============================================================================

DashboardAlertList::DashboardAlertList(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("card"));
    setAttribute(Qt::WA_StyledBackground, true);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 12, 14, 12);
    outer->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(label(tr("Health & Alerts"), "section", this));
    header->addStretch();
    badge_ = new StatusBadge(tr("Unknown"), NoticeTone::Muted, this);
    badge_->setObjectName(QStringLiteral("dashboardHealthBadge"));
    header->addWidget(badge_);
    outer->addLayout(header);

    rowsHost_ = new QWidget(this);
    rowsLayout_ = new QVBoxLayout(rowsHost_);
    rowsLayout_->setContentsMargins(0, 0, 0, 0);
    rowsLayout_->setSpacing(6);
    outer->addWidget(rowsHost_);

    emptyLabel_ = label(tr("No active warnings"), "caption", this);
    emptyLabel_->setTextFormat(Qt::PlainText);
    emptyLabel_->setWordWrap(true);
    outer->addWidget(emptyLabel_);

    statusFooter_ = label({}, "caption", this);
    statusFooter_->setTextFormat(Qt::PlainText);
    statusFooter_->setWordWrap(true);
    outer->addWidget(statusFooter_);

    maintenanceFooter_ = label({}, "caption", this);
    maintenanceFooter_->setTextFormat(Qt::PlainText);
    maintenanceFooter_->setWordWrap(true);
    maintenanceFooter_->hide();
    outer->addWidget(maintenanceFooter_);
}

void DashboardAlertList::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (badge_) badge_->setAppearance(theme);
    lastSignature_.clear();
    rebuildRows();
    update();
}

void DashboardAlertList::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(theme_.card);
    p.setPen(QPen(theme_.border, 1.0));
    p.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);
}

void DashboardAlertList::setHeaderBadge(const QString &text, NoticeTone tone)
{
    if (badge_) badge_->setBadge(text, tone);
}

void DashboardAlertList::setStatusFooter(const QString &statusText, const QString &maintenanceText)
{
    if (statusFooter_) {
        if (statusFooter_->text() != statusText)
            statusFooter_->setText(statusText);
        const bool show = !statusText.isEmpty();
        if (statusFooter_->isVisible() != show)
            statusFooter_->setVisible(show);
    }
    if (maintenanceFooter_) {
        if (maintenanceFooter_->text() != maintenanceText)
            maintenanceFooter_->setText(maintenanceText);
        const bool show = !maintenanceText.isEmpty();
        if (maintenanceFooter_->isVisible() != show)
            maintenanceFooter_->setVisible(show);
    }
}

void DashboardAlertList::setAlerts(const QVector<DashboardAlertItem> &items,
                                   const QString &emptyTitle, const QString &emptyDetail)
{
    QString sig = emptyTitle + QLatin1Char('|') + emptyDetail;
    for (const auto &item : items) {
        sig += QLatin1Char('#') + item.id + QLatin1Char(':')
            + QString::number(static_cast<int>(item.severity)) + QLatin1Char(':')
            + item.title + QLatin1Char(':') + item.description + QLatin1Char(':')
            + item.timestamp + QLatin1Char(':') + (item.active ? '1' : '0')
            + QLatin1Char(':') + item.actionLabel;
    }
    if (sig == lastSignature_)
        return;
    lastSignature_ = sig;
    items_ = items;
    emptyTitle_ = emptyTitle;
    emptyDetail_ = emptyDetail;
    rebuildRows();
}

void DashboardAlertList::rebuildRows()
{
    clearLayout(rowsLayout_);
    renderedCount_ = 0;

    if (items_.isEmpty()) {
        rowsHost_->hide();
        const QString text = emptyDetail_.isEmpty() ? emptyTitle_ : (emptyTitle_ + QStringLiteral(" · ") + emptyDetail_);
        emptyLabel_->setText(text);
        emptyLabel_->show();
        seenIds_.clear();
        return;
    }

    emptyLabel_->hide();
    rowsHost_->show();
    QStringList currentIds;
    const int limit = qMin(items_.size(), qsizetype(4));
    for (int i = 0; i < limit; ++i) {
        const auto &item = items_[i];
        currentIds.append(item.id);
        const bool isNew = !seenIds_.contains(item.id);

        auto *row = new QFrame(rowsHost_);
        const QColor toneCol = toneAccent(item.severity, theme_);
        QColor fill = toneCol;
        fill.setAlpha(theme_.light ? 20 : 28);
        QColor border = toneCol;
        border.setAlpha(theme_.light ? 95 : 115);
        row->setStyleSheet(QStringLiteral(
            "QFrame { background: %1; border: 1px solid %2; border-radius: 8px; }")
            .arg(fill.name(QColor::HexArgb), border.name(QColor::HexArgb)));

        auto *rowLay = new QHBoxLayout(row);
        rowLay->setContentsMargins(10, 7, 10, 7);
        rowLay->setSpacing(8);

        auto *textCol = new QVBoxLayout;
        textCol->setSpacing(2);
        auto *titleRow = new QHBoxLayout;
        titleRow->setSpacing(6);
        auto *titleLbl = label(item.title, "smallStrong", row);
        titleLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.text.name()));
        titleLbl->setWordWrap(true);
        titleRow->addWidget(titleLbl, 1);
        if (!item.timestamp.isEmpty()) {
            auto *tsLbl = label(item.timestamp, "caption", row);
            tsLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.muted.name()));
            titleRow->addWidget(tsLbl);
        }
        textCol->addLayout(titleRow);
        if (!item.description.isEmpty()) {
            auto *descLbl = label(item.description, "caption", row);
            descLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.muted.name()));
            descLbl->setWordWrap(true);
            textCol->addWidget(descLbl);
        }
        rowLay->addLayout(textCol, 1);

        if (!item.actionLabel.isEmpty() && item.onAction) {
            auto *actBtn = new QPushButton(item.actionLabel, row);
            actBtn->setCursor(Qt::PointingHandCursor);
            actBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background: transparent; border: 1px solid %1; border-radius: 6px; "
                "padding: 3px 8px; color: %2; font-weight: 600; font-size: 11px; }"
                "QPushButton:hover { background: %3; }")
                .arg(border.name(QColor::HexArgb), toneCol.name(), fill.name(QColor::HexArgb)));
            connect(actBtn, &QPushButton::clicked, row, item.onAction);
            rowLay->addWidget(actBtn, 0, Qt::AlignVCenter);
        }

        rowsLayout_->addWidget(row);
        ++renderedCount_;

        if (isNew && animated_ && isVisible()
            && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().fade(row, 0.0, 1.0,
                                             MotionController::Scope::MicroInteraction,
                                             design::motion::cardEntranceMs,
                                             QStringLiteral("alertFade"));
        }
    }
    seenIds_ = currentIds;
}

// ============================================================================
// DashboardPlayerRoster
// ============================================================================

DashboardPlayerRoster::DashboardPlayerRoster(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("card"));
    setAttribute(Qt::WA_StyledBackground, true);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 12, 14, 12);
    outer->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(label(tr("Players"), "section", this));
    countBadge_ = new StatusBadge(tr("N/A"), NoticeTone::Muted, this);
    header->addWidget(countBadge_);
    header->addStretch();
    openBtn_ = new ActionButton(tr("Open Players"), QStringLiteral("players"));
    openBtn_->setParent(this);
    openBtn_->setObjectName(QStringLiteral("dashboardOpenPlayersButton"));
    connect(openBtn_, &QPushButton::clicked, this, [this] {
        if (openPlayersRequested) openPlayersRequested();
    });
    header->addWidget(openBtn_);
    outer->addLayout(header);

    summaryLabel_ = label(tr("Player count unavailable"), "caption", this);
    summaryLabel_->setTextFormat(Qt::PlainText);
    summaryLabel_->setWordWrap(true);
    outer->addWidget(summaryLabel_);

    chipsHost_ = new QWidget(this);
    auto *grid = new QGridLayout(chipsHost_);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(6);
    chipsHost_->hide();
    outer->addWidget(chipsHost_);
}

void DashboardPlayerRoster::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (countBadge_) countBadge_->setAppearance(theme);
    if (openBtn_) openBtn_->setAppearance(theme, animated);
    lastSignature_.clear();
    update();
}

void DashboardPlayerRoster::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(theme_.card);
    p.setPen(QPen(theme_.border, 1.0));
    p.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);
}

void DashboardPlayerRoster::setRoster(const QString &badgeText, NoticeTone badgeTone,
                                      const QString &stateSummary,
                                      const QVector<DashboardPlayerChipData> &players,
                                      int totalOnline)
{
    if (countBadge_) countBadge_->setBadge(badgeText, badgeTone);
    if (summaryLabel_) {
        if (summaryLabel_->text() != stateSummary)
            summaryLabel_->setText(stateSummary);
        const bool show = !stateSummary.isEmpty();
        if (summaryLabel_->isVisible() != show)
            summaryLabel_->setVisible(show);
    }

    QString sig = QString::number(totalOnline) + QLatin1Char('|') + badgeText;
    const int limit = qMin(players.size(), qsizetype(8));
    for (int i = 0; i < limit; ++i) {
        sig += QLatin1Char('#') + players[i].name + QLatin1Char(':')
            + (players[i].pingMs ? QString::number(qRound(*players[i].pingMs)) : QStringLiteral("-"))
            + QLatin1Char(':') + (players[i].isOperator ? '1' : '0');
    }
    if (sig == lastSignature_)
        return;
    lastSignature_ = sig;

    auto *grid = qobject_cast<QGridLayout *>(chipsHost_->layout());
    clearLayout(grid);
    renderedChips_ = 0;

    if (players.isEmpty()) {
        chipsHost_->hide();
        return;
    }

    chipsHost_->show();
    const int cols = 2;
    for (int i = 0; i < limit; ++i) {
        const auto &p = players[i];
        auto *chip = new QFrame(chipsHost_);
        chip->setStyleSheet(QStringLiteral(
            "QFrame { background: %1; border: 1px solid %2; border-radius: 7px; }")
            .arg(theme_.inset.name(), theme_.border.name()));
        auto *lay = new QHBoxLayout(chip);
        lay->setContentsMargins(8, 4, 8, 4);
        lay->setSpacing(6);
        auto *nameLbl = label(p.name, "smallStrong", chip);
        nameLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.text.name()));
        nameLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        lay->addWidget(nameLbl, 1);
        if (p.pingMs) {
            const int ms = qRound(*p.pingMs);
            const QColor pingCol = ms >= 150 ? theme_.warning : theme_.muted;
            auto *pingLbl = label(tr("%1 ms").arg(ms), "caption", chip);
            pingLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(pingCol.name()));
            lay->addWidget(pingLbl);
        }
        grid->addWidget(chip, i / cols, i % cols);
        ++renderedChips_;
    }
    if (totalOnline > limit) {
        auto *moreChip = label(tr("+%1 more online").arg(totalOnline - limit), "caption", chipsHost_);
        moreChip->setStyleSheet(QStringLiteral("color: %1; padding: 2px 6px;").arg(theme_.muted.name()));
        grid->addWidget(moreChip, (limit + cols - 1) / cols, 0, 1, cols);
    }
}

// ============================================================================
// DashboardActivityFeed
// ============================================================================

DashboardActivityFeed::DashboardActivityFeed(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("card"));
    setAttribute(Qt::WA_StyledBackground, true);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(14, 12, 14, 12);
    outer->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(label(tr("Recent Activity"), "section", this));
    header->addStretch();
    countBadge_ = new StatusBadge({}, NoticeTone::Muted, this);
    header->addWidget(countBadge_);
    outer->addLayout(header);

    rowsHost_ = new QWidget(this);
    rowsLayout_ = new QVBoxLayout(rowsHost_);
    rowsLayout_->setContentsMargins(0, 0, 0, 0);
    rowsLayout_->setSpacing(4);
    outer->addWidget(rowsHost_);

    emptyLabel_ = label(tr("No recent server activity"), "caption", this);
    emptyLabel_->setTextFormat(Qt::PlainText);
    emptyLabel_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    emptyLabel_->setWordWrap(true);
    outer->addWidget(emptyLabel_, 1);
}

void DashboardActivityFeed::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (countBadge_) countBadge_->setAppearance(theme);
    lastSignature_.clear();
    update();
}

void DashboardActivityFeed::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(theme_.card);
    p.setPen(QPen(theme_.border, 1.0));
    p.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);
}

void DashboardActivityFeed::setEntries(const QVector<DashboardActivityEntry> &entries, int maxVisible)
{
    const int limit = qMin(entries.size(), static_cast<qsizetype>(qMax(1, maxVisible)));
    QString sig;
    QStringList lines;
    for (int i = 0; i < limit; ++i) {
        const auto &e = entries[i];
        sig += QLatin1Char('#') + e.timestamp + QLatin1Char('|') + QString::number(static_cast<int>(e.tone))
            + QLatin1Char('|') + e.category + QLatin1Char('|') + e.text;
        lines.append(e.timestamp.isEmpty() ? e.text : (e.timestamp + QStringLiteral("  ") + e.text));
    }
    combinedText_ = lines.join(QLatin1Char('\n'));
    if (countBadge_) {
        if (limit > 0) countBadge_->setBadge(QString::number(entries.size()), NoticeTone::Muted);
        else countBadge_->setBadge({}, NoticeTone::Muted);
    }
    if (sig == lastSignature_)
        return;
    lastSignature_ = sig;

    clearLayout(rowsLayout_);
    renderedCount_ = 0;

    if (limit == 0) {
        rowsHost_->hide();
        emptyLabel_->setText(tr("No recent server activity"));
        emptyLabel_->show();
        return;
    }

    emptyLabel_->hide();
    rowsHost_->show();
    for (int i = 0; i < limit; ++i) {
        const auto &e = entries[i];
        QWidget *row = new QFrame(rowsHost_);
        row->setStyleSheet(QStringLiteral(
            "QFrame { background: %1; border: 1px solid transparent; border-radius: 6px; }")
            .arg(theme_.inset.name()));
        auto *lay = new QHBoxLayout(row);
        lay->setContentsMargins(8, 4, 8, 4);
        lay->setSpacing(7);

        auto *dot = new QFrame(row);
        dot->setFixedSize(7, 7);
        dot->setStyleSheet(QStringLiteral("background: %1; border-radius: 3px; border: none;")
                               .arg(toneAccent(e.tone, theme_).name()));
        lay->addWidget(dot, 0, Qt::AlignVCenter);

        if (!e.timestamp.isEmpty()) {
            auto *ts = label(e.timestamp, "caption", row);
            ts->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.muted.name()));
            lay->addWidget(ts, 0, Qt::AlignVCenter);
        }

        auto *msg = label(e.text, "caption", row);
        msg->setTextFormat(Qt::PlainText);
        msg->setWordWrap(true);
        msg->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.text.name()));
        lay->addWidget(msg, 1);

        if (e.onClick) {
            auto *go = new QPushButton(tr("View"), row);
            go->setCursor(Qt::PointingHandCursor);
            go->setStyleSheet(QStringLiteral(
                "QPushButton { background: transparent; border: none; color: %1; font-size: 11px; font-weight: 600; padding: 0 2px; }"
                "QPushButton:hover { text-decoration: underline; }")
                .arg(theme_.accent.name()));
            connect(go, &QPushButton::clicked, row, e.onClick);
            lay->addWidget(go, 0, Qt::AlignVCenter);
        }

        rowsLayout_->addWidget(row);
        ++renderedCount_;
    }
}
