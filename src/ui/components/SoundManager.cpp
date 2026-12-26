#include "ui/components/SoundManager.hpp"

#include "services/Diagnostics.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/Theme.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QFormLayout>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSlider>
#include <QTimeEdit>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#ifdef ENDSTONE_HAS_MULTIMEDIA
#include <QAudioDevice>
#include <QMediaDevices>
#include <QSoundEffect>
#include <QThread>
#endif

namespace {

constexpr int kMaxCachedVoices = 48;
constexpr int kPoolSizePerAsset = 2;
constexpr int kMaxSimultaneousVoices = 4;
constexpr qint64 kPendingPlayMaxAgeMs = 2000;
constexpr auto kMediaCode = "AUDIO-001";
constexpr auto kLoadFailCode = "AUDIO-002";

struct CategoryMeta {
    SoundCategory category;
    const char *key;
    const char *label;
    const char *preview;
    int defaultVolume;
    bool defaultEnabled;
};

constexpr std::array<CategoryMeta, static_cast<size_t>(SoundCategory::Count)> kCategoryMeta{{
    {SoundCategory::Interface,       "ui",            "Interface",                        "ui/click",             60, true},
    {SoundCategory::Navigation,      "navigation",    "Navigation & tabs",                "ui/navigation",        60, true},
    {SoundCategory::Dialogs,         "dialogs",       "Dialogs & prompts",                "ui/dialog_open",       55, true},
    {SoundCategory::Success,         "success",       "Save & completion feedback",       "notifications/success",75, true},
    {SoundCategory::WarningsErrors,  "warnings",      "Warnings & errors",                "notifications/warning",85, true},
    {SoundCategory::ServerLifecycle, "server",        "Server lifecycle",                 "server/online",        90, true},
    {SoundCategory::Alerts,          "alerts",        "Notifications & alerts",           "notifications/notice", 75, true},
    {SoundCategory::BackgroundOps,   "backups",       "Backups, updates & tasks",         "backups/completed",    75, true},
    {SoundCategory::Compatibility,   "compatibility", "Compatibility & content checks",   "content/scan",         70, true},
    {SoundCategory::Players,         "players",       "Players",                          "players/join",         45, false},
}};

int cooldownForPriorityMs(SoundPriority priority)
{
    switch (priority) {
    case SoundPriority::Low:      return 80;
    case SoundPriority::Normal:   return 120;
    case SoundPriority::High:     return 600;
    case SoundPriority::Critical: return 1000;
    }
    return 120;
}

QSet<QString> loadManifestAssetSet()
{
    QSet<QString> set;
    QFile manifest(QStringLiteral(":/audio/manifest.json"));
    if (!manifest.open(QIODevice::ReadOnly))
        return set;
    const QJsonObject durations = QJsonDocument::fromJson(manifest.readAll()).object().value(QStringLiteral("durationMs")).toObject();
    for (auto it = durations.begin(); it != durations.end(); ++it) {
        QString key = it.key();
        if (key.endsWith(QStringLiteral(".wav"), Qt::CaseInsensitive))
            key.chop(4);
        set.insert(key);
    }
    return set;
}

SoundCategory legacyPrefixCategory(const QString &path)
{
    const QString prefix = path.section('/', 0, 0);
    if (path == QLatin1String("ui/navigation") || path == QLatin1String("ui/tab")
        || path == QLatin1String("ui/expand") || path == QLatin1String("ui/collapse"))
        return SoundCategory::Navigation;
    if (path == QLatin1String("ui/dialog_open") || path == QLatin1String("ui/dialog_close")
        || path == QLatin1String("ui/accept") || path == QLatin1String("ui/cancel"))
        return SoundCategory::Dialogs;
    if (path == QLatin1String("ui/invalid"))
        return SoundCategory::WarningsErrors;
    if (prefix == QLatin1String("ui") || prefix == QLatin1String("variants"))
        return SoundCategory::Interface;
    if (prefix == QLatin1String("server"))
        return SoundCategory::ServerLifecycle;
    if (prefix == QLatin1String("players"))
        return SoundCategory::Players;
    if (prefix == QLatin1String("content")) {
        if (path == QLatin1String("content/warning")) return SoundCategory::WarningsErrors;
        if (path == QLatin1String("content/saved")) return SoundCategory::Success;
        return SoundCategory::Compatibility;
    }
    if (prefix == QLatin1String("files")) {
        if (path == QLatin1String("files/saved")) return SoundCategory::Success;
        return SoundCategory::BackgroundOps;
    }
    if (prefix == QLatin1String("backups") || prefix == QLatin1String("worldprep")) {
        if (path == QLatin1String("backups/failed")) return SoundCategory::WarningsErrors;
        return SoundCategory::BackgroundOps;
    }
    if (prefix == QLatin1String("updates"))
        return SoundCategory::Alerts;
    if (prefix == QLatin1String("notifications")) {
        if (path == QLatin1String("notifications/warning") || path == QLatin1String("notifications/error")
            || path == QLatin1String("notifications/critical") || path == QLatin1String("notifications/performance"))
            return SoundCategory::WarningsErrors;
        if (path == QLatin1String("notifications/success") || path == QLatin1String("notifications/recovery"))
            return SoundCategory::Success;
        return SoundCategory::Alerts;
    }
    return SoundCategory::Interface;
}

SoundPriority legacyPriority(const QString &path)
{
    if (path == QLatin1String("server/crash") || path == QLatin1String("notifications/critical"))
        return SoundPriority::Critical;
    if (path == QLatin1String("notifications/error") || path == QLatin1String("notifications/warning")
        || path == QLatin1String("server/failure") || path == QLatin1String("backups/failed")
        || path == QLatin1String("content/warning") || path == QLatin1String("notifications/performance"))
        return SoundPriority::High;
    if (path == QLatin1String("ui/press"))
        return SoundPriority::Low;
    return SoundPriority::Normal;
}

class NullSoundBackend final : public ISoundBackend {
public:
    QString backendName() const override { return QStringLiteral("unavailable"); }
    bool isAvailable() const override { return false; }
    int activeVoiceCount() const override { return 0; }
    bool play(const SoundPlayRequest &) override { return false; }
    void stopAll() override {}
    void preload(const QStringList &) override {}
    QString lastError() const override { return QStringLiteral("Audio backend unavailable on this platform or session."); }
};

#ifdef ENDSTONE_HAS_MULTIMEDIA
class QtMultimediaSoundBackend final : public QObject, public ISoundBackend {
public:
    explicit QtMultimediaSoundBackend(QObject *parent = nullptr) : QObject(parent)
    {
        if (Diagnostics::safeMode() || QApplication::platformName() == QLatin1String("offscreen"))
            return;
        clock_.start();
        QTimer::singleShot(0, this, [this] { ensureDeviceInitialized(); });
    }

