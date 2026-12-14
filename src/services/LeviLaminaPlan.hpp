#pragma once

#include "server/ServerDefinition.hpp"

#include <QByteArrayView>
#include <QStringList>

struct LeviLaminaPlan {
    QStringList packages;
    QString error;
};

LeviLaminaPlan reviewLeviLaminaPlan(QByteArrayView output);
LeviLaminaPlan previewLeviLaminaSetup(const QString &cacheRoot);
QString installLeviLaminaSetup(const QString &cacheRoot, const QString &destination,
                              const ServerProperties &properties, bool userAcceptedTerms);
