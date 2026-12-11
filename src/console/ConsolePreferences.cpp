#include "console/ConsolePreferences.hpp"

#include <QSettings>
#include <QVariant>

ConsolePreferences ConsolePreferences::load()
{
    ConsolePreferences p;
    QSettings s;
    s.beginGroup("console");
    const auto integer = [&](const char *key, int fallback, int low, int high) {
        return qBound(low, s.value(key, fallback).toInt(), high);
    };
    const auto flag = [&](const char *key, bool fallback) { return s.value(key, fallback).toBool(); };
    p.font = s.value("font").toString();
    p.fontSize = integer("fontSize", 12, 8, 28);
    p.lineSpacing = integer("lineSpacing", 4, 0, 16);
    p.entries = integer("entries", 50000, 100, 100000);
    p.memoryMiB = integer("memoryMiB", 48, 2, 128);
    p.interval = integer("interval", 40, 16, 250);
    p.timestamps = flag("timestamps", true);
    p.levels = flag("levels", true);
    p.ansi = flag("ansi", true);
    p.minecraft = flag("minecraft", true);
    p.follow = flag("follow", true);
    p.wrap = flag("wrap", false);
    p.persistentHistory = flag("persistentHistory", true);
    p.sharedHistory = flag("sharedHistory", false);
    p.historySize = integer("historySize", 200, 1, 1000);
    p.disk = flag("disk", true);
    p.diskRaw = flag("diskRaw", false);
    p.diskDirectory = s.value("diskDirectory").toString();
    p.rotateMiB = integer("rotateMiB", 10, 1, 250);
    p.retentionDays = integer("retentionDays", 14, 1, 365);
    for (const auto &key : {"text", "timestamp", "info", "warning", "error", "debug", "chat"}) {
        const QColor color(s.value(QStringLiteral("colors/") + key).toString());
        if (color.isValid())
            p.colors.insert(QString::fromLatin1(key), color);
    }
    return p;
}

void ConsolePreferences::save() const
{
    QSettings s;
    s.beginGroup("console");
    const QMap<QString, QVariant> values{
        {"font", font}, {"fontSize", fontSize}, {"lineSpacing", lineSpacing}, {"entries", entries},
        {"memoryMiB", memoryMiB}, {"interval", interval}, {"timestamps", timestamps}, {"levels", levels},
        {"ansi", ansi}, {"minecraft", minecraft}, {"follow", follow}, {"wrap", wrap},
        {"persistentHistory", persistentHistory}, {"sharedHistory", sharedHistory}, {"historySize", historySize},
        {"disk", disk}, {"diskRaw", diskRaw}, {"diskDirectory", diskDirectory},
        {"rotateMiB", rotateMiB}, {"retentionDays", retentionDays}};
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        s.setValue(it.key(), it.value());
    s.remove("colors");
    for (auto it = colors.cbegin(); it != colors.cend(); ++it)
        s.setValue(QStringLiteral("colors/") + it.key(), it.value().name());
}
