#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QJsonObject>

struct OptimizerAdvisorExport {
    QString file;
    QDateTime modified;
    QJsonObject data;
};

struct OptimizerToolkitReport {
    QJsonObject data;
    QString error;
};

struct ServerDefinition;
class ServerProcess;

QString installOptimizerArchive(const ServerDefinition &server, const QByteArray &archive,
                                const QByteArray &checksums, const QString &source, bool updateExisting = false);
QString downloadOptimizer(const ServerDefinition &server, bool updateExisting = false);
bool optimizerRuntimeSupported(const ServerDefinition &server);
bool optimizerBinaryPresent(const ServerDefinition &server);
OptimizerAdvisorExport latestOptimizerAdvisor(const ServerDefinition &server);
QString applyOptimizerTuning(const ServerDefinition &server, const OptimizerAdvisorExport &report);
QString setOptimizerProfile(const ServerDefinition &server, const QString &profile);
QString optimizerSummary(ServerProcess &server);
QStringList leviOptimizerInventory(const ServerDefinition &server);
OptimizerToolkitReport compareOptimizerReports(const QString &baseline, const QString &current);
OptimizerToolkitReport inspectOptimizerPack(const QString &directory, const QString &profile = {});
#ifdef Q_OS_WIN
OptimizerToolkitReport bakeOptimizerPacks(const QString &bedrock, const QString &directory, const QString &workspace);
#endif
