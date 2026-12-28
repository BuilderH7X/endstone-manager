#include "ui/components/WorkspaceKit.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QString escapeButtonText(QString text)
{
    static const QRegularExpression singleAmpersand(QStringLiteral("&(?!&)"));
    return text.replace(singleAmpersand, QStringLiteral("&&"));
}

const char *toneName(NoticeTone tone)
{
    switch (tone) {
    case NoticeTone::Info: return "info";
    case NoticeTone::Accent: return "accent";
    case NoticeTone::Warning: return "warning";
    case NoticeTone::Error: return "error";
    case NoticeTone::Muted:
    default: return "muted";
    }
}

QColor toneColor(NoticeTone tone, const Theme &theme)
{
    switch (tone) {
    case NoticeTone::Info: return theme.info;
    case NoticeTone::Accent: return theme.accent;
    case NoticeTone::Warning: return theme.warning;
    case NoticeTone::Error: return theme.error;
    case NoticeTone::Muted:
    default: return theme.muted;
    }
}

void repolish(QWidget *widget)
{
    if (!widget) return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}
}

StatusBadge::StatusBadge(const QString &text, NoticeTone tone, QWidget *parent)
    : QLabel(text, parent), tone_(tone), hasText_(!text.isEmpty())
{
    setObjectName("statusBadge");
    setTextFormat(Qt::PlainText);
    setAlignment(Qt::AlignCenter);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    QFont f = font();
    f.setPixelSize(11);
    f.setWeight(QFont::DemiBold);
    setFont(f);
    currentColor_ = toneColor(tone_, theme_);
    // Never call setVisible(true) while parentless: Qt on Windows creates a flashing native HWND.
    if (!hasText_)
        hide();
}

QSize StatusBadge::sizeHint() const
{
    if (!hasText_)
        return {0, 0};
    const int w = fontMetrics().horizontalAdvance(text()) + 20;
    const int h = qMax(20, fontMetrics().height() + 6);
    return {w, h};
}

void StatusBadge::setBadge(const QString &text, NoticeTone tone)
{
    const bool nextHasText = !text.isEmpty();
    if (tone_ == tone && hasText_ == nextHasText && this->text() == text)
        return;
    const bool toneChanged = (tone_ != tone);
    const bool textChanged = (this->text() != text);
    tone_ = tone;
    hasText_ = nextHasText;
    setText(text);
    if (!hasText_) {
        AnimationEngine::instance().cancel(this, QStringLiteral("badgeColor"));
        hide();
    } else if (parentWidget()) {
        setVisible(true);
    }
    if (toneChanged)
        applyColorTarget(true);
    if (textChanged)
        updateGeometry();
    update();
}

void StatusBadge::changeEvent(QEvent *event)
{
    QLabel::changeEvent(event);
    if (event->type() == QEvent::ParentChange && parentWidget())
        setVisible(hasText_);
}

void StatusBadge::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().cancel(this, QStringLiteral("badgeColor"));
    currentColor_ = toneColor(tone_, theme_);
    QLabel::hideEvent(event);
}

void StatusBadge::setAppearance(const Theme &theme)
{
    theme_ = theme;
    applyColorTarget(false);
}

void StatusBadge::applyColorTarget(bool animate)
{
    const QColor target = toneColor(tone_, theme_);
    if (animate && currentColor_.isValid() && isVisible()
        && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        AnimationEngine::instance().animateColor(
            this, QStringLiteral("badgeColor"), currentColor_, target,
            MotionController::Scope::MicroInteraction, design::motion::hoverMs,
            [this](const QColor &c) {
                currentColor_ = c;
                update();
            });
    } else {
        AnimationEngine::instance().cancel(this, QStringLiteral("badgeColor"));
        currentColor_ = target;
        update();
    }
}

void StatusBadge::paintEvent(QPaintEvent *)
{
    if (!hasText_)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor color = currentColor_.isValid() ? currentColor_ : toneColor(tone_, theme_);
    const bool light = theme_.background.lightnessF() > 0.5;
    QColor fill = color;
    fill.setAlpha(light ? 26 : 34);
    QColor border = color;
    border.setAlpha(light ? 115 : 135);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(fill);
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(bounds, qMin<qreal>(10.0, bounds.height() / 2.0), qMin<qreal>(10.0, bounds.height() / 2.0));
    p.setPen(color);
    p.setFont(font());
    p.drawText(rect(), Qt::AlignCenter, text());
}

