#include "ui/components/ControlFeedback.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QAbstractItemView>
#include <QEvent>
#include <QListWidget>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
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