    ~QtMultimediaSoundBackend() override
    {
        stopAll();
    }

    QString backendName() const override { return QStringLiteral("QtMultimedia"); }
    bool isAvailable() const override
    {
        if (!deviceInitialized_ && !Diagnostics::safeMode()
            && QApplication::platformName() != QLatin1String("offscreen")) {
            return !QMediaDevices::defaultAudioOutput().isNull();
        }
        return hasDevice_;
    }

    int activeVoiceCount() const override
    {
        return static_cast<int>(std::count_if(voices_.cbegin(), voices_.cend(),
            [](const CachedVoice &v) { return v.effect && v.effect->isPlaying(); }));
    }

    QString lastError() const override { return lastError_; }

    void preload(const QStringList &assetPaths) override
    {
        preloadQueue_ = assetPaths;
        if (Diagnostics::safeMode() || QApplication::platformName() == QLatin1String("offscreen"))
            return;
        if (QThread::currentThread() != thread()) {
            QMetaObject::invokeMethod(this, [this, assetPaths] { preload(assetPaths); }, Qt::QueuedConnection);
            return;
        }
        ensureDeviceInitialized();
        if (!hasDevice_) return;
        for (const QString &path : assetPaths)
            acquireVoice(path, false);
    }

    void stopAll() override
    {
        if (QThread::currentThread() != thread()) {
            QMetaObject::invokeMethod(this, [this] { stopAll(); }, Qt::QueuedConnection);
            return;
        }
        for (auto &v : voices_) {
            v.pending = false;
            if (v.effect)
                v.effect->stop();
        }
    }

    bool play(const SoundPlayRequest &request) override
    {
        if (Diagnostics::safeMode() || QApplication::platformName() == QLatin1String("offscreen"))
            return false;
        if (QThread::currentThread() != thread()) {
            QMetaObject::invokeMethod(this, [this, request] { (void)playOnMainThread(request); }, Qt::QueuedConnection);
            return true;
        }
        return playOnMainThread(request);
    }

private:
    struct CachedVoice {
        QString path;
        int slot = 0;
        std::unique_ptr<QSoundEffect> effect;
        qint64 lastUsedMs = -10000;
        SoundPriority lastPriority = SoundPriority::Normal;
        bool pending = false;
    };

    void ensureDeviceInitialized()
    {
        if (deviceInitialized_) return;
        deviceInitialized_ = true;
        // Initialize QMediaDevices safely on the main GUI thread (avoids worker-thread COM/WASAPI issues).
        devices_ = std::make_unique<QMediaDevices>(this);
        connect(devices_.get(), &QMediaDevices::audioOutputsChanged, this, [this] {
            applyDevice(QMediaDevices::defaultAudioOutput());
        });
        applyDevice(QMediaDevices::defaultAudioOutput());
    }

    bool playOnMainThread(const SoundPlayRequest &request)
    {
        ensureDeviceInitialized();
        if (!hasDevice_) {
            // Re-probe once in case a device connected after initial probe.
            applyDevice(QMediaDevices::defaultAudioOutput());
        }
        if (!hasDevice_) {
            lastError_ = QStringLiteral("No audio output device is currently available.");
            return false;
        }
        if (activeVoiceCount() >= kMaxSimultaneousVoices) {
            if (request.priority == SoundPriority::Critical) {
                auto victim = std::find_if(voices_.begin(), voices_.end(),
                    [](const CachedVoice &v) { return v.effect && v.effect->isPlaying() && v.lastPriority != SoundPriority::Critical; });
                if (victim != voices_.end())
                    victim->effect->stop();
                else
                    return false;
            } else {
                return false;
            }
        }
        CachedVoice *voice = acquireVoice(request.assetPath, true);
        if (!voice || !voice->effect) {
            lastError_ = QStringLiteral("Could not allocate audio voice (cache limit reached).");
            return false;
        }
        if (voice->effect->isPlaying()) {
            if (request.priority == SoundPriority::Critical && voice->lastPriority != SoundPriority::Critical)
                voice->effect->stop();
            else if (request.priority == SoundPriority::Low)
                return false;
            else
                voice->effect->stop();
        }
        voice->lastUsedMs = clock_.elapsed();
        voice->lastPriority = request.priority;
        voice->effect->setVolume(std::clamp(request.volume, 0.0, 1.0));
        if (voice->effect->status() == QSoundEffect::Ready) {
            voice->pending = false;
            voice->effect->play();
            return true;
        }
        if (voice->effect->status() == QSoundEffect::Loading) {
            voice->pending = true;
            return true;
        }
        lastError_ = QStringLiteral("Bundled sound failed to load: %1").arg(request.assetPath);
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Audio, kLoadFailCode,
                            "A bundled sound failed to load.");
        return false;
    }

