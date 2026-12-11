#include "ui/themes/Theme.hpp"

#include <QFile>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QSvgRenderer>
#include <QWidget>

Theme Theme::make(bool light)
{
    if (light)
        return {"#F2F5F7", "#E9EEF2", "#FFFFFF", "#D2DAE2", "#247D43", "#318A51",
                "#142027", "#52616C", "#B63434", "#865900", "#2A60A3", "#E7EDF2",
                "#F5F8FA", "#E1E8ED", "#D2EBDC"};
    return {"#101318", "#13171D", "#1C2129", "#30343B", "#68CB82", "#82DB9A",
            "#FFFFFF", "#A3A9B4", "#EF6464", "#E9B949", "#699FE9", "#090C10",
            "#161B22", "#252B33", "#203328"};
}

void Theme::apply(QWidget *root) const
{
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
    root->setPalette(palette);

    static const auto source = [] {
        QFile file{":/styles/interface.qss"};
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString{};
    }();
    QString style = source;
    const std::pair<const char *, QColor> tokens[] = {
        {"BACKGROUND", background}, {"SIDEBAR", sidebar}, {"CARD", card}, {"BORDER", border},
        {"ACCENT", accent}, {"TEXT", text}, {"MUTED", muted}, {"ERROR", error},
        {"INFO", info}, {"WARNING", warning}, {"CONSOLE", console}, {"INSET", inset},
        {"HOVER", hover}, {"SELECTION", selection}};
    for (const auto &[token, color] : tokens)
        style.replace(QStringLiteral("@%1@").arg(QString::fromLatin1(token)), color.name());
    root->setStyleSheet(style);
}

QIcon interfaceIcon(const QString &name, const QColor &color)
{
    static QSvgRenderer svg{QStringLiteral(":/icons/interface.svg")};
    static QHash<QString, QIcon> cache;
    const QString key = name + color.name(QColor::HexArgb);
    if (const auto found = cache.constFind(key); found != cache.cend())
        return found.value();

    QIcon icon;
    for (int scale : {1, 2, 3}) {
        QPixmap pixmap(24 * scale, 24 * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto element = name == "addons" ? QStringLiteral("worlds") : name == "performance" ? QStringLiteral("cpu") : name;
        svg.render(&painter, element, QRectF(3, 3, 18, 18));
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(QRect(0, 0, 24, 24), color);
        painter.end();
        icon.addPixmap(pixmap);
    }
    cache.insert(key, icon);
    return icon;
}
