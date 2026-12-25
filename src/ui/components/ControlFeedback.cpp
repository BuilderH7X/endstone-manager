#include "ui/components/ControlFeedback.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QAbstractItemView>
#include <QEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QRadialGradient>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QTableWidget>
#include <QTreeWidget>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace controls {

namespace {

class SmoothProgressFilter final : public QObject {
public:
    SmoothProgressFilter(QProgressBar *bar, const Theme &theme)
        : QObject(bar), bar_(bar), theme_(theme)
    {
        if (bar_) {
            visualRatio_ = targetRatio();
            bar_->installEventFilter(this);
            connect(bar_, &QProgressBar::valueChanged, this, [this] { onValueChanged(); });
        }
    }

    void setTheme(const Theme &theme)
    {
        theme_ = theme;
        if (bar_)
            bar_->update();
    }

    double visualRatio() const { return visualRatio_; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == bar_ && event->type() == QEvent::Paint && bar_) {
            if (bar_->minimum() == 0 && bar_->maximum() == 0)
                return false; // Let native Qt draw indeterminate progress.
            paintSmooth();
            return true;
        }
        if (watched == bar_ && event->type() == QEvent::Hide) {
            AnimationEngine::instance().cancel(this, QStringLiteral("progress"));
            visualRatio_ = targetRatio();
        }
        return false;
    }

private:
    double targetRatio() const
    {
        if (!bar_ || bar_->maximum() <= bar_->minimum())
            return 0.0;
        return std::clamp(
            static_cast<double>(bar_->value() - bar_->minimum()) / static_cast<double>(bar_->maximum() - bar_->minimum()),
            0.0, 1.0);
    }

    void onValueChanged()
    {
        if (!bar_) return;
        const double next = targetRatio();
        if (bar_->minimum() == 0 && bar_->maximum() == 0) {
            AnimationEngine::instance().cancel(this, QStringLiteral("progress"));
            return;
        }
        if (!bar_->isVisible() || !MotionController::instance().shouldAnimateWidget(bar_, MotionController::Scope::ChartOrCounter)) {
            AnimationEngine::instance().cancel(this, QStringLiteral("progress"));
            visualRatio_ = next;
            bar_->update();
            return;
        }
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("progress"), visualRatio_, next,
            MotionController::Scope::ChartOrCounter, design::motion::progressMs,
            [this](double v) {
                visualRatio_ = v;
                if (bar_) bar_->update();
            });
    }

    void paintSmooth()
    {
        QPainter p(bar_);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF bounds = QRectF(bar_->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const qreal radius = std::min<qreal>(design::radius::sm, bounds.height() / 2.0);
        p.setBrush(theme_.inset);
        p.setPen(QPen(theme_.border, 1.0));
        p.drawRoundedRect(bounds, radius, radius);

        const QString vState = bar_->property("validationState").toString();
        const QColor fillColor = vState == QLatin1String("error") ? theme_.error
            : (vState == QLatin1String("warning") ? theme_.warning
                : (vState == QLatin1String("valid") ? theme_.success : theme_.accent));
        if (visualRatio_ > 0.001) {
            const qreal fillW = std::max(bounds.height() * 0.6, (bounds.width() - 2.0) * visualRatio_);
            const QRectF chunk(bounds.left() + 1.0, bounds.top() + 1.0,
                               std::min(fillW, bounds.width() - 2.0), bounds.height() - 2.0);
            p.setPen(Qt::NoPen);
            p.setBrush(bar_->isEnabled() ? fillColor : (theme_.disabled.isValid() ? theme_.disabled : theme_.muted));
            p.drawRoundedRect(chunk, std::max<qreal>(2.0, radius - 1.0), std::max<qreal>(2.0, radius - 1.0));
        }
        if (bar_->isTextVisible() && bounds.height() >= 14.0) {
            p.setPen(visualRatio_ > 0.55 && theme_.onAccent.isValid() ? theme_.onAccent : theme_.text);
            p.setFont(bar_->font());
            p.drawText(bar_->rect(), Qt::AlignCenter, bar_->text());
        }
    }

    QPointer<QProgressBar> bar_;
    Theme theme_ = Theme::make(false);
    double visualRatio_ = 0.0;
};

