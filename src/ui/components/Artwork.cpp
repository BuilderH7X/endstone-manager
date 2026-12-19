#include "ui/components/Artwork.hpp"

#include <QImageReader>
#include <QLabel>
#include <QPainter>
#include <QPixmapCache>
#include <QSettings>

ArtworkBackdrop::ArtworkBackdrop(QString resource, bool sidebar, QWidget *parent)
    : QWidget(parent), resource_(std::move(resource)), sidebar_(sidebar)
{
    setAppearance(Theme::make(false), true);
}

void ArtworkBackdrop::setAppearance(const Theme &theme, bool enabled)
{
    const QColor nextBase = sidebar_ ? theme.sidebar : theme.background;
    if (base_ == nextBase && accent_ == theme.accent && enabled_ == enabled)
        return;
    base_ = nextBase;
    accent_ = theme.accent;
    enabled_ = enabled;
    composited_ = QPixmap();
    update();
}

void ArtworkBackdrop::paintEvent(QPaintEvent *)
{
    if (composited_.isNull() || composited_.size() != size()) {
        composited_ = QPixmap(size());
        composited_.fill(base_);
        QPainter painter(&composited_);
        if (enabled_) {
            if (!loaded_) {
                loaded_ = true;
                QImageReader reader(resource_);
                const QSize src = reader.size();
                if (src.isValid()) {
                    const QSize cap = sidebar_ ? QSize(440, 570) : QSize(1600, 400);
                    reader.setScaledSize(src.scaled(cap, Qt::KeepAspectRatio));
                }
                image_ = QPixmap::fromImage(reader.read());
            }
            if (!image_.isNull()) {
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                if (sidebar_) {
                    const int h = qMin(height(), 285);
                    const auto viewport = QRect(0, height() - h, width(), h);
                    painter.drawPixmap(viewport, image_, image_.rect());
                    QLinearGradient fade(viewport.topLeft(), viewport.bottomLeft());
                    const bool isLight = base_.lightnessF() > 0.5;
                    fade.setColorAt(0.0, base_);
                    fade.setColorAt(0.43, QColor(base_.red(), base_.green(), base_.blue(), isLight ? 198 : 45));
                    fade.setColorAt(0.82, QColor(base_.red(), base_.green(), base_.blue(), isLight ? 236 : 190));
                    fade.setColorAt(1.0, base_);
                    painter.fillRect(viewport, fade);
                } else {
                    const qreal ratio = qreal(width()) / qMax(1, height());
                    const int sourceHeight = qMin(image_.height(), qRound(image_.width() / ratio));
                    painter.drawPixmap(rect(), image_, QRect(0, (image_.height() - sourceHeight) / 3, image_.width(), sourceHeight));
                    QLinearGradient fade(rect().topLeft(), rect().topRight());
                    fade.setColorAt(0, base_);
                    fade.setColorAt(0.38, QColor(base_.red(), base_.green(), base_.blue(), 210));
                    fade.setColorAt(1, QColor(base_.red(), base_.green(), base_.blue(), 36));
                    painter.fillRect(rect(), fade);
                }
            }
        }
        if (!sidebar_) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(accent_);
            painter.drawRoundedRect(QRect(4, 22, 4, 43), 2, 2);
        }
    }
    QPainter screenPainter(this);
    screenPainter.drawPixmap(0, 0, composited_);
}

QPixmap bundledArtwork(const QString &resource, const QSize &size, qreal dpr)
{
    const auto pixels = size * dpr;
    const auto key = resource + QStringLiteral("/%1x%2@%3").arg(pixels.width()).arg(pixels.height()).arg(dpr);
    QPixmap image;
    if (QPixmapCache::find(key, &image)) return image;
    QImageReader reader(resource);
    const auto source = reader.size();
    if (!source.isValid() || source.width() > 4096 || source.height() > 4096) return {};
    reader.setScaledSize(source.scaled(pixels, Qt::KeepAspectRatio));
    image = QPixmap::fromImage(reader.read());
    if (!image.isNull()) {
        image.setDevicePixelRatio(dpr);
        QPixmapCache::insert(key, image);
    }
    return image;
}

void emptyArtwork(QLabel *label, const QString &name, bool visible)
{
    const QSettings settings;
    const bool enabled = visible && settings.value("appearance/artwork", true).toBool()
        && !settings.value("appearance/lowResource", false).toBool();
    if (enabled) {
        label->setPixmap(bundledArtwork(":/artwork/empty_" + name + ".png", {85, 85}, label->devicePixelRatioF()));
        label->setAlignment(Qt::AlignCenter);
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    label->setVisible(enabled);
}
