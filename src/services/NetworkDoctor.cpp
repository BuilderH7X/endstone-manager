#include "services/NetworkDoctor.hpp"
#include "content/ConfigSchema.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "server/ServerProcess.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QHostInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

namespace network {
namespace {

QString networkStorageDir(const QString &dataDir)
{
    const QString base = dataDir.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        : dataDir;
    return QDir(base).filePath(QStringLiteral("network"));
}

#ifdef Q_OS_WIN
struct DpapiBlob {
    DWORD cbData = 0;
    BYTE *pbData = nullptr;
};

QByteArray protectLocalSecret(const QByteArray &plain)
{
    if (plain.isEmpty()) return {};
    QLibrary crypt32(QStringLiteral("Crypt32.dll"));
    using ProtectFn = BOOL(WINAPI *)(DpapiBlob *, LPCWSTR, DpapiBlob *, PVOID, PVOID, DWORD, DpapiBlob *);
    auto fn = reinterpret_cast<ProtectFn>(crypt32.resolve("CryptProtectData"));
    if (!fn) return {};
    DpapiBlob in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE *>(const_cast<char *>(plain.constData()))};
    DpapiBlob out{};
    if (!fn(&in, L"EndstoneManagerDDNS", nullptr, nullptr, nullptr, 0, &out) || !out.pbData)
        return {};
    const QByteArray result(reinterpret_cast<const char *>(out.pbData), static_cast<qsizetype>(out.cbData));
    LocalFree(out.pbData);
    return result.toBase64();
}

QByteArray unprotectLocalSecret(const QByteArray &encoded)
{
    if (encoded.isEmpty()) return {};
    const QByteArray cipher = QByteArray::fromBase64(encoded);
    if (cipher.isEmpty()) return {};
    QLibrary crypt32(QStringLiteral("Crypt32.dll"));
    using UnprotectFn = BOOL(WINAPI *)(DpapiBlob *, LPWSTR *, DpapiBlob *, PVOID, PVOID, DWORD, DpapiBlob *);
    auto fn = reinterpret_cast<UnprotectFn>(crypt32.resolve("CryptUnprotectData"));
    if (!fn) return {};
    DpapiBlob in{static_cast<DWORD>(cipher.size()), reinterpret_cast<BYTE *>(const_cast<char *>(cipher.constData()))};
    DpapiBlob out{};
    if (!fn(&in, nullptr, nullptr, nullptr, nullptr, 0, &out) || !out.pbData)
        return {};
    const QByteArray plain(reinterpret_cast<const char *>(out.pbData), static_cast<qsizetype>(out.cbData));
    LocalFree(out.pbData);
    return plain;
}
#else
QByteArray protectLocalSecret(const QByteArray &plain)
{
    return plain.toBase64();
}

QByteArray unprotectLocalSecret(const QByteArray &encoded)
{
    return QByteArray::fromBase64(encoded);
}
#endif

bool isSafeEndpointUrl(const QUrl &url)
{
    if (!url.isValid()) return false;
    if (url.scheme() == QLatin1String("https")) return !url.host().isEmpty();
    if (url.scheme() == QLatin1String("http")) {
        const QString h = url.host().toLower();
        return h == QLatin1String("127.0.0.1") || h == QLatin1String("localhost") || h == QLatin1String("::1");
    }
    return false;
}

bool containsUnsafeShellChars(const QString &value)
{
    static const QRegularExpression bad(QStringLiteral("[\r\n\0&|;<>`$^\"']"), QRegularExpression::DotMatchesEverythingOption);
    return value.contains(QChar::Null) || bad.match(value).hasMatch();
}

quint32 parseIpv4HostOrder(const QString &ip, bool *ok)
{
    QHostAddress addr;
    if (!addr.setAddress(ip.trimmed()) || addr.protocol() != QAbstractSocket::IPv4Protocol) {
        if (ok) *ok = false;
        return 0;
    }
    return addr.toIPv4Address(ok);
}

QNetworkAccessManager &sharedNetwork()
{
    static QNetworkAccessManager nam;
    return nam;
}

} // namespace

bool isPrivateIpv4(const QString &ip)
{
    bool ok = false;
    const quint32 v = parseIpv4HostOrder(ip, &ok);
    if (!ok) return false;
    const quint32 a = (v >> 24) & 0xFFu;
    const quint32 b = (v >> 16) & 0xFFu;
    if (a == 10u) return true;
    if (a == 172u && b >= 16u && b <= 31u) return true;
    if (a == 192u && b == 168u) return true;
    if (a == 169u && b == 254u) return true;
    if (a == 127u) return true;
    return false;
}

bool isCgnatIpv4(const QString &ip)
{
    bool ok = false;
    const quint32 v = parseIpv4HostOrder(ip, &ok);
    if (!ok) return false;
    const quint32 a = (v >> 24) & 0xFFu;
    const quint32 b = (v >> 16) & 0xFFu;
    // RFC 6598 Shared Address Space: 100.64.0.0/10
    return a == 100u && b >= 64u && b <= 127u;
}

