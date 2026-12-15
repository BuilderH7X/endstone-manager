#pragma once

#include "server/ServerDefinition.hpp"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

class ServerProcess;

namespace network {

enum class HostingMode { LocalOnly, Lan, Internet };

enum class CheckStatus { Pass, Warning, Fail, Unavailable, Unverified };

struct NetworkCheckItem {
    QString id;
    QString category;
    QString title;
    QString detail;
    QString remediation;
    CheckStatus status = CheckStatus::Unverified;
};

struct DdnsConfig {
    QString provider = QStringLiteral("duckdns"); // "duckdns" or "generic"
    QString hostname;
    bool enabled = false;
    bool monitorChanges = false;
    int intervalMinutes = 30;
    QDateTime lastUpdated;
    QString lastIp;
};

struct FirewallRulePlan {
    QString serverId;
    QString ruleName;
    QString executablePath;
    QString protocol = QStringLiteral("UDP");
    QString direction = QStringLiteral("Inbound");
    QString profiles = QStringLiteral("Domain,Private,Public");
    int localPort = 19132;
    int localIpv6Port = 19133;
    QString summary;
    QStringList addRuleArgs;
    QStringList addIpv6RuleArgs;
    QStringList removeRuleArgs;
    QStringList manualCommands;
    QString error;
};

struct NetworkDiagnosticReport {
    QDateTime timestamp;
    QString serverId;
    QString serverName;
    QString transport = QStringLiteral("raknet");
    HostingMode hostingMode = HostingMode::Lan;
    QStringList localIpv4;
    QStringList localIpv6;
    QString advertisedPublicIp;
    QString discoveredPublicIp;
    QString ddnsHostname;
    QString ddnsResolvedIp;
    QString routerWanIp;
    int port4 = 19132;
    int port6 = 19133;
    bool suspectedCgnat = false;
    bool suspectedPrivateWan = false;
    QList<NetworkCheckItem> checks;

    QString plainTextSummary() const;
};

bool isPrivateIpv4(const QString &ip);
bool isCgnatIpv4(const QString &ip);
void enumerateLocalAddresses(QStringList &ipv4, QStringList &ipv6);

QString sanitizeRuleSegment(const QString &value);
QString redactNetworkSecrets(QString text, const QString &secretToken = {});

bool isValidDuckDnsSubdomain(const QString &domainOrHost);
QString normalizeDuckDnsDomain(const QString &domainOrHost);
DdnsConfig loadDdnsConfig(const QString &serverId, const QString &dataDir = {}, QString *tokenOut = nullptr);
QString saveDdnsConfig(const QString &serverId, const DdnsConfig &config, const QString &token, const QString &dataDir = {});
void removeDdnsConfig(const QString &serverId, const QString &dataDir = {});

NetworkDiagnosticReport diagnoseServerNetwork(const ServerDefinition &target,
                                              const ServerProperties &props,
                                              const QList<ServerProcess *> &allServers,
                                              HostingMode hostingMode,
                                              const DdnsConfig &ddns = {},
                                              const QString &discoveredPublicIp = {},
                                              const QString &routerWanIp = {},
                                              bool probeSockets = true,
                                              bool resolveDns = true);

ServerProperties buildNetherNetRecommendation(const ServerProperties &current, const QString &validatedPublicIp);

FirewallRulePlan buildWindowsFirewallPlan(const ServerDefinition &server, const ServerProperties &props);
FirewallRulePlan buildLinuxFirewallGuidance(const ServerDefinition &server, const ServerProperties &props);
QString applyWindowsFirewallPlanElevated(const FirewallRulePlan &plan, bool remove = false);

void fetchPublicIpAsync(QObject *context,
                        std::function<void(const QString &ip, const QString &error)> callback,
                        const QString &endpointOverride = {});

void updateDuckDnsAsync(const QString &domain,
                        const QString &token,
                        const QString &ip,
                        QObject *context,
                        std::function<void(bool ok, const QString &message)> callback,
                        const QString &endpointOverride = {});

QString checkStatusLabel(CheckStatus status);
QString hostingModeLabel(HostingMode mode);

} // namespace network
