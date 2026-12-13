#pragma once

#include <QByteArray>
#include <QString>

struct ServerDefinition;
class ServerProcess;

QString installOptimizerArchive(const ServerDefinition &server, const QByteArray &archive,
                                const QByteArray &checksums, const QString &source);
QString downloadOptimizer(const ServerDefinition &server);
QString optimizerSummary(ServerProcess &server);
