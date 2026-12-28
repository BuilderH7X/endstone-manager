#include "ui/themes/Theme.hpp"

#include "ui/components/ControlFeedback.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QApplication>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QSettings>
#include <QSvgRenderer>
#include <QVariant>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace {

QColor blend(const QColor &a, const QColor &b, double t)
{
    const double u = 1.0 - t;
    return QColor::fromRgbF(
        static_cast<float>(a.redF() * u + b.redF() * t),
        static_cast<float>(a.greenF() * u + b.greenF() * t),
        static_cast<float>(a.blueF() * u + b.blueF() * t));
}

QColor makeHoverAccent(const QColor &accent, bool light)
{
    return light ? accent.darker(114) : blend(accent, QColor("#FFFFFF"), 0.22);
}

QColor makeSelection(const QColor &accent, const QColor &card, bool light)
{
    return blend(card, accent, light ? 0.14 : 0.24);
}

void resolveAccent(Theme &t, const QString &presetId, const QColor &customAccent)
{
    const QString id = presetId.trimmed().toLower();
    if (id == QStringLiteral("custom") && customAccent.isValid()) {
        t.accentPreset = QStringLiteral("custom");
        t.accent = design::ensureReadableAccent(customAccent, t.card, t.light, 3.2);
        t.hoverAccent = makeHoverAccent(t.accent, t.light);
        t.selection = makeSelection(t.accent, t.card, t.light);
        t.onAccent = design::readableTextOn(t.accent);
        return;
    }

    for (const auto &preset : design::accentPresets()) {
        if (id == QLatin1String(preset.id)) {
            t.accentPreset = QString::fromLatin1(preset.id);
            t.accent = QColor(t.light ? preset.lightAccent : preset.darkAccent);
            t.hoverAccent = QColor(t.light ? preset.lightHover : preset.darkHover);
            t.selection = QColor(t.light ? preset.lightSelection : preset.darkSelection);
            t.onAccent = design::readableTextOn(t.accent);
            return;
        }
    }

    // Default: Endstone Purple
    const auto &purple = design::accentPresets().first();
    t.accentPreset = QString::fromLatin1(purple.id);
    t.accent = QColor(t.light ? purple.lightAccent : purple.darkAccent);
    t.hoverAccent = QColor(t.light ? purple.lightHover : purple.darkHover);
    t.selection = QColor(t.light ? purple.lightSelection : purple.darkSelection);
    t.onAccent = design::readableTextOn(t.accent);
}

} // namespace

Theme Theme::make(bool light)
{
    return make(light, QStringLiteral("purple"));
}

Theme Theme::make(bool light, const QString &accentPreset, const QColor &customAccent)
{
    Theme t;
    t.light = light;
    if (light) {
        t.background = QColor("#F5F6FA");
        t.secondaryBackground = QColor("#EFF1F7");
        t.elevatedSurface = QColor("#FFFFFF");
        t.sidebar = QColor("#ECEEF5");
        t.card = QColor("#FFFFFF");
        t.border = QColor("#D7DCE8");
        t.separator = QColor("#E2E6F0");
        t.text = QColor("#14171F");
        t.muted = QColor("#5A6275");
        t.success = QColor("#15803D");
        t.error = QColor("#C62828");
        t.warning = QColor("#9A5B00");
        t.info = QColor("#1D4ED8");
        t.console = QColor("#EEF1F7");
        t.inset = QColor("#F2F4F9");
        t.hover = QColor("#E6EAF3");
        t.pressed = QColor("#DCE2EE");
        t.disabled = QColor("#94A3B8");
        t.graphGrid = QColor("#DCE2EE");
    } else {
        // Phoenix v2.0 lifted obsidian / navy dark palette (calibrated to concept brightness)
        t.background = QColor("#171B2E");
        t.secondaryBackground = QColor("#1A1F35");
        t.elevatedSurface = QColor("#2A3354");
        t.sidebar = QColor("#181D31");
        t.card = QColor("#222944");
        t.border = QColor("#3A466D");
        t.separator = QColor("#313B5E");
        t.text = QColor("#F8F9FF");
        t.muted = QColor("#A9B5D4");
        t.success = QColor("#22C55E");
        t.error = QColor("#EF4444");
        t.warning = QColor("#F59E0B");
        t.info = QColor("#38BDF8");
        t.console = QColor("#111526");
        t.inset = QColor("#1A2036");
        t.hover = QColor("#2D3759");
        t.pressed = QColor("#36426B");
        t.disabled = QColor("#697699");
        t.graphGrid = QColor("#2F3959");
    }
    resolveAccent(t, accentPreset, customAccent);
    t.secondaryAccent = t.info;
    t.focus = t.accent;
    t.graphPrimary = t.accent;
    t.graphSecondary = t.info;
    return t;
}