    void applyDevice(const QAudioDevice &device)
    {
        voices_.clear();
        hasDevice_ = !device.isNull();
        currentDevice_ = device;
        if (!hasDevice_) {
            lastError_ = QStringLiteral("No audio output is available.");
            Diagnostics::record(Diagnostics::Level::Notice, Diagnostics::Area::Audio, kMediaCode,
                                "No audio output is available. Sound playback will resume when a device is available.");
            return;
        }
        lastError_.clear();
        if (!clock_.isValid()) clock_.start();
        for (const QString &path : preloadQueue_)
            acquireVoice(path, false);
    }

    CachedVoice *acquireVoice(const QString &path, bool allowPoolSecondSlot)
    {
        // Prefer an idle voice already loaded for this asset.
        CachedVoice *firstMatch = nullptr;
        int existingCount = 0;
        for (auto &v : voices_) {
            if (v.path != path || !v.effect) continue;
            ++existingCount;
            if (!firstMatch) firstMatch = &v;
            if (!v.effect->isPlaying() && !v.pending)
                return &v;
        }
        // If existing slot(s) are busy, allocate a second pooled slot for smooth overlap.
        if (firstMatch && (!allowPoolSecondSlot || existingCount >= kPoolSizePerAsset))
            return firstMatch;

        if (static_cast<int>(voices_.size()) >= kMaxCachedVoices) {
            auto idle = voices_.end();
            for (auto it = voices_.begin(); it != voices_.end(); ++it) {
                if (it->effect && !it->effect->isPlaying() && !it->pending
                    && (idle == voices_.end() || it->lastUsedMs < idle->lastUsedMs)) {
                    idle = it;
                }
            }
            if (idle == voices_.end())
                return firstMatch;
            voices_.erase(idle);
        }

        auto sound = std::make_unique<QSoundEffect>(currentDevice_.isNull() ? QMediaDevices::defaultAudioOutput() : currentDevice_);
        auto *raw = sound.get();
        connect(raw, &QSoundEffect::statusChanged, this, [this, raw] {
            if (raw->status() == QSoundEffect::Error) {
                lastError_ = QStringLiteral("A bundled sound could not be loaded.");
                Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Audio, kLoadFailCode,
                            "A bundled sound failed to load.");
                return;
            }
            for (auto &entry : voices_) {
                if (entry.effect.get() != raw || !entry.pending || raw->status() != QSoundEffect::Ready)
                    continue;
                entry.pending = false;
                if (clock_.elapsed() - entry.lastUsedMs < kPendingPlayMaxAgeMs
                    && activeVoiceCount() < kMaxSimultaneousVoices) {
                    raw->play();
                }
                break;
            }
        });
        raw->setSource(QUrl(QStringLiteral("qrc:/audio/%1.wav").arg(path)));
        voices_.push_back({path, existingCount, std::move(sound), -10000, SoundPriority::Normal, false});
        return &voices_.back();
    }

    QElapsedTimer clock_;
    QStringList preloadQueue_;
    std::vector<CachedVoice> voices_;
    std::unique_ptr<QMediaDevices> devices_;
    QAudioDevice currentDevice_;
    QString lastError_;
    bool deviceInitialized_ = false;
    bool hasDevice_ = false;
};
#endif

} // namespace

QString soundCategoryKey(SoundCategory category)
{
    const auto idx = static_cast<size_t>(category);
    return idx < kCategoryMeta.size() ? QString::fromLatin1(kCategoryMeta[idx].key) : QStringLiteral("ui");
}

QString soundCategoryLabel(SoundCategory category)
{
    const auto idx = static_cast<size_t>(category);
    return idx < kCategoryMeta.size() ? QString::fromLatin1(kCategoryMeta[idx].label) : QStringLiteral("Interface");
}

QString soundCategoryPreviewAsset(SoundCategory category)
{
    const auto idx = static_cast<size_t>(category);
    return idx < kCategoryMeta.size() ? QString::fromLatin1(kCategoryMeta[idx].preview) : QStringLiteral("ui/click");
}

SoundCategory soundEventCategory(SoundEvent event)
{
    switch (event) {
    case SoundEvent::UiClick:
    case SoundEvent::UiClickSoft:
    case SoundEvent::HoverSubtle:
    case SoundEvent::ToggleOn:
    case SoundEvent::ToggleOff:
    case SoundEvent::Copy:
        return SoundCategory::Interface;
    case SoundEvent::Expand:
    case SoundEvent::Collapse:
    case SoundEvent::NavSwitch:
    case SoundEvent::TabSwitch:
        return SoundCategory::Navigation;
    case SoundEvent::DialogOpen:
    case SoundEvent::DialogClose:
    case SoundEvent::DialogAccept:
    case SoundEvent::DialogCancel:
        return SoundCategory::Dialogs;
    case SoundEvent::ConfigSaved:
    case SoundEvent::FileSaved:
    case SoundEvent::CompatScanClean:
    case SoundEvent::AlertSuccess:
    case SoundEvent::AlertRecovery:
        return SoundCategory::Success;
    case SoundEvent::InvalidInput:
    case SoundEvent::CompatScanWarning:
    case SoundEvent::CompatScanCritical:
    case SoundEvent::BackupFailed:
    case SoundEvent::AlertWarning:
    case SoundEvent::AlertError:
    case SoundEvent::AlertCritical:
    case SoundEvent::AlertPerformance:
        return SoundCategory::WarningsErrors;
    case SoundEvent::ContentInstall:
    case SoundEvent::ContentRemove:
    case SoundEvent::CompatScanStart:
        return SoundCategory::Compatibility;
    case SoundEvent::FileChanged:
    case SoundEvent::ArchiveProcessed:
    case SoundEvent::WorldSwitch:
    case SoundEvent::BackupStart:
    case SoundEvent::BackupCompleted:
    case SoundEvent::BackupVerified:
    case SoundEvent::BackupRestore:
    case SoundEvent::TaskStarted:
    case SoundEvent::WorldPrepStart:
    case SoundEvent::WorldPrepPause:
    case SoundEvent::WorldPrepComplete:
        return SoundCategory::BackgroundOps;
    case SoundEvent::ServerStart:
    case SoundEvent::ServerProgress:
    case SoundEvent::ServerOnline:
    case SoundEvent::ServerRestart:
    case SoundEvent::ServerShutdown:
    case SoundEvent::ServerOffline:
    case SoundEvent::ServerCrash:
    case SoundEvent::ServerFailure:
    case SoundEvent::ServerRecovery:
    case SoundEvent::CompanionConnected:
    case SoundEvent::CompanionDisconnected:
        return SoundCategory::ServerLifecycle;
    case SoundEvent::PlayerJoin:
    case SoundEvent::PlayerLeave:
    case SoundEvent::PlayerModeration:
        return SoundCategory::Players;
    case SoundEvent::AlertInfo:
    case SoundEvent::UpdateAvailable:
        return SoundCategory::Alerts;
    case SoundEvent::Count:
        break;
    }
    return SoundCategory::Interface;
}

