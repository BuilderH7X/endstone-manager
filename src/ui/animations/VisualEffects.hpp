#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QList>
#include <QPointF>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <array>

/**
 * @brief 25 distinct, click-safe (WA_TransparentForMouseEvents), reduced-motion-aware
 *        native Qt QPainter visual effects rendered in a single pooled overlay.
 *
 * Zero idle CPU: the shared 60 fps timer runs only while active effects exist and stops
 * immediately when empty, hidden, or minimized. Hard-capped at 8 simultaneous effects.
 */
enum class VfxKind {
    ClickRipple = 0,
    ServerLaunchBurst,
    ServerOnlineHalo,
    ServerRestartArc,
    ServerStopImplosion,
    ServerCrashShockwave,
    BackupConfetti,
    BackupVerifyCheck,
    BackupRestoreWave,
    CompanionLinkBeam,
    CompanionDropPulse,
    PlayerJoinSpark,
    PlayerLeaveFade,
    TabSwitchSweep,
    PageArrivalGlow,
    ThemeCrossfade,
    AccentBloom,
    AddonInstallPop,
    CompatScanRadar,
    CompatCleanShield,
    AlertCriticalPing,
    CopyFlash,
    SaveShimmer,
    UpdateReadySparkles,
    CommandPaletteAura,
    Count
};

QString vfxKindId(VfxKind kind);
QString vfxKindLabel(VfxKind kind);
int vfxKindDefaultDurationMs(VfxKind kind);

class VfxOverlay final : public QWidget {
public:
    explicit VfxOverlay(QWidget *parent);

    void trigger(VfxKind kind, const QPoint &anchorInParent = {}, const QColor &color = {}, const QString &label = {});
    void clearAll();
    int activeCount() const { return static_cast<int>(effects_.size()); }
    static QList<VfxKind> allKinds();

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    struct Particle {
        double angle = 0.0;
        double speed = 0.0;
        double size = 3.0;
        double phase = 0.0;
        double spin = 0.0;
    };

    struct ActiveEffect {
        VfxKind kind = VfxKind::ClickRipple;
        QPointF anchor;
        QColor color;
        QString label;
        qint64 startMs = 0;
        int durationMs = 450;
        int seed = 0;
        std::array<Particle, 24> particles{};
        int particleCount = 0;
    };

    void step();
    void paintEffect(QPainter &p, const ActiveEffect &fx, double t) const;
    void syncGeometry();

    QElapsedTimer clock_;
    QTimer frameTimer_;
    QList<ActiveEffect> effects_;
    int nextSeed_ = 1;
};
