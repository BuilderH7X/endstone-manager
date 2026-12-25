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
                || name == QLatin1String("serverHeroCard") || name == QLatin1String("metricCard")) {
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
        // LeviLamina-style directional slide-left entrance on headers + spring settle on cards.
        if (!headers.isEmpty())
            AnimationEngine::instance().staggeredEntrance(headers, MotionController::Scope::CardEntrance, QPoint(-12, 0));
        if (!cards.isEmpty())
            AnimationEngine::instance().staggeredEntrance(cards, MotionController::Scope::CardEntrance, QPoint(0, 20));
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
    animation_.setEasingCurve(motion.effectiveEasing(scope));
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
    const bool reduced = MotionController::instance().effectiveQuality() == MotionQuality::Reduced;
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setOpacity(1.0 - progress);
    if (reduced) {
        painter.drawPixmap(QPointF(0.0, 0.0), frame_);
        return;
    }
    // LeviLamina-inspired cinematic scale-down + diagonal lift as incoming page glides beneath.
    const double scale = 1.0 - 0.026 * progress;
    const double dist = static_cast<double>(distancePx_) * 1.45;
    const double dx = -dist * direction_ * progress;
    const double dy = -8.0 * progress;
    const QPointF center(width() * 0.5, height() * 0.5);
    painter.save();
    painter.translate(center.x() + dx, center.y() + dy);
    painter.scale(scale, scale);
    painter.translate(-center.x(), -center.y());
    painter.drawPixmap(QPointF(0.0, 0.0), frame_);
    painter.restore();

    // Soft sweeping light edge across the cut (accent-tinted shimmer, fades smoothly in and out).
    const double envelope = 4.0 * progress * (1.0 - progress);
    if (envelope > 0.005) {
        const double edgeX = direction_ > 0 ? width() * (1.0 - progress) : width() * progress;
        QLinearGradient edge(edgeX - 48.0, 0.0, edgeX + 48.0, 0.0);
        QColor clear(139, 92, 246, 0);
        QColor sheen(167, 139, 250, static_cast<int>(80 * envelope));
        edge.setColorAt(0.0, clear);
        edge.setColorAt(0.5, sheen);
        edge.setColorAt(1.0, clear);
        painter.setOpacity(1.0);
        painter.fillRect(QRectF(edgeX - 48.0, 0.0, 96.0, height()), edge);
    }
}