QString Theme::savedAccentPreset()
{
    QSettings s;
    const QString preset = s.value(QStringLiteral("ui/accentPreset"), QStringLiteral("purple")).toString().trimmed().toLower();
    if (preset == QStringLiteral("custom"))
        return preset;
    for (const auto &p : design::accentPresets()) {
        if (preset == QLatin1String(p.id))
            return preset;
    }
    return QStringLiteral("purple");
}

QColor Theme::savedCustomAccent()
{
    QSettings s;
    const QColor c(s.value(QStringLiteral("ui/customAccent")).toString());
    return c.isValid() ? c : QColor("#9D4EDD");
}

void Theme::saveAccentPreference(const QString &preset, const QColor &customAccent)
{
    QSettings s;
    s.setValue(QStringLiteral("ui/accentPreset"), preset.trimmed().toLower());
    if (customAccent.isValid())
        s.setValue(QStringLiteral("ui/customAccent"), customAccent.name());
}

Theme Theme::makeFromSettings(bool light)
{
    return make(light, savedAccentPreset(), savedCustomAccent());
}

void Theme::apply(QWidget *root) const
{
    if (!root)
        return;
    auto &typo = TypographyManager::instance();
    const QString typoSig = typo.styleTokenSignature();
    const QString themeKey = QStringLiteral("%1|%2|%3|%4|%5|%6")
        .arg(background.name(), accent.name(), selection.name(),
             gradients ? QStringLiteral("1") : QStringLiteral("0"),
             light ? QStringLiteral("L") : QStringLiteral("D"),
             typoSig);
    if (root->property("emThemeKey").toString() == themeKey && !root->styleSheet().isEmpty())
        return;

    auto palette = root->palette();
    palette.setColor(QPalette::Window, background);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, inset);
    palette.setColor(QPalette::AlternateBase, card);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::Button, card);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, onAccent.isValid() ? onAccent : design::readableTextOn(accent));
    palette.setColor(QPalette::PlaceholderText, muted);
    palette.setColor(QPalette::ToolTipBase, card);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Disabled, QPalette::Text, disabled.isValid() ? disabled : muted);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabled.isValid() ? disabled : muted);
    // Synchronize the application-level palette so newly created QDialog, QMenu, QToolTip,
    // and popup widgets inherit the active dark/light palette on frame 0 (fixes light-grey flash).
    if (qApp && qApp->palette() != palette)
        qApp->setPalette(palette);
    if (root->palette() != palette)
        root->setPalette(palette);

    static QHash<QString, QString> styleCache;
    auto it = styleCache.constFind(themeKey);
    if (it == styleCache.constEnd()) {
        static const QString source = [] {
            QFile file{QStringLiteral(":/styles/interface.qss")};
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString{};
        }();
        QString compiled = source;
        compiled.replace("@ONLINE_BACKGROUND@", gradients
            ? "qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 @SELECTION@,stop:0.57 @INSET@)"
            : "@INSET@");
        compiled.replace("@METRIC_BACKGROUND@", gradients
            ? "qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 @CARD@,stop:1 @INSET@)"
            : "@CARD@");
        compiled.replace("@CHEVRON_DOWN@", light
            ? QStringLiteral(":/icons/chevron_down_light.svg")
            : QStringLiteral(":/icons/chevron_down_dark.svg"));
        const std::pair<const char *, QColor> tokens[] = {
            {"BACKGROUND", background}, {"SECONDARY_BACKGROUND", secondaryBackground},
            {"ELEVATED_SURFACE", elevatedSurface}, {"SIDEBAR", sidebar}, {"CARD", card},
            {"BORDER", border}, {"SEPARATOR", separator}, {"ACCENT", accent},
            {"SECONDARY_ACCENT", secondaryAccent}, {"HOVER_ACCENT", hoverAccent},
            {"PRESSED", pressed}, {"FOCUS", focus}, {"DISABLED", disabled},
            {"ON_ACCENT", onAccent.isValid() ? onAccent : design::readableTextOn(accent)},
            {"TEXT", text}, {"MUTED", muted}, {"SUCCESS", success}, {"ERROR", error},
            {"INFO", info}, {"WARNING", warning}, {"CONSOLE", console}, {"INSET", inset},
            {"HOVER", hover}, {"SELECTION", selection}};
        for (const auto &[token, color] : tokens)
            compiled.replace(QStringLiteral("@%1@").arg(QString::fromLatin1(token)), color.name());

        const auto &tp = typo.preferences();
        const int basePx = std::clamp(tp.baseFontSize, design::typography::minBaseSize, design::typography::maxBaseSize);
        const double hScale = std::clamp(tp.headingScale, design::typography::minHeadingScale, design::typography::maxHeadingScale);
        const bool bold = tp.boldMode;
        const int bodyW = tp.bodyWeight;
        const int brandW = bold ? 800 : 700;
        const int headingW = bold ? 800 : 700;
        const int sectionW = bold ? 700 : std::max(bodyW, 600);
        const int cardTitleW = bold ? 700 : std::max(bodyW, 600);
        const int metricW = bold ? 800 : 700;
        const int btnW = bold ? 700 : std::max(bodyW, 600);
        const int navW = bold ? 600 : bodyW;
        const int captionW = bold ? 500 : 400;

        const QString appFamilyQss = typo.qssFontFamilyString(typo.resolvedAppFamily(tp), false);
        const QString conFamilyQss = typo.qssFontFamilyString(typo.resolvedConsoleFamily(tp), true);

        const std::pair<const char *, QString> typoTokens[] = {
            {"APP_FONT", appFamilyQss},
            {"CONSOLE_FONT", conFamilyQss},
            {"BASE_SIZE", QString::number(basePx)},
            {"BRAND_SIZE", QString::number(static_cast<int>(std::round((basePx + 1) * std::min(1.15, hScale))))},
            {"HEADING_SIZE", QString::number(static_cast<int>(std::round((basePx + 17) * hScale)))},
            {"SERVER_NAME_SIZE", QString::number(static_cast<int>(std::round((basePx + 7) * hScale)))},
            {"SECTION_SIZE", QString::number(static_cast<int>(std::round((basePx + 3) * hScale)))},
            {"METRIC_SIZE", QString::number(static_cast<int>(std::round((basePx + 15) * hScale)))},
            {"CARD_TITLE_SIZE", QString::number(basePx + 1)},
            {"CAPTION_SIZE", QString::number(std::max(10, basePx - 1))},
            {"CONSOLE_SIZE", QString::number(tp.consoleFontSize)},
            {"BODY_WEIGHT", QString::number(bodyW)},
            {"BRAND_WEIGHT", QString::number(brandW)},
            {"HEADING_WEIGHT", QString::number(headingW)},
            {"SECTION_WEIGHT", QString::number(sectionW)},
            {"CARD_TITLE_WEIGHT", QString::number(cardTitleW)},
            {"METRIC_WEIGHT", QString::number(metricW)},
            {"BTN_WEIGHT", QString::number(btnW)},
            {"NAV_WEIGHT", QString::number(navW)},
            {"CAPTION_WEIGHT", QString::number(captionW)},
        };
        for (const auto &[token, val] : typoTokens)
            compiled.replace(QStringLiteral("@%1@").arg(QString::fromLatin1(token)), val);

        if (styleCache.size() >= 16)
            styleCache.clear();
        it = styleCache.insert(themeKey, compiled);
    }
    root->setProperty("emThemeKey", themeKey);
    if (root->styleSheet() != it.value())
        root->setStyleSheet(it.value());
    controls::enhanceTree(root, *this);
}

