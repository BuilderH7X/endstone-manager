#pragma once

#include "ui/themes/Theme.hpp"

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QWidget>

class QLabel;

class ArtworkBackdrop final : public QWidget {
public:
    ArtworkBackdrop(QString resource, bool sidebar, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool enabled);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString resource_;
    bool sidebar_, enabled_ = true, loaded_ = false;
    QColor base_, accent_;
    QPixmap image_;
    QPixmap composited_;
};

QPixmap bundledArtwork(const QString &resource, const QSize &size, qreal dpr = 1.0);
QIcon playerAvatarIcon(const QString &playerKey, int sizePx = 30, qreal dpr = 2.0,
                       const QColor &accent = QColor(QStringLiteral("#9D4EDD")));
void emptyArtwork(QLabel *label, const QString &name, bool visible);
