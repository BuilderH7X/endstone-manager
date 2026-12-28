#include "ui/components/CommandPalette.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/components/Controls.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QApplication>
#include <QEasingCurve>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPropertyAnimation>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

CommandPalette::CommandPalette(QWidget *parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("commandPalette"));
    setModal(false);
    setFixedWidth(560);
    setMaximumHeight(440);
    opacityAnim_ = new QPropertyAnimation(this, "windowOpacity", this);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 12);
    layout->setSpacing(10);

    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("commandPaletteSearch"));
    search_->setAccessibleName(tr("Command palette search"));
    search_->setPlaceholderText(tr("Jump to a workspace, server, or action…"));
    search_->setClearButtonEnabled(true);
    search_->installEventFilter(this);
    layout->addWidget(search_);

    list_ = new QListWidget(this);
    list_->setObjectName(QStringLiteral("commandPaletteList"));
    list_->setAccessibleName(tr("Command palette results"));
    list_->setFrameShape(QFrame::NoFrame);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setMinimumHeight(240);
    list_->setMaximumHeight(310);
    list_->installEventFilter(this);
    layout->addWidget(list_, 1);

    hint_ = label(tr("Enter to run  ·  ↑/↓ to navigate  ·  Esc to close"), "caption", this);
    hint_->setAlignment(Qt::AlignRight);
    layout->addWidget(hint_);

    connect(search_, &QLineEdit::textChanged, this, [this](const QString &q) { rebuildList(q); });
    connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        if (item) activateRow(list_->row(item));
    });

    setAppearance(theme_, true);
}

void CommandPalette::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    search_->setStyleSheet(QStringLiteral(
        "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 9px 12px; font-size: 14px; font-weight: 600; }"
        "QLineEdit:focus { border-color: %4; }")
        .arg(theme.inset.name(), theme.text.name(), theme.border.name(), theme.accent.name()));
    list_->setStyleSheet(QStringLiteral(
        "QListWidget { background: transparent; color: %1; border: none; outline: none; }"
        "QListWidget::item { padding: 8px 10px; border-radius: 7px; }"
        "QListWidget::item:selected { background: %2; color: %1; }"
        "QListWidget::item:hover:!selected { background: %3; }")
        .arg(theme.text.name(), theme.selection.name(), theme.hover.name()));
    hint_->setStyleSheet(QStringLiteral("color: %1;").arg(theme.muted.name()));
    update();
}

void CommandPalette::setCommands(QVector<PaletteCommand> commands)
{
    allCommands_ = std::move(commands);
    rebuildList(search_->text());
}

void CommandPalette::openCentered()
{
    closing_ = false;
    if (opacityAnim_) {
        opacityAnim_->stop();
        opacityAnim_->disconnect(this);
    }
    AnimationEngine::instance().cancel(this, QStringLiteral("paletteFade"));
    AnimationEngine::instance().cancel(this, QStringLiteral("paletteSlide"));
    search_->clear();
    rebuildList({});
    QPoint target;
    if (QWidget *p = parentWidget()) {
        const QPoint center = p->mapToGlobal(p->rect().center());
        target = QPoint(center.x() - width() / 2, qMax(p->mapToGlobal(QPoint(0, 0)).y() + 68, center.y() - 210));
        move(target);
    }
    if (!outsideFilterInstalled_ && qApp) {
        outsideFilterInstalled_ = true;
        qApp->installEventFilter(this);
    }
    const bool doAnim = animated_ && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::Dialog);
    setWindowOpacity(doAnim ? 0.02 : 1.0);
    show();
    raise();
    activateWindow();
    if (doAnim) {
        const QPoint start = target - QPoint(0, 14);
        move(start);
        QPointer<CommandPalette> guarded(this);
        QTimer::singleShot(10, this, [guarded] {
            if (!guarded || guarded->closing_ || !guarded->isVisible() || !guarded->opacityAnim_)
                return;
            guarded->opacityAnim_->stop();
            guarded->opacityAnim_->setDuration(180);
            guarded->opacityAnim_->setEasingCurve(QEasingCurve::OutCubic);
            guarded->opacityAnim_->setStartValue(0.02);
            guarded->opacityAnim_->setEndValue(1.0);
            guarded->opacityAnim_->start();
        });
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("paletteSlide"), 0.0, 1.0, MotionController::Scope::Dialog, 180,
            [this, start, target](double t) {
                move(start.x(), qRound(start.y() + (target.y() - start.y()) * t));
            },
            [this, target] { move(target); });
    }
    search_->setFocus(Qt::ShortcutFocusReason);
}

void CommandPalette::closeAnimated(std::function<void()> after)
{
    if (closing_ || !isVisible()) {
        if (after) after();
        return;
    }
    closing_ = true;
    if (opacityAnim_) {
        opacityAnim_->stop();
        opacityAnim_->disconnect(this);
    }
    AnimationEngine::instance().cancel(this, QStringLiteral("paletteFade"));
    AnimationEngine::instance().cancel(this, QStringLiteral("paletteSlide"));
    if (animated_ && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::Dialog)) {
        const QPoint start = pos();
        AnimationEngine::instance().animateScalar(
            this, QStringLiteral("paletteSlide"), 0.0, 1.0, MotionController::Scope::Dialog, 220,
            [this, start](double t) { move(start.x(), qRound(start.y() - 14.0 * t)); });
        if (opacityAnim_) {
            const double curOp = windowOpacity();
            opacityAnim_->setDuration(220);
            opacityAnim_->setEasingCurve(QEasingCurve::InCubic);
            opacityAnim_->setStartValue(curOp);
            opacityAnim_->setEndValue(0.0);
            connect(opacityAnim_, &QPropertyAnimation::finished, this, [this, after = std::move(after)]() mutable {
                QDialog::reject();
                setWindowOpacity(1.0);
                closing_ = false;
                if (after) after();
            });
            opacityAnim_->start();
        } else {
            QDialog::reject();
            setWindowOpacity(1.0);
            closing_ = false;
            if (after) after();
        }
    } else {
        QDialog::reject();
        setWindowOpacity(1.0);
        closing_ = false;
        if (after) after();
    }
}