PageHeader::PageHeader(const QString &title, const QString &subtitle, QWidget *parent) : QFrame(parent)
{
    setObjectName("workspaceHeader");
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 2, 0, 6);
    outer->setSpacing(12);

    auto *left = new QVBoxLayout;
    left->setSpacing(3);
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(10);
    title_ = label(title, "heading", this);
    badge_ = new StatusBadge({}, NoticeTone::Muted, this);
    titleRow->addWidget(title_);
    titleRow->addWidget(badge_);
    titleRow->addStretch();
    left->addLayout(titleRow);

    subtitle_ = label(subtitle, "caption", this);
    subtitle_->setWordWrap(true);
    subtitle_->setVisible(!subtitle.isEmpty());
    left->addWidget(subtitle_);
    outer->addLayout(left, 1);

    actions_ = new QHBoxLayout;
    actions_->setSpacing(8);
    outer->addLayout(actions_);
}

void PageHeader::setTitle(const QString &title) { title_->setText(title); }

void PageHeader::setSubtitle(const QString &subtitle)
{
    subtitle_->setText(subtitle);
    subtitle_->setVisible(!subtitle.isEmpty());
}

void PageHeader::setContextBadge(const QString &text, NoticeTone tone)
{
    badge_->setToolTip(text);
    const QString compact = text.size() > 36 ? text.left(33) + QStringLiteral("…") : text;
    badge_->setBadge(compact, tone);
    badge_->setMaximumWidth(280);
}

void PageHeader::addAction(QWidget *widget)
{
    if (widget) actions_->addWidget(widget);
}

void PageHeader::setAppearance(const Theme &theme)
{
    badge_->setAppearance(theme);
}

class TabActivePill final : public QWidget {
public:
    explicit TabActivePill(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    void setAppearance(const Theme &theme)
    {
        theme_ = theme;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        // Phoenix v2.0 solid Endstone Purple gradient active tab pill with soft outer bloom.
        if (theme_.gradients) {
            QColor glow = theme_.accent;
            glow.setAlpha(theme_.light ? 40 : 64);
            p.setPen(Qt::NoPen);
            p.setBrush(glow);
            p.drawRoundedRect(bounds.adjusted(-1.5, -1.0, 1.5, 1.5), design::radius::md + 1, design::radius::md + 1);
            QLinearGradient grad(bounds.topLeft(), bounds.bottomRight());
            grad.setColorAt(0.0, AnimationEngine::lerpColor(theme_.accent, QColor("#B56BF0"), 0.25));
            grad.setColorAt(1.0, AnimationEngine::lerpColor(theme_.accent, QColor("#5A189A"), 0.35));
            p.setBrush(grad);
        } else {
            p.setBrush(theme_.accent);
        }
        QColor border = AnimationEngine::lerpColor(theme_.accent, QColor("#FFFFFF"), 0.24);
        border.setAlpha(155);
        p.setPen(QPen(border, 1.0));
        p.drawRoundedRect(bounds, design::radius::md, design::radius::md);

        // Crisp specular top sheen
        QColor sheen(255, 255, 255, theme_.light ? 90 : 48);
        p.setPen(QPen(sheen, 1.0));
        p.drawLine(QPointF(bounds.left() + 8.0, bounds.top() + 1.0),
                   QPointF(bounds.right() - 8.0, bounds.top() + 1.0));
    }

private:
    Theme theme_ = Theme::make(false);
};

class TabIndicatorBar final : public QWidget {
public:
    explicit TabIndicatorBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedHeight(3);
    }

    void setColor(const QColor &color)
    {
        if (color_ == color) return;
        color_ = color;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        const QColor c = color_.isValid() ? color_ : QColor(139, 92, 246);
        QColor bloom = c;
        bloom.setAlpha(72);
        p.setBrush(bloom);
        p.drawRoundedRect(QRectF(rect()).adjusted(-2, -1, 2, 1), 2.5, 2.5);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(rect()), design::radius::indicator, design::radius::indicator);
    }

