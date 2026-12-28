#include "ui/components/Controls.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QFrame>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace {
QColor blend(const QColor &a, const QColor &b, double amount)
{
    return QColor::fromRgbF(
        static_cast<float>(a.redF() + (b.redF() - a.redF()) * amount),
        static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * amount),
        static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * amount));
}
} // namespace

QLabel *label(const QString &text, const char *style, QWidget *parent)
{
    auto *result = new QLabel(text, parent);
    result->setTextFormat(Qt::PlainText);
    if (style)
        result->setObjectName(QString::fromLatin1(style));
    return result;
}

QFrame *panel(const char *style, QWidget *parent)
{
    auto *frame = new QFrame(parent);
    frame->setObjectName(QString::fromLatin1(style));
    return frame;
}

IconButton::IconButton(const QString &name, const QString &description, const QColor &color, QWidget *parent)
    : QToolButton(parent), iconName_(name), iconColor_(color)
{
    setObjectName(name + QStringLiteral("Button"));
    setIcon(interfaceIcon(name, color, 18));
    setIconSize(QSize(18, 18));
    setToolTip(description);
    setAccessibleName(description);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setFixedSize(34, 32);
}

void IconButton::setAppearance(const Theme &theme, const QColor &iconColor)
{
    theme_ = theme;
    const QColor next = iconColor.isValid() ? iconColor : theme.muted;
    if (iconColor_ != next) {
        iconColor_ = next;
        setIcon(interfaceIcon(iconName_, iconColor_, 18));
    }
    update();
}

void IconButton::enterEvent(QEnterEvent *event)
{
    QToolButton::enterEvent(event);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("iconHover"), hoverAmount_, 1.0,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](double v) { hoverAmount_ = v; update(); });
}

void IconButton::leaveEvent(QEvent *event)
{
    QToolButton::leaveEvent(event);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("iconHover"), hoverAmount_, 0.0,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](double v) { hoverAmount_ = v; update(); });
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("iconPress"), pressAmount_, 0.0,
        MotionController::Scope::MicroInteraction, design::motion::pressMs,
        [this](double v) { pressAmount_ = v; update(); });
}

void IconButton::mousePressEvent(QMouseEvent *event)
{
    QToolButton::mousePressEvent(event);
    if (event->button() == Qt::LeftButton) {
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("iconPress"), pressAmount_, 1.0,
            MotionController::Scope::MicroInteraction, design::motion::pressMs,
            [this](double v) { pressAmount_ = v; update(); });
    }
}

void IconButton::mouseReleaseEvent(QMouseEvent *event)
{
    QToolButton::mouseReleaseEvent(event);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("iconPress"), pressAmount_, 0.0,
        MotionController::Scope::MicroInteraction, design::motion::pressMs,
        [this](double v) { pressAmount_ = v; update(); });
}

void IconButton::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().stopForTarget(this);
    hoverAmount_ = 0.0;
    pressAmount_ = 0.0;
    QToolButton::hideEvent(event);
}

void IconButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    const double pressMixIcon = isDown() ? 1.0 : pressAmount_;
    if (pressMixIcon > 0.01) {
        const double sc = 1.0 - 0.08 * pressMixIcon;
        p.translate(width() * 0.5, height() * 0.5);
        p.scale(sc, sc);
        p.translate(-width() * 0.5, -height() * 0.5);
    }
    const double bgStrength = std::max(hoverAmount_, isDown() ? 1.0 : pressAmount_);
    if (isEnabled() && bgStrength > 0.01) {
        QColor bg = (isDown() || pressAmount_ > 0.2)
            ? (theme_.pressed.isValid() ? theme_.pressed : theme_.hover)
            : theme_.hover;
        if (objectName() == QLatin1String("closeButton"))
            bg = theme_.error;
        bg.setAlphaF(static_cast<float>(std::clamp(bgStrength * 0.85, 0.0, 0.95)));
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(bounds, design::radius::sm, design::radius::sm);
    }
    if (hasFocus()) {
        const QColor focusCol = theme_.focus.isValid() ? theme_.focus : theme_.accent;
        p.setPen(QPen(focusCol, design::components::focusRingWidth));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(bounds, design::radius::sm, design::radius::sm);
    }
    const QSize sz = iconSize();
    const int x = (width() - sz.width()) / 2;
    const int y = (height() - sz.height()) / 2;
    icon().paint(&p, x, y, sz.width(), sz.height(), Qt::AlignCenter,
                 isEnabled() ? QIcon::Normal : QIcon::Disabled);
}