void enumerateLocalAddresses(QStringList &ipv4, QStringList &ipv6)
{
    ipv4.clear();
    ipv6.clear();
    for (const auto &iface : QNetworkInterface::allInterfaces()) {
        if (!(iface.flags() & QNetworkInterface::IsUp) || (iface.flags() & QNetworkInterface::IsLoopBack))
            continue;
        for (const auto &entry : iface.addressEntries()) {
            const auto ip = entry.ip();
            if (ip.isLoopback()) continue;
            if (ip.protocol() == QAbstractSocket::IPv4Protocol) {
                const QString s = ip.toString();
                if (!s.startsWith(QLatin1String("169.254.")) && !ipv4.contains(s))
                    ipv4.append(s);
            } else if (ip.protocol() == QAbstractSocket::IPv6Protocol) {
                QHostAddress clean = ip;
                clean.setScopeId(QString{});
                const QString s = clean.toString();
                if (!clean.isLinkLocal() && !ipv6.contains(s))
                    ipv6.append(s);
            }
        }
    }
}

QString sanitizeRuleSegment(const QString &value)
{
    QString clean;
    clean.reserve(value.size());
    for (const QChar c : value) {
        if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_'))
            clean.append(c);
        else if (!clean.endsWith(QLatin1Char('-')))
            clean.append(QLatin1Char('-'));
    }
    while (clean.endsWith(QLatin1Char('-'))) clean.chop(1);
    if (clean.isEmpty()) clean = QStringLiteral("server");
    return clean.left(32);
}

QString redactNetworkSecrets(QString text, const QString &secretToken)
{
    static const QRegularExpression queryToken(QStringLiteral("(token|key|secret|pass|auth)=([^&\\s]+)"),
                                               QRegularExpression::CaseInsensitiveOption);
    text.replace(queryToken, QStringLiteral("\\1=[REDACTED]"));
    if (!secretToken.trimmed().isEmpty())
        text.replace(secretToken, QStringLiteral("[REDACTED]"));
    return text;
}

bool isValidDuckDnsSubdomain(const QString &domainOrHost)
{
    const QString normalized = normalizeDuckDnsDomain(domainOrHost);
    static const QRegularExpression subRe(QStringLiteral("^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$"));
    return subRe.match(normalized).hasMatch();
}

QString normalizeDuckDnsDomain(const QString &domainOrHost)
{
    QString s = domainOrHost.trimmed().toLower();
    if (s.endsWith(QLatin1String(".duckdns.org")))
        s.chop(12);
    return s;
}

DdnsConfig loadDdnsConfig(const QString &serverId, const QString &dataDir, QString *tokenOut)
{
    DdnsConfig cfg;
    if (tokenOut) tokenOut->clear();
    if (serverId.isEmpty()) return cfg;
    const QString safeId = sanitizeRuleSegment(serverId);
    const QDir dir(networkStorageDir(dataDir));
    const QByteArray raw = content::boundedRead(dir.filePath(safeId + QStringLiteral(".json")), 64 * 1024);
    if (!raw.isEmpty()) {
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        cfg.provider = obj.value(QStringLiteral("provider")).toString(QStringLiteral("duckdns"));
        cfg.hostname = obj.value(QStringLiteral("hostname")).toString();
        cfg.enabled = obj.value(QStringLiteral("enabled")).toBool();
        cfg.monitorChanges = obj.value(QStringLiteral("monitorChanges")).toBool();
        cfg.intervalMinutes = qBound(5, obj.value(QStringLiteral("intervalMinutes")).toInt(30), 1440);
        cfg.lastUpdated = QDateTime::fromString(obj.value(QStringLiteral("lastUpdated")).toString(), Qt::ISODate);
        cfg.lastIp = obj.value(QStringLiteral("lastIp")).toString();
    }
    if (tokenOut) {
        const QByteArray enc = content::boundedRead(dir.filePath(safeId + QStringLiteral(".secret")), 16 * 1024);
        if (!enc.isEmpty())
            *tokenOut = QString::fromUtf8(unprotectLocalSecret(enc));
    }
    return cfg;
}

