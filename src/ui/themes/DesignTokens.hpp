#pragma once

#include <QColor>
#include <QEasingCurve>
#include <QPointF>
#include <QString>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace design {

namespace spacing {
inline constexpr int xs = 4;
inline constexpr int sm = 8;
inline constexpr int md = 12;
inline constexpr int lg = 16;
inline constexpr int xl = 20;
inline constexpr int xxl = 28;
inline constexpr int pageMargin = 24;
inline constexpr int cardPadding = 16;
inline constexpr int sectionGap = 18;
} // namespace spacing

namespace radius {
inline constexpr int xs = 4;
inline constexpr int sm = 6;
inline constexpr int md = 8;
inline constexpr int lg = 12;
inline constexpr int xl = 14;
inline constexpr int pill = 999;
inline constexpr double indicator = 1.5; // Fluent-Qt 3px capsule indicator
} // namespace radius

namespace icons {
inline constexpr int xs = 14;
inline constexpr int sm = 16;
inline constexpr int md = 18;
inline constexpr int lg = 22;
inline constexpr int xl = 28;
inline constexpr int cacheCapacity = 512;
} // namespace icons

namespace typography {
inline constexpr int weightRegular = 400;
inline constexpr int weightMedium = 500;
inline constexpr int weightSemibold = 600;
inline constexpr int weightBold = 700;
inline constexpr int weightExtraBold = 800;

inline constexpr int defaultBaseSize = 13;
inline constexpr int minBaseSize = 11;
inline constexpr int maxBaseSize = 18;
inline constexpr int defaultConsoleSize = 12;
inline constexpr int minConsoleSize = 8;
inline constexpr int maxConsoleSize = 28;
inline constexpr double defaultHeadingScale = 1.0;
inline constexpr double minHeadingScale = 0.85;
inline constexpr double maxHeadingScale = 1.35;
inline constexpr double defaultLetterSpacing = 0.0;
inline constexpr double minLetterSpacing = -0.5;
inline constexpr double maxLetterSpacing = 2.0;

inline constexpr const char *defaultAppFamily = "Poppins";
inline constexpr const char *defaultConsoleFamily = "JetBrains Mono";
inline constexpr const char *arabicFallbackFamily = "Noto Sans Arabic";
inline constexpr const char *latinFallbackFamily = "Noto Sans";
} // namespace typography

namespace components {
inline constexpr int buttonHeight = 36;
inline constexpr int buttonHeightCompact = 30;
inline constexpr int inputHeight = 34;
inline constexpr int sidebarExpandedWidth = 220;
inline constexpr int sidebarCollapsedWidth = 62;
inline constexpr int sidebarRowHeight = 35;
inline constexpr int cardBorderWidth = 1;
inline constexpr double focusRingWidth = 1.5;
inline constexpr int elevationAlphaDark = 70;
inline constexpr int elevationAlphaLight = 28;
} // namespace components

