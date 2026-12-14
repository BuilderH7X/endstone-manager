#pragma once

#include "server/ServerDefinition.hpp"
#include "services/Downloads.hpp"

#include <QByteArrayView>
#include <QStringList>

struct LeviLaminaPlan {
    QStringList packages;
    QString error;
};

LeviLaminaPlan reviewLeviLaminaPlan(QByteArrayView output);
LeviLaminaPlan previewLeviLaminaSetup(const QString &cacheRoot);
NetResult previewLeviLaminaChanges(const QString &cacheRoot, const QString &workspace, const QString &removePackage = {});
QString installLeviLaminaSetup(const QString &cacheRoot, const QString &destination,
                              const ServerProperties &properties, bool userAcceptedTerms);
