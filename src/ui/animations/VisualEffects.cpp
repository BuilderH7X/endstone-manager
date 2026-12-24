#include "ui/animations/VisualEffects.hpp"

#include "ui/animations/MotionController.hpp"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr int kMaxConcurrentEffects = 8;

struct VfxMeta {
    VfxKind kind;
    const char *id;
    const char *label;
    int durationMs;
    int particles;
};

constexpr std::array<VfxMeta, static_cast<size_t>(VfxKind::Count)> kMeta{{
    {VfxKind::ClickRipple,          "click-ripple",          "Button Click Ripple",          320,  0},
    {VfxKind::ServerLaunchBurst,    "server-launch-burst",   "Server Launch Ember Burst",    720, 20},
    {VfxKind::ServerOnlineHalo,     "server-online-halo",    "Server Online Dual Halo",      820, 12},
    {VfxKind::ServerRestartArc,     "server-restart-arc",    "Server Restart Orbit Arc",     760, 10},
    {VfxKind::ServerStopImplosion,  "server-stop-implosion", "Server Stop Implosion",        580, 16},
    {VfxKind::ServerCrashShockwave, "server-crash-shockwave","Server Crash Shockwave",       780, 18},
    {VfxKind::BackupConfetti,       "backup-confetti",       "Backup Voxel Confetti",        900, 24},
    {VfxKind::BackupVerifyCheck,    "backup-verify-check",   "Backup Verify Check Ring",     680,  8},
    {VfxKind::BackupRestoreWave,    "backup-restore-wave",   "Backup Restore Wave",          760, 12},
    {VfxKind::CompanionLinkBeam,    "companion-link-beam",   "Companion Link Spark Beam",    620, 14},
    {VfxKind::CompanionDropPulse,   "companion-drop-pulse",  "Companion Disconnect Pulse",   620,  8},
    {VfxKind::PlayerJoinSpark,      "player-join-spark",     "Player Join Rising Sparks",    640, 12},
    {VfxKind::PlayerLeaveFade,      "player-leave-fade",     "Player Leave Drift Fade",      580, 10},
    {VfxKind::TabSwitchSweep,       "tab-switch-sweep",      "Tab Switch Highlight Sweep",   340,  0},
    {VfxKind::PageArrivalGlow,      "page-arrival-glow",     "Page Arrival Accent Glow",     460,  0},
    {VfxKind::ThemeCrossfade,       "theme-crossfade",       "Theme Toggle Radial Wash",     520,  0},
    {VfxKind::AccentBloom,          "accent-bloom",          "Accent Change Ripple Bloom",   620, 14},
    {VfxKind::AddonInstallPop,      "addon-install-pop",     "Add-on Install Voxel Pop",     760, 20},
    {VfxKind::CompatScanRadar,      "compat-scan-radar",     "Compatibility Scan Radar",     820,  0},
    {VfxKind::CompatCleanShield,    "compat-clean-shield",   "Compatibility Clean Shield",   700, 12},
    {VfxKind::AlertCriticalPing,    "alert-critical-ping",   "Critical Alert Beacon Ping",   860,  0},
    {VfxKind::CopyFlash,            "copy-flash",            "Clipboard Copy Flash",         380,  8},
    {VfxKind::SaveShimmer,          "save-shimmer",          "Save Gloss Diagonal Shimmer",  480,  6},
    {VfxKind::UpdateReadySparkles,  "update-ready-sparkles", "Update Available Sparkles",    920, 22},
    {VfxKind::CommandPaletteAura,   "command-palette-aura",  "Command Palette Focus Aura",   420,  0},
}};

const VfxMeta &metaFor(VfxKind kind)
{
    const auto idx = static_cast<size_t>(kind);
    return idx < kMeta.size() ? kMeta[idx] : kMeta[0];
}

double easeOutCubic(double t)
{
    const double u = 1.0 - std::clamp(t, 0.0, 1.0);
    return 1.0 - u * u * u;
}

double easeOutQuint(double t)
{
    const double u = 1.0 - std::clamp(t, 0.0, 1.0);
    return 1.0 - u * u * u * u * u;
}

} // namespace

QString vfxKindId(VfxKind kind)
{
    return QString::fromLatin1(metaFor(kind).id);
}

