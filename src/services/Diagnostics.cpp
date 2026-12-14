#include "services/Diagnostics.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QLoggingCategory>
#include <QScopedValueRollback>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QSettings>
#include <QTimer>
#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

Q_LOGGING_CATEGORY(diagnosticLog, "endstone.manager.diagnostics", QtInfoMsg)

namespace {
using Level = Diagnostics::Level;
using Area = Diagnostics::Area;
constexpr qsizetype capacity = 2048;
std::mutex instanceMutex;
Diagnostics *instance = nullptr;
QtMessageHandler previousHandler = nullptr;

QByteArray line(const Diagnostics::Event &event, bool includeMessage = true)
{
    static const QRegularExpression publicCode(QStringLiteral("^[A-Z]{2,12}-[0-9]{3}$"));
    QJsonObject record{
        {"time", event.time.toString(Qt::ISODateWithMs)}, {"level", Diagnostics::name(event.level)},
        {"component", Diagnostics::name(event.area)},
        {"code", includeMessage || publicCode.match(event.code).hasMatch() ? event.code : QStringLiteral("GENERAL")}
    };
    if (includeMessage) record.insert("message", event.message);
    if (event.durationMs >= 0) record.insert("durationMs", event.durationMs);
    return QJsonDocument(record).toJson(QJsonDocument::Compact) + '\n';
}

void captureQt(QtMsgType type, const QMessageLogContext &, const QString &)
{
    static thread_local bool capturing = false;
    if (capturing) return;
    const QScopedValueRollback guard(capturing, true);
    switch (type) {
    case QtDebugMsg:
    case QtInfoMsg: break;
    case QtWarningMsg: Diagnostics::record(Level::Warning, Area::Qt, "QT-001", "Qt reported a warning."); break;
    case QtCriticalMsg: Diagnostics::record(Level::Critical, Area::Qt, "QT-002", "Qt reported a critical error."); break;
    case QtFatalMsg: Diagnostics::record(Level::Fatal, Area::Qt, "QT-003", "Qt reported a fatal error."); break;
    }
}
}

struct Diagnostics::Impl {
    Impl(const QString &directory, Options limits) : root(directory), options(limits), lock(root.filePath("session.lock"))
    {
        options.fileBytes = qBound(1024LL, options.fileBytes, 100LL * 1024 * 1024);
        options.totalBytes = qBound<qint64>(options.fileBytes, options.totalBytes, 1024LL * 1024 * 1024);
        options.days = qBound(1, options.days, 90);
        lock.setStaleLockTime(0);
        if (QDir().mkpath(root.absolutePath()) && lock.tryLock()) {
            const auto marker = root.filePath("session.pending");
            recovered = QFileInfo::exists(marker);
            writable = content::saveBytes(marker, "running\n");
        }
        if (!writable) ++diskFailures;
        if (writable) worker = std::thread([this] { write(); });
    }

    void prune()
    {
        qint64 total = 0;
        const auto expiry = QDateTime::currentDateTimeUtc().addDays(-options.days);
        for (const auto &entry : root.entryInfoList({"diagnostic-*.jsonl"}, QDir::Files | QDir::NoSymLinks, QDir::Time)) {
            total += entry.size();
            if ((entry.lastModified() < expiry || total > options.totalBytes) && QFile::remove(entry.absoluteFilePath()))
                total -= entry.size();
        }
    }

    void write()
    {
        QFile file;
        QDate currentDate;
        qint64 written = 0;
        prune();
        while (true) {
            std::deque<Event> batch;
            {
                std::unique_lock guard(mutex);
                signal.wait(guard, [&] { return closing || !pending.empty(); });
                if (pending.empty()) break;
                batch.swap(pending);
            }
            quint64 failures = 0;
            for (const auto &event : batch) {
                const auto payload = line(event);
                const auto date = event.time.date();
                if (!file.isOpen() || currentDate != date || written + payload.size() > options.fileBytes) {
                    file.close();
                    currentDate = date;
                    file.setFileName(root.filePath("diagnostic-" + event.time.toString("yyyyMMdd-hhmmsszzz")
                        + '-' + QString::number(sequence++) + ".jsonl"));
                    written = 0;
                    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                        ++failures;
                        continue;
                    }
                    prune();
                }
                if (file.write(payload) == payload.size()) written += payload.size();
                else ++failures;
            }
            if (file.isOpen() && !file.flush()) ++failures;
            if (failures) {
                std::lock_guard guard(mutex);
                diskFailures += failures;
            }
        }
        file.close();
        prune();
    }

    QDir root;
    Options options;
    QLockFile lock;
    bool recovered = false, writable = false, closing = false;
    quint64 sequence = 0, eventSequence = 0, dropped = 0, diskFailures = 0;
    mutable std::mutex mutex;
    std::condition_variable signal;
    std::deque<Event> history, pending;
    std::thread worker;
    std::unique_ptr<QTimer> heartbeat;
    qint64 verboseUntil = 0;
    bool developer = false;
};

