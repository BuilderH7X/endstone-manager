#include "ui/animations/PageTransition.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QEvent>
#include <QFrame>
#include <QLinearGradient>
#include <QPainter>
#include <QPointer>
#include <QStackedWidget>
#include <QTimer>

#include <algorithm>
#include <cmath>

void PageTransition::scheduleCardSettle(QWidget *page)
{
    if (!page || !MotionController::instance().shouldAnimateWidget(page, MotionController::Scope::CardEntrance))
        return;
    QPointer<QWidget> guarded(page);
    QTimer::singleShot(0, page, [guarded] {
        if (!guarded || !guarded->isVisible())
            return;
        QList<QWidget *> cards;
        QList<QWidget *> headers;
        const auto frames = guarded->findChildren<QFrame *>();
        for (QFrame *f : frames) {
            if (!f || !f->isVisible() || f->height() < 40 || f->width() < 80)
                continue;
            const QString name = f->objectName();
            if (name == QLatin1String("workspaceHeader")) {
                if (headers.size() < 2)
                    headers.push_back(f);
                continue;
            }
            if (f->height() < 56)
                continue;
            if (name == QLatin1String("card") || name == QLatin1String("dashboardKpiCard")
                || name == QLatin1String("serverCard") || name == QLatin1String("marketplaceCard")
                || name == QLatin1String("portalHeaderCard") || name == QLatin1String("portalControlBar")
                || name == QLatin1String("portalItemCard") || name == QLatin1String("extHeaderCard")
                || name == QLatin1String("serverHeroCard") || name == QLatin1String("metricCard")
                || name == QLatin1String("phoenixHeroCard") || name == QLatin1String("phoenixActiveServerCard")
                || name == QLatin1String("phoenixInactiveServerCard") || name == QLatin1String("phoenixAmberBanner")
                || name == QLatin1String("phoenixSuccessBanner")) {
                // Skip nested cards inside another animated card (keep motion clean).
                bool nested = false;
                for (QWidget *p = f->parentWidget(); p && p != guarded.data(); p = p->parentWidget()) {
                    const QString pn = p->objectName();
                    if (pn == QLatin1String("card") || pn == QLatin1String("serverCard")
                        || pn == QLatin1String("marketplaceCard") || pn == QLatin1String("portalItemCard")) {
                        nested = true;
                        break;
                    }
                }
                if (!nested)
                    cards.push_back(f);
            }
            if (cards.size() >= design::motion::maxCardEntranceStaggerItems)
                break;
        }
        // Choreographed spring-eased entrance: crisp lateral header sweep + rising soft card cascade.
        if (!headers.isEmpty())
            AnimationEngine::instance().choreographedEntrance(headers, MotionController::Scope::CardEntrance, QPoint(-18, 0), false);
        if (!cards.isEmpty())
            AnimationEngine::instance().choreographedEntrance(cards, MotionController::Scope::CardEntrance, QPoint(0, 14), true);
    });
}

PageTransition::PageTransition(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    parent->installEventFilter(this);
    animation_.setStartValue(0.0);
    animation_.setEndValue(1.0);
    animation_.setDuration(design::motion::pageTransition().durationMs);
    animation_.setEasingCurve(design::motion::pageTransition().easing);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&animation_, &QVariantAnimation::finished, this, &PageTransition::finish);
    hide();
}

