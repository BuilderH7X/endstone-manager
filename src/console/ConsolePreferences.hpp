#pragma once

#include <QColor>
#include <QMap>
#include <QString>

struct ConsolePreferences {
    QString font;
    int fontSize = 12, lineSpacing = 4, entries = 50000, memoryMiB = 48, interval = 40;
    bool timestamps = true, levels = true, ansi = true, minecraft = true, follow = true, wrap = false;
    bool persistentHistory = true, sharedHistory = false;
    int historySize = 200;
    bool disk = true, diskRaw = false;
    QString diskDirectory;
    int rotateMiB = 10, retentionDays = 14;
    QMap<QString, QColor> colors;

    static ConsolePreferences load();
    void save() const;
};