private:
    QColor color_;
};

SectionTabs::SectionTabs(QWidget *parent) : QWidget(parent)
{
    setObjectName("sectionTabsBar");
    setCursor(Qt::ArrowCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(4, 4, 4, 4);
    layout_->setSpacing(4);
    layout_->addStretch(1);
    layout_->addStretch(1);

    pill_ = new TabActivePill(this);
    pill_->hide();
    pill_->lower();

    indicator_ = new TabIndicatorBar(this);
    indicator_->hide();
}

int SectionTabs::addTab(const QString &id, const QString &title, const QString &icon, const QString &tooltip)
{
    auto *button = new QPushButton(escapeButtonText(title), this);
    button->setAccessibleName(title);
    button->setObjectName("sectionTab");
    button->setProperty("sectionId", id);
    button->setProperty("activeTab", false);
    button->setCursor(Qt::ArrowCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setIconSize(QSize(15, 15));
    if (!tooltip.isEmpty()) button->setToolTip(tooltip);
    if (!icon.isEmpty()) button->setIcon(interfaceIcon(icon, theme_.muted));
    const int insertAt = tabs_.size() + 1;
    layout_->insertWidget(insertAt, button);
    tabs_.append({id, icon, button});
    if (pill_) pill_->lower();
    if (indicator_) indicator_->raise();
    connect(button, &QPushButton::clicked, this, [this, id] { setCurrentId(id, true); });
    return insertAt;
}

void SectionTabs::setCurrentId(const QString &id, bool notify)
{
    if (id.isEmpty()) return;
    bool found = false;
    for (const auto &tab : tabs_) {
        if (tab.id == id && tab.button->isEnabled()) {
            found = true;
            break;
        }
    }
    if (!found) return;
    const bool changed = currentId_ != id;
    currentId_ = id;
    for (const auto &tab : tabs_) {
        const bool active = tab.id == currentId_;
        tab.button->setProperty("activeTab", active);
        if (!tab.iconName.isEmpty())
            tab.button->setIcon(interfaceIcon(tab.iconName, active ? QColor("#FFFFFF") : theme_.muted));
        repolish(tab.button);
    }
    if (notify && changed && currentChanged)
        currentChanged(currentId_);
    updateIndicator(changed);
}

QString SectionTabs::currentId() const { return currentId_; }

void SectionTabs::updateIndicator(bool animate)
{
    if (!indicator_ || !pill_)
        return;
    QPushButton *activeBtn = nullptr;
    for (const auto &tab : tabs_) {
        if (tab.id == currentId_ && tab.button->isVisible()) {
            activeBtn = tab.button;
            break;
        }
    }
    if (!activeBtn || activeBtn->width() <= 0) {
        pill_->hide();
        indicator_->hide();
        return;
    }
    if (layout_)
        layout_->activate();
    static_cast<TabActivePill *>(pill_)->setAppearance(theme_);
    static_cast<TabIndicatorBar *>(indicator_)->setColor(theme_.accent);
    const QRect btnRect = activeBtn->geometry();
    const QRect pillTarget = btnRect;
    const int barW = qBound(16, btnRect.width() - 28, 42);
    const QRect barTarget(btnRect.center().x() - barW / 2, btnRect.bottom() - 3, barW, 3);
    pill_->show();
    pill_->lower();
    indicator_->show();
    indicator_->raise();

    auto &engine = AnimationEngine::instance();
    auto &motion = MotionController::instance();
    const int dur = motion.effectiveDuration(design::motion::tabIndicator().durationMs, MotionController::Scope::TabIndicator);
    if (animate && indicatorPlaced_ && dur > 0 && motion.shouldAnimateWidget(this, MotionController::Scope::TabIndicator)) {
        const QRect pillStart = pill_->geometry();
        const QRect barStart = indicator_->geometry();
        if (pillStart != pillTarget || barStart != barTarget) {
            engine.animateSpring(
                indicator_, QStringLiteral("tabIndicatorGeo"), 0.0, 1.0,
                MotionController::Scope::TabIndicator,
                [this, pillStart, pillTarget, barStart, barTarget](double t) {
                    const double stretch = std::sin(std::clamp(t, 0.0, 1.0) * 3.14159265) * 0.14;
                    const int extraW = qRound(std::abs(barTarget.x() - barStart.x()) * stretch);
                    const int bx = qRound(barStart.x() + (barTarget.x() - barStart.x()) * t) - extraW / 2;
                    pill_->setGeometry(
                        qRound(pillStart.x() + (pillTarget.x() - pillStart.x()) * t),
                        qRound(pillStart.y() + (pillTarget.y() - pillStart.y()) * t),
                        qRound(pillStart.width() + (pillTarget.width() - pillStart.width()) * t),
                        qRound(pillStart.height() + (pillTarget.height() - pillStart.height()) * t));
                    indicator_->setGeometry(
                        bx,
                        qRound(barStart.y() + (barTarget.y() - barStart.y()) * t),
                        qRound(barStart.width() + (barTarget.width() - barStart.width()) * t) + extraW,
                        qRound(barStart.height() + (barTarget.height() - barStart.height()) * t));
                },
                [this, pillTarget, barTarget] {
                    pill_->setGeometry(pillTarget);
                    indicator_->setGeometry(barTarget);
                });
        }
    } else {
        engine.cancel(indicator_, QStringLiteral("tabIndicatorGeo"));
        pill_->setGeometry(pillTarget);
        indicator_->setGeometry(barTarget);
    }
    indicatorPlaced_ = true;
}

void SectionTabs::paintEvent(QPaintEvent *)
{
    QRect contentBounds;
    for (const auto &tab : tabs_) {
        if (tab.button && tab.button->isVisible() && tab.button->width() > 0)
            contentBounds = contentBounds.isNull() ? tab.button->geometry() : contentBounds.united(tab.button->geometry());
    }
    if (contentBounds.isNull())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(contentBounds).adjusted(-4.0, -4.0, 4.0, 4.0).adjusted(0.5, 0.5, -0.5, -0.5);
    QColor track = theme_.inset;
    track.setAlpha(theme_.light ? 235 : 220);
    p.setBrush(track);
    p.setPen(QPen(theme_.border, 1.0));
    p.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);
}

void SectionTabs::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateIndicator(false);
    QTimer::singleShot(0, this, [this] { updateIndicator(false); });
}