SoundPriority soundEventPriority(SoundEvent event)
{
    switch (event) {
    case SoundEvent::ServerCrash:
    case SoundEvent::AlertCritical:
    case SoundEvent::CompatScanCritical:
        return SoundPriority::Critical;
    case SoundEvent::ServerFailure:
    case SoundEvent::AlertError:
    case SoundEvent::AlertWarning:
    case SoundEvent::AlertPerformance:
    case SoundEvent::BackupFailed:
    case SoundEvent::CompatScanWarning:
        return SoundPriority::High;
    case SoundEvent::HoverSubtle:
        return SoundPriority::Low;
    default:
        return SoundPriority::Normal;
    }
}

const char *soundEventAssetPath(SoundEvent event)
{
    switch (event) {
    case SoundEvent::UiClick:               return "ui/click";
    case SoundEvent::UiClickSoft:           return "ui/click_soft";
    case SoundEvent::HoverSubtle:           return "ui/press";
    case SoundEvent::ToggleOn:              return "ui/toggle_on";
    case SoundEvent::ToggleOff:             return "ui/toggle_off";
    case SoundEvent::Expand:                return "ui/expand";
    case SoundEvent::Collapse:              return "ui/collapse";
    case SoundEvent::Copy:                  return "ui/copy";
    case SoundEvent::InvalidInput:          return "ui/invalid";
    case SoundEvent::NavSwitch:             return "ui/navigation";
    case SoundEvent::TabSwitch:             return "ui/tab";
    case SoundEvent::DialogOpen:            return "ui/dialog_open";
    case SoundEvent::DialogClose:           return "ui/dialog_close";
    case SoundEvent::DialogAccept:          return "ui/accept";
    case SoundEvent::DialogCancel:          return "ui/cancel";
    case SoundEvent::ConfigSaved:           return "content/saved";
    case SoundEvent::ContentInstall:        return "content/install";
    case SoundEvent::ContentRemove:         return "content/remove";
    case SoundEvent::CompatScanStart:       return "content/scan";
    case SoundEvent::CompatScanClean:       return "notifications/success";
    case SoundEvent::CompatScanWarning:     return "content/warning";
    case SoundEvent::CompatScanCritical:    return "notifications/error";
    case SoundEvent::FileChanged:           return "files/change";
    case SoundEvent::FileSaved:             return "files/saved";
    case SoundEvent::ArchiveProcessed:      return "files/archive";
    case SoundEvent::WorldSwitch:           return "files/world_switch";
    case SoundEvent::ServerStart:           return "server/start";
    case SoundEvent::ServerProgress:        return "server/progress";
    case SoundEvent::ServerOnline:          return "server/online";
    case SoundEvent::ServerRestart:         return "server/restart";
    case SoundEvent::ServerShutdown:        return "server/shutdown";
    case SoundEvent::ServerOffline:         return "server/offline";
    case SoundEvent::ServerCrash:           return "server/crash";
    case SoundEvent::ServerFailure:         return "server/failure";
    case SoundEvent::ServerRecovery:        return "server/recovery";
    case SoundEvent::CompanionConnected:    return "server/connected";
    case SoundEvent::CompanionDisconnected: return "server/disconnected";
    case SoundEvent::PlayerJoin:            return "players/join";
    case SoundEvent::PlayerLeave:           return "players/leave";
    case SoundEvent::PlayerModeration:      return "players/moderation";
    case SoundEvent::BackupStart:           return "backups/start";
    case SoundEvent::BackupCompleted:       return "backups/completed";
    case SoundEvent::BackupVerified:        return "backups/verified";
    case SoundEvent::BackupFailed:          return "backups/failed";
    case SoundEvent::BackupRestore:         return "backups/restore";
    case SoundEvent::TaskStarted:           return "backups/task";
    case SoundEvent::AlertInfo:             return "notifications/notice";
    case SoundEvent::AlertSuccess:          return "notifications/success";
    case SoundEvent::AlertWarning:          return "notifications/warning";
    case SoundEvent::AlertError:            return "notifications/error";
    case SoundEvent::AlertCritical:         return "notifications/critical";
    case SoundEvent::AlertRecovery:         return "notifications/recovery";
    case SoundEvent::AlertPerformance:      return "notifications/performance";
    case SoundEvent::WorldPrepStart:        return "worldprep/start";
    case SoundEvent::WorldPrepPause:        return "worldprep/pause";
    case SoundEvent::WorldPrepComplete:     return "worldprep/completed";
    case SoundEvent::UpdateAvailable:       return "updates/available";
    case SoundEvent::Count:                 break;
    }
    return "ui/click";
}

