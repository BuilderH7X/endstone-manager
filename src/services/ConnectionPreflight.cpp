#include "services/ConnectionPreflight.hpp"
#include "content/BedrockPacks.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerManager.hpp"
#include "services/CompanionInstaller.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkInterface>
#include <QSettings>
#include <cstddef>
#include <memory>
#include <optional>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <qt_windows.h>
#include <iphlpapi.h>
#include <netfw.h>
#include <objbase.h>
#include <sddl.h>
#include <QLibrary>
#include <vector>
#endif

namespace {
QString tr(const char *message)
{
    return QCoreApplication::translate("ConnectionPreflight", message);
}

#ifdef Q_OS_WIN
template<class Table, class Read>
std::optional<unsigned> windowsEndpoints(int port, Read read)
{
    DWORD bytes = 0;
    if (read(nullptr, &bytes) != ERROR_INSUFFICIENT_BUFFER || bytes < sizeof(DWORD) || bytes > 4 * 1024 * 1024) return {};
    std::vector<DWORD> storage((bytes + sizeof(DWORD) - 1) / sizeof(DWORD));
    if (read(storage.data(), &bytes) != ERROR_SUCCESS || bytes < sizeof(DWORD)
        || bytes > storage.size() * sizeof(DWORD)) return {};
    const auto *table = reinterpret_cast<const Table *>(storage.data());
    const auto capacity = bytes >= offsetof(Table, table)
        ? (bytes - offsetof(Table, table)) / sizeof(table->table[0]) : 0;
    if (table->dwNumEntries > capacity) return {};
    unsigned matches = 0;
    for (DWORD i = 0; i < table->dwNumEntries; ++i)
        if (ntohs(static_cast<u_short>(table->table[i].dwLocalPort)) == port) ++matches;
    return matches;
}

QStringList firewallProfiles()
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return {tr("Windows Firewall policy unavailable.")};
    struct ComScope { ~ComScope() { CoUninitialize(); } } scope;
    INetFwPolicy2 *raw = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&raw))))
        return {tr("Windows Firewall policy unavailable.")};
    const auto release = [](INetFwPolicy2 *policy) { policy->Release(); };
    std::unique_ptr<INetFwPolicy2, decltype(release)> policy(raw, release);
    long active = 0;
    if (FAILED(policy->get_CurrentProfileTypes(&active))) return {tr("Active Windows Firewall profiles unavailable.")};
    QStringList result;
    for (const auto profile : {NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC}) {
        if (!(active & profile)) continue;
        const auto name = profile == NET_FW_PROFILE2_DOMAIN ? tr("Domain")
                        : profile == NET_FW_PROFILE2_PRIVATE ? tr("Private") : tr("Public");
        VARIANT_BOOL enabled = VARIANT_FALSE;
        if (FAILED(policy->get_FirewallEnabled(profile, &enabled))) {
            result << tr("%1 firewall profile: unavailable").arg(name);
            continue;
        }
        result << tr("%1 firewall profile: %2").arg(name, enabled != VARIANT_FALSE ? tr("Enabled") : tr("Disabled"));
    }
    return result.isEmpty() ? QStringList{tr("No active Windows Firewall profiles were reported.")} : result;
}

QStringList minecraftLoopback()
{
    wchar_t systemPath[MAX_PATH]{};
    const auto length = GetSystemDirectoryW(systemPath, MAX_PATH);
    if (!length || length >= MAX_PATH) return {tr("Minecraft app loopback policy unavailable.")};
    QLibrary firewall(QDir(QString::fromWCharArray(systemPath, length)).filePath("FirewallAPI.dll"));
    using ReadConfig = DWORD (WINAPI *)(DWORD *, PSID_AND_ATTRIBUTES *);
    const auto read = reinterpret_cast<ReadConfig>(firewall.resolve("NetworkIsolationGetAppContainerConfig"));
    DWORD count = 0;
    PSID_AND_ATTRIBUTES entries = nullptr;
    if (!read || read(&count, &entries) != ERROR_SUCCESS)
        return {tr("Minecraft app loopback policy unavailable.")};
    QStringList report;
    const auto describe = [&](const QString &client, const wchar_t *sidString) {
        PSID sid = nullptr;
        if (!ConvertStringSidToSidW(sidString, &sid)) return;
        bool allowed = false;
        for (DWORD i = 0; i < count; ++i)
            if (entries[i].Sid && EqualSid(sid, entries[i].Sid)) allowed = true;
        LocalFree(sid);
        report << tr("%1 local loopback exemption: %2").arg(client, allowed ? tr("Listed") : tr("Missing"));
    };
    describe(tr("Minecraft for Windows"), L"S-1-15-2-1958404141-86561845-1752920682-3514627264-368642714-62675701-733520436");
    describe(tr("Minecraft Preview"), L"S-1-15-2-424268864-5579737-879501358-346833251-474568803-887069379-4040235476");
    if (entries) {
        for (DWORD i = 0; i < count; ++i)
            if (entries[i].Sid) HeapFree(GetProcessHeap(), 0, entries[i].Sid);
        HeapFree(GetProcessHeap(), 0, entries);
    }
    report << tr("Loopback exemptions apply to a Minecraft client running on this PC.");
    return report;
}
#endif

#ifdef Q_OS_LINUX
std::optional<unsigned> linuxEndpoints(const QString &protocol, int port)
{
    QFile table("/proc/net/" + protocol);
    if (!table.open(QIODevice::ReadOnly)) return {};
    table.readLine();
    unsigned count = 0;
    for (int examined = 0; !table.atEnd() && examined < 32768; ++examined) {
        const auto row = table.readLine(1024).simplified().split(' ');
        if (row.size() < 4 || (protocol.startsWith("tcp") && row.at(3) != "0A")) continue;
        if (row.at(1).split(':').value(1).toInt(nullptr, 16) == port) ++count;
    }
    return table.atEnd() ? std::optional(count) : std::nullopt;
}
#endif
}

