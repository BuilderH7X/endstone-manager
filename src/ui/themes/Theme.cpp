#include "ui/themes/Theme.hpp"

#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QSvgRenderer>
#include <QVariant>
#include <QWidget>

Theme Theme::make(bool light)
{
    if (light)
        return {"#F2F5F7", "#E9EEF2", "#FFFFFF", "#D2DAE2", "#247D43", "#318A51",
                "#142027", "#52616C", "#B63434", "#865900", "#2A60A3", "#E7EDF2",
                "#F5F8FA", "#E1E8ED", "#D2EBDC"};
    return {"#0B1117", "#0E161D", "#142029", "#2B3A45", "#55E87A", "#83F39E",
            "#F1F5F9", "#9EADBC", "#F06470", "#F5C66A", "#52B9F5", "#080F15",
            "#101A22", "#1A2731", "#1B4730"};
}

void Theme::apply(QWidget *root) const
{
    const QString themeKey = QStringLiteral("%1|%2|%3|%4")
        .arg(background.name(), accent.name(), selection.name(), gradients ? QStringLiteral("1") : QStringLiteral("0"));
    if (root->property("emThemeKey").toString() == themeKey && !root->styleSheet().isEmpty())
        return;

    auto palette = root->palette();
    palette.setColor(QPalette::Window, background);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, inset);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::Button, card);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, QColor{"#091510"});
    palette.setColor(QPalette::PlaceholderText, muted);
    palette.setColor(QPalette::ToolTipBase, card);
    palette.setColor(QPalette::ToolTipText, text);
    if (root->palette() != palette)
        root->setPalette(palette);

    static QHash<QString, QString> styleCache;
    auto it = styleCache.constFind(themeKey);
    if (it == styleCache.constEnd()) {
        static const QString source = [] {
            QFile file{":/styles/interface.qss"};
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString{};
        }();
        QString compiled = source;
        compiled.replace("@ONLINE_BACKGROUND@", gradients ? "qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 @SELECTION@,stop:0.57 @INSET@)" : "@INSET@");
        compiled.replace("@METRIC_BACKGROUND@", gradients ? "qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 @CARD@,stop:1 @INSET@)" : "@CARD@");
        const std::pair<const char *, QColor> tokens[] = {
            {"BACKGROUND", background}, {"SIDEBAR", sidebar}, {"CARD", card}, {"BORDER", border},
            {"ACCENT", accent}, {"TEXT", text}, {"MUTED", muted}, {"ERROR", error},
            {"INFO", info}, {"WARNING", warning}, {"CONSOLE", console}, {"INSET", inset},
            {"HOVER", hover}, {"SELECTION", selection}};
        for (const auto &[token, color] : tokens)
            compiled.replace(QStringLiteral("@%1@").arg(QString::fromLatin1(token)), color.name());
        it = styleCache.insert(themeKey, compiled);
    }
    root->setProperty("emThemeKey", themeKey);
    if (root->styleSheet() != it.value())
        root->setStyleSheet(it.value());
}

QIcon interfaceIcon(const QString &name, const QColor &color)
{
    static QSvgRenderer svg{QStringLiteral(":/icons/interface.svg")};
    static QHash<QString, QIcon> cache;
    static const QHash<QString, QString> aliases{
        {"addons", "worlds"}, {"content", "plugins"}, {"performance", "cpu"},
        {"download", "files"}, {"downloads", "files"}, {"extensions", "plugins"}, {"catalogue", "search"},
        {"optimization", "cpu"}, {"gamerules", "configuration"},
        {"updates", "clock"}, {"refresh", "restart"}, {"releases", "clock"},
        {"history", "files"}, {"backup", "backups"}
    };
    const int maxScale = (qGuiApp && qGuiApp->devicePixelRatio() > 2.0) ? 3 : 2;
    const QString key = QStringLiteral("%1|%2|%3").arg(name, color.name(QColor::HexArgb)).arg(maxScale);
    if (const auto found = cache.constFind(key); found != cache.cend())
        return found.value();

    const QString &element = aliases.value(name, name);
    QIcon icon;
    for (int scale = 1; scale <= maxScale; ++scale) {
        QPixmap pixmap(24 * scale, 24 * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        svg.render(&painter, element, QRectF(3, 3, 18, 18));
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(QRect(0, 0, 24, 24), color);
        painter.end();
        icon.addPixmap(pixmap);
    }
    if (cache.size() >= 256)
        cache.clear();
    cache.insert(key, icon);
    return icon;
}