void PageTransition::play(const QPixmap &outgoing, int direction, MotionController::Scope scope, int distancePx)
{
    auto &motion = MotionController::instance();
    if (outgoing.isNull() || !motion.isMotionEnabled(scope)) {
        finish();
        return;
    }
    const auto profile = design::motion::pageTransition();
    const int duration = motion.effectiveDuration(profile.durationMs, scope);
    if (duration <= 0) {
        finish();
        return;
    }
    animation_.stop();
    animation_.setDuration(duration);
    animation_.setEasingCurve(design::motion::leviEase());
    frame_ = outgoing;
    direction_ = direction >= 0 ? 1 : -1;
    distancePx_ = qMax(0, distancePx);
    frameTimer_.invalidate();
    if (!parentWidget()) {
        finish();
        return;
    }
    setGeometry(parentWidget()->rect());
    raise();
    show();
    motion.trackAnimation(&animation_);
    animation_.start();
    // Failsafe: never leave a transition overlay visible if an animation stalls.
    QPointer<PageTransition> self(this);
    QTimer::singleShot(duration + 180, this, [self] {
        if (self && self->isVisible() && self->animation_.state() != QAbstractAnimation::Running)
            self->finish();
    });
}

void PageTransition::transitionTo(QStackedWidget *stack, QWidget *target, bool animated,
                                  MotionController::Scope scope, int distancePx)
{
    if (!stack || !target)
        return;
    QWidget *previous = stack->currentWidget();
    if (previous == target)
        return;

    auto *overlay = static_cast<PageTransition *>(
        stack->findChild<QWidget *>(QStringLiteral("workspaceTabTransition"), Qt::FindDirectChildrenOnly));
    if (overlay)
        overlay->finish();

    const int prevIdx = stack->indexOf(previous);
    const int nextIdx = stack->indexOf(target);
    const int direction = (prevIdx >= 0 && nextIdx >= 0 && nextIdx < prevIdx) ? -1 : 1;

    auto &motion = MotionController::instance();
    const qreal dpr = stack->devicePixelRatioF();
    const qreal pixels = qreal(stack->width()) * stack->height() * dpr * dpr;
    const bool canAnimate = animated && previous && stack->isVisible() && !stack->window()->isMinimized()
        && motion.isMotionEnabled(scope)
        && motion.effectiveDuration(design::motion::workspaceTab().durationMs, scope) > 0
        && pixels > 0 && pixels <= 4500000.0;

    QPixmap outgoing;
    if (canAnimate) {
        outgoing = stack->grab();
        if (!overlay) {
            overlay = new PageTransition(stack);
            overlay->setObjectName(QStringLiteral("workspaceTabTransition"));
        }
    }

    stack->setCurrentWidget(target);

    if (canAnimate && overlay && !outgoing.isNull())
        overlay->play(outgoing, direction, scope, distancePx);
    if (animated && stack->isVisible())
        scheduleCardSettle(target);
}

void PageTransition::finish()
{
    animation_.stop();
    hide();
    frame_ = {};
    frameTimer_.invalidate();
}

bool PageTransition::eventFilter(QObject *object, QEvent *event)
{
    if (object == parentWidget() && !frame_.isNull()
        && (event->type() == QEvent::Resize || event->type() == QEvent::Hide
            || event->type() == QEvent::DevicePixelRatioChange
            || (event->type() == QEvent::WindowStateChange && parentWidget()->isMinimized())))
        finish();
    return QWidget::eventFilter(object, event);
}