QString soundEventId(SoundEvent event)
{
    return QString::fromLatin1(soundEventAssetPath(event));
}

SoundSettings SoundSettings::defaults()
{
    SoundSettings s;
    for (size_t i = 0; i < kCategoryMeta.size(); ++i) {
        s.categoryEnabled[i] = kCategoryMeta[i].defaultEnabled;
        s.categoryVolume[i] = kCategoryMeta[i].defaultVolume;
    }
    return s;
}

SoundSettings SoundSettings::validated() const
{
    SoundSettings s = *this;
    s.schemaVersion = kSchemaVersion;
    s.masterVolume = std::clamp(s.masterVolume, 0, 100);
    if (s.pack != QLatin1String("endstone") && s.pack != QLatin1String("minimal")
        && s.pack != QLatin1String("voxel") && s.pack != QLatin1String("silent")) {
        s.pack = QStringLiteral("endstone");
    }
    for (size_t i = 0; i < kCategoryMeta.size(); ++i)
        s.categoryVolume[i] = std::clamp(s.categoryVolume[i], 0, 100);
    return s;
}

SoundSettings SoundSettings::load()
{
    SoundSettings s = defaults();
    QSettings store;
    store.beginGroup(QStringLiteral("audio"));
    const int ver = store.value(QStringLiteral("schemaVersion"), 1).toInt();
    s.enabled = store.value(QStringLiteral("enabled"), s.enabled).toBool();
    s.muted = store.value(QStringLiteral("muted"), s.muted).toBool();
    s.playWhenMinimized = store.value(QStringLiteral("background"), s.playWhenMinimized).toBool();
    s.quietMode = store.value(QStringLiteral("doNotDisturb"), s.quietMode).toBool();
    s.quietHours = store.value(QStringLiteral("quietHours"), s.quietHours).toBool();
    s.quietFrom = store.value(QStringLiteral("quietFrom"), s.quietFrom).toTime();
    s.quietTo = store.value(QStringLiteral("quietTo"), s.quietTo).toTime();
    s.hoverEnabled = store.value(QStringLiteral("hover"), false).toBool();
    s.masterVolume = store.value(QStringLiteral("master"), s.masterVolume).toInt();
    s.pack = store.value(QStringLiteral("pack"), s.pack).toString();

    for (size_t i = 0; i < kCategoryMeta.size(); ++i) {
        const QString key = QString::fromLatin1(kCategoryMeta[i].key);
        const int legacyVol = store.value(key, s.categoryVolume[i]).toInt();
        s.categoryVolume[i] = legacyVol;
        if (ver >= 2) {
            s.categoryEnabled[i] = store.value(QStringLiteral("catEnabled/%1").arg(key), s.categoryEnabled[i]).toBool();
            if (ver < 4 && (kCategoryMeta[i].category == SoundCategory::Interface
                            || kCategoryMeta[i].category == SoundCategory::Navigation
                            || kCategoryMeta[i].category == SoundCategory::Dialogs)) {
                // Schema v3 erroneously forced core UI/Nav/Dialog cues off; restore them on upgrade.
                s.categoryEnabled[i] = true;
            }
        } else {
            const bool isUiNoise = (kCategoryMeta[i].category == SoundCategory::Players);
            s.categoryEnabled[i] = isUiNoise ? false : (legacyVol > 0 || kCategoryMeta[i].defaultEnabled);
            if (legacyVol == 0)
                s.categoryVolume[i] = kCategoryMeta[i].defaultVolume;
        }
    }
    return s.validated();
}

void SoundSettings::save() const
{
    const SoundSettings v = validated();
    QSettings store;
    store.beginGroup(QStringLiteral("audio"));
    store.setValue(QStringLiteral("schemaVersion"), kSchemaVersion);
    store.setValue(QStringLiteral("enabled"), v.enabled);
    store.setValue(QStringLiteral("muted"), v.muted);
    store.setValue(QStringLiteral("background"), v.playWhenMinimized);
    store.setValue(QStringLiteral("doNotDisturb"), v.quietMode);
    store.setValue(QStringLiteral("quietHours"), v.quietHours);
    store.setValue(QStringLiteral("quietFrom"), v.quietFrom);
    store.setValue(QStringLiteral("quietTo"), v.quietTo);
    store.setValue(QStringLiteral("hover"), v.hoverEnabled);
    store.setValue(QStringLiteral("master"), v.masterVolume);
    store.setValue(QStringLiteral("pack"), v.pack);
    for (size_t i = 0; i < kCategoryMeta.size(); ++i) {
        const QString key = QString::fromLatin1(kCategoryMeta[i].key);
        store.setValue(key, v.categoryVolume[i]);
        store.setValue(QStringLiteral("catEnabled/%1").arg(key), v.categoryEnabled[i]);
    }
}

bool MockSoundBackend::play(const SoundPlayRequest &request)
{
    if (!available_) {
        lastError_ = QStringLiteral("Simulated unavailable audio device.");
        return false;
    }
    if (shouldFail_)
        return false;
    if (checkAssets_ && !knownAssets_.contains(request.assetPath)) {
        lastError_ = QStringLiteral("Missing sound asset: %1").arg(request.assetPath);
        return false;
    }
    if (simulatedActiveVoices_ >= kMaxSimultaneousVoices) {
        if (request.priority != SoundPriority::Critical) {
            lastError_ = QStringLiteral("Simultaneous playback limit reached.");
            return false;
        }
        if (simulatedCriticalVoices_ >= kMaxSimultaneousVoices) {
            lastError_ = QStringLiteral("All simultaneous voices are critical; not preempting.");
            return false;
        }
    }
    played_.append(request);
    lastError_.clear();
    return true;
}

void MockSoundBackend::stopAll()
{
    ++stopAllCount_;
    simulatedActiveVoices_ = 0;
    simulatedCriticalVoices_ = 0;
}