QString connectionPreflight(const ServerDefinition &server, bool running)
{
    QStringList report{server.name, versionSummary(server), {}};
    const QDir root(server.directory);
    const QFileInfo executable(server.executable);
    report << tr("Launch executable: %1").arg(executable.isFile() && executable.isExecutable()
        ? QDir::toNativeSeparators(executable.absoluteFilePath()) : tr("Missing or not executable"));
    const auto canonical = serverPathKey(server.directory);
    for (const auto &component : canonical.split('/')) {
        if (component.compare("OneDrive", Qt::CaseInsensitive) == 0 || component.startsWith("OneDrive - ", Qt::CaseInsensitive)) {
            report << tr("This directory is under OneDrive. Verify it is fully local before running the server.");
            break;
        }
    }
#ifdef Q_OS_LINUX
    if (server.endstone == "0.11.17" && canonical.contains(' '))
        report << tr("Endstone 0.11.17 on Linux requires a server directory without spaces.");
#endif
    if (!running && ServerManager::directoryInUse(server.directory))
        report << tr("A Bedrock process is already using this directory.");
    const auto properties = content::pathWithoutLinks(root.path(), "server.properties") ? readServerProperties(root.path()) : ServerProperties{};
    const int v4 = properties.value("server-port", QString::number(server.port)).toInt();
    const int v6 = properties.value("server-portv6", QString::number(server.ipv6Port)).toInt();
    const auto transport = properties.value("transport", "nethernet");
    report << QString{} << tr("Configured address: %1 · transport: %2").arg(server.addressWithPort(), transport)
           << tr("IPv4 UDP port %1 · IPv6 UDP port %2").arg(v4).arg(v6);
    if (transport == "nethernet") report << tr("NetherNet TCP signaling port %1").arg(v4);
    if (v4 < 1 || v4 > 65535 || v6 < 1 || v6 > 65535 || v4 == v6)
        report << tr("Choose two distinct ports from 1 through 65535.");
    const auto endpoint = [&](const QString &name, int port, std::optional<unsigned> count) {
        if (port < 1 || port > 65535) return;
        report << tr("%1 %2 · %3").arg(name).arg(port).arg(count
            ? (*count ? tr("%1 local endpoints in use").arg(*count) : tr("No matching local endpoint observed"))
            : tr("Endpoint table unavailable"));
    };
#ifdef Q_OS_WIN
    endpoint("UDP IPv4", v4, windowsEndpoints<MIB_UDPTABLE_OWNER_PID>(v4, [](void *p, DWORD *bytes) {
        return GetExtendedUdpTable(p, bytes, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0);
    }));
    endpoint("UDP IPv6", v6, windowsEndpoints<MIB_UDP6TABLE_OWNER_PID>(v6, [](void *p, DWORD *bytes) {
        return GetExtendedUdpTable(p, bytes, FALSE, AF_INET6, UDP_TABLE_OWNER_PID, 0);
    }));
    if (transport == "nethernet") {
        endpoint("TCP IPv4", v4, windowsEndpoints<MIB_TCPTABLE_OWNER_PID>(v4, [](void *p, DWORD *bytes) {
            return GetExtendedTcpTable(p, bytes, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
        }));
        endpoint("TCP IPv6", v4, windowsEndpoints<MIB_TCP6TABLE_OWNER_PID>(v4, [](void *p, DWORD *bytes) {
            return GetExtendedTcpTable(p, bytes, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_LISTENER, 0);
        }));
    }
    report << QString{} << firewallProfiles() << minecraftLoopback();
    const QSettings vc("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x64",
                       QSettings::Registry64Format);
    report << tr("Visual C++ x64 runtime registry: %1")
        .arg(vc.value("Installed").toInt() == 1 ? vc.value("Version", tr("Installed")).toString() : tr("Unavailable"));
#elif defined(Q_OS_LINUX)
    endpoint("UDP IPv4", v4, linuxEndpoints("udp", v4));
    endpoint("UDP IPv6", v6, linuxEndpoints("udp6", v6));
    if (transport == "nethernet") {
        endpoint("TCP IPv4", v4, linuxEndpoints("tcp", v4));
        endpoint("TCP IPv6", v4, linuxEndpoints("tcp6", v4));
    }
#endif
    report << (running ? tr("Matching endpoints may belong to the running server.")
                       : tr("An occupied port can block startup when the configured bind addresses overlap."));
    QStringList addresses;
    for (const auto &address : QNetworkInterface::allAddresses()) {
        if (!address.isLoopback() && !address.isLinkLocal() && addresses.size() < 16)
            addresses.append(address.toString());
    }
    report << tr("Local addresses: %1").arg(addresses.isEmpty() ? tr("Unavailable") : addresses.join(", "));
    report << tr("Xbox authentication: %1 · allowlist: %2").arg(properties.value("online-mode", tr("Engine default")),
        properties.value("allow-list", tr("Engine default")));
    report << tr("Companion: %1").arg(server.leviLamina.isEmpty()
        ? companionInstallationStatus(inspectCompanion(server)) : tr("Native LeviLamina telemetry unverified"));
    const auto world = properties.value("level-name", "Bedrock level");
    const auto references = content::worldPacks(root.path(), world);
    if (!references.error.isEmpty()) report << tr("World pack configuration: %1").arg(references.error);
    else report << tr("Configured world pack references: %1 behavior · %2 resource")
        .arg(references.behavior.size()).arg(references.resources.size());
    return report.join('\n');
}