void PageTransition::paintEvent(QPaintEvent *)
{
    if (frame_.isNull())
        return;
    if (frameTimer_.isValid())
        MotionController::instance().reportFrameDurationMs(static_cast<double>(frameTimer_.nsecsElapsed()) / 1'000'000.0);
    frameTimer_.start();
    const double progress = animation_.currentValue().toDouble();
    const auto &motion = MotionController::instance();
    const bool reduced = motion.effectiveQuality() == MotionQuality::Reduced;
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (reduced) {
        painter.setOpacity(1.0 - progress);
        painter.drawPixmap(QPointF(0.0, 0.0), frame_);
        return;
    }

    const QColor accent = palette().color(QPalette::Highlight).isValid()
        ? palette().color(QPalette::Highlight) : QColor(QStringLiteral("#8B5CF6"));
    const auto style = motion.preferences().transitionStyle;

    if (style == TransitionStyle::FluidCurtain) {
        // Silky clip-curtain wipe with a thin luminous leading edge parting away.
        const qreal cut = width() * (direction_ >= 0 ? (1.0 - progress) : progress);
        QRectF clipRect = direction_ >= 0
            ? QRectF(0.0, 0.0, cut, height())
            : QRectF(cut, 0.0, width() - cut, height());
        painter.save();
        painter.setClipRect(clipRect);
        painter.setOpacity(1.0 - 0.18 * progress);
        const qreal drift = -10.0 * direction_ * progress;
        painter.drawPixmap(QPointF(drift, 0.0), frame_);
        painter.restore();

        // Thin soft leading shimmer line (fades smoothly to zero).
        const qreal edgeAlpha = std::sin(progress * 3.14159265) * 0.48;
        if (edgeAlpha > 0.01) {
            QLinearGradient glow(cut - 18.0 * direction_, 0.0, cut + 4.0 * direction_, 0.0);
            QColor edgeColor = accent;
            edgeColor.setAlphaF(static_cast<float>(edgeAlpha));
            QColor edgeClear = accent;
            edgeClear.setAlphaF(0.0f);
            glow.setColorAt(0.0, edgeClear);
            glow.setColorAt(0.85, edgeColor);
            glow.setColorAt(1.0, edgeClear);
            painter.fillRect(QRectF(std::min(cut - 18.0 * direction_, cut + 4.0 * direction_), 0.0, 22.0, height()), glow);
        }
        return;
    }

    if (style == TransitionStyle::SpatialSlide) {
        // Generous momentum-driven spatial slide with subtle depth scale.
        const double scale = 1.0 - 0.018 * progress;
        const double dist = std::max(28.0, static_cast<double>(distancePx_) * 2.2);
        const double dx = -dist * direction_ * progress;
        const QPointF center(width() * 0.5, height() * 0.5);
        painter.setOpacity(1.0 - progress);
        painter.save();
        painter.translate(center.x() + dx, center.y());
        painter.scale(scale, scale);
        painter.translate(-center.x(), -center.y());
        painter.drawPixmap(QPointF(0.0, 0.0), frame_);
        painter.restore();
        return;
    }

    // Default: DepthParallax — outgoing view recedes gracefully with subtle depth veil and edge accent.
    const double scale = 1.0 - 0.036 * progress;
    const double dist = static_cast<double>(distancePx_) * 1.35;
    const double dx = -dist * direction_ * progress;
    const double dy = -8.0 * progress;
    const QPointF center(width() * 0.5, height() * 0.5);
    painter.save();
    painter.setOpacity(std::max(0.0, 1.0 - progress * 1.08));
    painter.translate(center.x() + dx, center.y() + dy);
    painter.scale(scale, scale);
    painter.translate(-center.x(), -center.y());
    painter.drawPixmap(QPointF(0.0, 0.0), frame_);
    QColor veil(8, 10, 18);
    veil.setAlphaF(static_cast<float>(0.22 * progress));
    painter.fillRect(QRectF(0.0, 0.0, width(), height()), veil);
    painter.restore();

    // Subtle traveling accent hairline across top edge of the workspace during transition.
    const qreal sweepAlpha = std::sin(progress * 3.14159265) * 0.55;
    if (sweepAlpha > 0.01) {
        const qreal beamW = width() * 0.34;
        const qreal beamX = direction_ >= 0
            ? (width() + beamW) * progress - beamW
            : width() - (width() + beamW) * progress;
        QLinearGradient beam(beamX, 0.0, beamX + beamW, 0.0);
        QColor clear = accent; clear.setAlphaF(0.0f);
        QColor core = accent; core.setAlphaF(static_cast<float>(sweepAlpha));
        beam.setColorAt(0.0, clear);
        beam.setColorAt(0.5, core);
        beam.setColorAt(1.0, clear);
        painter.fillRect(QRectF(beamX, 0.0, beamW, 2.0), beam);
    }
}