void SectionTabs::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateIndicator(false);
}

void SectionTabs::hideEvent(QHideEvent *event)
{
    if (indicator_)
        AnimationEngine::instance().cancel(indicator_, QStringLiteral("tabIndicatorGeo"));
    QWidget::hideEvent(event);
}

void SectionTabs::setTabVisible(const QString &id, bool visible)
{
    bool changed = false;
    for (const auto &tab : tabs_) {
        if (tab.id == id && tab.button->isVisibleTo(this) != visible) {
            tab.button->setVisible(visible);
            changed = true;
        }
    }
    if (!changed)
        return;
    if (layout_)
        layout_->activate();
    updateIndicator(false);
    update();
}

void SectionTabs::setTabEnabled(const QString &id, bool enabled)
{
    for (const auto &tab : tabs_) {
        if (tab.id == id) tab.button->setEnabled(enabled);
    }
}

void SectionTabs::setAppearance(const Theme &theme)
{
    theme_ = theme;
    for (const auto &tab : tabs_) {
        const bool active = tab.id == currentId_;
        if (!tab.iconName.isEmpty())
            tab.button->setIcon(interfaceIcon(tab.iconName, active ? QColor("#FFFFFF") : theme.muted));
        repolish(tab.button);
    }
    updateIndicator(false);
}

