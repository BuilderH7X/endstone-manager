#pragma once

#include <QColor>
#include <QDateTime>
#include <QString>
#include <QVector>
#include <memory>

enum class LogLevel { Trace, Debug, Info, Warning, Error, Fatal, Unknown };
enum class LogCategory { Server, Endstone, Plugin, Chat, Player, Command, Manager, Installation, StandardError };

struct LogEntry {
    quint64 sequence = 0, session = 0;
    QDateTime time;
    QString serverId, source, message, raw, plugin, player;
    LogLevel level = LogLevel::Unknown;
    LogCategory category = LogCategory::Server;
    qsizetype memoryCost() const;
};

using LogPtr = std::shared_ptr<const LogEntry>;

QString levelName(LogLevel level);
QString categoryName(LogCategory category);
LogEntry parseLog(quint64 sequence, quint64 session, const QString &serverId,
                  const QString &source, const QString &raw);

struct LogStyle {
    int offset = 0, length = 0;
    QColor foreground, background;
    bool bold = false, italic = false, underline = false, strike = false;
};
struct StyledLog {
    QString text;
    QVector<LogStyle> styles;
};

StyledLog terminalText(QStringView source, bool ansi, bool minecraft);
bool sensitiveCommand(const QString &command);
bool destructiveCommand(const QString &command);
