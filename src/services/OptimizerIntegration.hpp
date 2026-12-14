#pragma once

#include <QByteArray>
#include <QString>

struct ServerDefinition;
class ServerProcess;

QString installOptimizerArchive(const ServerDefinition &server, const QByteArray &archive,
                                const QByteArray &checksums, const QString &source, bool updateExisting = false);
QString downloadOptimizer(const ServerDefinition &server, bool updateExisting = false);
QString optimizerSummary(ServerProcess &server);
