#pragma once

#include <QColor>
#include <QIcon>

class QWidget;

struct Theme {
    QColor background, sidebar, card, border, accent, hoverAccent;
    QColor text, muted, error, warning, info, console, inset, hover, selection;
    bool gradients = true;
    bool artwork = true;

    static Theme make(bool light);
    void apply(QWidget *root) const;
};

QIcon interfaceIcon(const QString &name, const QColor &color);