QString saveDdnsConfig(const QString &serverId, const DdnsConfig &config, const QString &token, const QString &dataDir)
{
    if (serverId.isEmpty()) return QStringLiteral("Invalid server identifier.");
    const QString safeId = sanitizeRuleSegment(serverId);
    const QString base = networkStorageDir(dataDir);
    if (!QDir().mkpath(base)) return QStringLiteral("Could not create network storage directory.");

    const QJsonObject obj{
        {QStringLiteral("provider"), config.provider},
        {QStringLiteral("hostname"), config.hostname.trimmed()},
        {QStringLiteral("enabled"), config.enabled},
        {QStringLiteral("monitorChanges"), config.monitorChanges},
        {QStringLiteral("intervalMinutes"), qBound(5, config.intervalMinutes, 1440)},
        {QStringLiteral("lastUpdated"), config.lastUpdated.toString(Qt::ISODate)},
        {QStringLiteral("lastIp"), config.lastIp.trimmed()}
    };
    const QDir dir(base);
    if (!content::saveBytes(dir.filePath(safeId + QStringLiteral(".json")),
                            QJsonDocument(obj).toJson(QJsonDocument::Indented)))
        return QStringLiteral("Could not save network settings.");

    const QString secretPath = dir.filePath(safeId + QStringLiteral(".secret"));
    if (token.isEmpty()) {
        QFile::remove(secretPath);
    } else {
        const QByteArray encoded = protectLocalSecret(token.toUtf8());
        if (encoded.isEmpty() || !content::saveBytes(secretPath, encoded))
            return QStringLiteral("Could not store protected DDNS token cleanly.");
#ifndef Q_OS_WIN
        QFile::setPermissions(secretPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
    }
    return {};
}

void removeDdnsConfig(const QString &serverId, const QString &dataDir)
{
    if (serverId.isEmpty()) return;
    const QString safeId = sanitizeRuleSegment(serverId);
    const QDir dir(networkStorageDir(dataDir));
    QFile::remove(dir.filePath(safeId + QStringLiteral(".json")));
    QFile::remove(dir.filePath(safeId + QStringLiteral(".secret")));
}

QString NetworkDiagnosticReport::plainTextSummary() const
{
    QStringList out;
    out << QStringLiteral("Network Doctor Report (%1)").arg(timestamp.toString(Qt::ISODate));
    out << QStringLiteral("Server: %1 (%2)").arg(serverName, hostingModeLabel(hostingMode));
    out << QStringLiteral("Transport: %1 · Ports: IPv4=%2 / IPv6=%3").arg(transport).arg(port4).arg(port6);
    if (!localIpv4.isEmpty()) out << QStringLiteral("Local IPv4: %1").arg(localIpv4.join(QStringLiteral(", ")));
    if (!advertisedPublicIp.isEmpty()) out << QStringLiteral("Advertised server-public-ip: %1").arg(advertisedPublicIp);
    if (!discoveredPublicIp.isEmpty()) out << QStringLiteral("Opt-in discovered public IP: %1").arg(discoveredPublicIp);
    if (!ddnsHostname.isEmpty())
        out << QStringLiteral("DDNS Host: %1 -> DNS=%2").arg(ddnsHostname, ddnsResolvedIp.isEmpty() ? QStringLiteral("(unresolved)") : ddnsResolvedIp);
    out << QStringLiteral("---");
    for (const auto &c : checks) {
        out << QStringLiteral("[%1] %2: %3").arg(checkStatusLabel(c.status), c.title, c.detail);
        if (!c.remediation.isEmpty())
            out << QStringLiteral("   -> Fix: %1").arg(c.remediation);
    }
    return out.join('\n');
}

NetworkDiagnosticReport diagnoseServerNetwork(const ServerDefinition &target,
                                              const ServerProperties &props,
                                              const QList<ServerProcess *> &allServers,
                                              HostingMode hostingMode,
                                              const DdnsConfig &ddns,
                                              const QString &discoveredPublicIp,
                                              const QString &routerWanIp,
                                              bool probeSockets,
                                              bool resolveDns)
{
    NetworkDiagnosticReport rep;
    rep.timestamp = QDateTime::currentDateTimeUtc();
    rep.serverId = target.id;
    rep.serverName = target.name.isEmpty() ? QStringLiteral("New Server") : target.name;
    rep.hostingMode = hostingMode;
    rep.transport = props.value(QStringLiteral("transport"), QStringLiteral("raknet")).trimmed();
    rep.port4 = props.value(QStringLiteral("server-port"), QString::number(target.port)).toInt();
    rep.port6 = props.value(QStringLiteral("server-portv6"), QString::number(target.ipv6Port)).toInt();
    rep.advertisedPublicIp = props.value(QStringLiteral("server-public-ip")).trimmed();
    rep.discoveredPublicIp = discoveredPublicIp.trimmed();
    rep.ddnsHostname = ddns.hostname.trimmed();
    rep.routerWanIp = routerWanIp.trimmed();

    enumerateLocalAddresses(rep.localIpv4, rep.localIpv6);

    // 1. Local network interfaces
    if (rep.localIpv4.isEmpty() && rep.localIpv6.isEmpty()) {
        rep.checks.append({QStringLiteral("local-interfaces"), QStringLiteral("Interfaces"),
                           QStringLiteral("Local network adapters"),
                           QStringLiteral("No active non-loopback LAN network interface detected."),
                           hostingMode == HostingMode::LocalOnly
                               ? QStringLiteral("Localhost-only play (127.0.0.1) still works without LAN access.")
                               : QStringLiteral("Connect Ethernet/Wi-Fi to advertise LAN or internet access."),
                           hostingMode == HostingMode::LocalOnly ? CheckStatus::Pass : CheckStatus::Warning});
    } else {
        rep.checks.append({QStringLiteral("local-interfaces"), QStringLiteral("Interfaces"),
                           QStringLiteral("Local network adapters"),
                           QStringLiteral("LAN IPv4: %1%2").arg(
                               rep.localIpv4.isEmpty() ? QStringLiteral("none") : rep.localIpv4.join(QStringLiteral(", ")),
                               rep.localIpv6.isEmpty() ? QString{} : QStringLiteral(" | IPv6: %1").arg(rep.localIpv6.join(QStringLiteral(", ")))),
                           {}, CheckStatus::Pass});
    }

    // 2. Port & UDP conflict checks
    const auto portFindings = content::checkPortConflicts(target, props, allServers, hostingMode == HostingMode::Internet, probeSockets);
    bool hasConfirmedPort = false;
    bool hasPotentialPort = false;
    QStringList portMsgs;
    for (const auto &f : portFindings) {
        if (f.key == QLatin1String("server-public-ip") || f.key == QLatin1String("server-ip")) continue;
        portMsgs.append(f.message);
        if (f.severity == content::PortConflictFinding::Severity::ConfirmedActive) hasConfirmedPort = true;
        else if (f.severity == content::PortConflictFinding::Severity::PotentialOffline) hasPotentialPort = true;
    }
    if (hasConfirmedPort || hasPotentialPort) {
        rep.checks.append({QStringLiteral("udp-ports"), QStringLiteral("Ports"),
                           QStringLiteral("UDP ports (%1 / %2)").arg(rep.port4).arg(rep.port6),
                           portMsgs.join('\n'),
                           QStringLiteral("Assign unused unique UDP ports for server-port and server-portv6."),
                           hasConfirmedPort ? CheckStatus::Fail : CheckStatus::Warning});
    } else {
        rep.checks.append({QStringLiteral("udp-ports"), QStringLiteral("Ports"),
                           QStringLiteral("UDP ports (%1 / %2)").arg(rep.port4).arg(rep.port6),
                           probeSockets
                               ? QStringLiteral("No registered server overlaps and live UDP socket bind check succeeded.")
                               : QStringLiteral("No configured port conflicts detected across registered servers."),
                           {}, CheckStatus::Pass});
    }

    // 3. Authentication security posture
    const bool onlineMode = props.value(QStringLiteral("online-mode"), QStringLiteral("true")) != QLatin1String("false");
    rep.checks.append({QStringLiteral("online-mode"), QStringLiteral("Security"),
                       QStringLiteral("Xbox Live / Microsoft authentication"),
                       onlineMode
                           ? QStringLiteral("Enabled (online-mode=true).")
                           : QStringLiteral("Disabled (online-mode=false). Unauthenticated accounts can join and allowlist is inactive."),
                       onlineMode ? QString{} : QStringLiteral("Keep online-mode=true; do not disable authentication to debug firewall or NAT issues."),
                       onlineMode ? CheckStatus::Pass : CheckStatus::Warning});

    // 4. Transport & NetherNet server-public-ip
    if (rep.transport == QLatin1String("nethernet")) {
        const QString bindIp = props.value(QStringLiteral("server-ip")).trimmed();
        if (!content::isValidLiteralIp(rep.advertisedPublicIp)) {
            rep.checks.append({QStringLiteral("nethernet-public-ip"), QStringLiteral("NetherNet"),
                               QStringLiteral("NetherNet server-public-ip"),
                               QStringLiteral("Invalid value \"%1\". Bedrock Dedicated Server requires a literal IPv4/IPv6 address, not a hostname or DuckDNS domain.").arg(rep.advertisedPublicIp),
                               QStringLiteral("Replace with your numeric public IPv4 address (or blank for LAN-only)."),
                               CheckStatus::Fail});
        } else if (hostingMode == HostingMode::Internet && rep.advertisedPublicIp.isEmpty()) {
            rep.checks.append({QStringLiteral("nethernet-public-ip"), QStringLiteral("NetherNet"),
                               QStringLiteral("NetherNet server-public-ip missing for internet hosting"),
                               QStringLiteral("Localhost connections often succeed while external internet players fail to connect when transport=nethernet lacks server-public-ip."),
                               !rep.discoveredPublicIp.isEmpty()
                                   ? QStringLiteral("Apply discovered public IP (%1) to server-public-ip and leave server-ip blank.").arg(rep.discoveredPublicIp)
                                   : QStringLiteral("Discover or enter your public IPv4 address into server-public-ip."),
                               CheckStatus::Fail});
        } else if (hostingMode == HostingMode::Internet && !rep.discoveredPublicIp.isEmpty() && rep.advertisedPublicIp != rep.discoveredPublicIp) {
            rep.checks.append({QStringLiteral("nethernet-public-ip"), QStringLiteral("NetherNet"),
                               QStringLiteral("NetherNet server-public-ip differs from current public IP"),
                               QStringLiteral("Configured server-public-ip (%1) does not match discovered public IP (%2).").arg(rep.advertisedPublicIp, rep.discoveredPublicIp),
                               QStringLiteral("Update server-public-ip to %1 and restart the server.").arg(rep.discoveredPublicIp),
                               CheckStatus::Warning});
        } else {
            rep.checks.append({QStringLiteral("nethernet-public-ip"), QStringLiteral("NetherNet"),
                               QStringLiteral("NetherNet configuration"),
                               hostingMode == HostingMode::Internet
                                   ? QStringLiteral("NetherNet enabled with literal server-public-ip=%1 (local bind=%2).")
                                         .arg(rep.advertisedPublicIp, bindIp.isEmpty() ? QStringLiteral("auto/all") : bindIp)
                                   : QStringLiteral("NetherNet enabled for local/LAN play (server-public-ip optional)."),
                               {}, CheckStatus::Pass});
        }
    } else {
        rep.checks.append({QStringLiteral("transport"), QStringLiteral("Transport"),
                           QStringLiteral("RakNet direct UDP transport"),
                           QStringLiteral("Using classic RakNet UDP transport on port %1.").arg(rep.port4),
                           hostingMode == HostingMode::Internet
                               ? QStringLiteral("Forward UDP port %1 in your router to this host's LAN IP.").arg(rep.port4)
                               : QString{},
                           CheckStatus::Pass});
    }

    // 5. OS Firewall status (no silent modification)
#ifdef Q_OS_WIN
    const auto fw = buildWindowsFirewallPlan(target, props);
    rep.checks.append({QStringLiteral("os-firewall"), QStringLiteral("Firewall"),
                       QStringLiteral("Windows Defender Firewall rule plan"),
                       hostingMode == HostingMode::LocalOnly
                           ? QStringLiteral("Localhost-only hosting typically needs no inbound firewall rule.")
                           : (fw.error.isEmpty() ? fw.summary : fw.error),
                       hostingMode == HostingMode::LocalOnly
                           ? QString{}
                           : QStringLiteral("Use Review & Apply Windows Firewall Rule when ready (requires Administrator confirmation)."),
                       hostingMode == HostingMode::LocalOnly ? CheckStatus::Pass : (fw.error.isEmpty() ? CheckStatus::Unverified : CheckStatus::Warning)});
#else
    const auto fw = buildLinuxFirewallGuidance(target, props);
    rep.checks.append({QStringLiteral("os-firewall"), QStringLiteral("Firewall"),
                       QStringLiteral("Linux firewall check"),
                       hostingMode == HostingMode::LocalOnly
                           ? QStringLiteral("Localhost-only hosting requires no external firewall rule.")
                           : fw.summary,
                       fw.manualCommands.join(QStringLiteral("\n")),
                       hostingMode == HostingMode::LocalOnly ? CheckStatus::Pass : CheckStatus::Unverified});
#endif

    // 6. DDNS & NAT / CGNAT analysis
    if (hostingMode == HostingMode::Internet) {
        if (!rep.ddnsHostname.isEmpty() && resolveDns) {
            const QHostInfo hostInfo = QHostInfo::fromName(rep.ddnsHostname);
            for (const QHostAddress &addr : hostInfo.addresses()) {
                if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
                    rep.ddnsResolvedIp = addr.toString();
                    break;
                }
            }
            if (rep.ddnsResolvedIp.isEmpty()) {
                rep.checks.append({QStringLiteral("ddns-dns"), QStringLiteral("DDNS"),
                                   QStringLiteral("DDNS DNS resolution"),
                                   QStringLiteral("Could not resolve IPv4 A record for \"%1\".").arg(rep.ddnsHostname),
                                   QStringLiteral("Verify the DDNS hostname and trigger a DDNS update."),
                                   CheckStatus::Warning});
            } else if (!rep.discoveredPublicIp.isEmpty() && rep.ddnsResolvedIp != rep.discoveredPublicIp) {
                rep.checks.append({QStringLiteral("ddns-dns"), QStringLiteral("DDNS"),
                                   QStringLiteral("Stale DDNS record detected"),
                                   QStringLiteral("%1 currently resolves to %2, which differs from public IP %3.")
                                       .arg(rep.ddnsHostname, rep.ddnsResolvedIp, rep.discoveredPublicIp),
                                   QStringLiteral("Update your DDNS record (e.g., DuckDNS Update) so players reach %1.").arg(rep.discoveredPublicIp),
                                   CheckStatus::Warning});
            } else {
                rep.checks.append({QStringLiteral("ddns-dns"), QStringLiteral("DDNS"),
                                   QStringLiteral("DDNS DNS resolution"),
                                   QStringLiteral("%1 resolves to %2.").arg(rep.ddnsHostname, rep.ddnsResolvedIp),
                                   {}, CheckStatus::Pass});
            }
        }

        if (!rep.routerWanIp.isEmpty()) {
            if (isCgnatIpv4(rep.routerWanIp)) {
                rep.suspectedCgnat = true;
                rep.checks.append({QStringLiteral("cgnat"), QStringLiteral("NAT / CGNAT"),
                                   QStringLiteral("Suspected Carrier-Grade NAT (CGNAT)"),
                                   QStringLiteral("Router WAN IP %1 falls inside 100.64.0.0/10 (RFC 6598). Inbound router port forwarding usually cannot reach the internet under CGNAT.").arg(rep.routerWanIp),
                                   QStringLiteral("Contact your ISP for a public IPv4 address or host over IPv6 / an authorized relay."),
                                   CheckStatus::Warning});
            } else if (isPrivateIpv4(rep.routerWanIp)) {
                rep.suspectedPrivateWan = true;
                rep.checks.append({QStringLiteral("double-nat"), QStringLiteral("NAT / CGNAT"),
                                   QStringLiteral("Suspected Double NAT"),
                                   QStringLiteral("Router WAN IP %1 is a private address behind an upstream modem/router.").arg(rep.routerWanIp),
                                   QStringLiteral("Put the upstream ISP modem in bridge mode or forward UDP port %1 through both routers.").arg(rep.port4),
                                   CheckStatus::Warning});
            } else if (!rep.discoveredPublicIp.isEmpty() && rep.routerWanIp != rep.discoveredPublicIp) {
                rep.suspectedCgnat = true;
                rep.checks.append({QStringLiteral("wan-mismatch"), QStringLiteral("NAT / CGNAT"),
                                   QStringLiteral("Router WAN vs. public IP mismatch"),
                                   QStringLiteral("Router WAN (%1) does not match discovered public IP (%2); CGNAT or upstream NAT is likely.").arg(rep.routerWanIp, rep.discoveredPublicIp),
                                   QStringLiteral("Verify inbound UDP reachability from an external mobile/cellular client."),
                                   CheckStatus::Warning});
            } else {
                rep.checks.append({QStringLiteral("wan-match"), QStringLiteral("NAT / CGNAT"),
                                   QStringLiteral("Public WAN IP matches"),
                                   QStringLiteral("Router WAN IP (%1) matches your public IP — single-router NAT looks healthy.").arg(rep.routerWanIp),
                                   {}, CheckStatus::Pass});
            }
        }

        rep.checks.append({QStringLiteral("external-udp-truth"), QStringLiteral("External Test"),
                           QStringLiteral("External UDP/Minecraft client verification"),
                           QStringLiteral("Unverified locally — DNS resolution and local listening sockets do not prove external router UDP forwarding."),
                           QStringLiteral("Test joining from a device outside your Wi-Fi (e.g., mobile cellular hotspot) after applying firewall/port-forwarding."),
                           CheckStatus::Unverified});
    }

    return rep;
}