void SectionTabs::keyPressEvent(QKeyEvent *event)
{
    if (tabs_.isEmpty()) {
        QWidget::keyPressEvent(event);
        return;
    }
    const bool rtl = layoutDirection() == Qt::RightToLeft;
    int step = 0;
    if (event->key() == Qt::Key_Right) step = rtl ? -1 : 1;
    else if (event->key() == Qt::Key_Left) step = rtl ? 1 : -1;
    if (step == 0) {
        QWidget::keyPressEvent(event);
        return;
    }
    int current = 0;
    for (int i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].id == currentId_) {
            current = i;
            break;
        }
    }
    for (int offset = 1; offset <= tabs_.size(); ++offset) {
        const int idx = (current + step * offset + tabs_.size()) % tabs_.size();
        if (tabs_[idx].button->isVisible() && tabs_[idx].button->isEnabled()) {
            setCurrentId(tabs_[idx].id, true);
            tabs_[idx].button->setFocus();
            event->accept();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

ContentCard::ContentCard(const QString &title, const QString &description, QWidget *parent)
    : QFrame(parent), currentBg_(theme_.card), currentBorder_(theme_.border)
{
    setObjectName("card");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    title_ = label(title, "section", this);
    title_->setWordWrap(true);
    badge_ = new StatusBadge({}, NoticeTone::Muted, this);
    header->addWidget(title_, 1);
    header->addWidget(badge_);
    layout->addLayout(header);

    description_ = label(description, "caption", this);
    description_->setWordWrap(true);
    description_->setVisible(!description.isEmpty());
    layout->addWidget(description_);

    metadata_ = label({}, "muted", this);
    metadata_->setWordWrap(true);
    metadata_->hide();
    layout->addWidget(metadata_);

    actions_ = new QHBoxLayout;
    actions_->setSpacing(8);
    actions_->addStretch();
    layout->addLayout(actions_);
}

void ContentCard::setTitle(const QString &title) { title_->setText(title); }

void ContentCard::setDescription(const QString &description)
{
    description_->setText(description);
    description_->setVisible(!description.isEmpty());
}

void ContentCard::setBadge(const QString &text, NoticeTone tone)
{
    badge_->setBadge(text, tone);
}

void ContentCard::setMetadata(const QString &text)
{
    metadata_->setText(text);
    metadata_->setVisible(!text.isEmpty());
}

void ContentCard::addAction(QWidget *widget)
{
    if (widget) actions_->insertWidget(qMax(0, actions_->count() - 1), widget);
}

void ContentCard::setHoverAnimated(bool enabled)
{
    hoverAnimated_ = enabled;
    if (!enabled) {
        AnimationEngine::instance().cancel(this, QStringLiteral("hoverBg"));
        AnimationEngine::instance().cancel(this, QStringLiteral("hoverBorder"));
        currentBg_ = theme_.card;
        currentBorder_ = theme_.border;
        update();
    }
}

void ContentCard::setAppearance(const Theme &theme)
{
    theme_ = theme;
    AnimationEngine::instance().cancel(this, QStringLiteral("hoverBg"));
    AnimationEngine::instance().cancel(this, QStringLiteral("hoverBorder"));
    currentBg_ = theme_.card;
    currentBorder_ = (hoverAnimated_ && underMouse()) ? AnimationEngine::lerpColor(theme_.border, theme_.accent, 0.55) : theme_.border;
    badge_->setAppearance(theme);
    update();
}

void ContentCard::playEntrance(int staggerIndex)
{
    const int capped = qBound(0, staggerIndex, design::motion::maxCardEntranceStaggerItems);
    const int baseMs = design::motion::cardEntranceMs + capped * design::motion::cardEntranceStaggerMs;
    AnimationEngine::instance().slide(this, QPoint(0, 8), true,
                                      MotionController::Scope::CardEntrance, baseMs,
                                      QStringLiteral("entrance"));
}

void ContentCard::animateHover(bool hovered)
{
    if (!hoverAnimated_)
        return;
    // Keep card surface stable (never flash/flicker whole form cards when moving between child controls).
    AnimationEngine::instance().cancel(this, QStringLiteral("hoverBg"));
    currentBg_ = theme_.card;
    const QColor targetBorder = hovered
        ? AnimationEngine::lerpColor(theme_.border, theme_.accent, 0.55)
        : theme_.border;
    auto &engine = AnimationEngine::instance();
    engine.animateColor(this, QStringLiteral("hoverBorder"), currentBorder_, targetBorder,
                        MotionController::Scope::MicroInteraction, design::motion::hoverMs,
                        [this](const QColor &c) {
                            currentBorder_ = c;
                            update();
                        });
}

void ContentCard::enterEvent(QEnterEvent *event)
{
    QFrame::enterEvent(event);
    animateHover(true);
}

void ContentCard::leaveEvent(QEvent *event)
{
    QFrame::leaveEvent(event);
    animateHover(false);
}

void ContentCard::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().stopForTarget(this);
    currentBg_ = theme_.card;
    currentBorder_ = theme_.border;
    QFrame::hideEvent(event);
}

void ContentCard::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const QColor base = currentBg_.isValid() ? currentBg_ : theme_.card;
    if (theme_.gradients) {
        QLinearGradient grad(bounds.topLeft(), bounds.bottomRight());
        grad.setColorAt(0.0, theme_.light ? base.lighter(102) : base.lighter(112));
        grad.setColorAt(1.0, base);
        painter.setBrush(grad);
    } else {
        painter.setBrush(base);
    }
    const QColor borderCol = currentBorder_.isValid() ? currentBorder_ : theme_.border;
    if (theme_.gradients && borderCol != theme_.border && theme_.accent.isValid()) {
        // Subtle LeviLamina-style accent rim halo when card is hovered (fixed widget geometry).
        QColor halo = theme_.accent;
        halo.setAlpha(theme_.light ? 30 : 42);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(halo, 3.0));
        painter.drawRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), design::radius::lg, design::radius::lg);
    }
    painter.setPen(QPen(borderCol, 1.0));
    painter.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);

    // Subtle Fluent top-edge elevation sheen (no hitbox movement on hover).
    QColor sheen(255, 255, 255, theme_.light ? 145 : 22);
    painter.setPen(QPen(sheen, 1.0));
    painter.drawLine(QPointF(bounds.left() + design::radius::lg, bounds.top() + 1.0),
                     QPointF(bounds.right() - design::radius::lg, bounds.top() + 1.0));
}