void MockSoundBackend::preload(const QStringList &assetPaths)
{
    preloaded_ = assetPaths;
}

void MockSoundBackend::clear()
{
    played_.clear();
    lastError_.clear();
    simulatedActiveVoices_ = 0;
    simulatedCriticalVoices_ = 0;
}

struct SoundManager::Impl {
    Impl(QWidget *w, std::unique_ptr<ISoundBackend> b)
        : window(w), backend(std::move(b)), manifestAssets(loadManifestAssetSet())
    {
        clock.start();
    }

    QWidget *window = nullptr;
    std::unique_ptr<ISoundBackend> backend;
    QSet<QString> manifestAssets;
    SoundSettings settings = SoundSettings::defaults();
    QElapsedTimer clock;
    QHash<QString, qint64> lastEventMs;
    qint64 lastUiMs = -10000;
    QString lastError;
};

SoundManager::SoundManager(QWidget *window, std::unique_ptr<ISoundBackend> customBackend)
    : QObject(window)
{
    std::unique_ptr<ISoundBackend> chosen = std::move(customBackend);
    if (!chosen) {
#ifdef ENDSTONE_HAS_MULTIMEDIA
        chosen = std::make_unique<QtMultimediaSoundBackend>(this);
#else
        chosen = std::make_unique<NullSoundBackend>();
#endif
    }
    impl_ = std::make_unique<Impl>(window, std::move(chosen));
    reload();
    if (impl_->backend) {
        impl_->backend->preload({
            QStringLiteral("ui/click"),
            QStringLiteral("ui/click_soft"),
            QStringLiteral("ui/navigation"),
            QStringLiteral("ui/tab"),
            QStringLiteral("ui/toggle_on"),
            QStringLiteral("ui/toggle_off"),
            QStringLiteral("ui/dialog_open"),
            QStringLiteral("ui/dialog_close"),
            QStringLiteral("notifications/notice"),
            QStringLiteral("notifications/success"),
            QStringLiteral("notifications/warning"),
            QStringLiteral("notifications/error"),
            QStringLiteral("server/start"),
            QStringLiteral("server/online"),
            QStringLiteral("server/shutdown"),
        });
    }
    if (qApp)
        qApp->installEventFilter(this);
}

SoundManager::~SoundManager()
{
    stopAll();
    if (qApp)
        qApp->removeEventFilter(this);
}

void SoundManager::stopAll()
{
    if (impl_ && impl_->backend)
        impl_->backend->stopAll();
}

void SoundManager::reload()
{
    impl_->settings = SoundSettings::load();
    if (!impl_->settings.enabled || impl_->settings.muted || impl_->settings.quietMode
        || impl_->settings.pack == QLatin1String("silent")) {
        stopAll();
    }
    emit settingsChanged();
}

void SoundManager::applySettings(const SoundSettings &settings, bool persist)
{
    impl_->settings = settings.validated();
    if (persist)
        impl_->settings.save();
    if (!impl_->settings.enabled || impl_->settings.muted || impl_->settings.quietMode
        || impl_->settings.pack == QLatin1String("silent")) {
        stopAll();
    }
    emit settingsChanged();
}

void SoundManager::resetSettings(bool persist)
{
    if (persist)
        QSettings().remove(QStringLiteral("audio"));
    applySettings(SoundSettings::defaults(), persist);
}

const SoundSettings &SoundManager::currentSettings() const
{
    return impl_->settings;
}

bool SoundManager::available() const
{
    return impl_->backend && impl_->backend->isAvailable();
}

QString SoundManager::backendName() const
{
    return impl_->backend ? impl_->backend->backendName() : QStringLiteral("none");
}

QString SoundManager::lastError() const
{
    return !impl_->lastError.isEmpty() ? impl_->lastError
        : (impl_->backend ? impl_->backend->lastError() : QString{});
}

int SoundManager::activeVoiceCount() const
{
    return impl_->backend ? impl_->backend->activeVoiceCount() : 0;
}

QStringList SoundManager::manifestAssets() const
{
    QStringList list = impl_->manifestAssets.values();
    list.sort();
    return list;
}

ISoundBackend *SoundManager::backend() const
{
    return impl_->backend.get();
}

void SoundManager::feedback(QWidget *widget, const char *effect)
{
    if (!widget || !widget->window()) return;
    if (auto *manager = widget->window()->findChild<SoundManager *>(QString{}, Qt::FindDirectChildrenOnly))
        manager->play(effect);
}

void SoundManager::feedbackEvent(QWidget *widget, SoundEvent event)
{
    if (!widget || !widget->window()) return;
    if (auto *manager = widget->window()->findChild<SoundManager *>(QString{}, Qt::FindDirectChildrenOnly))
        manager->playEvent(event);
}

bool SoundManager::playEvent(SoundEvent event, bool preview, qint64 nowMsOverride)
{
    if (event == SoundEvent::Count) return false;
    const QString assetPath = QString::fromLatin1(soundEventAssetPath(event));
    return playInternal(assetPath,
                        soundEventCategory(event),
                        soundEventPriority(event),
                        preview,
                        soundEventId(event),
                        nowMsOverride);
}

bool SoundManager::play(const char *effect, bool preview, qint64 nowMsOverride)
{
    if (!effect || !*effect)
        return false;
    const QString path = QString::fromLatin1(effect);
    return playInternal(path,
                        legacyPrefixCategory(path),
                        legacyPriority(path),
                        preview,
                        path,
                        nowMsOverride);
}