QString vfxKindLabel(VfxKind kind)
{
    return QString::fromLatin1(metaFor(kind).label);
}

int vfxKindDefaultDurationMs(VfxKind kind)
{
    return metaFor(kind).durationMs;
}

QList<VfxKind> VfxOverlay::allKinds()
{
    QList<VfxKind> out;
    out.reserve(static_cast<qsizetype>(VfxKind::Count));
    for (const auto &m : kMeta)
        out.append(m.kind);
    return out;
}

VfxOverlay::VfxOverlay(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("vfxOverlay"));
    // Guaranteed click-through: never steals or blocks mouse/keyboard events.
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);
    clock_.start();
    frameTimer_.setInterval(16);
    frameTimer_.setTimerType(Qt::PreciseTimer);
    connect(&frameTimer_, &QTimer::timeout, this, &VfxOverlay::step);
    hide();
}

void VfxOverlay::syncGeometry()
{
    if (QWidget *p = parentWidget()) {
        if (geometry() != p->rect())
            setGeometry(p->rect());
    }
}

void VfxOverlay::trigger(VfxKind kind, const QPoint &anchorInParent, const QColor &color, const QString &label)
{
    QWidget *p = parentWidget();
    if (!p || !p->isVisible() || !window() || window()->isMinimized() || kind == VfxKind::Count)
        return;

    const auto quality = MotionController::instance().effectiveQuality();
    if (quality == MotionQuality::Off)
        return;

    const auto &meta = metaFor(kind);
    const int baseMs = meta.durationMs;
    const int effMs = (quality == MotionQuality::Reduced) ? qMax(140, baseMs / 2) : baseMs;

    syncGeometry();
    ActiveEffect fx;
    fx.kind = kind;
    fx.anchor = anchorInParent.isNull() ? QPointF(width() * 0.5, height() * 0.5) : QPointF(anchorInParent);
    fx.color = color.isValid() ? color : QColor(QStringLiteral("#8B5CF6"));
    fx.label = label;
    fx.startMs = clock_.elapsed();
    fx.durationMs = effMs;
    fx.seed = nextSeed_++;

    const int maxParts = (quality == MotionQuality::Reduced) ? qMin(6, meta.particles) : meta.particles;
    fx.particleCount = std::clamp(maxParts, 0, static_cast<int>(fx.particles.size()));
    auto *rng = QRandomGenerator::global();
    for (int i = 0; i < fx.particleCount; ++i) {
        const double baseAngle = (static_cast<double>(i) / qMax(1, fx.particleCount)) * 2.0 * std::numbers::pi;
        fx.particles[static_cast<size_t>(i)] = {
            baseAngle + (rng->generateDouble() - 0.5) * 0.45,
            35.0 + rng->generateDouble() * 80.0,
            2.5 + rng->generateDouble() * 4.0,
            rng->generateDouble(),
            (rng->generateDouble() - 0.5) * 6.0
        };
    }

    while (effects_.size() >= kMaxConcurrentEffects)
        effects_.removeFirst();
    effects_.append(fx);

    raise();
    show();
    if (!frameTimer_.isActive())
        frameTimer_.start();
    update();
}

void VfxOverlay::clearAll()
{
    effects_.clear();
    frameTimer_.stop();
    hide();
}

void VfxOverlay::hideEvent(QHideEvent *event)
{
    effects_.clear();
    frameTimer_.stop();
    QWidget::hideEvent(event);
}

void VfxOverlay::step()
{
    if (!parentWidget() || !parentWidget()->isVisible() || !window() || window()->isMinimized()) {
        clearAll();
        return;
    }
    syncGeometry();
    const qint64 now = clock_.elapsed();
    for (qsizetype i = effects_.size() - 1; i >= 0; --i) {
        if (now - effects_[i].startMs >= effects_[i].durationMs)
            effects_.removeAt(i);
    }
    if (effects_.isEmpty()) {
        frameTimer_.stop();
        hide();
        return;
    }
    update();
}

void VfxOverlay::paintEvent(QPaintEvent *)
{
    if (effects_.isEmpty())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qint64 now = clock_.elapsed();
    for (const auto &fx : effects_) {
        const double t = std::clamp(static_cast<double>(now - fx.startMs) / qMax(1, fx.durationMs), 0.0, 1.0);
        paintEffect(p, fx, t);
    }
}