EmptyState::EmptyState(const QString &icon, const QString &title, const QString &description, QWidget *parent)
    : QFrame(parent), iconName_(icon)
{
    setObjectName("emptyStateCard");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(8);
    layout->addStretch();

    icon_ = label({});
    icon_->setAlignment(Qt::AlignCenter);
    layout->addWidget(icon_);

    title_ = label(title, "section");
    title_->setAlignment(Qt::AlignCenter);
    title_->setWordWrap(true);
    layout->addWidget(title_);

    description_ = label(description, "caption");
    description_->setAlignment(Qt::AlignCenter);
    description_->setWordWrap(true);
    layout->addWidget(description_);

    actionSlot_ = new QHBoxLayout;
    actionSlot_->addStretch();
    actionSlot_->addStretch();
    layout->addLayout(actionSlot_);
    layout->addStretch();
    setAppearance(theme_, false);
}

void EmptyState::setState(const QString &icon, const QString &title, const QString &description)
{
    iconName_ = icon;
    title_->setText(title);
    description_->setText(description);
    setAppearance(theme_, false);
}

ActionButton *EmptyState::setPrimaryAction(const QString &text, const QString &icon, std::function<void()> callback)
{
    clearPrimaryAction();
    action_ = new ActionButton(text, icon, true);
    action_->setAppearance(theme_, false);
    if (callback) connect(action_, &QPushButton::clicked, this, std::move(callback));
    actionSlot_->insertWidget(1, action_);
    return action_;
}

void EmptyState::clearPrimaryAction()
{
    if (!action_) return;
    actionSlot_->removeWidget(action_);
    action_->deleteLater();
    action_ = nullptr;
}

void EmptyState::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    icon_->setPixmap(interfaceIcon(iconName_, theme.accent).pixmap(QSize(28, 28), devicePixelRatioF()));
    if (action_) action_->setAppearance(theme, animated);
}

void EmptyState::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    if (animated_ && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::CardEntrance))
        AnimationEngine::instance().fade(this, 0.0, 1.0, MotionController::Scope::CardEntrance, 180, QStringLiteral("emptyStateIn"));
}

void EmptyState::hideEvent(QHideEvent *event)
{
    AnimationEngine::instance().cancel(this, QStringLiteral("emptyStateIn"));
    QFrame::hideEvent(event);
}

