#pragma once

#include "services/Downloads.hpp"

#include <QList>
#include <QString>
#include <QStringList>

struct LipInstalledPackage {
    QString spec;
    QString version;
    bool lockedCore = false;
    bool explicitRoot = false;
    QString category;
};

struct LipOperationPlan {
    enum class Action { Install, Update, Uninstall };
    Action action = Action::Install;
    QString packageSpec;
    QString dryRunOutput;
    QStringList summaryLines;
    QString error;
};

struct LipCuratedEntry {
    QString id;
    QString name;
    QString category;
    QString versionHint;
    QString notes;
    bool pythonOnlyEndstoneBridge = false;
};

bool validateLipPackageSpec(const QString &spec, QString *error = nullptr);
bool isProtectedCoreLipPackage(const QString &spec);
QList<LipInstalledPackage> listInstalledLipPackages(const QString &workspace, QString *error = nullptr);
QList<LipCuratedEntry> curatedLeviLaminaMods();

LipOperationPlan previewLipOperation(const QString &cacheRoot,
                                     const QString &workspace,
                                     LipOperationPlan::Action action,
                                     const QString &packageSpec);

QString executeLipPlan(const QString &cacheRoot,
                       const QString &workspace,
                       const LipOperationPlan &plan,
                       bool userConfirmed);
