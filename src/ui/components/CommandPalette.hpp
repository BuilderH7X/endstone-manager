#pragma once

#include "ui/themes/Theme.hpp"

#include <QDialog>
#include <QString>
#include <QVector>

#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;

struct PaletteCommand {
    QString id;
    QString title;
    QString category;
    QString shortcut;
    QString keywords;
    std::function<void()> execute;
};

/**
 * @brief Lightweight keyboard-first Command Palette (Ctrl+K).
 *
 * Lazily constructed on first invocation so startup incurs zero cost.
 * Uses zero background timers and supports full keyboard navigation.
 */
class CommandPalette final : public QDialog {
public:
    explicit CommandPalette(QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void setCommands(QVector<PaletteCommand> commands);
    void openCentered();

    void filterForTesting(const QString &query);
    int visibleCountForTesting() const;
    bool executeCurrentForTesting();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void rebuildList(const QString &query);
    void activateRow(int row);

    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QVector<PaletteCommand> allCommands_;
    QVector<int> filteredIndices_;
    QLineEdit *search_ = nullptr;
    QListWidget *list_ = nullptr;
    QLabel *hint_ = nullptr;
};
