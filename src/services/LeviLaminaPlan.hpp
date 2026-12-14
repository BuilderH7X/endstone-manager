#pragma once

#include <QByteArrayView>
#include <QStringList>

struct LeviLaminaPlan {
    QStringList packages;
    QString error;
};

LeviLaminaPlan reviewLeviLaminaPlan(QByteArrayView output);
LeviLaminaPlan previewLeviLaminaSetup(const QString &cacheRoot);