ServerProperties buildNetherNetRecommendation(const ServerProperties &current, const QString &validatedPublicIp)
{
    ServerProperties patch = current;
    patch.insert(QStringLiteral("transport"), QStringLiteral("nethernet"));
    if (content::isValidLiteralIp(validatedPublicIp) && !validatedPublicIp.trimmed().isEmpty())
        patch.insert(QStringLiteral("server-public-ip"), validatedPublicIp.trimmed());
    if (!patch.contains(QStringLiteral("server-udp-ports")) && patch.contains(QStringLiteral("server-port")))
        patch.insert(QStringLiteral("server-udp-ports"), patch.value(QStringLiteral("server-port")));
    return patch;
}

FirewallRulePlan buildWindowsFirewallPlan(const ServerDefinition &server, const ServerProperties &props)
{
    FirewallRulePlan plan;
    plan.serverId = server.id;
    plan.localPort = props.value(QStringLiteral("server-port"), QString::number(server.port)).toInt();
    plan.localIpv6Port = props.value(QStringLiteral("server-portv6"), QString::number(server.ipv6Port)).toInt();
    if (plan.localPort < 1 || plan.localPort > 65535) plan.localPort = 19132;
    if (plan.localIpv6Port < 1 || plan.localIpv6Port > 65535) plan.localIpv6Port = 19133;

    const QString exe = !server.executable.trimmed().isEmpty()
        ? QDir::toNativeSeparators(QFileInfo(server.executable.trimmed()).absoluteFilePath())
        : QString{};
    plan.executablePath = exe;
    plan.ruleName = QStringLiteral("EndstoneManager-%1-UDP").arg(sanitizeRuleSegment(server.id.isEmpty() ? server.name : server.id));

    if (exe.isEmpty() || containsUnsafeShellChars(exe) || containsUnsafeShellChars(plan.ruleName)) {
        plan.error = QStringLiteral("A safe local executable path is required to scope a Windows Firewall rule.");
        return plan;
    }

    plan.addRuleArgs = {
        QStringLiteral("advfirewall"), QStringLiteral("firewall"), QStringLiteral("add"), QStringLiteral("rule"),
        QStringLiteral("name=%1").arg(plan.ruleName),
        QStringLiteral("dir=in"), QStringLiteral("action=allow"), QStringLiteral("protocol=UDP"),
        QStringLiteral("localport=%1,%2").arg(plan.localPort).arg(plan.localIpv6Port),
        QStringLiteral("program=%1").arg(exe),
        QStringLiteral("profile=private,public,domain"), QStringLiteral("enable=yes")
    };
    plan.removeRuleArgs = {
        QStringLiteral("advfirewall"), QStringLiteral("firewall"), QStringLiteral("delete"), QStringLiteral("rule"),
        QStringLiteral("name=%1").arg(plan.ruleName)
    };
    plan.summary = QStringLiteral("Inbound UDP allow rule \"%1\" for ports %2, %3 bound strictly to %4")
                       .arg(plan.ruleName).arg(plan.localPort).arg(plan.localIpv6Port).arg(exe);
    plan.manualCommands = {
        QStringLiteral("netsh advfirewall firewall add rule name=\"%1\" dir=in action=allow protocol=UDP localport=%2,%3 program=\"%4\" enable=yes")
            .arg(plan.ruleName).arg(plan.localPort).arg(plan.localIpv6Port).arg(exe)
    };
    return plan;
}

