#include "ui/components/CommandPalette.hpp"

#include "ui/animations/DialogTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QVBoxLayout>
#include <algorithm>

CommandPalette::CommandPalette(QWidget *parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("commandPalette"));
    setModal(true);
    setFixedWidth(560);
    setMaximumHeight(440);
    dialogs::DialogTransition::attach(this, dialogs::Profile::Utility);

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
    search_->clear();
    rebuildList({});
    if (QWidget *p = parentWidget()) {
        const QPoint center = p->mapToGlobal(p->rect().center());
        move(center.x() - width() / 2, qMax(p->mapToGlobal(QPoint(0, 0)).y() + 72, center.y() - 210));
    }
    show();
    raise();
    activateWindow();
    search_->setFocus(Qt::ShortcutFocusReason);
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
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(theme_.card);
    p.setPen(QPen(theme_.border, 1.0));
    p.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);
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
    accept();
    if (fn) fn();
}