bool SoundManager::playInternal(const QString &assetPath,
                                SoundCategory category,
                                SoundPriority priority,
                                bool preview,
                                const QString &eventId,
                                qint64 nowMsOverride)
{
    if (assetPath.isEmpty() || !impl_->backend)
        return false;

    const auto &s = impl_->settings;
    if (!s.enabled && !preview) return false;
    if (s.muted && !preview) return false;
    if (s.pack == QLatin1String("silent") && !preview) return false;
    if (s.quietMode && !preview) return false;
    if (!preview && !s.playWhenMinimized && impl_->window && impl_->window->isMinimized())
        return false;

    if (s.quietHours && !preview && s.quietFrom != s.quietTo) {
        const QTime now = QTime::currentTime();
        const bool inWindow = s.quietFrom < s.quietTo
            ? (now >= s.quietFrom && now < s.quietTo)
            : (now >= s.quietFrom || now < s.quietTo);
        if (inWindow) return false;
    }

    QString path = assetPath;
    const auto catIdx = static_cast<size_t>(category);

    if (!preview && !s.categoryEnabled[catIdx])
        return false;

    if (category == SoundCategory::Interface && s.pack != QLatin1String("endstone") && s.pack != QLatin1String("silent")) {
        path = (s.pack == QLatin1String("voxel")) ? QStringLiteral("variants/voxel") : QStringLiteral("variants/minimal");
    }

    if (!impl_->manifestAssets.isEmpty() && !impl_->manifestAssets.contains(path)) {
        impl_->lastError = QStringLiteral("Missing bundled sound asset: %1").arg(path);
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Audio, kLoadFailCode,
                            "A bundled sound asset is missing from manifest.json.");
        return false;
    }

    if (!available()) {
        impl_->lastError = impl_->backend->lastError();
        return false;
    }

    const qreal catVol = preview ? std::max(s.categoryVolume[catIdx], 50) : s.categoryVolume[catIdx];
    const qreal masterVol = preview ? std::max(s.masterVolume, 50) : s.masterVolume;
    qreal effectiveVolume = (masterVol * catVol) / 10000.0;
    if (s.pack == QLatin1String("minimal"))
        effectiveVolume *= 0.65;
    if (effectiveVolume <= 0.0)
        return false;

    const qint64 nowMs = nowMsOverride >= 0 ? nowMsOverride : impl_->clock.elapsed();
    if (!preview) {
        if (category == SoundCategory::Interface && (nowMs - impl_->lastUiMs) < 65)
            return false;
        const int cd = cooldownForPriorityMs(priority);
        const auto lastIt = impl_->lastEventMs.constFind(path);
        if (lastIt != impl_->lastEventMs.cend() && (nowMs - lastIt.value()) < cd)
            return false;
    }

    SoundPlayRequest req;
    req.assetPath = path;
    req.volume = std::clamp(effectiveVolume, 0.0, 1.0);
    req.priority = priority;
    req.preview = preview;
    req.category = category;
    req.eventId = eventId;

    if (!impl_->backend->play(req)) {
        impl_->lastError = impl_->backend->lastError();
        return false;
    }
    impl_->lastError.clear();
    impl_->lastEventMs.insert(path, nowMs);
    if (category == SoundCategory::Interface)
        impl_->lastUiMs = nowMs;
    return true;
}

bool SoundManager::eventFilter(QObject *object, QEvent *event)
{
    if (object == impl_->window && event->type() == QEvent::WindowStateChange
        && impl_->window->isMinimized() && !impl_->settings.playWhenMinimized) {
        stopAll();
    }

    if (!impl_->window || !impl_->settings.enabled || impl_->settings.muted)
        return false;

    const auto type = event->type();
    if (type == QEvent::MouseButtonRelease) {
        auto *btn = qobject_cast<QAbstractButton *>(object);
        auto *me = static_cast<QMouseEvent *>(event);
        if (btn && me->button() == Qt::LeftButton && btn->isEnabled() && btn->isVisible()
            && btn->rect().contains(me->pos()) && btn->window() == impl_->window
            && !btn->objectName().startsWith(QLatin1String("audio"))
            && !btn->property("silentSound").toBool()) {
            if (btn->isCheckable()) {
                // toggled state updates immediately after release for standard controls;
                // reflect the upcoming toggle direction cleanly.
                playEvent(!btn->isChecked() ? SoundEvent::ToggleOn : SoundEvent::ToggleOff);
            } else {
                const QString cls = QString::fromLatin1(btn->metaObject()->className());
                playEvent(cls.contains(QLatin1String("Navigation")) ? SoundEvent::NavSwitch : SoundEvent::UiClickSoft);
            }
        }
    } else if (type == QEvent::Enter && impl_->settings.hoverEnabled) {
        auto *btn = qobject_cast<QAbstractButton *>(object);
        if (btn && btn->isEnabled() && btn->isVisible() && btn->window() == impl_->window
            && !btn->property("silentSound").toBool()) {
            playEvent(SoundEvent::HoverSubtle);
        }
    } else if (type == QEvent::Show || type == QEvent::Hide) {
        auto *dlg = qobject_cast<QDialog *>(object);
        if (dlg && !dlg->testAttribute(Qt::WA_DontShowOnScreen)
            && dlg->windowFlags().testFlag(Qt::Dialog)) {
            if (type == QEvent::Show && dlg->isVisible())
                playEvent(SoundEvent::DialogOpen);
            else if (type == QEvent::Hide)
                playEvent(SoundEvent::DialogClose);
        }
    }
    return false;
}

void SoundManager::toggleMute()
{
    SoundSettings next = impl_->settings;
    next.muted = !next.muted;
    applySettings(next, true);
}

