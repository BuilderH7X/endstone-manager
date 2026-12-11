#pragma once

#include "console/LogEntry.hpp"
#include <functional>

QString exportLogs(const QString &destination, const QList<LogPtr> &entries, bool raw,
                   const std::function<bool()> &cancelled = {});
QString exportArchive(const QString &source, const QString &destination,
                      const std::function<bool()> &cancelled = {});
