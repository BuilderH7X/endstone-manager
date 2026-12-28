#include "ui/components/DashboardWidgets.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Artwork.hpp"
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
#include <QPainterPath>
#include <QLinearGradient>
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
            const qreal w = std::min(std::max(4.0, bounds.width() * value_), bounds.width());
            const QRectF barRect(bounds.left(), bounds.top(), w, bounds.height());
            QColor baseCol = fill_.isValid() ? fill_ : QColor(157, 78, 221);
            QColor glow = baseCol;
            glow.setAlpha(72);
            p.setBrush(glow);
            p.drawRoundedRect(barRect.adjusted(-1.0, -1.5, 1.0, 1.5), 3.0, 3.0);
            p.setBrush(baseCol);
            p.drawRoundedRect(barRect, 2.0, 2.0);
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
    setFixedHeight(126);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(14, 10, 14, 10);
    col->setSpacing(4);

    auto *header = new QHBoxLayout;
    header->setSpacing(7);
    icon_ = label({}, nullptr, this);
    icon_->setFixedSize(16, 16);
    header->addWidget(icon_);
    title_ = label(title, "caption", this);
    title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(title_, 1);
    pill_ = new StatusBadge({}, NoticeTone::Muted, this);
    pill_->hide();
    header->addWidget(pill_);
    col->addLayout(header);

    value_ = label(QStringLiteral("—"), "metric", this);
    value_->setTextFormat(Qt::PlainText);
    value_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    col->addWidget(value_);

    auto *bar = new MiniProgressBar(this);
    bar->hide();
    progressTrack_ = bar;
    col->addWidget(bar);

    sparkSpacer_ = new QWidget(this);
    sparkSpacer_->setFixedHeight(20);
    sparkSpacer_->setAttribute(Qt::WA_TransparentForMouseEvents);
    sparkSpacer_->hide();
    col->addWidget(sparkSpacer_);

    col->addStretch(1);

    detail_ = label(defaultDetail, "caption", this);
    detail_->setTextFormat(Qt::PlainText);
    detail_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    detail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    col->addWidget(detail_);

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
    if (pill_)
        pill_->setAppearance(theme_);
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

void DashboardKpiCard::setStatusPill(const QString &text, NoticeTone tone)
{
    if (!pill_) return;
    if (text.isEmpty()) {
        pill_->hide();
        return;
    }
    pill_->setBadge(text, tone);
    pill_->show();
}

void DashboardKpiCard::setVisualMode(VisualMode mode)
{
    if (visualMode_ == mode) return;
    visualMode_ = mode;
    const bool isSpark = (mode == VisualMode::LineSparkline || mode == VisualMode::BarSparkline);
    if (progressTrack_ && mode != VisualMode::ProgressBar)
        progressTrack_->hide();
    if (sparkSpacer_)
        sparkSpacer_->setVisible(isSpark);
    setFixedHeight(126);
    update();
}

void DashboardKpiCard::setSparklineSamples(const QVector<double> &samples, double maxHint)
{
    sparkSamples_ = samples;
    sparkMax_ = maxHint;
    update();
}

