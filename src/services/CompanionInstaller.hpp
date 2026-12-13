#pragma once

#include "server/ServerDefinition.hpp"

class ServerProcess;

inline constexpr char companionSdk[] = "0.11.17";
inline constexpr char companionFileName[] = "endstone_manager_bridge.dll";

enum class CompanionInstallation { Missing, Verified, Untrusted, Damaged, UnsupportedRuntime, UnsafePath };

QString companionPath(const ServerDefinition &server);
CompanionInstallation inspectCompanion(const ServerDefinition &server);
QString companionInstallationStatus(CompanionInstallation installation);
bool companionInstalled(const ServerDefinition &server);
bool companionEnabled(const ServerDefinition &server);
void setCompanionEnabled(const ServerDefinition &server, bool enabled);
QString installCompanion(ServerProcess &server, const QString &source, const QByteArray &expectedHash);
QString removeCompanion(ServerProcess &server);