QToolButton *iconButton(const QString &name, const QString &description, const QColor &color)
{
    return new IconButton(name, description, color);
}

ActionButton::ActionButton(const QString &text, const QString &icon, bool primary)
    : QPushButton(text), iconName_(icon), primary_(primary),
      variant_(primary ? Variant::Primary : Variant::Secondary)
{
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);

    spinner_.setDuration(750);
    spinner_.setStartValue(0.0);
    spinner_.setEndValue(360.0);
    spinner_.setLoopCount(-1);
    connect(&spinner_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        spinAngle_ = value.toDouble();
        update();
    });

    connect(this, &QPushButton::pressed, this, [this] {
        animateHover(1.0);
        animatePress(1.0);
        auto &motion = MotionController::instance();
        if (animated_ && motion.shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
            rippleOrigin_ = underMouse() ? mapFromGlobal(QCursor::pos()) : rect().center();
            rippleActive_ = true;
            rippleProgress_ = 0.0;
            AnimationEngine::instance().animateScalar(
                this, QStringLiteral("ripple"), 0.0, 1.0,
                MotionController::Scope::MicroInteraction, design::motion::rippleMs,
                [this](double v) {
                    rippleProgress_ = v;
                    update();
                },
                [this] {
                    rippleActive_ = false;
                    rippleProgress_ = 0.0;
                    update();
                });
        }
    });
    connect(this, &QPushButton::released, this, [this] {
        animatePress(0.0);
        animateHover(underMouse() ? 1.0 : 0.0);
    });
}

void ActionButton::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (!animated_) {
        AnimationEngine::instance().cancel(this, QStringLiteral("ripple"));
        AnimationEngine::instance().cancel(this, QStringLiteral("btnPress"));
        rippleActive_ = false;
        rippleProgress_ = 0.0;
        pressAmount_ = 0.0;
        animateHover(underMouse() ? 1.0 : 0.0);
    }
    update();
}

void ActionButton::setPrimary(bool primary)
{
    if (primary_ == primary && variant_ == (primary ? Variant::Primary : Variant::Secondary))
        return;
    primary_ = primary;
    variant_ = primary ? Variant::Primary : Variant::Secondary;
    update();
}

void ActionButton::setVariant(Variant variant)
{
    if (variant_ == variant) return;
    variant_ = variant;
    primary_ = (variant == Variant::Primary);
    update();
}

void ActionButton::setLoading(bool loading)
{
    if (loading_ == loading) return;
    loading_ = loading;
    setEnabled(!loading);
    if (loading_ && isVisible() && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        MotionController::instance().trackAnimation(&spinner_);
        spinner_.start();
    } else {
        spinner_.stop();
    }
    update();
}

QSize ActionButton::sizeHint() const
{
    const bool hasIcon = !iconName_.isEmpty() || loading_;
    return {fontMetrics().horizontalAdvance(text()) + (hasIcon ? 50 : 28), design::components::buttonHeight};
}

void ActionButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const bool active = isEnabled() || loading_;
    const QColor accentBase = variant_ == Variant::Destructive ? theme_.error
        : (variant_ == Variant::Success ? theme_.success
            : (variant_ == Variant::Warning ? theme_.warning : theme_.accent));
    const QColor accentHover = variant_ == Variant::Primary ? theme_.hoverAccent : blend(accentBase, QColor("#FFFFFF"), theme_.light ? 0.12 : 0.18);
    const bool filledVariant = (variant_ == Variant::Primary || variant_ == Variant::Destructive
                                || variant_ == Variant::Success || variant_ == Variant::Warning);
    const QColor primaryText = variant_ == Variant::Primary ? QColor("#FFFFFF")
        : (variant_ == Variant::Destructive ? QColor("#FFFFFF")
            : (variant_ == Variant::Warning ? QColor("#111318") : design::readableTextOn(accentBase)));
    const QColor disabledFg = theme_.disabled.isValid() ? theme_.disabled : theme_.muted;
    const QColor foreground = !active ? disabledFg
        : (filledVariant ? primaryText : theme_.text);

    const double pressMix = isDown() ? 1.0 : pressAmount_;
    if (active && pressMix > 0.01) {
        // Tactile LeviLamina-style press scale painted inside the fixed widget hitbox (zero edge flicker).
        const double sc = 1.0 - 0.038 * pressMix;
        painter.translate(width() * 0.5, height() * 0.5);
        painter.scale(sc, sc);
        painter.translate(-width() * 0.5, -height() * 0.5);
    }

    QColor fill = theme_.inset;
    if (active) {
        if (filledVariant) {
            fill = blend(accentBase, accentHover, hoverAmount_);
        } else if (variant_ == Variant::Subtle) {
            QColor base = theme_.card;
            base.setAlpha(0);
            fill = AnimationEngine::lerpColor(base, theme_.hover, hoverAmount_);
        } else {
            fill = blend(theme_.card, theme_.hover, hoverAmount_);
        }
        if (pressMix > 0.01) {
            const QColor pressTarget = (filledVariant && variant_ == Variant::Primary && theme_.pressed.isValid())
                ? theme_.pressed : blend(fill, theme_.background, 0.24);
            fill = AnimationEngine::lerpColor(fill, pressTarget, pressMix);
        }
    }

    const QColor focusColor = theme_.focus.isValid() ? theme_.focus : theme_.accent;
    const QColor border = hasFocus() ? focusColor
        : (filledVariant && active ? fill
            : (variant_ == Variant::Subtle ? AnimationEngine::lerpColor(QColor(0, 0, 0, 0), theme_.border, hoverAmount_)
                : blend(theme_.border, theme_.accent, hoverAmount_ * 0.85)));
    const QRectF btnRect = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
    // Multi-layer inset neon glow halo on hover (drawn inside widget bounds so Qt never clips it).
    if (active && (hoverAmount_ > 0.03 || (filledVariant && !theme_.light)) && (filledVariant || variant_ != Variant::Subtle)) {
        const double intensity = std::max(filledVariant && !theme_.light ? 0.34 : 0.0, hoverAmount_);
        QColor glow = filledVariant ? accentBase : theme_.accent;
        const int baseAlpha = static_cast<int>((filledVariant ? (theme_.light ? 90 : 145) : 95) * intensity);
        for (int layer = 3; layer >= 1; --layer) {
            QColor ring = glow;
            ring.setAlpha(baseAlpha / (layer + 1));
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(ring, layer * 2.0));
            painter.drawRoundedRect(btnRect.adjusted(-layer * 0.45, -layer * 0.45, layer * 0.45, layer * 0.45),
                                    design::radius::md + layer * 0.45, design::radius::md + layer * 0.45);
        }
    }
    if (active && filledVariant && theme_.gradients) {
        QLinearGradient heroGrad(btnRect.topLeft(), btnRect.bottomRight());
        if (variant_ == Variant::Primary) {
            heroGrad.setColorAt(0.0, blend(fill, QColor("#C77DFF"), 0.18 + hoverAmount_ * 0.12));
            heroGrad.setColorAt(1.0, blend(fill, QColor("#5A189A"), 0.28));
        } else {
            heroGrad.setColorAt(0.0, fill.lighter(104 + static_cast<int>(hoverAmount_ * 10)));
            heroGrad.setColorAt(1.0, fill.darker(110));
        }
        painter.setBrush(heroGrad);
    } else {
        painter.setBrush(fill);
    }
    painter.setPen(QPen(border, hasFocus() ? design::components::focusRingWidth : 1.0));
    painter.drawRoundedRect(btnRect, design::radius::md, design::radius::md);

    // Subtle top-edge highlight sheen on hover.
    if (active && hoverAmount_ > 0.05) {
        QPainterPath clipPath;
        clipPath.addRoundedRect(btnRect.adjusted(0.5, 0.5, -0.5, -0.5), design::radius::md, design::radius::md);
        painter.save();
        painter.setClipPath(clipPath);
        QLinearGradient sheen(0.0, btnRect.top(), width(), btnRect.bottom());
        QColor s0(255, 255, 255, 0);
        QColor s1(255, 255, 255, static_cast<int>(hoverAmount_ * (filledVariant ? 46 : 24)));
        sheen.setColorAt(0.0, s0);
        sheen.setColorAt(0.45, s1);
        sheen.setColorAt(1.0, s0);
        painter.fillRect(btnRect, sheen);
        painter.restore();
    }

    if (rippleActive_) {
        const auto progress = static_cast<qreal>(rippleProgress_);
        QPainterPath boundary;
        boundary.addRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), design::radius::md, design::radius::md);
        painter.save();
        painter.setClipPath(boundary);
        QColor wave = filledVariant ? primaryText : theme_.accent;
        wave.setAlphaF(static_cast<float>((1.0 - progress) * 0.22));
        painter.setBrush(wave);
        painter.setPen(Qt::NoPen);
        const auto radius = (width() + height()) * progress;
        painter.drawEllipse(QPointF(rippleOrigin_), radius, radius);
        painter.restore();
    }

    const bool showLeading = loading_ || !iconName_.isEmpty();
    const int iconWidth = showLeading ? 22 : 0;
    const int textWidth = fontMetrics().horizontalAdvance(text());
    const int left = (width() - textWidth - iconWidth) / 2;
    if (loading_) {
        painter.save();
        QPen arcPen(foreground, 2.0, Qt::SolidLine, Qt::RoundCap);
        painter.setPen(arcPen);
        painter.setBrush(Qt::NoBrush);
        const QRectF arcRect(left, (height() - 14) / 2.0, 14, 14);
        painter.drawArc(arcRect, static_cast<int>(-spinAngle_ * 16), 240 * 16);
        painter.restore();
    } else if (!iconName_.isEmpty()) {
        const bool spinIcon = (iconName_ == QLatin1String("restart") || iconName_ == QLatin1String("refresh"));
        if (spinIcon && (hoverAmount_ > 0.01 || pressMix > 0.01)) {
            const QEasingCurve spring = design::motion::fluentEntranceCurve(0.8);
            const double easedHover = spring.valueForProgress(std::clamp(hoverAmount_, 0.0, 1.0));
            const double angle = easedHover * 180.0 + pressMix * 180.0;
            painter.save();
            painter.translate(left + 8.5, height() * 0.5);
            painter.rotate(angle);
            interfaceIcon(iconName_, foreground, 18).paint(&painter, -8, -8, 17, 17);
            painter.restore();
        } else {
            interfaceIcon(iconName_, foreground, 18).paint(&painter, left, (height() - 17) / 2, 17, 17);
        }
    }
    painter.setPen(foreground);
    painter.setFont(font());
    painter.drawText(QRect(left + iconWidth, 0, textWidth + 2, height()), Qt::AlignVCenter, text());
}

