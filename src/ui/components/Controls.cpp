#include "ui/components/Controls.hpp"

#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QFrame>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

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

QToolButton *iconButton(const QString &name, const QString &description, const QColor &color)
{
    auto *button = new QToolButton;
    button->setObjectName(name + "Button");
    button->setIcon(interfaceIcon(name, color, 18));
    button->setIconSize(QSize(18, 18));
    button->setToolTip(description);
    button->setAccessibleName(description);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setFixedSize(34, 32);
    return button;
}

ActionButton::ActionButton(const QString &text, const QString &icon, bool primary)
    : QPushButton(text), iconName_(icon), primary_(primary)
{
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    hover_.setDuration(design::motion::hoverMs);
    hover_.setEasingCurve(design::motion::standardEase);
    connect(&hover_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        hoverAmount_ = value.toDouble();
        update();
    });
    ripple_.setDuration(design::motion::rippleMs);
    ripple_.setStartValue(0.0);
    ripple_.setEndValue(1.0);
    ripple_.setEasingCurve(design::motion::standardEase);
    connect(&ripple_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&ripple_, &QVariantAnimation::finished, this, qOverload<>(&QWidget::update));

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
        auto &motion = MotionController::instance();
        if (animated_ && motion.shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
            const int dur = motion.effectiveDuration(design::motion::rippleMs, MotionController::Scope::MicroInteraction);
            if (dur > 0) {
                rippleOrigin_ = underMouse() ? mapFromGlobal(QCursor::pos()) : rect().center();
                ripple_.stop();
                ripple_.setDuration(dur);
                ripple_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::MicroInteraction));
                motion.trackAnimation(&ripple_);
                ripple_.start();
            }
        }
    });
    connect(this, &QPushButton::released, this, [this] { animateHover(underMouse() ? 1.0 : 0.0); });
}

void ActionButton::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (!animated_) {
        ripple_.stop();
        animateHover(underMouse() ? 1.0 : 0.0);
    }
    update();
}

void ActionButton::setPrimary(bool primary)
{
    if (primary_ == primary) return;
    primary_ = primary;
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
    return {fontMetrics().horizontalAdvance(text()) + (hasIcon ? 50 : 28), 36};
}

void ActionButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor primaryText = theme_.onAccent.isValid() ? theme_.onAccent : design::readableTextOn(theme_.accent);
    const QColor foreground = (!isEnabled() && !loading_) ? theme_.muted
        : (primary_ ? primaryText : theme_.text);
    QColor fill = theme_.inset;
    if (isEnabled() || loading_) {
        fill = primary_ ? blend(theme_.accent, theme_.hoverAccent, hoverAmount_)
                        : blend(theme_.card, theme_.hover, hoverAmount_);
        if (isDown())
            fill = blend(fill, theme_.background, 0.22);
    }
    const QColor border = hasFocus() ? theme_.accent
        : (primary_ && (isEnabled() || loading_) ? fill : blend(theme_.border, theme_.accent, hoverAmount_ * 0.75));
    painter.setBrush(fill);
    painter.setPen(QPen(border, hasFocus() ? 1.5 : 1.0));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75), 8, 8);
    if (ripple_.state() == QAbstractAnimation::Running) {
        const auto progress = ripple_.currentValue().toReal();
        QPainterPath boundary;
        boundary.addRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 8, 8);
        painter.save();
        painter.setClipPath(boundary);
        QColor wave = primary_ ? primaryText : theme_.accent;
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
        interfaceIcon(iconName_, foreground, 18).paint(&painter, left, (height() - 17) / 2, 17, 17);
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
    hover_.stop();
    auto &motion = MotionController::instance();
    const int dur = motion.effectiveDuration(design::motion::hoverMs, MotionController::Scope::MicroInteraction);
    if (animated_ && dur > 0 && motion.shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        hover_.setDuration(dur);
        hover_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::MicroInteraction));
        hover_.setStartValue(hoverAmount_);
        hover_.setEndValue(target);
        motion.trackAnimation(&hover_);
        hover_.start();
    } else {
        hoverAmount_ = target;
        update();
    }
}