FirewallRulePlan buildLinuxFirewallGuidance(const ServerDefinition &server, const ServerProperties &props)
{
    FirewallRulePlan plan;
    plan.serverId = server.id;
    plan.localPort = props.value(QStringLiteral("server-port"), QString::number(server.port)).toInt();
    plan.localIpv6Port = props.value(QStringLiteral("server-portv6"), QString::number(server.ipv6Port)).toInt();
    plan.ruleName = QStringLiteral("EndstoneManager-%1").arg(sanitizeRuleSegment(server.id.isEmpty() ? server.name : server.id));

    QString detected = QStringLiteral("none detected");
    if (!QStandardPaths::findExecutable(QStringLiteral("ufw")).isEmpty()) detected = QStringLiteral("ufw");
    else if (!QStandardPaths::findExecutable(QStringLiteral("firewall-cmd")).isEmpty()) detected = QStringLiteral("firewalld");
    else if (!QStandardPaths::findExecutable(QStringLiteral("nft")).isEmpty()) detected = QStringLiteral("nftables");

    plan.summary = QStringLiteral("Detected firewall tool: %1. Inbound UDP ports %2 and %3 are required for remote play.").arg(detected).arg(plan.localPort).arg(plan.localIpv6Port);
    plan.manualCommands = {
        QStringLiteral("sudo ufw allow %1/udp && sudo ufw allow %2/udp").arg(plan.localPort).arg(plan.localIpv6Port),
        QStringLiteral("sudo firewall-cmd --permanent --add-port=%1/udp --add-port=%2/udp && sudo firewall-cmd --reload").arg(plan.localPort).arg(plan.localIpv6Port)
    };
    return plan;
}