Diagnostics::Diagnostics(const QString &directory, Options options) : impl_(std::make_unique<Impl>(directory, options))
{
    {
        std::lock_guard guard(instanceMutex);
        Q_ASSERT(!instance);
        instance = this;
        previousHandler = qInstallMessageHandler(captureQt);
    }
    record(Level::Info, Area::Application, "APP-001", "Manager started.");
    if (impl_->recovered)
        record(Level::Warning, Area::Application, "APP-002", "The previous manager session ended unexpectedly. Check unfinished operations.");
    if (safeMode())
        record(Level::Notice, Area::Application, "APP-003", "Manager started in Safe Mode.");
    setDeveloperMode(QSettings().value("diagnostics/developer", false).toBool());
    qCInfo(diagnosticLog) << "Diagnostic capture started";
    impl_->heartbeat = std::make_unique<QTimer>();
    const auto elapsed = std::make_shared<QElapsedTimer>();
    const auto lastWarning = std::make_shared<qint64>(-60000);
    const auto tick = std::make_shared<qint64>(0);
    elapsed->start();
    const auto threshold = qBound(50, QSettings().value("diagnostics/eventLoopWarningMs", 250).toInt(), 30000);
    QObject::connect(impl_->heartbeat.get(), &QTimer::timeout, [elapsed, lastWarning, tick, threshold] {
        const auto previous = elapsed->elapsed();
        const auto delay = previous - *tick - 1000;
        *tick = previous;
        if (delay >= threshold && previous - *lastWarning >= 60000) {
            *lastWarning = previous;
            Diagnostics::record(Level::Warning, Area::Interface, "UI-001", "The interface event loop ran late.", delay);
        }
    });
    impl_->heartbeat->setTimerType(Qt::PreciseTimer);
    impl_->heartbeat->start(1000);
}

Diagnostics::~Diagnostics()
{
    record(Level::Info, Area::Application, "APP-004", "Manager shut down.");
    {
        std::lock_guard guard(instanceMutex);
        qInstallMessageHandler(previousHandler);
        instance = nullptr;
    }
    {
        std::lock_guard guard(impl_->mutex);
        impl_->closing = true;
    }
    impl_->signal.notify_one();
    if (impl_->worker.joinable()) impl_->worker.join();
    if (impl_->writable) QFile::remove(impl_->root.filePath("session.pending"));
}

Diagnostics *Diagnostics::active()
{
    std::lock_guard guard(instanceMutex);
    return instance;
}

bool Diagnostics::safeMode()
{
    static const auto enabled = QCoreApplication::arguments().contains("--safe-mode");
    return enabled;
}

void Diagnostics::setDeveloperMode(bool enabled, int minutes)
{
    std::lock_guard guard(instanceMutex);
    if (!instance) return;
    instance->impl_->developer = enabled;
    instance->impl_->verboseUntil = minutes > 0 ? QDateTime::currentMSecsSinceEpoch() + minutes * 60000LL : 0;
}

void Diagnostics::record(Level level, Area area, const char *code, const char *message, qint64 durationMs)
{
    std::lock_guard guard(instanceMutex);
    if (!instance) return;
    auto &impl = *instance->impl_;
    if (level <= Level::Debug && (!impl.developer
        || (impl.verboseUntil && QDateTime::currentMSecsSinceEpoch() >= impl.verboseUntil))) return;
    {
        std::lock_guard lock(impl.mutex);
        const Event event{QDateTime::currentDateTimeUtc(), level, area, QString::fromLatin1(code),
                          QString::fromUtf8(message), durationMs, ++impl.eventSequence};
        if (impl.history.size() == capacity) impl.history.pop_front();
        impl.history.push_back(event);
        if (impl.writable) {
            if (impl.pending.size() == capacity) ++impl.dropped;
            else impl.pending.push_back(event);
        }
    }
    impl.signal.notify_one();
}

Diagnostics::Snapshot Diagnostics::snapshot() const
{
    std::lock_guard guard(impl_->mutex);
    return {QList<Event>(impl_->history.begin(), impl_->history.end()), impl_->dropped,
            impl_->diskFailures, static_cast<qsizetype>(impl_->pending.size()), impl_->eventSequence};
}

bool Diagnostics::recoveredSession() const { return impl_->recovered; }

QString Diagnostics::name(Level level)
{
    static constexpr std::array names{"Trace", "Debug", "Info", "Notice", "Warning", "Error", "Critical", "Fatal"};
    return QString::fromLatin1(names.at(static_cast<size_t>(level)));
}

QString Diagnostics::name(Area area)
{
    static constexpr std::array names{"Application", "Interface", "Server", "Setup", "Companion", "Monitoring",
                                      "Maintenance", "Audio", "Downloads", "Extensions", "Qt"};
    return QString::fromLatin1(names.at(static_cast<size_t>(area)));
}

QString Diagnostics::exportBundle(const QString &destination, bool system, bool events) const
{
    if (!system && !events) return QObject::tr("Select information to include.");
    const QTemporaryDir staging;
    if (!staging.isValid()) return QObject::tr("Could not prepare the support bundle.");
    QStringList paths;
    if (system) {
        const auto info = QJsonObject{{"version", QCoreApplication::applicationVersion()},
                                      {"qt", qVersion()}, {"os", QSysInfo::prettyProductName()},
                                      {"architecture", QSysInfo::currentCpuArchitecture()}};
        if (!content::saveBytes(staging.filePath("application.json"), QJsonDocument(info).toJson()))
            return QObject::tr("Could not write the application information.");
        paths.append("application.json");
    }
    if (events) {
        QByteArray bytes;
        for (const auto &event : snapshot().events) bytes += line(event, false);
        if (!content::saveBytes(staging.filePath("diagnostics.jsonl"), bytes))
            return QObject::tr("Could not write the diagnostic events.");
        paths.append("diagnostics.jsonl");
    }
    return content::writeZip(destination, staging.path(), paths);
}