class LeviSliderFilter final : public QObject {
public:
    LeviSliderFilter(QSlider *slider, const Theme &theme)
        : QObject(slider), slider_(slider), theme_(theme)
    {
        if (slider_) {
            slider_->setAttribute(Qt::WA_Hover, true);
            slider_->setMouseTracking(true);
            slider_->setCursor(Qt::PointingHandCursor);
            if (slider_->minimumHeight() < 32)
                slider_->setMinimumHeight(32);
            visualRatio_ = targetRatio();
            slider_->installEventFilter(this);
            connect(slider_, &QSlider::valueChanged, this, [this] { onValueChanged(); });
        }
    }

    void setTheme(const Theme &theme)
    {
        theme_ = theme;
        if (slider_)
            slider_->update();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != slider_ || !slider_)
            return false;
        switch (event->type()) {
        case QEvent::Paint:
            paintSlider();
            return true;
        case QEvent::Enter:
        case QEvent::HoverEnter:
            animateScale(1.0, design::motion::hoverMs);
            break;
        case QEvent::Leave:
        case QEvent::HoverLeave:
            animateScale(0.0, design::motion::hoverMs);
            animatePress(0.0);
            break;
        case QEvent::MouseButtonPress: {
            const auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton && slider_->isEnabled()) {
                animatePress(1.0);
                setValueFromX(me->position().x());
                dragging_ = true;
                return true;
            }
            break;
        }
        case QEvent::MouseMove: {
            if (dragging_ && slider_->isEnabled()) {
                const auto *me = static_cast<QMouseEvent *>(event);
                setValueFromX(me->position().x());
                return true;
            }
            break;
        }
        case QEvent::MouseButtonRelease: {
            if (dragging_) {
                dragging_ = false;
                animatePress(0.0);
                return true;
            }
            break;
        }
        case QEvent::Hide:
            dragging_ = false;
            AnimationEngine::instance().stopForTarget(this);
            hover_ = 0.0;
            press_ = 0.0;
            visualRatio_ = targetRatio();
            break;
        default:
            break;
        }
        return false;
    }

