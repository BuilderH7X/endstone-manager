#include "ui/components/ControlFeedback.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProgressBar>
#include <QRadialGradient>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionButton>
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
            if (slider_->minimumHeight() < 34)
                slider_->setMinimumHeight(34);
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
        constexpr qreal padX = 18.0;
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

        // Thumb scale: 1.0x idle -> 1.14x hover -> 1.22x active press
        const double scale = 1.0 + 0.14 * hover_ + 0.08 * press_;
        const qreal thumbR = 7.5 * scale;

        // Soft diffused radial accent glow halo clamped cleanly inside widget bounds (no overlap).
        if (enabled) {
            const qreal maxR = std::max(thumbR, std::min(thumbY, slider_->height() - thumbY) - 0.5);
            const qreal glowR = std::min(thumbR + 5.0 + 2.0 * hover_ + 1.5 * press_, maxR);
            QRadialGradient rg(QPointF(thumbX, thumbY), glowR);
            QColor inner = accent;
            inner.setAlphaF(static_cast<float>(0.32 + 0.20 * hover_ + 0.16 * press_));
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

class AnimatedCheckBoxFilter final : public QObject {
public:
    AnimatedCheckBoxFilter(QCheckBox *box, const Theme &theme)
        : QObject(box), box_(box), theme_(theme)
    {
        if (box_) {
            box_->setAttribute(Qt::WA_Hover, true);
            box_->setCursor(Qt::PointingHandCursor);
            checkProgress_ = box_->isChecked() ? 1.0 : 0.0;
            box_->installEventFilter(this);
            connect(box_, &QCheckBox::toggled, this, [this](bool on) { animateCheck(on ? 1.0 : 0.0); });
        }
    }

    void setTheme(const Theme &theme)
    {
        theme_ = theme;
        if (box_)
            box_->update();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != box_ || !box_)
            return false;
        switch (event->type()) {
        case QEvent::Paint:
            paintCheckBox();
            return true;
        case QEvent::Enter:
        case QEvent::HoverEnter:
            animateHover(1.0);
            break;
        case QEvent::Leave:
        case QEvent::HoverLeave:
            animateHover(0.0);
            break;
        case QEvent::Hide:
            AnimationEngine::instance().stopForTarget(this);
            hover_ = 0.0;
            checkProgress_ = box_->isChecked() ? 1.0 : 0.0;
            break;
        default:
            break;
        }
        return false;
    }

private:
    void animateCheck(double target)
    {
        if (!box_ || !box_->isVisible()
            || !MotionController::instance().shouldAnimateWidget(box_, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().cancel(this, QStringLiteral("cbCheck"));
            checkProgress_ = target;
            if (box_) box_->update();
            return;
        }
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("cbCheck"), checkProgress_, target,
            MotionController::Scope::MicroInteraction, 180,
            [this](double v) {
                checkProgress_ = v;
                if (box_) box_->update();
            });
    }

    void animateHover(double target)
    {
        if (!box_ || !box_->isVisible()
            || !MotionController::instance().shouldAnimateWidget(box_, MotionController::Scope::MicroInteraction)) {
            AnimationEngine::instance().cancel(this, QStringLiteral("cbHover"));
            hover_ = target;
            if (box_) box_->update();
            return;
        }
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("cbHover"), hover_, target,
            MotionController::Scope::MicroInteraction, design::motion::hoverMs,
            [this](double v) {
                hover_ = v;
                if (box_) box_->update();
            });
    }

    void paintCheckBox()
    {
        QStyleOptionButton opt;
        opt.initFrom(box_);
        opt.text = box_->text();
        opt.state |= box_->isChecked() ? QStyle::State_On : QStyle::State_Off;

        QPainter p(box_);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool enabled = box_->isEnabled();
        const bool rtl = box_->layoutDirection() == Qt::RightToLeft;
        const qreal indSize = 18.0;
        const qreal indY = (box_->height() - indSize) * 0.5;
        const qreal indX = rtl ? (box_->width() - indSize - 1.0) : 1.0;
        const QRectF ind(indX, indY, indSize, indSize);

        const QColor accent = theme_.accent.isValid() ? theme_.accent : QColor(QStringLiteral("#8B5CF6"));
        const QColor baseFill = theme_.inset.isValid() ? theme_.inset : theme_.card;
        const QColor offFill = AnimationEngine::lerpColor(baseFill, theme_.hover, hover_ * 0.65);
        const QColor fill = enabled
            ? AnimationEngine::lerpColor(offFill, accent, checkProgress_)
            : (theme_.disabled.isValid() ? theme_.disabled : theme_.muted);
        const QColor borderBase = AnimationEngine::lerpColor(theme_.border, accent, hover_ * 0.65);
        const QColor border = box_->hasFocus()
            ? (theme_.focus.isValid() ? theme_.focus : accent)
            : (enabled ? AnimationEngine::lerpColor(borderBase, accent, checkProgress_) : theme_.border);

        if (enabled && hover_ > 0.04 && checkProgress_ > 0.05) {
            QColor halo = accent;
            halo.setAlphaF(static_cast<float>(0.22 * hover_ * checkProgress_));
            p.setPen(Qt::NoPen);
            p.setBrush(halo);
            p.drawRoundedRect(ind.adjusted(-2.5, -2.5, 2.5, 2.5), 7.0, 7.0);
        }

        p.setBrush(fill);
        p.setPen(QPen(border, box_->hasFocus() ? 1.8 : 1.2));
        p.drawRoundedRect(ind, 5.0, 5.0);

        // Animated progressive checkmark stroke (never just a filled square!)
        if (checkProgress_ > 0.02) {
            const QPointF p0(ind.left() + ind.width() * 0.24, ind.top() + ind.height() * 0.52);
            const QPointF p1(ind.left() + ind.width() * 0.43, ind.top() + ind.height() * 0.72);
            const QPointF p2(ind.left() + ind.width() * 0.77, ind.top() + ind.height() * 0.30);

            QPainterPath path;
            path.moveTo(p0);
            if (checkProgress_ <= 0.45) {
                const double t = checkProgress_ / 0.45;
                path.lineTo(p0 + (p1 - p0) * t);
            } else {
                const double t = std::clamp((checkProgress_ - 0.45) / 0.55, 0.0, 1.0);
                path.lineTo(p1);
                path.lineTo(p1 + (p2 - p1) * t);
            }

            const QColor checkColor = enabled
                ? (theme_.onAccent.isValid() ? theme_.onAccent : design::readableTextOn(accent))
                : theme_.text;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(checkColor, 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(path);
        }

        // Draw label text cleanly beside the indicator
        if (!box_->text().isEmpty()) {
            const int gap = 8;
            const QRect textRect = rtl
                ? QRect(0, 0, qMax(0, static_cast<int>(indX) - gap), box_->height())
                : QRect(static_cast<int>(indX + indSize) + gap, 0,
                        qMax(0, box_->width() - static_cast<int>(indX + indSize) - gap), box_->height());
            p.setFont(box_->font());
            p.setPen(enabled ? theme_.text : (theme_.disabled.isValid() ? theme_.disabled : theme_.muted));
            p.drawText(textRect, Qt::AlignVCenter | (rtl ? Qt::AlignRight : Qt::AlignLeft) | Qt::TextShowMnemonic,
                       box_->text());
        }
    }

    QPointer<QCheckBox> box_;
    Theme theme_ = Theme::make(false);
    double checkProgress_ = 0.0;
    double hover_ = 0.0;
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
    static bool globalCheckBoxHookInstalled = false;
    if (!globalCheckBoxHookInstalled && qApp) {
        globalCheckBoxHookInstalled = true;
        class GlobalCheckBoxEnhancer final : public QObject {
        public:
            explicit GlobalCheckBoxEnhancer(Theme t, QObject *parent) : QObject(parent), theme_(t) {}
            void setTheme(const Theme &t) { theme_ = t; }
        protected:
            bool eventFilter(QObject *watched, QEvent *event) override
            {
                if (event->type() == QEvent::Show) {
                    if (auto *cb = qobject_cast<QCheckBox *>(watched)) {
                        if (!cb->property("emCheckBoxEnhanced").toBool()
                            && !cb->findChild<QObject *>(QStringLiteral("emAnimatedCheckBox"), Qt::FindDirectChildrenOnly)) {
                            cb->setProperty("emCheckBoxEnhanced", true);
                            auto *f = new AnimatedCheckBoxFilter(cb, theme_);
                            f->setObjectName(QStringLiteral("emAnimatedCheckBox"));
                        }
                    }
                }
                return false;
            }
        private:
            Theme theme_;
        };
        auto *enhancer = new GlobalCheckBoxEnhancer(theme, qApp);
        enhancer->setObjectName(QStringLiteral("emGlobalCheckBoxEnhancer"));
        qApp->installEventFilter(enhancer);
    }
    const auto boxes = root->findChildren<QCheckBox *>();
    for (auto *box : boxes) {
        if (!box)
            continue;
        box->setProperty("emCheckBoxEnhanced", true);
        if (auto *existing = static_cast<AnimatedCheckBoxFilter *>(
                box->findChild<QObject *>(QStringLiteral("emAnimatedCheckBox"), Qt::FindDirectChildrenOnly))) {
            existing->setTheme(theme);
        } else {
            auto *filter = new AnimatedCheckBoxFilter(box, theme);
            filter->setObjectName(QStringLiteral("emAnimatedCheckBox"));
        }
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
