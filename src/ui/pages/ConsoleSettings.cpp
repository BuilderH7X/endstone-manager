#include "ui/pages/ConsoleSettings.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <vector>

bool editConsolePreferences(QWidget *owner)
{
    auto preferences = ConsolePreferences::load();
    QDialog dialog(owner);
    dialog.setWindowTitle(QObject::tr("Console settings"));
    dialog.resize(590, 460);
    auto *layout = new QVBoxLayout(&dialog);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs, 1);
    const auto addTab = [&](const QString &name) {
        auto *page = new QWidget;
        tabs->addTab(page, name);
        return new QFormLayout(page);
    };
    std::vector<std::function<void()>> save;
    const auto number = [&](QFormLayout *form, const QString &title, int &value, int low, int high) {
        auto *widget = new QSpinBox;
        widget->setRange(low, high);
        widget->setValue(value);
        form->addRow(title, widget);
        save.push_back([widget, &value] { value = widget->value(); });
    };
    const auto option = [&](QFormLayout *form, const QString &title, bool &value) {
        auto *widget = new QCheckBox;
        widget->setChecked(value);
        form->addRow(title, widget);
        save.push_back([widget, &value] { value = widget->isChecked(); });
    };
    auto *appearance = addTab(QObject::tr("Appearance"));
    auto *font = new QFontComboBox;
    font->setFontFilters(QFontComboBox::MonospacedFonts);
    if (!preferences.font.isEmpty())
        font->setCurrentFont(QFont(preferences.font));
    appearance->addRow(QObject::tr("Font family"), font);
    number(appearance, QObject::tr("Font size"), preferences.fontSize, 8, 28);
    number(appearance, QObject::tr("Line spacing"), preferences.lineSpacing, 0, 16);
    option(appearance, QObject::tr("Timestamps"), preferences.timestamps);
    option(appearance, QObject::tr("Severity labels"), preferences.levels);
    option(appearance, QObject::tr("ANSI formatting"), preferences.ansi);
    option(appearance, QObject::tr("Minecraft formatting"), preferences.minecraft);
    option(appearance, QObject::tr("Word wrapping"), preferences.wrap);

    auto *history = addTab(QObject::tr("Live view"));
    number(history, QObject::tr("Maximum retained entries"), preferences.entries, 100, 100000);
    number(history, QObject::tr("Log memory limit (MiB per server)"), preferences.memoryMiB, 2, 128);
    number(history, QObject::tr("Update interval (ms)"), preferences.interval, 16, 250);
    option(history, QObject::tr("Auto-scroll by default"), preferences.follow);
    number(history, QObject::tr("Command history size"), preferences.historySize, 1, 1000);
    option(history, QObject::tr("Persist command history"), preferences.persistentHistory);
    option(history, QObject::tr("Share command history"), preferences.sharedHistory);

    auto *disk = addTab(QObject::tr("Disk logs"));
    option(disk, QObject::tr("Save manager-captured logs"), preferences.disk);
    option(disk, QObject::tr("Preserve raw text"), preferences.diskRaw);
    number(disk, QObject::tr("Rotate at (MiB)"), preferences.rotateMiB, 1, 250);
    number(disk, QObject::tr("Retention (days)"), preferences.retentionDays, 1, 365);
    auto *directory = new QLineEdit(preferences.diskDirectory);
    directory->setPlaceholderText(QObject::tr("Default: in each server directory"));
    auto *browse = new QPushButton(QObject::tr("Browse"));
    auto *row = new QHBoxLayout;
    row->addWidget(directory, 1);
    row->addWidget(browse);
    disk->addRow(QObject::tr("Log directory"), row);
    QObject::connect(browse, &QPushButton::clicked, &dialog, [&] {
        const auto chosen = QFileDialog::getExistingDirectory(&dialog, QObject::tr("Choose a log directory"));
        if (!chosen.isEmpty()) directory->setText(chosen);
    });

    auto *colors = addTab(QObject::tr("Colors"));
    for (const auto &key : {"text", "timestamp", "info", "warning", "error", "debug", "chat"}) {
        const QString role = QString::fromLatin1(key);
        auto *button = new QPushButton(preferences.colors.contains(role) ? preferences.colors.value(role).name()
                                                                       : QObject::tr("Default"));
        colors->addRow(role, button);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, role, button] {
            const auto value = QColorDialog::getColor(preferences.colors.value(role, QColor{"#cdd2dc"}),
                                                      &dialog, QObject::tr("Choose console color"));
            if (value.isValid()) {
                preferences.colors[role] = value;
                button->setText(value.name());
            }
        });
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    for (const auto &write : save) write();
    preferences.font = font->currentFont().family();
    preferences.diskDirectory = directory->text().trimmed().isEmpty()
        ? QString{} : QDir(directory->text().trimmed()).absolutePath();
    preferences.save();
    return true;
}
