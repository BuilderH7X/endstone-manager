#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

class QWidget;

struct Theme {
    QColor background, sidebar, card, border, accent, hoverAccent;
    QColor text, muted, error, warning, info, console, inset, hover, selection;
    QColor onAccent;
    QString accentPreset = QStringLiteral("purple");
    bool light = false;
    bool gradients = true;
    bool artwork = true;

    static Theme make(bool light);
    static Theme make(bool light, const QString &accentPreset, const QColor &customAccent = {});
    static Theme makeFromSettings(bool light);

    static QString savedAccentPreset();
    static QColor savedCustomAccent();
    static void saveAccentPreference(const QString &preset, const QColor &customAccent = {});

    void apply(QWidget *root) const;
};

QIcon interfaceIcon(const QString &name, const QColor &color, int sizePx = 24);