void DashboardKpiCard::setProgress(std::optional<double> ratio01, const QColor &fillColor)
{
    auto *bar = static_cast<MiniProgressBar *>(progressTrack_);
    if (!bar) return;
    if (!ratio01 || visualMode_ != VisualMode::ProgressBar) {
        if (!ratio01) {
            hasProgress_ = false;
            AnimationEngine::instance().cancel(this, QStringLiteral("kpiProgress"));
        } else {
            // Keep progress_ updated for Ring mode without ever showing the flat bar!
            hasProgress_ = true;
            progress_ = std::clamp(*ratio01, 0.0, 1.0);
            progressColor_ = fillColor.isValid() ? fillColor : accentForTone();
            update();
        }
        bar->hide();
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
    const bool hovered = underMouse() && interactive_;
    const QRectF bounds = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
    const QColor glowBase = (tone_ == NoticeTone::Warning) ? theme_.warning
        : (tone_ == NoticeTone::Error ? theme_.error
            : (tone_ == NoticeTone::Info ? theme_.info : accentForTone()));

    // Multi-layer inset neon glow halo (drawn inside widget rect so Qt never clips it)
    const int baseGlowAlpha = hovered ? (theme_.light ? 65 : 120) : (theme_.light ? 22 : 42);
    const QColor glowCol = hovered ? glowBase : (tone_ == NoticeTone::Muted ? theme_.accent : glowBase);
    for (int layer = 3; layer >= 1; --layer) {
        QColor ring = glowCol;
        ring.setAlpha(baseGlowAlpha / (layer + 1));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(ring, layer * 2.1));
        painter.drawRoundedRect(bounds.adjusted(-layer * 0.5, -layer * 0.5, layer * 0.5, layer * 0.5),
                                design::radius::lg + layer * 0.5, design::radius::lg + layer * 0.5);
    }

    const QColor bgTop = currentBg_.isValid() ? currentBg_.lighter(theme_.light ? 100 : 112) : theme_.card;
    const QColor bgBot = currentBg_.isValid() ? currentBg_ : theme_.card;

    if (theme_.gradients) {
        QLinearGradient grad(bounds.topLeft(), bounds.bottomLeft());
        grad.setColorAt(0.0, bgTop);
        grad.setColorAt(1.0, bgBot);
        painter.setBrush(grad);
    } else {
        painter.setBrush(bgBot);
    }
    const qreal penWidth = hasFocus() ? design::components::focusRingWidth : (hovered ? 1.5 : 1.0);
    QColor borderCol = currentBorder_.isValid() ? currentBorder_ : theme_.border;
    if (hovered && !hasFocus())
        borderCol = AnimationEngine::lerpColor(borderCol, glowCol, 0.72);
    painter.setPen(QPen(borderCol, penWidth));
    painter.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);

    // Subtle soft inner neon corner bloom at top-left
    if (!theme_.light || hovered) {
        QLinearGradient innerBloom(bounds.topLeft(), QPointF(bounds.left() + bounds.width() * 0.65, bounds.top() + 36.0));
        QColor ib0 = glowCol;
        ib0.setAlpha(hovered ? (theme_.light ? 24 : 42) : (theme_.light ? 0 : 18));
        QColor ib1 = glowCol;
        ib1.setAlpha(0);
        innerBloom.setColorAt(0.0, ib0);
        innerBloom.setColorAt(1.0, ib1);
        painter.setPen(Qt::NoPen);
        painter.setBrush(innerBloom);
        painter.drawRoundedRect(bounds.adjusted(1.0, 1.0, -1.0, -1.0), design::radius::lg - 1.0, design::radius::lg - 1.0);
    }

    // Subtle glassmorphic top highlight line
    if (!theme_.light) {
        painter.setPen(QPen(QColor(255, 255, 255, hovered ? 40 : 22), 1.0));
        painter.drawLine(QPointF(bounds.left() + 14.0, bounds.top() + 1.0),
                         QPointF(bounds.right() - 14.0, bounds.top() + 1.0));
    }

    // Subtle status accent strip along the top-left only for Warning/Error alerts.
    if (tone_ == NoticeTone::Warning || tone_ == NoticeTone::Error) {
        QColor bar = accentForTone();
        bar.setAlpha(225);
        painter.setPen(Qt::NoPen);
        painter.setBrush(bar);
        painter.drawRoundedRect(QRectF(bounds.left() + 14.0, bounds.top() + 1.0, 28.0, 2.5), 1.25, 1.25);
    }

    // Phoenix v2.0 embedded KPI visualizations (Ring / LineSparkline / BarSparkline)
    const QColor vizCol = (tone_ == NoticeTone::Warning) ? theme_.warning
        : (tone_ == NoticeTone::Error ? theme_.error : theme_.accent);
    if (visualMode_ == VisualMode::Ring) {
        const qreal dia = 36.0;
        const QRectF ringRect(bounds.right() - dia - 14.0, bounds.center().y() - dia * 0.5 + 4.0, dia, dia);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(theme_.border, 3.5));
        painter.drawEllipse(ringRect);
        const double ratio = hasProgress_ ? std::clamp(progress_, 0.02, 1.0) : 0.0;
        if (ratio > 0.0) {
            QColor glow = vizCol;
            glow.setAlpha(70);
            painter.setPen(QPen(glow, 7.5, Qt::SolidLine, Qt::RoundCap));
            painter.drawArc(ringRect, 90 * 16, static_cast<int>(-ratio * 360.0 * 16));
            painter.setPen(QPen(vizCol, 3.5, Qt::SolidLine, Qt::RoundCap));
            painter.drawArc(ringRect, 90 * 16, static_cast<int>(-ratio * 360.0 * 16));
        }
    } else if (visualMode_ == VisualMode::LineSparkline) {
        // Draw ONLY real telemetry samples (no fake sine wave when TPS is unavailable).
        if (sparkSamples_.size() >= 2) {
            const QRectF area = (sparkSpacer_ && sparkSpacer_->isVisible() && sparkSpacer_->height() >= 12)
                ? QRectF(sparkSpacer_->geometry()).adjusted(0.0, 2.0, 0.0, -2.0)
                : QRectF(bounds.left() + 14.0, bounds.bottom() - 42.0, bounds.width() - 28.0, 18.0);
            QPainterPath path;
            const int n = sparkSamples_.size();
            double maxV = sparkMax_ > 0.0 ? sparkMax_ : 20.0;
            for (double v : sparkSamples_) maxV = std::max(maxV, v);
            QPointF lastPt;
            for (int i = 0; i < n; ++i) {
                const qreal x = area.left() + area.width() * (double(i) / std::max(1, n - 1));
                const double norm = std::clamp(sparkSamples_[i] / maxV, 0.08, 1.0);
                const qreal y = area.bottom() - area.height() * norm;
                lastPt = QPointF(x, y);
                if (i == 0) path.moveTo(x, y);
                else path.lineTo(x, y);
            }
            QPainterPath fillPath = path;
            fillPath.lineTo(area.right(), area.bottom());
            fillPath.lineTo(area.left(), area.bottom());
            fillPath.closeSubpath();
            QLinearGradient areaGrad(0.0, area.top(), 0.0, area.bottom());
            QColor cTop = vizCol; cTop.setAlpha(105);
            QColor cBot = vizCol; cBot.setAlpha(8);
            areaGrad.setColorAt(0.0, cTop);
            areaGrad.setColorAt(1.0, cBot);
            painter.setPen(Qt::NoPen);
            painter.setBrush(areaGrad);
            painter.drawPath(fillPath);
            painter.setBrush(Qt::NoBrush);
            QColor g1 = vizCol; g1.setAlpha(42);
            QColor g2 = vizCol; g2.setAlpha(95);
            painter.setPen(QPen(g1, 6.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(path);
            painter.setPen(QPen(g2, 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(path);
            painter.setPen(QPen(vizCol.lighter(126), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(path);
            // Glowing endpoint dot
            QColor dotGlow = vizCol; dotGlow.setAlpha(90);
            painter.setPen(Qt::NoPen);
            painter.setBrush(dotGlow);
            painter.drawEllipse(lastPt, 4.5, 4.5);
            painter.setBrush(vizCol.lighter(135));
            painter.drawEllipse(lastPt, 2.2, 2.2);
        }
    } else if (visualMode_ == VisualMode::BarSparkline) {
        if (!sparkSamples_.isEmpty()) {
            const QRectF area = (sparkSpacer_ && sparkSpacer_->isVisible() && sparkSpacer_->height() >= 12)
                ? QRectF(sparkSpacer_->geometry()).adjusted(0.0, 2.0, 0.0, -2.0)
                : QRectF(bounds.left() + 14.0, bounds.bottom() - 42.0, bounds.width() - 28.0, 18.0);
            const int bars = 18;
            const qreal gap = 2.5;
            const qreal bw = std::max<qreal>(2.0, (area.width() - gap * (bars - 1)) / bars);
            double peak = 0.0;
            for (double v : sparkSamples_) peak = std::max(peak, v);
            // Auto-scale so low real CPU usage (0.3%-5%) visibly moves and animates!
            const double maxV = std::max(5.0, peak * 1.35);
            painter.setPen(Qt::NoPen);
            for (int i = 0; i < bars; ++i) {
                const int idx = std::clamp(int((double(i) / bars) * sparkSamples_.size()), 0, int(sparkSamples_.size()) - 1);
                const double norm = std::clamp(sparkSamples_[idx] / maxV, 0.12, 1.0);
                const qreal bh = area.height() * norm;
                const QRectF br(area.left() + i * (bw + gap), area.bottom() - bh, bw, bh);
                QColor bGlow = vizCol;
                bGlow.setAlpha(static_cast<int>(58 * norm + 20));
                painter.setBrush(bGlow);
                painter.drawRoundedRect(br.adjusted(-1.2, -1.2, 1.2, 1.0), 2.5, 2.5);
                QColor bc = vizCol;
                bc.setAlpha(static_cast<int>(125 + 130 * norm));
                painter.setBrush(bc);
                painter.drawRoundedRect(br, 1.5, 1.5);
            }
        }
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
        sig += QLatin1Char('#') + players[i].name + QLatin1Char(':') + players[i].uptimeText + QLatin1Char(':')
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
        lay->setContentsMargins(9, 5, 9, 5);
        lay->setSpacing(8);
        auto *avatar = new QLabel(chip);
        avatar->setFixedSize(28, 28);
        avatar->setPixmap(playerAvatarIcon(p.name, 28, devicePixelRatioF(), theme_.accent).pixmap(QSize(28, 28)));
        avatar->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        lay->addWidget(avatar, 0, Qt::AlignVCenter);
        auto *infoCol = new QVBoxLayout;
        infoCol->setContentsMargins(0, 0, 0, 0);
        infoCol->setSpacing(1);
        auto *nameLbl = label(p.name, "smallStrong", chip);
        nameLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.text.name()));
        nameLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        infoCol->addWidget(nameLbl);
        if (!p.uptimeText.isEmpty()) {
            auto *upLbl = label(p.uptimeText, "caption", chip);
            upLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1; font-size: 10px;").arg(theme_.muted.name()));
            infoCol->addWidget(upLbl);
        }
        lay->addLayout(infoCol, 1);
        if (p.pingMs) {
            const int ms = qRound(*p.pingMs);
            const QColor pingCol = ms >= 150 ? theme_.warning : theme_.success;
            auto *pingLbl = label(tr("%1 ms").arg(ms), "caption", chip);
            pingLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1; font-weight: 700;").arg(pingCol.name()));
            lay->addWidget(pingLbl, 0, Qt::AlignVCenter);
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
            auto *ts = label(QStringLiteral("[%1]").arg(e.timestamp), "caption", row);
            ts->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1; font-size: 10px;").arg(theme_.muted.name()));
            lay->addWidget(ts, 0, Qt::AlignVCenter);
        }

        const QString catTag = e.category.trimmed().isEmpty() ? QStringLiteral("INFO") : e.category.trimmed().toUpper();
        QColor catCol = theme_.success;
        if (catTag.contains(QLatin1String("CONFIG"))) catCol = theme_.info;
        else if (catTag.contains(QLatin1String("WORLD"))) catCol = QColor("#60A5FA");
        else if (catTag.contains(QLatin1String("BACKUP"))) catCol = theme_.warning;
        else if (catTag.contains(QLatin1String("WARN"))) catCol = theme_.warning;
        else if (catTag.contains(QLatin1String("ERR")) || catTag.contains(QLatin1String("CRASH"))) catCol = theme_.error;
        else if (catTag.contains(QLatin1String("SERVER")) || catTag.contains(QLatin1String("INFO"))) catCol = theme_.success;
        auto *catBadge = label(QStringLiteral("[%1]").arg(catTag.left(8)), nullptr, row);
        catBadge->setStyleSheet(QStringLiteral(
            "background: rgba(%1, %2, %3, 0.16); color: %4; border: 1px solid rgba(%1, %2, %3, 0.42);"
            "border-radius: 4px; padding: 1px 5px; font-size: 9px; font-weight: 800;")
            .arg(catCol.red()).arg(catCol.green()).arg(catCol.blue()).arg(catCol.name()));
        lay->addWidget(catBadge, 0, Qt::AlignVCenter);

        auto *msg = label(e.text, "caption", row);
        msg->setTextFormat(Qt::PlainText);
        msg->setWordWrap(true);
        msg->setStyleSheet(QStringLiteral("background: transparent; border: none; color: %1;").arg(theme_.text.name()));
        lay->addWidget(msg, 1);

        if (e.onClick) {
            auto *go = new QPushButton(tr("View"), row);
            go->setObjectName(QStringLiteral("activityViewBtn"));
            go->setCursor(Qt::PointingHandCursor);
            go->setFixedHeight(22);
            connect(go, &QPushButton::clicked, row, e.onClick);
            lay->addWidget(go, 0, Qt::AlignVCenter);
        }

        rowsLayout_->addWidget(row);
        ++renderedCount_;
    }
}