private:
    double targetRatio() const
    {
        if (!slider_ || slider_->maximum() <= slider_->minimum())
            return 0.0;
        return std::clamp(
            static_cast<double>(slider_->value() - slider_->minimum())
                / static_cast<double>(slider_->maximum() - slider_->minimum()),
            0.0, 1.0);
    }

    QRectF trackRect() const
    {
        constexpr qreal padX = 16.0;
        constexpr qreal trackH = 8.0;
        const qreal w = std::max<qreal>(8.0, slider_->width() - padX * 2.0);
        return QRectF(padX, (slider_->height() - trackH) * 0.5, w, trackH);
    }

    void setValueFromX(qreal x)
    {
        const QRectF tr = trackRect();
        const double ratio = std::clamp((x - tr.left()) / std::max<qreal>(1.0, tr.width()), 0.0, 1.0);
        const int nextVal = slider_->minimum()
            + static_cast<int>(std::lround(ratio * (slider_->maximum() - slider_->minimum())));
        if (slider_->value() != nextVal)
            slider_->setValue(nextVal);
    }

    void onValueChanged()
    {
        if (!slider_)
            return;
        const double next = targetRatio();
        if (dragging_ || !slider_->isVisible()
            || !MotionController::instance().shouldAnimateWidget(slider_, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().cancel(this, QStringLiteral("sliderRatio"));
            visualRatio_ = next;
            slider_->update();
            return;
        }
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("sliderRatio"), visualRatio_, next,
            MotionController::Scope::MicroInteraction, design::motion::toggleMs,
            [this](double v) {
                visualRatio_ = v;
                if (slider_) slider_->update();
            });
    }

    void animateScale(double target, int ms)
    {
        if (!slider_ || !MotionController::instance().shouldAnimateWidget(slider_, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().cancel(this, QStringLiteral("sliderHover"));
            hover_ = target;
            if (slider_) slider_->update();
            return;
        }
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("sliderHover"), hover_, target,
            MotionController::Scope::MicroInteraction, ms,
            [this](double v) {
                hover_ = v;
                if (slider_) slider_->update();
            });
    }

    void animatePress(double target)
    {
        if (!slider_ || !MotionController::instance().shouldAnimateWidget(slider_, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().cancel(this, QStringLiteral("sliderPress"));
            press_ = target;
            if (slider_) slider_->update();
            return;
        }
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("sliderPress"), press_, target,
            MotionController::Scope::MicroInteraction, design::motion::pressMs,
            [this](double v) {
                press_ = v;
                if (slider_) slider_->update();
            });
    }

    void paintSlider()
    {
        QPainter p(slider_);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool enabled = slider_->isEnabled();
        const QRectF track = trackRect();
        const qreal radius = track.height() * 0.5;

        // Track background (LeviLamina custom-slider rounded 8px pill)
        const QColor trackBg = theme_.light ? QColor(QStringLiteral("#E2E8F0")) : QColor(QStringLiteral("#1E2433"));
        const QColor trackBorder = theme_.light ? QColor(203, 213, 225, 190) : QColor(255, 255, 255, 18);
        p.setBrush(trackBg);
        p.setPen(QPen(trackBorder, 1.0));
        p.drawRoundedRect(track, radius, radius);

        const QColor accent = enabled
            ? (theme_.accent.isValid() ? theme_.accent : QColor(QStringLiteral("#8B5CF6")))
            : (theme_.disabled.isValid() ? theme_.disabled : theme_.muted);

        const qreal thumbX = track.left() + track.width() * visualRatio_;
        const qreal thumbY = track.center().y();

        // Active filled track segment
        if (visualRatio_ > 0.004) {
            const qreal fillW = std::max(track.height(), thumbX - track.left());
            const QRectF fillRect(track.left(), track.top(), std::min(fillW, track.width()), track.height());
            p.setPen(Qt::NoPen);
            if (enabled && theme_.gradients) {
                QLinearGradient fg(fillRect.left(), fillRect.top(), fillRect.right(), fillRect.top());
                fg.setColorAt(0.0, accent.darker(110));
                fg.setColorAt(1.0, accent.lighter(110));
                p.setBrush(fg);
            } else {
                p.setBrush(accent);
            }
            p.drawRoundedRect(fillRect, radius, radius);
        }

        // Thumb scale: 1.0x idle -> 1.18x hover -> 1.28x active press
        const double scale = 1.0 + 0.18 * hover_ + 0.10 * press_;
        const qreal thumbR = 9.0 * scale;

        // Soft diffused radial accent glow halo around the thumb
        if (enabled) {
            const qreal glowR = thumbR + 7.5 + 3.0 * hover_ + 2.5 * press_;
            QRadialGradient rg(QPointF(thumbX, thumbY), glowR);
            QColor inner = accent;
            inner.setAlphaF(static_cast<float>(0.36 + 0.24 * hover_ + 0.20 * press_));
            QColor outer = accent;
            outer.setAlphaF(0.0f);
            rg.setColorAt(0.0, inner);
            rg.setColorAt(1.0, outer);
            p.setPen(Qt::NoPen);
            p.setBrush(rg);
            p.drawEllipse(QPointF(thumbX, thumbY), glowR, glowR);
        }

        // Solid accent circular thumb with 3px dark cutout border (light-mode adaptive)
        const QColor cutout = theme_.light ? QColor(QStringLiteral("#FFFFFF")) : QColor(QStringLiteral("#0B0F17"));
        p.setBrush(accent);
        p.setPen(QPen(cutout, 2.8));
        p.drawEllipse(QPointF(thumbX, thumbY), thumbR, thumbR);

        if (slider_->hasFocus()) {
            const QColor focusCol = theme_.focus.isValid() ? theme_.focus : accent;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(focusCol, 1.5));
            p.drawEllipse(QPointF(thumbX, thumbY), thumbR + 3.0, thumbR + 3.0);
        }
    }

    QPointer<QSlider> slider_;
    Theme theme_ = Theme::make(false);
    double visualRatio_ = 0.0;
    double hover_ = 0.0;
    double press_ = 0.0;
    bool dragging_ = false;
};

} // namespace

InteractiveItemDelegate::InteractiveItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void InteractiveItemDelegate::setTheme(const Theme &theme)
{
    theme_ = theme;
}

QSize InteractiveItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize sz = QStyledItemDelegate::sizeHint(option, index);
    if (sz.height() < 28)
        sz.setHeight(28);
    return sz;
}

void InteractiveItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);

    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    const bool hovered = opt.state.testFlag(QStyle::State_MouseOver);
    const bool focused = opt.state.testFlag(QStyle::State_HasFocus);
    const bool rtl = opt.direction == Qt::RightToLeft;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (selected) {
        QColor sel = theme_.selection;
        painter->fillRect(opt.rect, sel);
        // Leading 3 px accent pill on the first column (shape + color accessibility cue).
        if (index.column() == 0) {
            const qreal barH = qMax(10.0, opt.rect.height() - 10.0);
            const qreal barY = opt.rect.top() + (opt.rect.height() - barH) / 2.0;
            const qreal barX = rtl ? (opt.rect.right() - 4.0) : (opt.rect.left() + 1.0);
            painter->setPen(Qt::NoPen);
            painter->setBrush(theme_.accent);
            painter->drawRoundedRect(QRectF(barX, barY, 3.0, barH), 1.5, 1.5);
        }
    } else if (hovered) {
        QColor hov = theme_.hover;
        hov.setAlpha(theme_.light ? 170 : 145);
        painter->fillRect(opt.rect, hov);
    }

    if (focused) {
        const QColor focusCol = theme_.focus.isValid() ? theme_.focus : theme_.accent;
        painter->setPen(QPen(focusCol, 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(QRectF(opt.rect).adjusted(0.5, 0.5, -0.5, -0.5));
    }
    painter->restore();

    // Let standard delegate paint icon/check/text without overwriting our custom row background.
    opt.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus);
    opt.backgroundBrush = Qt::NoBrush;
    QStyledItemDelegate::paint(painter, opt, index);
}

void enhanceTree(QWidget *root, const Theme &theme)
{
    if (!root)
        return;
    const auto views = root->findChildren<QAbstractItemView *>();
    for (auto *view : views) {
        if (!view || view->objectName() == QLatin1String("consoleOutput"))
            continue;
        auto *existing = view->itemDelegate();
        if (auto *ours = dynamic_cast<InteractiveItemDelegate *>(existing)) {
            ours->setTheme(theme);
            if (view->viewport())
                view->viewport()->update();
            continue;
        }
        // Only install on views using the stock Qt QStyledItemDelegate (never override specialized delegates).
        if (!existing || existing->metaObject() == &QStyledItemDelegate::staticMetaObject) {
            auto *delegate = new InteractiveItemDelegate(view);
            delegate->setTheme(theme);
            view->setItemDelegate(delegate);
            if (view->viewport())
                view->viewport()->setMouseTracking(true);
            view->setMouseTracking(true);
        }
    }
    const auto bars = root->findChildren<QProgressBar *>();
    for (auto *bar : bars) {
        if (bar)
            attachSmoothProgress(bar, theme);
    }
    const auto sliders = root->findChildren<QSlider *>();
    for (auto *slider : sliders) {
        if (slider && slider->orientation() == Qt::Horizontal)
            attachLeviSlider(slider, theme);
    }
}

void attachSmoothProgress(QProgressBar *bar, const Theme &theme)
{
    if (!bar)
        return;
    if (auto *existing = static_cast<SmoothProgressFilter *>(
            bar->findChild<QObject *>(QStringLiteral("emSmoothProgress"), Qt::FindDirectChildrenOnly))) {
        existing->setTheme(theme);
        return;
    }
    auto *filter = new SmoothProgressFilter(bar, theme);
    filter->setObjectName(QStringLiteral("emSmoothProgress"));
}

void attachLeviSlider(QSlider *slider, const Theme &theme)
{
    if (!slider || slider->orientation() != Qt::Horizontal)
        return;
    if (auto *existing = static_cast<LeviSliderFilter *>(
            slider->findChild<QObject *>(QStringLiteral("emLeviSlider"), Qt::FindDirectChildrenOnly))) {
        existing->setTheme(theme);
        return;
    }
    auto *filter = new LeviSliderFilter(slider, theme);
    filter->setObjectName(QStringLiteral("emLeviSlider"));
}

void setValidationState(QWidget *widget, const QString &state)
{
    if (!widget)
        return;
    if (widget->property("validationState").toString() == state)
        return;
    widget->setProperty("validationState", state);
    if (auto *s = widget->style()) {
        s->unpolish(widget);
        s->polish(widget);
    }
    widget->update();
}

} // namespace controls