void CommandPalette::reject()
{
    closeAnimated();
}

void CommandPalette::hideEvent(QHideEvent *event)
{
    if (outsideFilterInstalled_ && qApp) {
        outsideFilterInstalled_ = false;
        qApp->removeEventFilter(this);
    }
    if (opacityAnim_) {
        opacityAnim_->stop();
        opacityAnim_->disconnect(this);
    }
    AnimationEngine::instance().cancel(this, QStringLiteral("paletteFade"));
    AnimationEngine::instance().cancel(this, QStringLiteral("paletteSlide"));
    setWindowOpacity(1.0);
    if (graphicsEffect())
        setGraphicsEffect(nullptr);
    closing_ = false;
    QDialog::hideEvent(event);
}

void CommandPalette::filterForTesting(const QString &query)
{
    search_->setText(query);
    rebuildList(query);
}

int CommandPalette::visibleCountForTesting() const
{
    return list_ ? list_->count() : 0;
}

bool CommandPalette::executeCurrentForTesting()
{
    const int row = list_ ? list_->currentRow() : -1;
    if (row < 0 || row >= filteredIndices_.size())
        return false;
    activateRow(row);
    return true;
}

bool CommandPalette::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress && isVisible() && !closing_
        && object != this && !isAncestorOf(qobject_cast<QWidget *>(object))) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (!frameGeometry().contains(me->globalPosition().toPoint())) {
            closeAnimated();
            return false;
        }
    }
    if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
            reject();
            return true;
        }
        if (object == search_) {
            if (ke->key() == Qt::Key_Down) {
                if (list_->count() > 0)
                    list_->setCurrentRow(qMin(list_->currentRow() + 1, list_->count() - 1));
                return true;
            }
            if (ke->key() == Qt::Key_Up) {
                if (list_->count() > 0)
                    list_->setCurrentRow(qMax(list_->currentRow() - 1, 0));
                return true;
            }
            if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
                activateRow(list_->currentRow());
                return true;
            }
        }
    }
    return QDialog::eventFilter(object, event);
}

void CommandPalette::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF outer = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    QColor glow = theme_.accent;
    glow.setAlpha(90);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(glow, 3.0));
    p.drawRoundedRect(outer, design::radius::lg, design::radius::lg);
    p.setBrush(theme_.card);
    p.setPen(QPen(theme_.accent, 2.0));
    p.drawRoundedRect(outer, design::radius::lg, design::radius::lg);
}

void CommandPalette::rebuildList(const QString &query)
{
    list_->clear();
    filteredIndices_.clear();
    const QString needle = query.trimmed().toLower();
    const QStringList tokens = needle.isEmpty() ? QStringList{} : needle.split(QLatin1Char(' '), Qt::SkipEmptyParts);

    struct Scored { int idx; int score; };
    QVector<Scored> matches;
    matches.reserve(allCommands_.size());

    for (int i = 0; i < allCommands_.size(); ++i) {
        const auto &cmd = allCommands_[i];
        if (tokens.isEmpty()) {
            matches.push_back({i, 0});
            continue;
        }
        const QString titleL = cmd.title.toLower();
        const QString hay = titleL + QLatin1Char(' ') + cmd.category.toLower() + QLatin1Char(' ') + cmd.keywords.toLower();
        bool allFound = true;
        int score = 0;
        for (const QString &tok : tokens) {
            if (!hay.contains(tok)) {
                allFound = false;
                break;
            }
            if (titleL.startsWith(tok)) score -= 20;
            else if (titleL.contains(tok)) score -= 10;
            else score -= 1;
        }
        if (allFound)
            matches.push_back({i, score});
    }

    std::stable_sort(matches.begin(), matches.end(), [](const Scored &a, const Scored &b) {
        return a.score < b.score;
    });

    for (const auto &m : matches) {
        const auto &cmd = allCommands_[m.idx];
        filteredIndices_.push_back(m.idx);
        QString label = cmd.category.isEmpty() ? cmd.title : QStringLiteral("[%1]  %2").arg(cmd.category, cmd.title);
        if (!cmd.shortcut.isEmpty())
            label += QStringLiteral("    (%1)").arg(cmd.shortcut);
        auto *item = new QListWidgetItem(label, list_);
        item->setData(Qt::UserRole, m.idx);
    }

    if (list_->count() > 0)
        list_->setCurrentRow(0);
}

void CommandPalette::activateRow(int row)
{
    if (row < 0 || row >= filteredIndices_.size())
        return;
    const auto fn = allCommands_[filteredIndices_[row]].execute;
    closeAnimated([fn] { if (fn) fn(); });
}
