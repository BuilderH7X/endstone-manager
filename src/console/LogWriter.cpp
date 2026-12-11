#include "console/LogWriter.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QThreadPool>
#include <deque>
#include <mutex>

struct LogWriter::Queue {
    struct Batch {
        QString directory;
        QDate date;
        QByteArray bytes;
        quint64 entries;
        qint64 rotateBytes;
        int retentionDays;
    };
    std::mutex mutex;
    std::deque<Batch> pending;
    qsizetype bytes = 0;
    Status status;

    void drain()
    {
        QString previousDirectory;
        QDate previousDate;
        while (true) {
            Batch batch;
            {
                const std::scoped_lock guard(mutex);
                if (pending.empty()) {
                    status.busy = false;
                    return;
                }
                batch = std::move(pending.front());
                pending.pop_front();
            }
            const QString error = write(batch, batch.directory != previousDirectory || batch.date != previousDate);
            if (error.isEmpty()) {
                previousDirectory = batch.directory;
                previousDate = batch.date;
            }
            {
                const std::scoped_lock guard(mutex);
                bytes -= batch.bytes.size();
                if (!error.isEmpty())
                    status.dropped += batch.entries;
                status.error = error;
            }
        }
    }

    static QString write(const Batch &batch, bool prune)
    {
        QDir directory(batch.directory);
        if (!QDir().mkpath(batch.directory) || QFileInfo(batch.directory).isSymLink())
            return QStringLiteral("Cannot open the manager log directory.");
        static const QRegularExpression filename(QStringLiteral(R"(^manager-(\d{4}-\d{2}-\d{2})-(\d{6})\.log$)"));
        const auto day = batch.date.toString(Qt::ISODate);
        int last = -1;
        const auto files = directory.entryInfoList({"manager-*.log"}, QDir::Files | QDir::NoSymLinks);
        for (const auto &info : files) {
            const auto match = filename.match(info.fileName());
            if (!match.hasMatch())
                continue;
            if (match.captured(1) == day)
                last = qMax(last, match.captured(2).toInt());
            else if (prune && QDate::fromString(match.captured(1), Qt::ISODate)
                                  < batch.date.addDays(1 - batch.retentionDays))
                directory.remove(info.fileName());
        }
        last = qMax(last, 0);
        const auto pathFor = [&](int part) {
            return directory.filePath(QStringLiteral("manager-%1-%2.log").arg(day).arg(part, 6, 10, QChar('0')));
        };
        QString path = pathFor(last);
        const QFileInfo current(path);
        if (current.size() > 0 && current.size() + batch.bytes.size() > batch.rotateBytes)
            path = pathFor(last + 1);
        if (QFileInfo(path).isSymLink())
            return QStringLiteral("A manager log file is a symbolic link.");
        QFile log(path);
        if (!log.open(QIODevice::WriteOnly | QIODevice::Append)
            || log.write(batch.bytes) != batch.bytes.size() || !log.flush())
            return log.errorString();
        return {};
    }
};

LogWriter::LogWriter() : queue_(std::make_shared<Queue>()) {}

void LogWriter::enqueue(QString directory, QDate date, QByteArray bytes, quint64 entries,
                        qint64 rotateBytes, int retentionDays)
{
    if (bytes.isEmpty())
        return;
    const auto queue = queue_;
    bool launch = false;
    {
        const std::scoped_lock guard(queue->mutex);
        if (queue->bytes + bytes.size() > 8 * 1024 * 1024) {
            queue->status.dropped += entries;
            queue->status.error = QStringLiteral("Disk log queue full.");
            return;
        }
        queue->bytes += bytes.size();
        queue->pending.push_back({std::move(directory), date, std::move(bytes), entries, rotateBytes, retentionDays});
        launch = !queue->status.busy;
        queue->status.busy = true;
    }
    if (launch)
        QThreadPool::globalInstance()->start([queue] { queue->drain(); });
}

LogWriter::Status LogWriter::status() const
{
    const std::scoped_lock guard(queue_->mutex);
    return queue_->status;
}
