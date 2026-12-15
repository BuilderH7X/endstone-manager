#pragma once

#include "monitoring/LagIncidents.hpp"
#include "monitoring/ResourceSample.hpp"
#include "TelemetryCadence.hpp"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QTimer>
#include <array>
#include <atomic>
#include <cstddef>
#include <deque>
#include <memory>

class ServerManager;
class ServerProcess;

struct ResourceLimits {
    bool enabled = true;
    int cpu = 80, memoryMiB = 4096, freeGiB = 5, directoryGiB = 0, hostFreeMiB = 512;
    int seconds = 20, cooldown = 120;
};

struct MonitoringPreferences {
    bool enabled = true, disk = true, coreCpu = false, privateMemory = false, showHost = true,
         diagnostics = false, animationDiagnostics = false;
    int interval = telemetry::defaultIntervalMs, range = 60, retentionMinutes = 60, diskSeconds = 60;
    ResourceLimits limits;
    static MonitoringPreferences load();
    void save() const;
    static std::optional<ResourceLimits> overrideFor(const QString &id);
    static void saveOverride(const QString &id, const std::optional<ResourceLimits> &limits);
};

struct AlertLatch {
    qint64 since = -1, lastNotice = -1;
    bool active = false;
    enum class Change { None, Raised, QuietlyRaised, Recovered };
    Change update(qint64 now, bool crossed, bool recovered, qint64 duration, qint64 cooldown);
};

class MonitoringService final : public QObject {
    Q_OBJECT
public:
    static constexpr std::size_t historySampleLimit = 7201;

    struct ServerData {
        std::deque<ResourceSample> history;
        std::deque<ResourceSample> gameplayHistory;
        SessionStatistics stats;
        std::optional<double> lowestTps, peakMspt;
        quint64 gameplaySession = 0, gameplaySamples = 0;
        AlertLatch lag, criticalLag, highPing, staleGameplay;
        DiskUsage disk;
        QStringList recentAlerts;
        std::deque<monitoring::LagIncident> incidents;
        std::array<AlertLatch, 6> alerts;
        quint64 session = 0;
        qint64 diskAt = -1;
        QString diskPath, logPath;
        bool stopped = true;
        const ResourceSample *latest() const { return history.empty() ? nullptr : &history.back(); }
        bool pressure() const;
    };
    struct Diagnostics {
        ProcessCounters manager;
        std::optional<double> cpu;
        double workerMs = 0;
        qint64 deliveryMs = 0, longestGuiIntervalMs = 0, sinceSampleMs = 0;
        qsizetype servers = 0, historyBytes = 0;
        quint64 skipped = 0;
    };

    explicit MonitoringService(ServerManager &manager, QObject *parent = nullptr);
    ~MonitoringService() override;
    const MonitoringPreferences &preferences() const { return preferences_; }
    void reload();
    const ServerData *data(const QString &id) const;
    const HostCounters &host() const { return host_; }
    std::optional<double> hostCpu() const { return hostCpu_; }
    Diagnostics diagnostics() const;
    qint64 now() const { return clock_.elapsed(); }
    void refreshDisk(const QString &id);
    unsigned scanProgress(const QString &id) const;
    bool scanning(const QString &id) const { return !id.isEmpty() && scanId_ == id; }
    void sampleNow();
    void setWindowMinimized(bool minimized);

signals:
    void sampled();
    void gameplaySampled(const QString &id);
    void storageChanged();
    void preferencesChanged();
    void advisory(const QString &text);

private:
    struct Batch {
        QList<ResourceSample> samples;
        HostCounters host;
        ProcessCounters manager;
        qint64 started = 0;
        double workerMs = 0;
        quint64 generation = 0;
    };
    void updateSamplingTimer();
    void applyBatch();
    void recordGameplay(ServerProcess &server);
    void evaluateAlerts(ServerProcess &server, ServerData &data);
    void scanNext();
    void prune();

    ServerManager &manager_;
    MonitoringPreferences preferences_;
    struct GameplayThresholds {
        double tps = 18, mspt = 40, criticalTps = 15, criticalMspt = 50, ping = 150;
    } gameplayThresholds_;
    QElapsedTimer clock_, guiTime_;
    QTimer timer_, diskTimer_, guiTimer_;
    QFutureWatcher<Batch> sampler_;
    QFutureWatcher<DiskUsage> scanner_;
    QHash<QString, ServerData> data_;
    QHash<QString, ResourceLimits> limits_;
    HostCounters host_;
    std::optional<double> hostCpu_;
    Diagnostics diagnostics_;
    qint64 lastBatch_ = -1;
    quint64 generation_ = 0;
    bool sampling_ = false, minimized_ = false;
    QString scanId_, scanPath_, scanLogPath_, priorityScan_;
    std::shared_ptr<std::atomic_bool> scanCancel_;
    std::shared_ptr<std::atomic_uint> visited_;
};
