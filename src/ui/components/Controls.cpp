#include "ui/components/Controls.hpp"

#include <QFrame>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

namespace {
QColor blend(const QColor &a, const QColor &b, double amount)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount,
                            a.greenF() + (b.greenF() - a.greenF()) * amount,
                            a.blueF() + (b.blueF() - a.blueF()) * amount);
}
}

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
    button->setIcon(interfaceIcon(name, color));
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
    hover_.setDuration(125);
    hover_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&hover_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        hoverAmount_ = value.toDouble();
        update();
    });
    ripple_.setDuration(290);
    ripple_.setStartValue(0.);
    ripple_.setEndValue(1.);
    ripple_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&ripple_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&ripple_, &QVariantAnimation::finished, this, qOverload<>(&QWidget::update));
    connect(this, &QPushButton::pressed, this, [this] {
        animateHover(1);
        if (animated_ && isVisible() && !window()->isMinimized()) {
            rippleOrigin_ = underMouse() ? mapFromGlobal(QCursor::pos()) : rect().center();
            ripple_.stop();
            ripple_.start();
        }
    });
    connect(this, &QPushButton::released, this, [this] { animateHover(underMouse() ? 1 : 0); });
}

void ActionButton::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (!animated_) {
        ripple_.stop();
        animateHover(underMouse() ? 1 : 0);
    }
    update();
}

void ActionButton::setPrimary(bool primary)
{
    if (primary_ == primary) return;
    primary_ = primary;
    update();
}

QSize ActionButton::sizeHint() const
{
    return {fontMetrics().horizontalAdvance(text()) + (iconName_.isEmpty() ? 28 : 50), 35};
}

void ActionButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor primaryText = theme_.accent.lightnessF() < 0.45 ? QColor{"#ffffff"} : QColor{"#081810"};
    const QColor foreground = !isEnabled() ? theme_.muted
        : (primary_ ? primaryText : theme_.text);
    QColor fill = theme_.inset;
    if (isEnabled()) {
        fill = primary_ ? blend(theme_.accent, theme_.hoverAccent, hoverAmount_)
                        : blend(theme_.card, theme_.hover, hoverAmount_);
        if (isDown())
            fill = blend(fill, theme_.background, 0.2);
    }
    painter.setBrush(fill);
    painter.setPen(hasFocus() ? theme_.text : (primary_ && isEnabled() ? fill : theme_.border));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 7, 7);
    if (ripple_.state() == QAbstractAnimation::Running) {
        const auto progress = ripple_.currentValue().toReal();
        QPainterPath boundary;
        boundary.addRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 7, 7);
        painter.save();
        painter.setClipPath(boundary);
        auto wave = theme_.text;
        wave.setAlphaF((1 - progress) * .21);
        painter.setBrush(wave);
        painter.setPen(Qt::NoPen);
        const auto radius = (width() + height()) * progress;
        painter.drawEllipse(QPointF(rippleOrigin_), radius, radius);
        painter.restore();
    }

    const int iconWidth = iconName_.isEmpty() ? 0 : 22;
    const int textWidth = fontMetrics().horizontalAdvance(text());
    const int left = (width() - textWidth - iconWidth) / 2;
    if (iconWidth)
        interfaceIcon(iconName_, foreground).paint(&painter, left, (height() - 17) / 2, 17, 17);
    painter.setPen(foreground);
    painter.drawText(QRect(left + iconWidth, 0, textWidth + 1, height()), Qt::AlignVCenter, text());
}

void ActionButton::enterEvent(QEnterEvent *event)
{
    QPushButton::enterEvent(event);
    animateHover(1);
}

void ActionButton::leaveEvent(QEvent *event)
{
    QPushButton::leaveEvent(event);
    animateHover(0);
}

void ActionButton::animateHover(double target)
{
    hover_.stop();
    if (animated_ && isVisible() && !window()->isMinimized()) {
        hover_.setStartValue(hoverAmount_);
        hover_.setEndValue(target);
        hover_.start();
    } else {
        hoverAmount_ = target;
        update();
    }
}

void ActionButton::hideEvent(QHideEvent *event)
{
    hover_.stop();
    ripple_.stop();
    QPushButton::hideEvent(event);
}

StatusDot::StatusDot(QWidget *parent) : QWidget(parent)
{
    setFixedSize(16, 16);
    pulse_.setDuration(1000);
    pulse_.setLoopCount(-1);
    pulse_.setKeyValueAt(0, 0.0);
    pulse_.setKeyValueAt(0.5, 1.0);
    pulse_.setKeyValueAt(1, 0.0);
    connect(&pulse_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void StatusDot::setStatus(const QColor &color, bool pulse)
{
    color_ = color;
    pulsing_ = pulse;
    if (pulse && isVisible() && pulse_.state() != QAbstractAnimation::Running)
        pulse_.start();
    else if (!pulse)
        pulse_.stop();
    update();
}

void StatusDot::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (pulsing_)
        pulse_.start();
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
        ? pulse_.currentValue().toDouble() : 0;
    halo.setAlphaF(0.21 - 0.13 * phase);
    painter.setBrush(halo);
    painter.drawEllipse(QPointF{8, 8}, 6 + phase * 2, 6 + phase * 2);
    painter.setBrush(color_);
    painter.drawEllipse(QPointF{8, 8}, 3.5, 3.5);
}
