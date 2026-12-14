#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <memory>

class Diagnostics {
public:
    enum class Level { Trace, Debug, Info, Notice, Warning, Error, Critical, Fatal };
    enum class Area { Application, Interface, Server, Setup, Companion, Monitoring, Maintenance, Audio, Downloads, Extensions, Qt };
    struct Event {
        QDateTime time;
        Level level;
        Area area;
        QString code, message;
        qint64 durationMs = -1;
        quint64 sequence = 0;
    };
    struct Options {
        qint64 fileBytes = 10 * 1024 * 1024;
        qint64 totalBytes = 100 * 1024 * 1024;
        int days = 14;
    };
    struct Snapshot {
        QList<Event> events;
        quint64 dropped = 0, diskFailures = 0;
        qsizetype pending = 0;
        quint64 sequence = 0;
    };

    Diagnostics(const QString &directory, Options options);
    ~Diagnostics();
    Diagnostics(const Diagnostics &) = delete;
    Diagnostics &operator=(const Diagnostics &) = delete;

    static void record(Level level, Area area, const char *code, const char *message, qint64 durationMs = -1);
    static Diagnostics *active();
    static bool safeMode();
    static void setDeveloperMode(bool enabled, int minutes = 0);
    static QString name(Level level);
    static QString name(Area area);
    Snapshot snapshot() const;
    bool recoveredSession() const;
    QString exportBundle(const QString &destination, bool system, bool events) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