void ActionButton::enterEvent(QEnterEvent *event)
{
    QPushButton::enterEvent(event);
    animateHover(1.0);
}

void ActionButton::leaveEvent(QEvent *event)
{
    QPushButton::leaveEvent(event);
    animateHover(0.0);
    animatePress(0.0);
}

void ActionButton::mousePressEvent(QMouseEvent *event)
{
    QPushButton::mousePressEvent(event);
    if (event->button() == Qt::LeftButton)
        animatePress(1.0);
}

void ActionButton::mouseReleaseEvent(QMouseEvent *event)
{
    QPushButton::mouseReleaseEvent(event);
    animatePress(0.0);
}

void ActionButton::showEvent(QShowEvent *event)
{
    QPushButton::showEvent(event);
    animateHover(underMouse() ? 1.0 : 0.0);
    if (loading_ && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        MotionController::instance().trackAnimation(&spinner_);
        spinner_.start();
    }
}

void ActionButton::animateHover(double target)
{
    if (!animated_) {
        AnimationEngine::instance().cancel(this, QStringLiteral("hover"));
        hoverAmount_ = target;
        update();
        return;
    }
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("hover"), hoverAmount_, target,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](double v) { hoverAmount_ = v; update(); });
}

void ActionButton::animatePress(double target)
{
    if (!animated_) {
        AnimationEngine::instance().cancel(this, QStringLiteral("btnPress"));
        pressAmount_ = target;
        update();
        return;
    }
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("btnPress"), pressAmount_, target,
        MotionController::Scope::MicroInteraction, design::motion::button().durationMs,
        [this](double v) { pressAmount_ = v; update(); });
}

void ActionButton::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().stopForTarget(this);
    hoverAmount_ = 0.0;
    pressAmount_ = 0.0;
    rippleActive_ = false;
    rippleProgress_ = 0.0;
    spinner_.stop();
    QPushButton::hideEvent(event);
}

ToggleSwitch::ToggleSwitch(bool checked, QWidget *parent)
    : QAbstractButton(parent), position_(checked ? 1.0 : 0.0)
{
    setCheckable(true);
    setChecked(checked);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        animateThumb(on ? 1.0 : 0.0);
    });
}