QString applyWindowsFirewallPlanElevated(const FirewallRulePlan &plan, bool remove)
{
    if (!plan.error.isEmpty()) return plan.error;
#ifdef Q_OS_WIN
    const QStringList &args = remove ? plan.removeRuleArgs : plan.addRuleArgs;
    if (args.isEmpty()) return QStringLiteral("No firewall rule arguments prepared.");
    QStringList quoted;
    for (const QString &a : args) {
        if (containsUnsafeShellChars(a)) return QStringLiteral("Unsafe character detected in firewall rule parameter.");
        quoted.append(a.contains(QLatin1Char(' ')) ? (QLatin1Char('"') + a + QLatin1Char('"')) : a);
    }
    const std::wstring argStr = quoted.join(QLatin1Char(' ')).toStdWString();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = L"netsh.exe";
    sei.lpParameters = argStr.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) {
        const DWORD err = GetLastError();
        if (err == ERROR_CANCELLED)
            return QStringLiteral("Administrator approval was cancelled by the user.");
        return QStringLiteral("Windows UAC elevation failed (error %1).").arg(err);
    }
    DWORD exitCode = 0;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 15000);
        GetExitCodeProcess(sei.hProcess, &exitCode);
        CloseHandle(sei.hProcess);
    }
    return exitCode == 0 ? QString{} : QStringLiteral("netsh.exe returned exit code %1.").arg(exitCode);
