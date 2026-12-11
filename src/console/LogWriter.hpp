#pragma once

#include <QDate>
#include <QString>
#include <memory>

class LogWriter {
public:
    struct Status { quint64 dropped = 0; QString error; bool busy = false; };
    LogWriter();
    void enqueue(QString directory, QDate date, QByteArray bytes, quint64 entries,
                 qint64 rotateBytes, int retentionDays);
    Status status() const;

private:
    struct Queue;
    std::shared_ptr<Queue> queue_;
};