void SoundManager::settings()
{
    QDialog dialog(impl_->window);
    dialog.setObjectName(QStringLiteral("soundSettings"));
    dialogs::DialogTransition::attach(&dialog, dialogs::Profile::Settings);
    dialog.setWindowTitle(tr("Audio and sound effects"));
    dialog.resize(620, 680);
    auto *outer = new QVBoxLayout(&dialog);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto *form = new QWidget(scroll);
    form->setObjectName(QStringLiteral("pageRoot"));
    form->setAttribute(Qt::WA_StyledBackground);
    scroll->setWidget(form);
    outer->addWidget(scroll);

    auto *layout = new QFormLayout(form);
    auto *device = new QLabel(available()
        ? tr("Audio output available (%1)").arg(backendName())
        : tr("Audio output unavailable (%1)").arg(backendName()), form);
    device->setObjectName(QStringLiteral("caption"));
    layout->addRow(device);

    const auto update = [this](const std::function<void(SoundSettings &)> &fn) {
        SoundSettings s = impl_->settings;
        fn(s);
        applySettings(s, true);
    };
    const auto check = [&](const QString &lbl, bool value, const std::function<void(SoundSettings &, bool)> &setter) {
        auto *option = new QCheckBox(lbl, form);
        option->setChecked(value);
        layout->addRow(option);
        connect(option, &QCheckBox::toggled, &dialog, [update, setter](bool checked) {
            update([setter, checked](SoundSettings &s) { setter(s, checked); });
        });
    };

    check(tr("Enable sound effects"), impl_->settings.enabled, [](SoundSettings &s, bool v) { s.enabled = v; });
    check(tr("Mute all sound effects"), impl_->settings.muted, [](SoundSettings &s, bool v) { s.muted = v; });
    check(tr("Play when minimized"), impl_->settings.playWhenMinimized, [](SoundSettings &s, bool v) { s.playWhenMinimized = v; });
    check(tr("Do not disturb (quiet mode)"), impl_->settings.quietMode, [](SoundSettings &s, bool v) { s.quietMode = v; });
    check(tr("Play hover sounds (subtle)"), impl_->settings.hoverEnabled, [](SoundSettings &s, bool v) { s.hoverEnabled = v; });
    check(tr("Quiet hours"), impl_->settings.quietHours, [](SoundSettings &s, bool v) { s.quietHours = v; });

    auto *hours = new QHBoxLayout;
    auto *from = new QTimeEdit(impl_->settings.quietFrom, form);
    auto *to = new QTimeEdit(impl_->settings.quietTo, form);
    hours->addWidget(from);
    hours->addWidget(new QLabel(tr("to"), form));
    hours->addWidget(to);
    layout->addRow(tr("Quiet hours schedule"), hours);
    connect(from, &QTimeEdit::timeChanged, &dialog, [update](const QTime &t) { update([t](SoundSettings &s) { s.quietFrom = t; }); });
    connect(to, &QTimeEdit::timeChanged, &dialog, [update](const QTime &t) { update([t](SoundSettings &s) { s.quietTo = t; }); });

    auto *packs = new QComboBox(form);
    packs->addItem(tr("Endstone"), QStringLiteral("endstone"));
    packs->addItem(tr("Minimal"), QStringLiteral("minimal"));
    packs->addItem(tr("Voxel"), QStringLiteral("voxel"));
    packs->addItem(tr("Silent"), QStringLiteral("silent"));
    packs->setCurrentIndex(qMax(0, packs->findData(impl_->settings.pack)));
    layout->addRow(tr("Sound pack"), packs);
    connect(packs, &QComboBox::currentIndexChanged, &dialog, [update, packs](int i) {
        update([p = packs->itemData(i).toString()](SoundSettings &s) { s.pack = p; });
    });

    auto *masterRow = new QHBoxLayout;
    auto *masterSlider = new QSlider(Qt::Horizontal, form);
    masterSlider->setRange(0, 100);
    masterSlider->setValue(impl_->settings.masterVolume);
    auto *masterPreview = new QPushButton(tr("Preview"), form);
    masterRow->addWidget(masterSlider, 1);
    masterRow->addWidget(masterPreview);
    layout->addRow(tr("Master volume"), masterRow);
    connect(masterSlider, &QSlider::valueChanged, &dialog, [update](int v) { update([v](SoundSettings &s) { s.masterVolume = v; }); });
    connect(masterPreview, &QPushButton::clicked, &dialog, [this] { play("notifications/notice", true); });

    for (size_t i = 0; i < kCategoryMeta.size(); ++i) {
        auto *row = new QHBoxLayout;
        auto *en = new QCheckBox(form);
        en->setChecked(impl_->settings.categoryEnabled[i]);
        auto *sl = new QSlider(Qt::Horizontal, form);
        sl->setRange(0, 100);
        sl->setValue(impl_->settings.categoryVolume[i]);
        auto *pv = new QPushButton(tr("Preview"), form);
        row->addWidget(en);
        row->addWidget(sl, 1);
        row->addWidget(pv);
        layout->addRow(tr(kCategoryMeta[i].label), row);
        connect(en, &QCheckBox::toggled, &dialog, [update, i](bool v) { update([i, v](SoundSettings &s) { s.categoryEnabled[i] = v; }); });
        connect(sl, &QSlider::valueChanged, &dialog, [update, i](int v) { update([i, v](SoundSettings &s) { s.categoryVolume[i] = v; }); });
        const char *sample = kCategoryMeta[i].preview;
        connect(pv, &QPushButton::clicked, &dialog, [this, sample] { play(sample, true); });
    }

    auto *reset = new QPushButton(tr("Restore audio defaults"), form);
    layout->addRow(reset);
    connect(reset, &QPushButton::clicked, &dialog, [this, &dialog] {
        resetSettings(true);
        dialog.accept();
        QTimer::singleShot(0, this, &SoundManager::settings);
    });

    auto *close = new QPushButton(tr("Done"), &dialog);
    outer->addWidget(close, 0, Qt::AlignRight);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    controls::enhanceTree(&dialog, Theme::makeFromSettings(QSettings().value(QStringLiteral("appearance/light"), false).toBool()));
    dialog.exec();
}