#else
    Q_UNUSED(remove);
    return QStringLiteral("Automated Windows Firewall elevation is available on Windows only.");
#endif
}

void fetchPublicIpAsync(QObject *context,
                        std::function<void(const QString &ip, const QString &error)> callback,
                        const QString &endpointOverride)
{
    const QUrl url = endpointOverride.trimmed().isEmpty()
        ? QUrl(QStringLiteral("https://api.ipify.org?format=text"))
        : QUrl(endpointOverride.trimmed());
    if (!isSafeEndpointUrl(url)) {
        if (callback) callback({}, QStringLiteral("Refused insecure non-HTTPS public IP endpoint."));
        return;
    }

    QNetworkRequest req(url);
    req.setTransferTimeout(6000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto *reply = sharedNetwork().get(req);
    const bool hasContext = context != nullptr;
    QPointer<QObject> guard(context);
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, guard, hasContext, cb = std::move(callback)]() {
        reply->deleteLater();
        if (hasContext && guard.isNull()) return;
        if (reply->error() != QNetworkReply::NoError) {
            if (cb) cb({}, redactNetworkSecrets(reply->errorString()));
            return;
        }
        const QString text = QString::fromUtf8(reply->read(128)).trimmed();
        QHostAddress addr;
        if (text.isEmpty() || !addr.setAddress(text)) {
            if (cb) cb({}, QStringLiteral("Public IP service returned an unexpected non-IP response."));
            return;
        }
        if (cb) cb(addr.toString(), {});
    });
}

