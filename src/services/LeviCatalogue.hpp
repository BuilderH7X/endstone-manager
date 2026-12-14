#pragma once

#include <QByteArrayView>
#include <QDateTime>
#include <QImage>
#include <QUrl>
#include <QStringList>
#include <QList>

struct LeviCatalogueEntry {
    QString id, name, owner, description;
    QStringList tags, bedrockVersions, dependencies;
    QUrl page, thumbnail;
};
struct LeviCatalogueResult {
    QList<LeviCatalogueEntry> entries;
    QDateTime fetched;
    QString error;
    bool offline = false;
};

LeviCatalogueResult parseLeviCatalogue(QByteArrayView json);
LeviCatalogueResult loadLeviCatalogue(const QString &cacheFile);
QImage loadLeviThumbnail(const QUrl &image, const QString &cacheDirectory, bool offline);
bool clearLeviThumbnailCache(const QString &cacheDirectory);
QStringList leviCatalogueReleases(const QString &id, const QString &bedrock, QString &error);
