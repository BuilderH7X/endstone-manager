#pragma once

#include "server/ServerDefinition.hpp"

class ServerProcess;

inline constexpr char companionSdk[] = "0.11.17";
inline constexpr char companionSdkNext[] = "0.11.18";
bool companionSdkSupported(const QString &sdk);
#ifdef Q_OS_WIN
inline constexpr char companionFileName[] = "endstone_manager_bridge.dll";
#else
inline constexpr char companionFileName[] = "endstone_manager_bridge.so";
#endif

enum class CompanionInstallation { Missing, Verified, Untrusted, Damaged, UnsupportedRuntime, UnsafePath };

QString companionPath(const ServerDefinition &server);
bool bundledCompanionPackage(const ServerDefinition &server, QString *libraryPath, QByteArray *expectedSha256);
CompanionInstallation inspectCompanion(const ServerDefinition &server);
QString companionInstallationStatus(CompanionInstallation installation);
bool companionInstalled(const ServerDefinition &server);
bool companionEnabled(const ServerDefinition &server);
void setCompanionEnabled(const ServerDefinition &server, bool enabled);
QString installCompanion(ServerProcess &server, const QString &source, const QByteArray &expectedHash);
QString installBundledCompanionByDefault(ServerProcess &server);
/// Installs the bundled companion when the caller already holds the server directory lock (e.g. ServerProcess::start).
QString installBundledCompanionLocked(const ServerDefinition &def);
QString removeCompanion(ServerProcess &server);