void updateDuckDnsAsync(const QString &domain,
                        const QString &token,
                        const QString &ip,
                        QObject *context,
                        std::function<void(bool ok, const QString &message)> callback,
                        const QString &endpointOverride)
{
    const QString normDomain = normalizeDuckDnsDomain(domain);
    const QString cleanToken = token.trimmed();
    const QString cleanIp = ip.trimmed();
    if (!isValidDuckDnsSubdomain(normDomain)) {
        if (callback) callback(false, QStringLiteral("Enter a valid DuckDNS subdomain (letters, digits, hyphens)."));
        return;
    }
    if (cleanToken.isEmpty() || containsUnsafeShellChars(cleanToken)) {
        if (callback) callback(false, QStringLiteral("Enter a valid DuckDNS token before updating."));
        return;
    }
    if (!cleanIp.isEmpty() && !content::isValidLiteralIp(cleanIp)) {
        if (callback) callback(false, QStringLiteral("Optional DuckDNS IP override must be a valid literal IP."));
        return;
    }

    QUrl url = endpointOverride.trimmed().isEmpty()
        ? QUrl(QStringLiteral("https://www.duckdns.org/update"))
        : QUrl(endpointOverride.trimmed());
    if (!isSafeEndpointUrl(url)) {
        if (callback) callback(false, QStringLiteral("Refused insecure non-HTTPS DuckDNS endpoint."));
        return;
    }

    QUrlQuery query(url);
    query.addQueryItem(QStringLiteral("domains"), normDomain);
    query.addQueryItem(QStringLiteral("token"), cleanToken);
    if (!cleanIp.isEmpty()) query.addQueryItem(QStringLiteral("ip"), cleanIp);
    url.setQuery(query);

    QNetworkRequest req(url);
    req.setTransferTimeout(8000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto *reply = sharedNetwork().get(req);
    const bool hasContext = context != nullptr;
    QPointer<QObject> guard(context);
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, guard, hasContext, cleanToken, normDomain, cb = std::move(callback)]() {
        reply->deleteLater();
        if (hasContext && guard.isNull()) return;
        if (reply->error() != QNetworkReply::NoError) {
            if (cb) cb(false, redactNetworkSecrets(reply->errorString(), cleanToken));
            return;
        }
        const QString body = QString::fromUtf8(reply->read(64)).trimmed();
        if (body.compare(QLatin1String("OK"), Qt::CaseInsensitive) == 0) {
            if (cb) cb(true, QStringLiteral("DuckDNS accepted update for %1.duckdns.org.").arg(normDomain));
        } else {
            if (cb) cb(false, QStringLiteral("DuckDNS rejected update (%1).").arg(redactNetworkSecrets(body, cleanToken)));
        }
    });
}

QString checkStatusLabel(CheckStatus status)
{
    switch (status) {
    case CheckStatus::Pass: return QStringLiteral("PASS");
    case CheckStatus::Warning: return QStringLiteral("WARN");
    case CheckStatus::Fail: return QStringLiteral("FAIL");
    case CheckStatus::Unavailable: return QStringLiteral("UNAVAILABLE");
    case CheckStatus::Unverified: return QStringLiteral("UNVERIFIED");
    }
    return QStringLiteral("UNVERIFIED");
}

QString hostingModeLabel(HostingMode mode)
{
    switch (mode) {
    case HostingMode::LocalOnly: return QStringLiteral("Local computer only");
    case HostingMode::Lan: return QStringLiteral("Local network (LAN)");
    case HostingMode::Internet: return QStringLiteral("Internet hosting");
    }
    return QStringLiteral("Local network (LAN)");
}

} // namespace network
