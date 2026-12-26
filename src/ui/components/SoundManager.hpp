#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTime>

#include <array>
#include <memory>

class QWidget;

enum class SoundCategory {
    Interface,
    Navigation,
    Dialogs,
    Success,
    WarningsErrors,
    ServerLifecycle,
    Alerts,
    BackgroundOps,
    Compatibility,
    Players,
    Count
};

enum class SoundPriority {
    Low,
    Normal,
    High,
    Critical
};

enum class SoundEvent {
    UiClick,
    UiClickSoft,
    HoverSubtle,
    ToggleOn,
    ToggleOff,
    Expand,
    Collapse,
    Copy,
    InvalidInput,
    NavSwitch,
    TabSwitch,
    DialogOpen,
    DialogClose,
    DialogAccept,
    DialogCancel,
    ConfigSaved,
    ContentInstall,
    ContentRemove,
    CompatScanStart,
    CompatScanClean,
    CompatScanWarning,
    CompatScanCritical,
    FileChanged,
    FileSaved,
    ArchiveProcessed,
    WorldSwitch,
    ServerStart,
    ServerProgress,
    ServerOnline,
    ServerRestart,
    ServerShutdown,
    ServerOffline,
    ServerCrash,
    ServerFailure,
    ServerRecovery,
    CompanionConnected,
    CompanionDisconnected,
    PlayerJoin,
    PlayerLeave,
    PlayerModeration,
    BackupStart,
    BackupCompleted,
    BackupVerified,
    BackupFailed,
    BackupRestore,
    TaskStarted,
    AlertInfo,
    AlertSuccess,
    AlertWarning,
    AlertError,
    AlertCritical,
    AlertRecovery,
    AlertPerformance,
    WorldPrepStart,
    WorldPrepPause,
    WorldPrepComplete,
    UpdateAvailable,
    Count
};

QString soundCategoryKey(SoundCategory category);
QString soundCategoryLabel(SoundCategory category);
QString soundCategoryPreviewAsset(SoundCategory category);
SoundCategory soundEventCategory(SoundEvent event);
SoundPriority soundEventPriority(SoundEvent event);
const char *soundEventAssetPath(SoundEvent event);
QString soundEventId(SoundEvent event);

struct SoundSettings {
    static constexpr int kSchemaVersion = 4;

    int schemaVersion = kSchemaVersion;
    bool enabled = true;
    bool muted = false;
    int masterVolume = 55;
    bool playWhenMinimized = false;
    bool quietMode = false;
    bool quietHours = false;
    QTime quietFrom{22, 0};
    QTime quietTo{8, 0};
    bool hoverEnabled = false;
    QString pack = QStringLiteral("endstone");

    std::array<bool, static_cast<size_t>(SoundCategory::Count)> categoryEnabled{};
    std::array<int, static_cast<size_t>(SoundCategory::Count)> categoryVolume{};

    static SoundSettings defaults();
    SoundSettings validated() const;
    static SoundSettings load();
    void save() const;
};

struct SoundPlayRequest {
    QString assetPath;
    qreal volume = 0.5;
    SoundPriority priority = SoundPriority::Normal;
    bool preview = false;
    SoundCategory category = SoundCategory::Interface;
    QString eventId;
};

class ISoundBackend {
public:
    virtual ~ISoundBackend() = default;
    virtual QString backendName() const = 0;
    virtual bool isAvailable() const = 0;
    virtual int activeVoiceCount() const = 0;
    virtual bool play(const SoundPlayRequest &request) = 0;
    virtual void stopAll() = 0;
    virtual void preload(const QStringList &assetPaths) = 0;
    virtual QString lastError() const = 0;
};

/**
 * @brief Deterministic mock audio backend for Stage 7 automated testing.
 */
class MockSoundBackend final : public ISoundBackend {
public:
    QString backendName() const override { return QStringLiteral("mock"); }
    bool isAvailable() const override { return available_; }
    int activeVoiceCount() const override { return simulatedActiveVoices_; }
    bool play(const SoundPlayRequest &request) override;
    void stopAll() override;
    void preload(const QStringList &assetPaths) override;
    QString lastError() const override { return lastError_; }

    void setAvailable(bool available) { available_ = available; }
    void setShouldFail(bool fail, const QString &error = QStringLiteral("Simulated audio backend failure"))
    {
        shouldFail_ = fail;
        lastError_ = fail ? error : QString{};
    }
    void setActiveVoiceCount(int count) { simulatedActiveVoices_ = count; }
    void setActiveCriticalVoiceCount(int count) { simulatedCriticalVoices_ = count; }
    void setKnownAssets(const QStringList &assets) { knownAssets_ = assets; checkAssets_ = true; }

    const QList<SoundPlayRequest> &played() const { return played_; }
    int stopAllCount() const { return stopAllCount_; }
    int activeCriticalVoiceCount() const { return simulatedCriticalVoices_; }
    const QStringList &preloaded() const { return preloaded_; }
    void clear();

private:
    bool available_ = true;
    bool shouldFail_ = false;
    bool checkAssets_ = false;
    int simulatedActiveVoices_ = 0;
    int simulatedCriticalVoices_ = 0;
    int stopAllCount_ = 0;
    QString lastError_;
    QStringList knownAssets_;
    QStringList preloaded_;
    QList<SoundPlayRequest> played_;
};

/**
 * @brief Centralized, non-blocking application-wide sound effects manager.
 *
 * Preserves legacy play(const char*, bool), feedback(QWidget*, const char*),
 * settings(), reload(), toggleMute(), and available() APIs while adding typed
 * events, injectable backends, bounded cache, priority/cooldown policy, and
 * versioned settings persistence.
 */
class SoundManager final : public QObject {
    Q_OBJECT
public:
    explicit SoundManager(QWidget *window, std::unique_ptr<ISoundBackend> customBackend = nullptr);
    ~SoundManager() override;

    bool play(const char *effect, bool preview = false, qint64 nowMsOverride = -1);
    bool playEvent(SoundEvent event, bool preview = false, qint64 nowMsOverride = -1);
    static void feedback(QWidget *widget, const char *effect);
    static void feedbackEvent(QWidget *widget, SoundEvent event);

    void settings();
    void reload();
    void applySettings(const SoundSettings &settings, bool persist = true);
    void resetSettings(bool persist = true);
    const SoundSettings &currentSettings() const;

    void toggleMute();
    bool available() const;
    QString backendName() const;
    QString lastError() const;
    int activeVoiceCount() const;
    QStringList manifestAssets() const;
    ISoundBackend *backend() const;

    void stopAll();

signals:
    void settingsChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    bool playInternal(const QString &assetPath,
                      SoundCategory category,
                      SoundPriority priority,
                      bool preview,
                      const QString &eventId,
                      qint64 nowMsOverride);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};