void VfxOverlay::paintEffect(QPainter &p, const ActiveEffect &fx, double t) const
{
    const double e = easeOutCubic(t);
    const double e5 = easeOutQuint(t);
    const double fade = 1.0 - t;
    const QPointF c = fx.anchor;
    QColor col = fx.color;

    auto drawRing = [&](double radius, double thickness, double alpha, const QColor &rc) {
        if (alpha <= 0.01 || radius <= 0.5)
            return;
        QColor ring = rc;
        ring.setAlphaF(static_cast<float>(std::clamp(alpha, 0.0, 1.0)));
        p.setPen(QPen(ring, thickness, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, radius, radius);
    };

    auto drawParticles = [&](bool inward, bool upward, bool voxelRect, double spreadScale = 1.0) {
        p.setPen(Qt::NoPen);
        for (int i = 0; i < fx.particleCount; ++i) {
            const auto &pt = fx.particles[static_cast<size_t>(i)];
            const double dist = (inward ? (1.0 - e) : e) * pt.speed * spreadScale;
            double dx = std::cos(pt.angle) * dist;
            double dy = std::sin(pt.angle) * dist;
            if (upward) {
                dy = -std::abs(pt.speed) * e * 1.15 - pt.phase * 14.0 * e;
                dx *= 0.55;
            }
            QColor pc = col;
            if (fx.kind == VfxKind::BackupConfetti || fx.kind == VfxKind::AddonInstallPop) {
                const QColor palette[] = {col, QColor("#10B981"), QColor("#3B82F6"), QColor("#F59E0B"), QColor("#A855F7")};
                pc = palette[i % 5];
            }
            pc.setAlphaF(static_cast<float>(std::clamp(fade * (0.55 + 0.45 * pt.phase), 0.0, 1.0)));
            p.setBrush(pc);
            const double sz = pt.size * (1.0 - 0.35 * t);
            p.save();
            p.translate(c.x() + dx, c.y() + dy);
            if (voxelRect) {
                p.rotate(pt.spin * t * 90.0);
                p.drawRoundedRect(QRectF(-sz * 0.5, -sz * 0.5, sz, sz), 1.2, 1.2);
            } else {
                p.drawEllipse(QPointF(0, 0), sz * 0.55, sz * 0.55);
            }
            p.restore();
        }
    };

    switch (fx.kind) {
    case VfxKind::ClickRipple:
        drawRing(8.0 + e * 42.0, 2.0 * fade + 0.5, fade * 0.65, col);
        break;
    case VfxKind::ServerLaunchBurst:
        drawRing(10.0 + e * 48.0, 2.2, fade * 0.7, col);
        drawParticles(false, true, true, 1.0);
        break;
    case VfxKind::ServerOnlineHalo:
        drawRing(14.0 + e5 * 78.0, 2.8 * fade + 0.8, fade * 0.85, col);
        drawRing(8.0 + e * 50.0, 1.6, std::clamp((1.0 - t * 1.15) * 0.7, 0.0, 1.0), col.lighter(130));
        drawParticles(false, false, false, 0.85);
        break;
    case VfxKind::ServerRestartArc: {
        QColor arcCol = col;
        arcCol.setAlphaF(static_cast<float>(fade * 0.9));
        p.setPen(QPen(arcCol, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        const double r = 24.0 + e * 22.0;
        const QRectF box(c.x() - r, c.y() - r, r * 2.0, r * 2.0);
        const int startDeg = static_cast<int>(t * 360.0 * 16.0);
        p.drawArc(box, startDeg, 110 * 16);
        p.drawArc(box, startDeg + 180 * 16, 110 * 16);
        drawParticles(false, false, false, 0.7);
        break;
    }
    case VfxKind::ServerStopImplosion:
        drawRing((1.0 - e) * 56.0 + 4.0, 2.0, fade * 0.75, col);
        drawParticles(true, false, true, 0.9);
        break;
    case VfxKind::ServerCrashShockwave:
        drawRing(12.0 + e5 * 95.0, 4.0 * fade + 1.0, fade * 0.9, col);
        drawRing(6.0 + e * 62.0, 2.0, fade * 0.6, QColor("#F97316"));
        drawParticles(false, false, true, 1.25);
        break;
    case VfxKind::BackupConfetti:
        drawRing(10.0 + e * 44.0, 1.8, fade * 0.5, col);
        drawParticles(false, false, true, 1.15);
        break;
    case VfxKind::BackupVerifyCheck: {
        drawRing(12.0 + e * 38.0, 2.4, fade * 0.8, col);
        QColor chk = col.lighter(120);
        chk.setAlphaF(static_cast<float>(fade * 0.95));
        p.setPen(QPen(chk, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        const double sc = 0.6 + e5 * 0.6;
        QPainterPath path;
        path.moveTo(c + QPointF(-10 * sc, 1 * sc));
        path.lineTo(c + QPointF(-3 * sc, 8 * sc));
        path.lineTo(c + QPointF(11 * sc, -7 * sc));
        p.drawPath(path);
        break;
    }
    case VfxKind::BackupRestoreWave: {
        const double bandY = c.y();
        const double bandW = qMax(80.0, width() * 0.65 * e);
        const double leftX = c.x() - bandW * 0.5;
        QLinearGradient g(leftX, bandY, leftX + bandW, bandY);
        QColor c0 = col; c0.setAlphaF(0.0f);
        QColor c1 = col; c1.setAlphaF(static_cast<float>(fade * 0.55));
        g.setColorAt(0.0, c0); g.setColorAt(0.5, c1); g.setColorAt(1.0, c0);
        p.fillRect(QRectF(leftX, bandY - 2.0, bandW, 4.0), g);
        drawParticles(false, true, false, 0.8);
        break;
    }
    case VfxKind::CompanionLinkBeam: {
        const double span = (1.0 - e) * 70.0;
        QColor beam = col;
        beam.setAlphaF(static_cast<float>(fade * 0.85));
        p.setPen(QPen(beam, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c - QPointF(span, 0), c + QPointF(span, 0));
        drawRing(6.0 + e * 32.0, 2.0, fade * 0.75, col.lighter(125));
        drawParticles(true, false, false, 0.75);
        break;
    }
    case VfxKind::CompanionDropPulse:
        drawRing(10.0 + e * 48.0, 2.0, fade * 0.7, col);
        drawParticles(false, false, false, 0.65);
        break;
    case VfxKind::PlayerJoinSpark:
        drawParticles(false, true, false, 0.75);
        drawRing(6.0 + e * 24.0, 1.4, fade * 0.55, col);
        break;
    case VfxKind::PlayerLeaveFade:
        drawParticles(false, false, false, 0.8);
        break;
    case VfxKind::TabSwitchSweep: {
        const double sx = c.x() - 75.0 + e * 150.0;
        QLinearGradient g(sx - 40.0, c.y(), sx + 40.0, c.y());
        QColor clear = col; clear.setAlphaF(0.0f);
        QColor mid = col; mid.setAlphaF(static_cast<float>(fade * 0.42));
        g.setColorAt(0.0, clear); g.setColorAt(0.5, mid); g.setColorAt(1.0, clear);
        p.fillRect(QRectF(sx - 40.0, c.y() - 12.0, 80.0, 24.0), g);
        break;
    }
    case VfxKind::PageArrivalGlow: {
        const double topY = std::clamp(c.y(), 0.0, static_cast<double>(qMax(0, height() - 24)));
        const double glowH = qMin(88.0, static_cast<double>(height()) - topY);
        const double halfW = qMin(static_cast<double>(width()) * 0.48, 460.0);
        // Softly feathered radial top wash (no sharp left/right rectangular edge).
        QRadialGradient rg(QPointF(c.x(), topY), qMax(80.0, halfW), QPointF(c.x(), topY));
        QColor inner = col; inner.setAlphaF(static_cast<float>(fade * 0.22));
        QColor outer = col; outer.setAlphaF(0.0f);
        rg.setColorAt(0.0, inner);
        rg.setColorAt(1.0, outer);
        p.fillRect(QRectF(std::max(0.0, c.x() - halfW), topY, halfW * 2.0, glowH), rg);
        break;
    }
    case VfxKind::ThemeCrossfade: {
        const double maxR = std::hypot(width(), height()) * 0.75;
        QRadialGradient rg(c, qMax(1.0, maxR * e5));
        QColor inner = col; inner.setAlphaF(static_cast<float>(fade * 0.14));
        QColor outer = col; outer.setAlphaF(0.0f);
        rg.setColorAt(0.0, inner); rg.setColorAt(1.0, outer);
        p.fillRect(rect(), rg);
        break;
    }
    case VfxKind::AccentBloom:
        drawRing(16.0 + e5 * 140.0, 3.0 * fade + 1.0, fade * 0.7, col);
        drawParticles(false, false, false, 1.15);
        break;
    case VfxKind::AddonInstallPop:
        drawRing(10.0 + e * 54.0, 2.4, fade * 0.85, col);
        drawParticles(false, false, true, 1.05);
        break;
    case VfxKind::CompatScanRadar:
        drawRing(18.0 + e * 90.0, 2.0, fade * 0.75, col);
        drawRing(8.0 + e * 48.0, 1.2, fade * 0.45, col.lighter(130));
        break;
    case VfxKind::CompatCleanShield: {
        drawRing(12.0 + e * 42.0, 2.4, fade * 0.85, col);
        QColor sh = col.lighter(120);
        sh.setAlphaF(static_cast<float>(fade * 0.9));
        p.setPen(QPen(sh, 2.2));
        p.setBrush(Qt::NoBrush);
        const double s = 0.85 + e * 0.35;
        QPainterPath shield;
        shield.moveTo(c + QPointF(0, -14 * s));
        shield.lineTo(c + QPointF(12 * s, -8 * s));
        shield.lineTo(c + QPointF(10 * s, 5 * s));
        shield.lineTo(c + QPointF(0, 14 * s));
        shield.lineTo(c + QPointF(-10 * s, 5 * s));
        shield.lineTo(c + QPointF(-12 * s, -8 * s));
        shield.closeSubpath();
        p.drawPath(shield);
        break;
    }
    case VfxKind::AlertCriticalPing:
        drawRing(10.0 + e * 72.0, 3.0 * fade + 1.0, fade * 0.95, col);
        if (t > 0.25)
            drawRing(6.0 + (t - 0.25) * 60.0, 1.8, fade * 0.75, col);
        break;
    case VfxKind::CopyFlash:
        drawRing(5.0 + e * 22.0, 1.6, fade * 0.75, col);
        drawParticles(false, false, true, 0.45);
        break;
    case VfxKind::SaveShimmer: {
        const double offset = (e * 2.0 - 0.5) * 260.0;
        QLinearGradient g(c.x() + offset - 60, c.y() - 30, c.x() + offset + 60, c.y() + 30);
        QColor clear = col; clear.setAlphaF(0.0f);
        QColor mid = col; mid.setAlphaF(static_cast<float>(fade * 0.45));
        g.setColorAt(0.0, clear); g.setColorAt(0.5, mid); g.setColorAt(1.0, clear);
        p.fillRect(QRectF(c.x() - 150, c.y() - 28, 300, 56), g);
        drawParticles(false, true, true, 0.55);
        break;
    }
    case VfxKind::UpdateReadySparkles:
        drawRing(12.0 + e * 56.0, 2.0, fade * 0.75, col);
        drawParticles(false, true, false, 1.25);
        break;
    case VfxKind::CommandPaletteAura: {
        // Soft diffused radial focus halo behind the Command Palette (never a detached wireframe border).
        const double r = qMin(360.0 + e5 * 45.0, qMax(width(), height()) * 0.45);
        QRadialGradient rg(c, qMax(80.0, r));
        QColor inner = col; inner.setAlphaF(static_cast<float>(fade * 0.16));
        QColor mid = col; mid.setAlphaF(static_cast<float>(fade * 0.06));
        QColor outer = col; outer.setAlphaF(0.0f);
        rg.setColorAt(0.0, inner);
        rg.setColorAt(0.55, mid);
        rg.setColorAt(1.0, outer);
        p.fillRect(QRectF(c.x() - r, c.y() - r, r * 2.0, r * 2.0), rg);
        break;
    }
    case VfxKind::Count:
        break;
    }
}