void ActionButton::hideEvent(QHideEvent *event)
{
    hover_.stop();
    hoverAmount_ = 0.0;
    ripple_.stop();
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

    thumb_.setDuration(design::motion::toggleMs);
    thumb_.setEasingCurve(design::motion::standardEase);
    connect(&thumb_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        position_ = v.toDouble();
        update();
    });
    hover_.setDuration(design::motion::hoverMs);
    hover_.setEasingCurve(design::motion::standardEase);
    connect(&hover_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        hoverAmount_ = v.toDouble();
        update();
    });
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
    return {44, 24};
}

void ToggleSwitch::nextCheckState()
{
    QAbstractButton::nextCheckState();
}

void ToggleSwitch::animateThumb(double target)
{
    thumb_.stop();
    auto &motion = MotionController::instance();
    const int dur = motion.effectiveDuration(design::motion::toggleMs, MotionController::Scope::MicroInteraction);
    if (dur > 0 && motion.shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        thumb_.setDuration(dur);
        thumb_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::MicroInteraction));
        thumb_.setStartValue(position_);
        thumb_.setEndValue(target);
        motion.trackAnimation(&thumb_);
        thumb_.start();
    } else {
        position_ = target;
        update();
    }
}

void ToggleSwitch::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    auto &motion = MotionController::instance();
    const int dur = motion.effectiveDuration(design::motion::hoverMs, MotionController::Scope::MicroInteraction);
    if (dur > 0 && motion.shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        hover_.stop();
        hover_.setDuration(dur);
        hover_.setStartValue(hoverAmount_);
        hover_.setEndValue(1.0);
        motion.trackAnimation(&hover_);
        hover_.start();
    } else {
        hoverAmount_ = 1.0;
        update();
    }
}

void ToggleSwitch::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    hover_.stop();
    hoverAmount_ = 0.0;
    update();
}

void ToggleSwitch::hideEvent(QHideEvent *event)
{
    thumb_.stop();
    hover_.stop();
    QAbstractButton::hideEvent(event);
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF track(1.0, 2.0, width() - 2.0, height() - 4.0);
    const double r = track.height() / 2.0;

    const QColor offTrack = blend(theme_.inset, theme_.hover, hoverAmount_);
    const QColor onTrack = blend(theme_.accent, theme_.hoverAccent, hoverAmount_ * 0.5);
    QColor trackColor = isEnabled() ? blend(offTrack, onTrack, position_) : theme_.inset;
    QColor borderColor = hasFocus() ? theme_.accent
        : blend(theme_.border, theme_.accent, std::max(position_, hoverAmount_ * 0.7));

    p.setPen(QPen(borderColor, hasFocus() ? 1.8 : 1.0));
    p.setBrush(trackColor);
    p.drawRoundedRect(track, r, r);

    const double knobDia = track.height() - 6.0;
    const double minX = track.left() + 3.0;
    const double maxX = track.right() - knobDia - 3.0;
    const double knobX = minX + (maxX - minX) * position_;
    const QRectF knob(knobX, track.top() + 3.0, knobDia, knobDia);

    p.setPen(Qt::NoPen);
    QColor knobColor = !isEnabled() ? theme_.muted
        : (position_ > 0.5 ? (theme_.onAccent.isValid() ? theme_.onAccent : QColor("#FFFFFF")) : theme_.text);
    p.setBrush(knobColor);
    p.drawEllipse(knob);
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
    color_ = color;
    pulsing_ = pulse;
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
    pulse_.stop();
    QWidget::hideEvent(event);
}

void StatusDot::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    auto halo = color_;
    const double phase = pulse_.state() == QAbstractAnimation::Running
        ? pulse_.currentValue().toDouble() : 0.0;
    halo.setAlphaF(static_cast<float>(0.24 - 0.14 * phase));
    painter.setBrush(halo);
    painter.drawEllipse(QPointF{8, 8}, 6.0 + phase * 2.0, 6.0 + phase * 2.0);
    painter.setBrush(color_);
    painter.drawEllipse(QPointF{8, 8}, 3.6, 3.6);
}
