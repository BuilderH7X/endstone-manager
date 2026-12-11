#pragma once

#include "console/LogEntry.hpp"

#include <QRegularExpression>

struct LogQuery {
    int severity = -1, category = -1;
    QString source, plugin, text;
    int minutes = 0;
    bool sensitive = false, wholeWord = false, regex = false;
    QRegularExpression expression;

    QString prepare();
    bool accepts(const LogEntry &entry, const QDateTime &now) const;
    QList<std::pair<int, int>> positions(const QString &message, int limit = 128) const;
};