SettingsRow::SettingsRow(const QString &title, const QString &explanation, QWidget *control, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 4, 0, 4);
    layout->setSpacing(14);

    auto *text = new QVBoxLayout;
    text->setSpacing(2);
    auto *heading = label(title, "smallStrong", this);
    heading->setWordWrap(true);
    text->addWidget(heading);
    if (!explanation.isEmpty()) {
        auto *hint = label(explanation, "caption", this);
        hint->setWordWrap(true);
        text->addWidget(hint);
    }
    layout->addLayout(text, 1);
    if (control) layout->addWidget(control, 0, Qt::AlignVCenter);
}

ExpandableSection::ExpandableSection(const QString &title, bool expanded, QWidget *parent)
    : QFrame(parent), expanded_(expanded)
{
    setObjectName("card");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(8);

    toggle_ = new QPushButton(escapeButtonText(title), this);
    toggle_->setAccessibleName(title);
    toggle_->setObjectName("expandableToggle");
    toggle_->setCursor(Qt::PointingHandCursor);
    toggle_->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(toggle_);

    body_ = new QWidget(this);
    bodyLayout_ = new QVBoxLayout(body_);
    bodyLayout_->setContentsMargins(0, 4, 0, 2);
    bodyLayout_->setSpacing(8);
    body_->setVisible(expanded_);
    layout->addWidget(body_);

    connect(toggle_, &QPushButton::clicked, this, [this] { setExpanded(!expanded_); });
    setAppearance(theme_);
}

void ExpandableSection::setExpanded(bool expanded)
{
    auto &engine = AnimationEngine::instance();
    if (expanded_ == expanded && !engine.isRunning(body_, QStringLiteral("height")))
        return;
    expanded_ = expanded;
    setAppearance(theme_);
    const int fromH = expanded
        ? (body_->isVisible() ? qMax(0, body_->height()) : 0)
        : qMax(1, body_->height());
    const int toH = expanded ? qMax(1, body_->sizeHint().height()) : 0;
    engine.animateHeight(body_, fromH, toH, true,
                         MotionController::Scope::Expandable,
                         design::motion::expandableMs,
                         QStringLiteral("height"));
}

void ExpandableSection::hideEvent(QHideEvent *event)
{
    auto &engine = AnimationEngine::instance();
    if (engine.isRunning(body_, QStringLiteral("height"))) {
        engine.cancel(body_, QStringLiteral("height"));
        body_->setMaximumHeight(QWIDGETSIZE_MAX);
        body_->setVisible(expanded_);
    }
    QFrame::hideEvent(event);
}

void ExpandableSection::setAppearance(const Theme &theme)
{
    theme_ = theme;
    QPixmap arrow = expanded_
        ? interfaceIcon(QStringLiteral("chevron-down"), theme.muted, 14).pixmap(QSize(14, 14), devicePixelRatioF())
        : interfaceIcon(QStringLiteral("chevron"), theme.muted, 14).pixmap(QSize(14, 14), devicePixelRatioF()).transformed(QTransform().rotate(180));
    toggle_->setIcon(QIcon(arrow));
}

SkeletonCard::SkeletonCard(int heightPx, QWidget *parent) : QFrame(parent)
{
    setFixedHeight(qMax(44, heightPx));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    shimmer_.setStartValue(0.0);
    shimmer_.setEndValue(1.0);
    shimmer_.setDuration(design::motion::skeletonPulseMs);
    shimmer_.setLoopCount(-1);
    connect(&shimmer_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        phase_ = v.toDouble();
        update();
    });
}

void SkeletonCard::setAppearance(const Theme &theme)
{
    theme_ = theme;
    update();
}

void SkeletonCard::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    auto &motion = MotionController::instance();
    if (motion.isMotionEnabled(MotionController::Scope::Decorative)) {
        shimmer_.setDuration(motion.effectiveDuration(design::motion::skeletonPulseMs, MotionController::Scope::Decorative));
        motion.trackAnimation(&shimmer_);
        shimmer_.start();
    }
}

void SkeletonCard::hideEvent(QHideEvent *event)
{
    shimmer_.stop();
    QFrame::hideEvent(event);
}