void ToggleSwitch::setAppearance(const Theme &theme)
{
    theme_ = theme;
    update();
}

QSize ToggleSwitch::sizeHint() const
{
    return {46, 26};
}

void ToggleSwitch::nextCheckState()
{
    QAbstractButton::nextCheckState();
}

void ToggleSwitch::animateThumb(double target)
{
    AnimationSpringConfig cfg;
    cfg.stiffness = 460.0;
    cfg.damping = 30.0;
    cfg.mass = 0.9;
    AnimationEngine::instance().animateSpring(
        this, QStringLiteral("toggleThumb"), position_, target,
        MotionController::Scope::MicroInteraction,
        [this](double v) { position_ = v; update(); },
        [this, target] { position_ = target; update(); },
        0.0, cfg);
}

void ToggleSwitch::animateHover(double target)
{
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("toggleHover"), hoverAmount_, target,
        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
        [this](double v) { hoverAmount_ = v; update(); });
}

void ToggleSwitch::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    animateHover(1.0);
}

void ToggleSwitch::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    animateHover(0.0);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("togglePress"), pressAmount_, 0.0,
        MotionController::Scope::MicroInteraction, design::motion::pressMs,
        [this](double v) { pressAmount_ = v; update(); });
}

void ToggleSwitch::mousePressEvent(QMouseEvent *event)
{
    QAbstractButton::mousePressEvent(event);
    if (event->button() == Qt::LeftButton) {
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("togglePress"), pressAmount_, 1.0,
            MotionController::Scope::MicroInteraction, design::motion::pressMs,
            [this](double v) { pressAmount_ = v; update(); });
    }
}

void ToggleSwitch::mouseReleaseEvent(QMouseEvent *event)
{
    QAbstractButton::mouseReleaseEvent(event);
    AnimationEngine::instance().animateScalar(
        this, QStringLiteral("togglePress"), pressAmount_, 0.0,
        MotionController::Scope::MicroInteraction, design::motion::pressMs,
        [this](double v) { pressAmount_ = v; update(); });
}

void ToggleSwitch::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().stopForTarget(this);
    position_ = isChecked() ? 1.0 : 0.0;
    hoverAmount_ = 0.0;
    pressAmount_ = 0.0;
    QAbstractButton::hideEvent(event);
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF track(3.0, 3.0, width() - 6.0, height() - 6.0);
    const double r = track.height() * 0.5;
    const bool enabled = isEnabled();
    const QColor accent = theme_.accent.isValid() ? theme_.accent : QColor(QStringLiteral("#8B5CF6"));

    // Soft outer glow halo when checked or hovered (LeviLamina glowing pill switch).
    const double glowAmt = enabled ? std::max(position_ * 0.65, hoverAmount_ * 0.55) : 0.0;
    if (glowAmt > 0.02) {
        QColor halo = accent;
        halo.setAlphaF(static_cast<float>(0.28 * glowAmt));
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawRoundedRect(track.adjusted(-2.5, -2.5, 2.5, 2.5), r + 2.5, r + 2.5);
    }

    const QColor offBase = theme_.light ? QColor(QStringLiteral("#CBD5E1")) : QColor(QStringLiteral("#232A38"));
    const QColor offHover = theme_.light ? QColor(QStringLiteral("#B6C2D4")) : QColor(QStringLiteral("#2F384A"));
    const QColor offTrack = blend(offBase, offHover, hoverAmount_);
    const QColor onTrack = blend(accent, accent.lighter(114), hoverAmount_ * 0.55);
    const QColor trackColor = enabled ? blend(offTrack, onTrack, position_) : (theme_.light ? QColor("#E2E8F0") : QColor("#1A1F29"));

    if (enabled && position_ > 0.02 && theme_.gradients) {
        QLinearGradient grad(track.topLeft(), track.bottomRight());
        grad.setColorAt(0.0, blend(offTrack, accent.darker(108), position_));
        grad.setColorAt(1.0, blend(offTrack, onTrack, position_));
        p.setBrush(grad);
    } else {
        p.setBrush(trackColor);
    }
    const QColor focusCol = theme_.focus.isValid() ? theme_.focus : accent;
    const QColor borderCol = hasFocus() ? focusCol
        : (theme_.light ? QColor(0, 0, 0, 26) : QColor(255, 255, 255, static_cast<int>(18 + 26 * position_)));
    p.setPen(QPen(borderCol, hasFocus() ? design::components::focusRingWidth : 1.0));
    p.drawRoundedRect(track, r, r);

    // Pure white circular thumb with subtle shadow and smooth press pill stretch.
    const double knobDia = track.height() - 4.0;
    const double stretch = pressAmount_ * 3.5;
    const double knobW = knobDia + stretch;
    const double minX = track.left() + 2.0;
    const double maxX = track.right() - knobW - 2.0;
    const double knobX = minX + (maxX - minX) * std::clamp(position_, 0.0, 1.0);
    const QRectF knob(knobX, track.top() + 2.0, knobW, knobDia);

    p.setPen(Qt::NoPen);
    if (enabled) {
        p.setBrush(QColor(0, 0, 0, theme_.light ? 38 : 95));
        p.drawRoundedRect(knob.translated(0.0, 1.2), knobDia * 0.5, knobDia * 0.5);
    }
    p.setBrush(enabled ? QColor(QStringLiteral("#FFFFFF")) : QColor(QStringLiteral("#94A3B8")));
    p.drawRoundedRect(knob, knobDia * 0.5, knobDia * 0.5);
}