QIcon interfaceIcon(const QString &name, const QColor &color, int sizePx)
{
    static QSvgRenderer svg{QStringLiteral(":/icons/interface.svg")};
    static QHash<QString, QIcon> cache;
    static const QHash<QString, QString> aliases{
        {"addons", "worlds"}, {"content", "plugins"}, {"performance", "cpu"},
        {"download", "files"}, {"downloads", "files"}, {"extensions", "plugins"}, {"catalogue", "search"},
        {"optimization", "cpu"}, {"gamerules", "configuration"},
        {"updates", "clock"}, {"refresh", "restart"}, {"releases", "clock"},
        {"history", "files"}, {"backup", "backups"},
        {"typography", "configuration"}, {"motion", "start"}, {"accent", "dashboard"},
        {"play", "start"}, {"check", "start"}, {"warning", "force"}
    };
    const int clampedSize = std::clamp(sizePx, 12, 64);
    const int maxScale = (qGuiApp && qGuiApp->devicePixelRatio() > 2.0) ? 3 : 2;
    const QString key = QStringLiteral("%1|%2|%3|%4")
        .arg(name, color.name(QColor::HexArgb))
        .arg(clampedSize)
        .arg(maxScale);
    if (const auto found = cache.constFind(key); found != cache.cend())
        return found.value();

    const QString &element = aliases.value(name, name);
    QIcon icon;
    const double pad = clampedSize * 0.125;
    const QRectF target(pad, pad, clampedSize - 2.0 * pad, clampedSize - 2.0 * pad);
    for (int scale = 1; scale <= maxScale; ++scale) {
        QPixmap pixmap(clampedSize * scale, clampedSize * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        svg.render(&painter, element, target);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(QRect(0, 0, clampedSize, clampedSize), color);
        painter.end();
        icon.addPixmap(pixmap);
    }
    if (cache.size() >= design::icons::cacheCapacity)
        cache.clear();
    cache.insert(key, icon);
    return icon;
}