void SkeletonCard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(theme_.border);
    p.setBrush(theme_.card);
    p.drawRoundedRect(bounds, 12, 12);

    const QColor base = theme_.inset;
    QColor peak = theme_.hover;
    if (shimmer_.state() == QAbstractAnimation::Running) {
        QLinearGradient grad(bounds.left() - bounds.width() * 0.5 + bounds.width() * 1.5 * phase_, 0,
                             bounds.left() + bounds.width() * 1.5 * phase_, 0);
        grad.setColorAt(0.0, base);
        grad.setColorAt(0.5, peak);
        grad.setColorAt(1.0, base);
        p.setBrush(grad);
    } else {
        p.setBrush(base);
    }
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(16, 16, qMin(220.0, bounds.width() * 0.45), 14), 6, 6);
    if (height() >= 68)
        p.drawRoundedRect(QRectF(16, 40, qMin(360.0, bounds.width() * 0.72), 11), 5, 5);
    if (height() >= 96)
        p.drawRoundedRect(QRectF(16, 62, qMin(180.0, bounds.width() * 0.35), 11), 5, 5);
}

InlineNotice::InlineNotice(NoticeTone tone, QWidget *parent) : QFrame(parent), tone_(tone)
{
    setObjectName("inlineNotice");
    setProperty("tone", toneName(tone));
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(12, 9, 12, 9);
    row->setSpacing(10);

    icon_ = label({});
    row->addWidget(icon_, 0, Qt::AlignTop);

    auto *text = new QVBoxLayout;
    text->setSpacing(2);
    title_ = label({}, "smallStrong");
    title_->setWordWrap(true);
    message_ = label({}, "caption");
    message_->setWordWrap(true);
    text->addWidget(title_);
    text->addWidget(message_);
    row->addLayout(text, 1);

    primary_ = new QPushButton(this);
    primary_->setObjectName("noticeAction");
    primary_->setCursor(Qt::PointingHandCursor);
    primary_->hide();
    row->addWidget(primary_);

    secondary_ = new QPushButton(this);
    secondary_->setObjectName("noticeAction");
    secondary_->setCursor(Qt::PointingHandCursor);
    secondary_->hide();
    row->addWidget(secondary_);
    setAppearance(theme_, false);
}

void InlineNotice::setNotice(NoticeTone tone, const QString &title, const QString &message)
{
    const bool changed = (tone_ != tone || title_->text() != title || message_->text() != message);
    tone_ = tone;
    setProperty("tone", toneName(tone));
    title_->setText(title);
    title_->setVisible(!title.isEmpty());
    message_->setText(message);
    message_->setVisible(!message.isEmpty());
    setAppearance(theme_, false);
    repolish(this);
    if (changed && isVisible()
        && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::MicroInteraction)) {
        AnimationEngine::instance().fade(this, 0.72, 1.0,
                                         MotionController::Scope::MicroInteraction,
                                         design::motion::hoverMs,
                                         QStringLiteral("noticeFade"));
    }
}

void InlineNotice::setActions(const QString &primaryText, std::function<void()> primaryCallback,
                              const QString &secondaryText, std::function<void()> secondaryCallback)
{
    primary_->disconnect();
    secondary_->disconnect();
    primary_->setText(primaryText);
    primary_->setVisible(!primaryText.isEmpty());
    if (!primaryText.isEmpty() && primaryCallback)
        connect(primary_, &QPushButton::clicked, this, std::move(primaryCallback));
    secondary_->setText(secondaryText);
    secondary_->setVisible(!secondaryText.isEmpty());
    if (!secondaryText.isEmpty() && secondaryCallback)
        connect(secondary_, &QPushButton::clicked, this, std::move(secondaryCallback));
}

void InlineNotice::clearActions()
{
    primary_->disconnect();
    secondary_->disconnect();
    primary_->hide();
    secondary_->hide();
}

void InlineNotice::setAppearance(const Theme &theme, bool)
{
    theme_ = theme;
    const QColor color = toneColor(tone_, theme);
    icon_->setPixmap(interfaceIcon("performance", color).pixmap(QSize(16, 16), devicePixelRatioF()));
    QColor fill = color;
    const bool light = theme.background.lightnessF() > 0.5;
    fill.setAlpha(light ? 22 : 28);
    QColor border = color;
    border.setAlpha(light ? 95 : 110);
    setStyleSheet(QString("QFrame#inlineNotice { background: %1; border: 1px solid %2; border-radius: 10px; }")
        .arg(fill.name(QColor::HexArgb), border.name(QColor::HexArgb)));
}