StatusDot::StatusDot(QWidget *parent) : QWidget(parent)
{
    setFixedSize(16, 16);
    pulse_.setDuration(design::motion::statusPulseMs);
    pulse_.setLoopCount(-1);
    pulse_.setKeyValueAt(0.0, 0.0);
    pulse_.setKeyValueAt(0.5, 1.0);
    pulse_.setKeyValueAt(1.0, 0.0);
    connect(&pulse_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void StatusDot::setStatus(const QColor &color, bool pulse)
{
    const bool colorChanged = (color_ != color);
    color_ = color;
    pulsing_ = pulse;

    if (colorChanged) {
        if (displayedColor_.isValid() && isVisible()
            && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().animateColor(
                this, QStringLiteral("dotColor"), displayedColor_, color_,
                MotionController::Scope::MicroInteraction, design::motion::hoverMs,
                [this](const QColor &c) { displayedColor_ = c; update(); });
        } else {
            AnimationEngine::instance().cancel(this, QStringLiteral("dotColor"));
            displayedColor_ = color_;
        }
    } else if (!displayedColor_.isValid()) {
        displayedColor_ = color_;
    }

    auto &motion = MotionController::instance();
    const bool allowPulse = pulse && isVisible() && motion.isMotionEnabled(MotionController::Scope::Decorative);
    if (allowPulse && pulse_.state() != QAbstractAnimation::Running) {
        pulse_.setDuration(motion.effectiveDuration(design::motion::statusPulseMs, MotionController::Scope::Decorative));
        motion.trackAnimation(&pulse_);
        pulse_.start();
    } else if (!allowPulse) {
        pulse_.stop();
    }
    update();
}

void StatusDot::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    auto &motion = MotionController::instance();
    if (pulsing_ && motion.isMotionEnabled(MotionController::Scope::Decorative)) {
        pulse_.setDuration(motion.effectiveDuration(design::motion::statusPulseMs, MotionController::Scope::Decorative));
        motion.trackAnimation(&pulse_);
        pulse_.start();
    }
}

void StatusDot::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().cancel(this, QStringLiteral("dotColor"));
    displayedColor_ = color_;
    pulse_.stop();
    QWidget::hideEvent(event);
}

void StatusDot::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const QColor active = displayedColor_.isValid() ? displayedColor_ : color_;
    auto halo = active;
    const double phase = pulse_.state() == QAbstractAnimation::Running
        ? pulse_.currentValue().toDouble() : 0.0;
    // Dual expanding pulse ring (LeviLamina-style live status beacon).
    if (pulse_.state() == QAbstractAnimation::Running) {
        auto outerRing = active;
        outerRing.setAlphaF(static_cast<float>(0.34 * (1.0 - phase)));
        painter.setPen(QPen(outerRing, 1.3));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QPointF{8, 8}, 4.5 + phase * 3.3, 4.5 + phase * 3.3);
        painter.setPen(Qt::NoPen);
    }
    halo.setAlphaF(static_cast<float>(0.24 - 0.12 * phase));
    painter.setBrush(halo);
    painter.drawEllipse(QPointF{8, 8}, 5.8 + phase * 2.0, 5.8 + phase * 2.0);
    painter.setBrush(active);
    painter.drawEllipse(QPointF{8, 8}, 3.6, 3.6);
}
