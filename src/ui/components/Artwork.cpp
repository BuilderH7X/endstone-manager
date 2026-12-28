#include "ui/components/Artwork.hpp"

#include <QDir>
#include <QHash>
#include <QImageReader>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QRandomGenerator>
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
                    const QSize cap = sidebar_ ? QSize(360, 480) : QSize(1280, 220);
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

QIcon playerAvatarIcon(const QString &playerKey, int sizePx, qreal dpr, const QColor &accent)
{
    static const QStringList faces = [] {
        QDir dir(QStringLiteral(":/artwork/player_faces"));
        return dir.entryList({QStringLiteral("*.png")}, QDir::Files, QDir::Name);
    }();
    if (faces.isEmpty())
        return {};

    QString safeKey = playerKey.trimmed().toLower();
    if (safeKey.isEmpty())
        safeKey = QStringLiteral("_default");
    for (QChar &ch : safeKey) {
        if (ch == QLatin1Char('/') || ch == QLatin1Char('\\') || ch == QLatin1Char(':'))
            ch = QLatin1Char('_');
    }

    QSettings settings;
    const QString settingsKey = QStringLiteral("players/avatars/") + safeKey;
    QString chosen = settings.value(settingsKey).toString();
    if (chosen.isEmpty() || !faces.contains(chosen)) {
        const int idx = QRandomGenerator::global()->bounded(static_cast<int>(faces.size()));
        chosen = faces.at(idx);
        settings.setValue(settingsKey, chosen);
    }

    const int sz = qMax(16, sizePx);
    const qreal scale = dpr >= 1.0 ? dpr : 1.0;
    const QColor borderCol = accent.isValid() ? accent : QColor(QStringLiteral("#9D4EDD"));
    static QHash<QString, QIcon> iconCache;
    const QString cacheKey = QStringLiteral("%1|%2|%3|%4")
        .arg(chosen).arg(sz).arg(qRound(scale * 100.0)).arg(borderCol.name());
    if (auto it = iconCache.constFind(cacheKey); it != iconCache.cend())
        return it.value();

    const int px = qRound(sz * scale);
    QPixmap canvas(px, px);
    canvas.setDevicePixelRatio(scale);
    canvas.fill(Qt::transparent);

    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF outer(1.2, 1.2, sz - 2.4, sz - 2.4);
    const QRectF inner(3.0, 3.0, sz - 6.0, sz - 6.0);

    // Soft outer purple glow ring inside widget bounds
    QColor glow = borderCol;
    glow.setAlpha(62);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(glow, 2.6));
    p.drawRoundedRect(outer, 7.0, 7.0);

    // Dark-purple rounded placeholder box
    p.setBrush(QColor(27, 23, 48, 230));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(outer, 7.0, 7.0);
    QColor tint = borderCol;
    tint.setAlpha(38);
    p.setBrush(tint);
    p.drawRoundedRect(outer, 7.0, 7.0);

    // Crisp pixel-art face scaled to cover inner square, clipped to rounded rect to smooth outer edges
    const QImage raw(QStringLiteral(":/artwork/player_faces/") + chosen);
    if (!raw.isNull()) {
        const int innerPx = qMax(1, qRound(inner.width() * scale));
        QImage scaled = raw.scaled(QSize(innerPx, innerPx), Qt::KeepAspectRatioByExpanding, Qt::FastTransformation);
        const int cropX = qMax(0, (scaled.width() - innerPx) / 2);
        const int cropY = qMax(0, (scaled.height() - innerPx) / 2);
        const QImage cropped = scaled.copy(cropX, cropY, innerPx, innerPx);

        p.save();
        QPainterPath clip;
        clip.addRoundedRect(inner, 5.0, 5.0);
        p.setClipPath(clip);
        p.drawImage(inner, cropped);
        p.restore();
    }

    // Crisp purple outline frame
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(borderCol, 1.6));
    p.drawRoundedRect(outer, 7.0, 7.0);
    p.end();

    QIcon icon(canvas);
    if (iconCache.size() >= 128)
        iconCache.clear();
    iconCache.insert(cacheKey, icon);
    return icon;
}