namespace motion {
// Fluent-Qt calibrated durations (adapted under MIT License)
inline constexpr int fastMs = 150;
inline constexpr int normalMs = 250;
inline constexpr int slowMs = 400;
inline constexpr int verySlowMs = 700;

inline constexpr int hoverMs = 190;
inline constexpr int pressMs = 140;
inline constexpr int rippleMs = 340;
inline constexpr int toggleMs = 280;
inline constexpr int tabIndicatorMs = 320;
inline constexpr int pageTransitionMs = 360;
inline constexpr int sidebarWidthMs = 320;
inline constexpr int sidebarIndicatorMs = 300;
inline constexpr int expandableMs = 280;
inline constexpr int dialogOpenMs = 320;
inline constexpr int toastMs = 300;
inline constexpr int counterMs = 340;
inline constexpr int graphMs = 320;
inline constexpr int skeletonPulseMs = 1350;
inline constexpr int statusPulseMs = 1600;
inline constexpr int progressMs = 280;
inline constexpr int cardEntranceMs = 420;
inline constexpr int cardEntranceStaggerMs = 48;
inline constexpr int maxCardEntranceStaggerItems = 12;

inline constexpr QEasingCurve::Type standardEase = QEasingCurve::OutCubic;
inline constexpr QEasingCurve::Type emphasisEase = QEasingCurve::OutQuint;
inline constexpr QEasingCurve::Type exitEase = QEasingCurve::InQuint;

inline QEasingCurve leviEase()
{
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment(QPointF(0.16, 1.0), QPointF(0.3, 1.0), QPointF(1.0, 1.0));
    return curve;
}

inline QEasingCurve fluentEntranceCurve(double amplitude = 0.5)
{
    QEasingCurve curve(QEasingCurve::OutBack);
    curve.setOvershoot(amplitude);
    return curve;
}

struct ShadowParams {
    double offsetY = 2.0;
    double blurRadius = 8.0;
    int alpha = 36;
};

inline constexpr ShadowParams elevationShadow(int level, bool light)
{
    switch (level) {
    case 0: return {0.0, 0.0, 0};
    case 1: return {1.0, 4.0, light ? 16 : 38};
    case 2: return {2.0, 8.0, light ? 22 : 52};
    case 3: return {4.0, 14.0, light ? 28 : 68};
    default: return {6.0, 22.0, light ? 36 : 86};
    }
}

struct Profile {
    int durationMs = 150;
    QEasingCurve::Type easing = standardEase;
    int distancePx = 0;
    double scaleDelta = 0.0;
    double opacityFrom = 1.0;
    double opacityTo = 1.0;
};

inline constexpr Profile microInteraction() { return {hoverMs, standardEase, 0, 0.0, 1.0, 1.0}; }
inline constexpr Profile button() { return {pressMs, standardEase, 0, 0.015, 1.0, 1.0}; }
inline constexpr Profile hover() { return {hoverMs, standardEase, 0, 0.0, 1.0, 1.0}; }
inline constexpr Profile cardEntrance() { return {cardEntranceMs, emphasisEase, 8, 0.0, 0.0, 1.0}; }
inline constexpr Profile pageTransition() { return {pageTransitionMs, standardEase, 20, 0.0, 1.0, 0.0}; }
inline constexpr Profile dialog() { return {dialogOpenMs, emphasisEase, 12, 0.0, 0.92, 1.0}; }
inline constexpr Profile toast() { return {toastMs, standardEase, 16, 0.0, 0.0, 1.0}; }
inline constexpr Profile expandable() { return {expandableMs, standardEase, 0, 0.0, 1.0, 1.0}; }
inline constexpr Profile navigationHover() { return {hoverMs, standardEase, 0, 0.0, 1.0, 1.0}; }
inline constexpr Profile sidebarToggle() { return {sidebarWidthMs, QEasingCurve::InOutCubic, 0, 0.0, 1.0, 1.0}; }
inline constexpr Profile tabIndicator() { return {tabIndicatorMs, standardEase, 0, 0.0, 1.0, 1.0}; }
inline constexpr Profile workspaceTab() { return {pageTransitionMs, standardEase, 14, 0.0, 1.0, 0.0}; }
} // namespace motion

struct AccentPreset {
    const char *id;
    const char *label;
    const char *darkAccent;
    const char *darkHover;
    const char *darkSelection;
    const char *lightAccent;
    const char *lightHover;
    const char *lightSelection;
};

inline const QVector<AccentPreset> &accentPresets()
{
    static const QVector<AccentPreset> presets{
        {"purple", "Endstone Purple", "#8B5CF6", "#A78BFA", "#261E3F", "#6D28D9", "#5B21B6", "#EDE9FE"},
        {"amethyst", "Amethyst", "#A855F7", "#C084FC", "#2D1C42", "#7E22CE", "#6B21A8", "#F3E8FF"},
        {"blue", "Ocean Blue", "#3B82F6", "#60A5FA", "#182846", "#2563EB", "#1D4ED8", "#DBEAFE"},
        {"emerald", "Emerald", "#22C55E", "#4ADE80", "#163126", "#15803D", "#166534", "#DCFCE7"},
        {"crimson", "Crimson", "#EF4444", "#F87171", "#3B1B22", "#DC2626", "#B91C1C", "#FEE2E2"},
        {"amber", "Amber", "#F59E0B", "#FBBF24", "#382914", "#B45309", "#92400E", "#FEF3C7"},
        {"monochrome", "Monochrome", "#94A3B8", "#CBD5E1", "#252B36", "#475569", "#334155", "#E2E8F0"},
    };
    return presets;
}

inline double relativeLuminance(const QColor &color)
{
    const auto channel = [](double v) {
        return v <= 0.03928 ? (v / 12.92) : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
}

inline double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    const double lighter = std::max(la, lb);
    const double darker = std::min(la, lb);
    return (lighter + 0.05) / (darker + 0.05);
}

inline QColor ensureReadableAccent(const QColor &candidate, const QColor &background, bool light, double minRatio = 3.2)
{
    if (!candidate.isValid())
        return QColor(light ? "#6D28D9" : "#8B5CF6");
    QColor adjusted = candidate;
    if (contrastRatio(adjusted, background) >= minRatio)
        return adjusted;
    float h = 0.0f, s = 0.0f, l = 0.0f, a = 1.0f;
    adjusted.getHslF(&h, &s, &l, &a);
    if (h < 0.0f)
        h = 0.0f;
    for (int i = 0; i < 40 && contrastRatio(adjusted, background) < minRatio; ++i) {
        l = light ? std::max(0.18f, l - 0.025f) : std::min(0.88f, l + 0.025f);
        adjusted.setHslF(h, std::min(s, 0.90f), l, a);
    }
    return adjusted;
}

inline QColor readableTextOn(const QColor &surface)
{
    const QColor dark("#0D0F14");
    const QColor light("#F8FAFC");
    return contrastRatio(light, surface) >= contrastRatio(dark, surface) ? light : dark;
}

} // namespace design
