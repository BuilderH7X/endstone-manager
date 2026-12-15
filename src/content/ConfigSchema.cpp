#include "content/ConfigSchema.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerProcess.hpp"
#include "services/OptimizerIntegration.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUdpSocket>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace content {
namespace {

constexpr int maxHistoryRevisions = 25;

QList<QPair<int, int>> expandUdpPorts(const QString &spec)
{
    QList<QPair<int, int>> ranges;
    for (const QString &rawPart : spec.split(',', Qt::SkipEmptyParts)) {
        const QString part = rawPart.trimmed();
        const int dash = part.indexOf('-');
        if (dash >= 0) {
            bool okA = false, okB = false;
            const int a = part.left(dash).trimmed().toInt(&okA);
            const int b = part.mid(dash + 1).trimmed().toInt(&okB);
            if (okA && okB && a >= 1 && b <= 65535 && a <= b)
                ranges.append({a, b});
        } else {
            bool ok = false;
            const int p = part.toInt(&ok);
            if (ok && p >= 1 && p <= 65535)
                ranges.append({p, p});
        }
    }
    return ranges;
}

bool rangesOverlap(const QList<QPair<int, int>> &a, const QList<QPair<int, int>> &b, int *samplePort = nullptr)
{
    for (const auto &ra : a) {
        for (const auto &rb : b) {
            const int lo = (std::max)(ra.first, rb.first);
            const int hi = (std::min)(ra.second, rb.second);
            if (lo <= hi) {
                if (samplePort) *samplePort = lo;
                return true;
            }
        }
    }
    return false;
}

bool canBindUdpPort(int port, bool ipv6)
{
    if (port < 1 || port > 65535) return false;
    QUdpSocket socket;
    const QHostAddress addr = ipv6 ? QHostAddress(QHostAddress::AnyIPv6) : QHostAddress(QHostAddress::AnyIPv4);
    const bool bound = socket.bind(addr, static_cast<quint16>(port), QAbstractSocket::DontShareAddress);
    if (bound) socket.close();
    return bound;
}

bool comparePropertyValues(const QString &key, const QString &left, const QString &right)
{
    if (isSensitiveKeyName(key))
        return left == right;
    return left.trimmed() == right.trimmed();
}

} // namespace

bool isSensitiveKeyName(const QString &key)
{
    static const QRegularExpression sensitive(QStringLiteral("(password|passcode|secret|token|api[_ -]?key|credential)"),
                                               QRegularExpression::CaseInsensitiveOption);
    return sensitive.match(key).hasMatch();
}

QString loaderKeyForServer(const ServerDefinition &server)
{
    if (!server.leviLamina.isEmpty()) return QStringLiteral("levilamina");
    if (!server.endstone.isEmpty()) return QStringLiteral("endstone");
    return QStringLiteral("bds");
}

QVersionNumber parseBdsVersion(const QString &minecraftVersion)
{
    QString cleaned = minecraftVersion.trimmed();
    if (cleaned.startsWith('v', Qt::CaseInsensitive))
        cleaned.remove(0, 1);
    const QVersionNumber parsed = QVersionNumber::fromString(cleaned);
    if (parsed.isNull()) return {};
    // Normalize 26.70 style version strings into 1.26.70 for range checks.
    if (parsed.majorVersion() >= 20 && parsed.majorVersion() < 100)
        return QVersionNumber({1, parsed.majorVersion(), parsed.minorVersion(), parsed.microVersion()});
    return parsed;
}

bool isPropertySupported(const PropertySpec &spec, const QString &bdsVersion, const QString &loader)
{
    if (!spec.supportedLoaders.isEmpty() && !loader.isEmpty() && !spec.supportedLoaders.contains(loader))
        return false;
    const QVersionNumber ver = parseBdsVersion(bdsVersion);
    if (ver.isNull())
        return true;
    if (!spec.minBdsVersion.isEmpty()) {
        const QVersionNumber minVer = parseBdsVersion(spec.minBdsVersion);
        if (!minVer.isNull() && ver < minVer)
            return false;
    }
    if (!spec.maxBdsVersion.isEmpty()) {
        const QVersionNumber maxVer = parseBdsVersion(spec.maxBdsVersion);
        if (!maxVer.isNull() && ver > maxVer)
            return false;
    }
    return true;
}

QList<PropertySpec> serverPropertySchemaForVersion(const QString &bdsVersion, const QString &loader)
{
    const QList<PropertySpec> all{
        // General
        {QStringLiteral("server-name"), QStringLiteral("Server name"),
         QStringLiteral("Name displayed in Minecraft Bedrock server lists and LAN discovery."),
         PropertyCategory::General, PropertyType::String, QStringLiteral("Dedicated Server"),
         {}, 0, 0, false, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("motd"), QStringLiteral("name"), QStringLiteral("title")}, false},

        {QStringLiteral("max-players"), QStringLiteral("Maximum players"),
         QStringLiteral("Maximum number of concurrent players permitted on this server."),
         PropertyCategory::General, PropertyType::Integer, QStringLiteral("10"),
         {}, 1, 65535, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false,
         QStringLiteral("Higher player counts increase CPU, RAM, and outbound network bandwidth."),
         {QStringLiteral("slots"), QStringLiteral("player limit"), QStringLiteral("max players")}, false},

        {QStringLiteral("gamemode"), QStringLiteral("Default game mode"),
         QStringLiteral("Game mode assigned to new players joining the world."),
         PropertyCategory::General, PropertyType::Enumeration, QStringLiteral("survival"),
         {QStringLiteral("survival"), QStringLiteral("creative"), QStringLiteral("adventure")},
         0, 0, false, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("mode"), QStringLiteral("survival"), QStringLiteral("creative")}, false},

        {QStringLiteral("force-gamemode"), QStringLiteral("Force default game mode"),
         QStringLiteral("Reset players back to the default game mode every time they join."),
         PropertyCategory::General, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("reset gamemode"), QStringLiteral("force mode")}, false},

        {QStringLiteral("difficulty"), QStringLiteral("Difficulty"),
         QStringLiteral("World combat, hunger, and mob behavior difficulty."),
         PropertyCategory::General, PropertyType::Enumeration, QStringLiteral("easy"),
         {QStringLiteral("peaceful"), QStringLiteral("easy"), QStringLiteral("normal"), QStringLiteral("hard")},
         0, 0, false, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("peaceful"), QStringLiteral("hard"), QStringLiteral("mobs")}, false},

        {QStringLiteral("level-name"), QStringLiteral("Active world folder"),
         QStringLiteral("Folder name under worlds/ that BDS loads on startup. Existing worlds keep their chunks; entering a new name creates a new world."),
         PropertyCategory::General, PropertyType::DirectoryName, QStringLiteral("Bedrock level"),
         {}, 0, 0, false, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("world"), QStringLiteral("level"), QStringLiteral("folder")}, false},

        {QStringLiteral("level-seed"), QStringLiteral("World generation seed"),
         QStringLiteral("Seed used ONLY when generating a brand-new world folder. Changing this does not regenerate chunks in an existing world."),
         PropertyCategory::General, PropertyType::OptionalString, QString{},
         {}, 0, 0, false, {}, {}, {}, RestartRequirement::NewWorldOnly, {}, {}, false, {},
         {QStringLiteral("seed"), QStringLiteral("terrain"), QStringLiteral("new world")}, false},

        {QStringLiteral("default-player-permission-level"), QStringLiteral("Default player permission"),
         QStringLiteral("Permission level assigned to players joining for the first time."),
         PropertyCategory::General, PropertyType::Enumeration, QStringLiteral("member"),
         {QStringLiteral("visitor"), QStringLiteral("member"), QStringLiteral("operator")},
         0, 0, false, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, true, {},
         {QStringLiteral("permissions"), QStringLiteral("op"), QStringLiteral("visitor")}, false},

        {QStringLiteral("allow-list"), QStringLiteral("Require allowlist"),
         QStringLiteral("Only allow players listed in allowlist.json to join (requires Online authentication enabled)."),
         PropertyCategory::General, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, QStringLiteral("online-mode"), QStringLiteral("true"), true, {},
         {QStringLiteral("whitelist"), QStringLiteral("allowlist"), QStringLiteral("private server")}, false},

        // Gameplay
        {QStringLiteral("allow-cheats"), QStringLiteral("Allow cheats"),
         QStringLiteral("Permits operator commands and cheats. Enabling cheats permanently disables Xbox/Bedrock achievements on the loaded world."),
         PropertyCategory::Gameplay, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("commands"), QStringLiteral("cheats"), QStringLiteral("achievements")}, false},

        {QStringLiteral("view-distance"), QStringLiteral("View distance (chunks)"),
         QStringLiteral("Maximum chunk view radius sent to each player."),
         PropertyCategory::Gameplay, PropertyType::Integer, QStringLiteral("32"),
         {}, 5, 128, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false,
         QStringLiteral("Higher values significantly increase RAM, chunk disk I/O, and network upload."),
         {QStringLiteral("render distance"), QStringLiteral("chunks")}, false},

        {QStringLiteral("tick-distance"), QStringLiteral("Simulation distance (chunks)"),
         QStringLiteral("Radius around players where redstone, entities, and crops actively tick (4–12 chunks)."),
         PropertyCategory::Gameplay, PropertyType::Integer, QStringLiteral("4"),
         {}, 4, 12, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false,
         QStringLiteral("Each step above 4 increases active entity/chunk MSPT quadratically."),
         {QStringLiteral("simulation distance"), QStringLiteral("sim distance"), QStringLiteral("ticking")}, false},

        {QStringLiteral("player-idle-timeout"), QStringLiteral("Player idle timeout (minutes)"),
         QStringLiteral("Minutes of inactivity before disconnecting a player (0 disables auto-kick)."),
         PropertyCategory::Gameplay, PropertyType::Integer, QStringLiteral("30"),
         {}, 0, 1440, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("afk"), QStringLiteral("idle"), QStringLiteral("timeout")}, false},

        {QStringLiteral("texturepack-required"), QStringLiteral("Require resource packs"),
         QStringLiteral("Require players to accept server resource packs before joining."),
         PropertyCategory::Gameplay, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("resource packs"), QStringLiteral("texture pack")}, false},

        {QStringLiteral("server-authoritative-movement"), QStringLiteral("Movement validation mode"),
         QStringLiteral("Controls whether movement anti-desync correction runs on the server."),
         PropertyCategory::Gameplay, PropertyType::Enumeration, QStringLiteral("server-auth"),
         {QStringLiteral("client-auth"), QStringLiteral("server-auth"), QStringLiteral("server-auth-with-rewind")},
         0, 0, false, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, true, {},
         {QStringLiteral("movement"), QStringLiteral("anti-cheat"), QStringLiteral("rewind")}, true},

        {QStringLiteral("server-authoritative-block-breaking"), QStringLiteral("Server-authoritative block breaking"),
         QStringLiteral("Compute block breaking progress on the server to limit fast-break cheating."),
         PropertyCategory::Gameplay, PropertyType::Boolean, QStringLiteral("true"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, true, {},
         {QStringLiteral("block breaking"), QStringLiteral("mining"), QStringLiteral("anti-cheat")}, true},

        {QStringLiteral("correct-player-movement"), QStringLiteral("Correct player movement"),
         QStringLiteral("Apply server position corrections when a client diverges from server simulation."),
         PropertyCategory::Gameplay, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("movement correction"), QStringLiteral("rubberband")}, true},

        {QStringLiteral("chat-restriction"), QStringLiteral("Chat restriction"),
         QStringLiteral("Controls whether player chat is allowed normally, dropped, or disabled."),
         PropertyCategory::Gameplay, PropertyType::Enumeration, QStringLiteral("None"),
         {QStringLiteral("None"), QStringLiteral("Dropped"), QStringLiteral("Disabled")},
         0, 0, false, QStringLiteral("1.20.0"), {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("chat"), QStringLiteral("mute")}, true},

        {QStringLiteral("disable-player-interaction"), QStringLiteral("Disable player interaction"),
         QStringLiteral("Prevents players from breaking, placing, or interacting with world blocks."),
         PropertyCategory::Gameplay, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("interaction"), QStringLiteral("hub"), QStringLiteral("readonly")}, true},

        // Network
        {QStringLiteral("server-port"), QStringLiteral("IPv4 UDP port"),
         QStringLiteral("Primary IPv4 UDP port listened on by Bedrock Dedicated Server (default 19132). Changing server.properties does not modify router port-forwarding or Windows/Linux firewall rules."),
         PropertyCategory::Network, PropertyType::Port, QStringLiteral("19132"),
         {}, 1, 65535, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("port"), QStringLiteral("ipv4"), QStringLiteral("udp"), QStringLiteral("raknet")}, false},

        {QStringLiteral("server-portv6"), QStringLiteral("IPv6 UDP port"),
         QStringLiteral("IPv6 UDP port listened on by Bedrock Dedicated Server (default 19133; must differ from server-port)."),
         PropertyCategory::Network, PropertyType::Port, QStringLiteral("19133"),
         {}, 1, 65535, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("ipv6"), QStringLiteral("portv6")}, false},

        {QStringLiteral("online-mode"), QStringLiteral("Online authentication (Microsoft / Xbox Live)"),
         QStringLiteral("Recommended ON. Verifies Microsoft/Xbox Live identity for joining players. Disabling this allows unauthenticated clients and breaks allowlist enforcement."),
         PropertyCategory::Network, PropertyType::Boolean, QStringLiteral("true"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, true, {},
         {QStringLiteral("auth"), QStringLiteral("xbox live"), QStringLiteral("online mode"), QStringLiteral("security")}, false},

        {QStringLiteral("enable-lan-visibility"), QStringLiteral("LAN server visibility"),
         QStringLiteral("Broadcasts this server to Minecraft clients on the local network."),
         PropertyCategory::Network, PropertyType::Boolean, QStringLiteral("true"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("lan"), QStringLiteral("local network"), QStringLiteral("broadcast")}, false},

        {QStringLiteral("transport"), QStringLiteral("Network transport"),
         QStringLiteral("RakNet uses traditional direct UDP port connections. NetherNet uses WebRTC/ICE transport and requires literal server-public-ip when accepting external players."),
         PropertyCategory::Network, PropertyType::Enumeration, QStringLiteral("raknet"),
         {QStringLiteral("raknet"), QStringLiteral("nethernet")},
         0, 0, false, QStringLiteral("1.21.50"), {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("raknet"), QStringLiteral("nethernet"), QStringLiteral("transport")}, false},

        {QStringLiteral("server-ip"), QStringLiteral("Local bind IP address (optional)"),
         QStringLiteral("Local network interface IP to bind to. Leave blank to bind all local interfaces (0.0.0.0). Different from server-public-ip."),
         PropertyCategory::Network, PropertyType::IpAddress, QString{},
         {}, 0, 0, false, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("bind ip"), QStringLiteral("local address"), QStringLiteral("interface")}, true},

        {QStringLiteral("server-public-ip"), QStringLiteral("Advertised public IP address (NetherNet)"),
         QStringLiteral("Literal public IPv4/IPv6 advertised to external NetherNet clients. Do NOT put a DuckDNS hostname here — BDS requires a literal IP address. Leave blank for LAN-only servers."),
         PropertyCategory::Network, PropertyType::IpAddress, QString{},
         {}, 0, 0, false, QStringLiteral("1.21.50"), {}, {}, RestartRequirement::RestartRequired,
         QStringLiteral("transport"), QStringLiteral("nethernet"), false, {},
         {QStringLiteral("public ip"), QStringLiteral("nethernet"), QStringLiteral("external ip"), QStringLiteral("duckdns")}, false},

        {QStringLiteral("server-udp-ports"), QStringLiteral("NetherNet UDP port range (optional)"),
         QStringLiteral("Comma-separated UDP ports or start-end ranges used for NetherNet ICE candidates (for example 19132 or 19132-19134)."),
         PropertyCategory::Network, PropertyType::PortRange, QString{},
         {}, 0, 0, false, QStringLiteral("1.21.50"), {}, {}, RestartRequirement::RestartRequired,
         QStringLiteral("transport"), QStringLiteral("nethernet"), false, {},
         {QStringLiteral("udp ports"), QStringLiteral("ice ports"), QStringLiteral("nethernet")}, true},

        // Performance
        {QStringLiteral("max-threads"), QStringLiteral("Maximum worker threads"),
         QStringLiteral("Maximum BDS thread pool workers (0 lets Bedrock choose automatically). Increasing max-threads alone does not guarantee higher TPS if single-thread chunk/entity ticks bottleneck."),
         PropertyCategory::Performance, PropertyType::Integer, QStringLiteral("8"),
         {}, 0, 1024, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false,
         QStringLiteral("Use 0 for Bedrock automatic selection or follow Endstone Optimizer hardware guidance."),
         {QStringLiteral("threads"), QStringLiteral("cores"), QStringLiteral("workers"), QStringLiteral("cpu")}, false},

        {QStringLiteral("compression-threshold"), QStringLiteral("Packet compression threshold (bytes)"),
         QStringLiteral("Minimum packet size in bytes before BDS compresses outgoing packets (1 = compress almost all packets, higher values trade bandwidth for slightly less CPU)."),
         PropertyCategory::Performance, PropertyType::Integer, QStringLiteral("1"),
         {}, 0, 65535, true, {}, {}, {}, RestartRequirement::RestartRequired, {}, {}, false,
         QStringLiteral("Default 1 minimizes bandwidth; 256–512 can lower compression CPU on high-bandwidth LANs."),
         {QStringLiteral("compression"), QStringLiteral("packet"), QStringLiteral("mtu")}, false},

        {QStringLiteral("compression-algorithm"), QStringLiteral("Compression codec"),
         QStringLiteral("Network packet compression codec supported by Bedrock Dedicated Server."),
         PropertyCategory::Performance, PropertyType::Enumeration, QStringLiteral("zlib"),
         {QStringLiteral("zlib"), QStringLiteral("snappy")},
         0, 0, false, QStringLiteral("1.20.0"), {}, {}, RestartRequirement::RestartRequired, {}, {}, false,
         QStringLiteral("Snappy prioritizes speed over compression ratio; zlib compresses smaller at higher CPU."),
         {QStringLiteral("zlib"), QStringLiteral("snappy"), QStringLiteral("codec")}, false},

        {QStringLiteral("content-log-file-enabled"), QStringLiteral("Write content log file"),
         QStringLiteral("Writes Bedrock add-on/pack diagnostics to disk log files."),
         PropertyCategory::Performance, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false,
         QStringLiteral("Enabling verbose disk logging adds small disk write overhead when packs emit warnings."),
         {QStringLiteral("content log"), QStringLiteral("disk log")}, true},

        {QStringLiteral("content-log-console-output-enabled"), QStringLiteral("Echo content errors to console"),
         QStringLiteral("Prints Bedrock add-on diagnostics directly into the server stdout console."),
         PropertyCategory::Performance, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("console log"), QStringLiteral("content errors")}, true},

        {QStringLiteral("emit-server-telemetry"), QStringLiteral("Emit BDS telemetry"),
         QStringLiteral("Enables Mojang Bedrock Dedicated Server built-in telemetry reporting."),
         PropertyCategory::Performance, PropertyType::Boolean, QStringLiteral("false"),
         {QStringLiteral("false"), QStringLiteral("true")}, 0, 0, false, {}, {}, {},
         RestartRequirement::RestartRequired, {}, {}, false, {},
         {QStringLiteral("telemetry"), QStringLiteral("analytics")}, true},
    };

    QList<PropertySpec> filtered;
    for (const auto &spec : all) {
        if (isPropertySupported(spec, bdsVersion, loader))
            filtered.append(spec);
    }
    return filtered;
}

QList<PropertySpec> serverPropertySchema(const ServerDefinition &server)
{
    return serverPropertySchemaForVersion(server.minecraft, loaderKeyForServer(server));
}

QList<PropertySpec> searchSchema(const QList<PropertySpec> &schema, const QString &query)
{
    const QString needle = query.trimmed().toLower();
    if (needle.isEmpty()) return schema;
    const QStringList terms = needle.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QList<PropertySpec> matches;
    for (const auto &spec : schema) {
        const QString haystack = (spec.key + ' ' + spec.title + ' ' + spec.description + ' '
                                  + categoryDisplayName(spec.category) + ' ' + spec.synonyms.join(' ')).toLower();
        bool allMatch = true;
        for (const QString &t : terms) {
            if (!haystack.contains(t)) {
                allMatch = false;
                break;
            }
        }
        if (allMatch) matches.append(spec);
    }
    return matches;
}

QList<ConfigPreset> performancePresets(const ServerDefinition &server)
{
    QList<ConfigPreset> presets;
    presets.append({QStringLiteral("low"), QStringLiteral("Low-resource server"),
        QStringLiteral("Conservative view/simulation distances and snappy compression for modest hardware or small VPS instances."),
        QStringLiteral("Built-in preset (does not alter authentication or cheats)"),
        {{QStringLiteral("view-distance"), QStringLiteral("12")},
         {QStringLiteral("tick-distance"), QStringLiteral("4")},
         {QStringLiteral("max-threads"), QStringLiteral("4")},
         {QStringLiteral("compression-threshold"), QStringLiteral("1")},
         {QStringLiteral("compression-algorithm"), QStringLiteral("snappy")}}});

    presets.append({QStringLiteral("balanced"), QStringLiteral("Balanced"),
        QStringLiteral("Bedrock defaults tuned for reliable small-to-medium multiplayer groups with low bandwidth overhead."),
        QStringLiteral("Built-in preset (standard BDS baseline)"),
        {{QStringLiteral("view-distance"), QStringLiteral("24")},
         {QStringLiteral("tick-distance"), QStringLiteral("4")},
         {QStringLiteral("max-threads"), QStringLiteral("0")},
         {QStringLiteral("compression-threshold"), QStringLiteral("1")},
         {QStringLiteral("compression-algorithm"), QStringLiteral("zlib")}}});

    presets.append({QStringLiteral("high"), QStringLiteral("High-capacity server"),
        QStringLiteral("Expanded view/simulation bounds with automatic threading; best paired with fast SSD storage and higher RAM."),
        QStringLiteral("Built-in preset (workload-dependent, not universally optimal)"),
        {{QStringLiteral("view-distance"), QStringLiteral("32")},
         {QStringLiteral("tick-distance"), QStringLiteral("6")},
         {QStringLiteral("max-threads"), QStringLiteral("0")},
         {QStringLiteral("compression-threshold"), QStringLiteral("256")},
         {QStringLiteral("compression-algorithm"), QStringLiteral("snappy")}}});

    const auto advisor = latestOptimizerAdvisor(server);
    const auto proposals = advisor.data.value(QStringLiteral("advisor")).toObject().value(QStringLiteral("server_properties")).toObject();
    if (!proposals.isEmpty()) {
        ServerProperties mapped;
        for (auto it = proposals.begin(); it != proposals.end(); ++it) {
            if (it.key() == QStringLiteral("online-mode")) continue; // Never weaken auth via preset
            const QString val = it.value().isString() ? it.value().toString()
                : it.value().isBool() ? (it.value().toBool() ? QStringLiteral("true") : QStringLiteral("false"))
                : QString::number(it.value().toInt());
            if (!val.isEmpty()) mapped.insert(it.key(), val);
        }
        if (!mapped.isEmpty()) {
            presets.append({QStringLiteral("optimizer"), QStringLiteral("Optimizer Advisor"),
                QStringLiteral("Hardware-aware suggestions read from the latest Endstone Optimizer advisor report."),
                advisor.file,
                mapped});
        }
    }
    return presets;
}

ServerProperties buildDefaultProperties(const ServerDefinition &server, const QString &presetId)
{
    ServerProperties result;
    const auto schema = serverPropertySchema(server);
    for (const auto &spec : schema) {
        if (!spec.defaultValue.isEmpty())
            result.insert(spec.key, spec.defaultValue);
    }
    if (server.port >= 1 && server.port <= 65535)
        result.insert(QStringLiteral("server-port"), QString::number(server.port));
    if (server.ipv6Port >= 1 && server.ipv6Port <= 65535 && server.ipv6Port != server.port)
        result.insert(QStringLiteral("server-portv6"), QString::number(server.ipv6Port));
    if (!presetId.isEmpty()) {
        for (const auto &preset : performancePresets(server)) {
            if (preset.id == presetId) {
                for (auto it = preset.values.cbegin(); it != preset.values.cend(); ++it)
                    result.insert(it.key(), it.value());
                break;
            }
        }
    }
    return result;
}

QString validatePropertyValue(const PropertySpec &spec, const QString &value)
{
    const QString v = value.trimmed();
    if (value.contains('\n') || value.contains('\r') || value.contains(QChar::Null))
        return QStringLiteral("%1 cannot contain newlines or NUL bytes.").arg(spec.key);
    switch (spec.type) {
    case PropertyType::Boolean:
        if (v != QStringLiteral("true") && v != QStringLiteral("false"))
            return QStringLiteral("%1 must be true or false.").arg(spec.key);
        return {};
    case PropertyType::Integer: {
        bool ok = false;
        const int num = v.toInt(&ok);
        if (!ok) return QStringLiteral("%1 must be a whole number.").arg(spec.key);
        if (spec.hasBounds && (num < int(spec.minValue) || num > int(spec.maxValue)))
            return QStringLiteral("%1 must be between %2 and %3.").arg(spec.key).arg(int(spec.minValue)).arg(int(spec.maxValue));
        return {};
    }
    case PropertyType::Port: {
        bool ok = false;
        const int num = v.toInt(&ok);
        if (!ok || num < 1 || num > 65535)
            return QStringLiteral("%1 must be a valid UDP port between 1 and 65535.").arg(spec.key);
        return {};
    }
    case PropertyType::Decimal: {
        bool ok = false;
        const double num = v.toDouble(&ok);
        if (!ok) return QStringLiteral("%1 must be a valid number.").arg(spec.key);
        if (spec.hasBounds && (num < spec.minValue || num > spec.maxValue))
            return QStringLiteral("%1 must be between %2 and %3.").arg(spec.key).arg(spec.minValue).arg(spec.maxValue);
        return {};
    }
    case PropertyType::Enumeration:
        if (!spec.allowedValues.isEmpty() && !spec.allowedValues.contains(v))
            return QStringLiteral("%1 must be one of: %2.").arg(spec.key, spec.allowedValues.join(QStringLiteral(", ")));
        return {};
    case PropertyType::DirectoryName:
        if (v.isEmpty() || v == QStringLiteral(".") || v == QStringLiteral("..") || v.endsWith('.')
            || v.endsWith(' ') || v.contains(QRegularExpression(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f])"))))
            return QStringLiteral("%1 must be a safe directory name inside worlds/.").arg(spec.key);
        return {};
    case PropertyType::IpAddress:
        if (!isValidLiteralIp(v))
            return QStringLiteral("%1 must be blank or a valid literal IPv4/IPv6 address (hostnames such as DuckDNS are not allowed here).").arg(spec.key);
        return {};
    case PropertyType::PortRange:
        if (!isValidUdpPortSpec(v))
            return QStringLiteral("%1 must list valid ports or start-end ranges between 1 and 65535.").arg(spec.key);
        return {};
    case PropertyType::String:
    case PropertyType::OptionalString:
    case PropertyType::StructuredText:
        return {};
    }
    return {};
}

QString categoryDisplayName(PropertyCategory category)
{
    switch (category) {
    case PropertyCategory::General: return QStringLiteral("General");
    case PropertyCategory::Gameplay: return QStringLiteral("Gameplay");
    case PropertyCategory::Network: return QStringLiteral("Network");
    case PropertyCategory::Performance: return QStringLiteral("Performance");
    case PropertyCategory::Advanced: return QStringLiteral("Advanced");
    }
    return QStringLiteral("General");
}

void ConfigDraft::load(const ServerDefinition &server, const ConfigFile &file)
{
    loaded_ = true;
    serverId_ = server.id;
    original_ = file;
    rawBytes_ = file.original;
    if (!file.exists && rawBytes_.isEmpty()) {
        // Pre-seed raw representation cleanly only on save if needed; keep original bytes empty so diff is clear
        rawBytes_ = QByteArray{};
    }
    rebuildCachedProperties();
    originalProps_ = draftProps_;
}

void ConfigDraft::clear()
{
    loaded_ = false;
    serverId_.clear();
    original_ = {};
    rawBytes_.clear();
    rawError_.clear();
    originalProps_.clear();
    draftProps_.clear();
    duplicates_.clear();
}

void ConfigDraft::rebuildCachedProperties()
{
    duplicates_ = findDuplicateKeys(rawBytes_);
    draftProps_ = properties(rawBytes_);
    if (!original_.exists && rawBytes_.isEmpty()) {
        rawError_.clear();
        return;
    }
    rawError_ = validateConfig(QStringLiteral("server.properties"), rawBytes_);
}

QString ConfigDraft::propertyValue(const QString &key, const QString &fallback) const
{
    if (draftProps_.contains(key)) return draftProps_.value(key);
    return fallback;
}

QString ConfigDraft::originalPropertyValue(const QString &key, const QString &fallback) const
{
    if (originalProps_.contains(key)) return originalProps_.value(key);
    return fallback;
}

bool ConfigDraft::isPropertyDirty(const QString &key) const
{
    if (draftProps_.contains(key) != originalProps_.contains(key))
        return true;
    return !comparePropertyValues(key, draftProps_.value(key), originalProps_.value(key));
}

void ConfigDraft::setProperty(const QString &key, const QString &value)
{
    rawBytes_ = patchProperties(rawBytes_, {{key, value}});
    rebuildCachedProperties();
}

void ConfigDraft::setProperties(const ServerProperties &changes)
{
    if (changes.isEmpty()) return;
    rawBytes_ = patchProperties(rawBytes_, changes);
    rebuildCachedProperties();
}

void ConfigDraft::setRawBytes(const QByteArray &bytes)
{
    rawBytes_ = bytes;
    rawError_ = validateConfig(QStringLiteral("server.properties"), rawBytes_);
    duplicates_ = findDuplicateKeys(rawBytes_);
    if (rawError_.isEmpty())
        draftProps_ = properties(rawBytes_);
}

void ConfigDraft::resetProperty(const QString &key, const QList<PropertySpec> &schema)
{
    for (const auto &spec : schema) {
        if (spec.key == key) {
            setProperty(key, spec.defaultValue);
            return;
        }
    }
}

void ConfigDraft::resetCategory(PropertyCategory category, const QList<PropertySpec> &schema)
{
    ServerProperties updates;
    for (const auto &spec : schema) {
        if (spec.category == category)
            updates.insert(spec.key, spec.defaultValue);
    }
    setProperties(updates);
}

void ConfigDraft::resolveDuplicates(const QMap<QString, QString> &resolvedValues)
{
    rawBytes_ = deduplicateKeys(rawBytes_, resolvedValues);
    rebuildCachedProperties();
}

void ConfigDraft::discardAll()
{
    rawBytes_ = original_.original;
    rebuildCachedProperties();
}

QList<PropertyChangeEntry> ConfigDraft::computeDiff(const QList<PropertySpec> &schema) const
{
    QMap<QString, PropertySpec> byKey;
    for (const auto &spec : schema)
        byKey.insert(spec.key, spec);

    QSet<QString> keys;
    for (auto it = originalProps_.cbegin(); it != originalProps_.cend(); ++it) keys.insert(it.key());
    for (auto it = draftProps_.cbegin(); it != draftProps_.cend(); ++it) keys.insert(it.key());

    QList<PropertyChangeEntry> diff;
    for (const QString &k : keys) {
        const bool hadOrig = originalProps_.contains(k);
        const bool hasNow = draftProps_.contains(k);
        const QString before = hadOrig ? originalProps_.value(k) : QStringLiteral("(unset)");
        const QString after = hasNow ? draftProps_.value(k) : QStringLiteral("(removed)");
        if (hadOrig == hasNow && comparePropertyValues(k, before, after))
            continue;
        PropertyChangeEntry entry;
        entry.key = k;
        entry.securitySensitive = isSensitiveKeyName(k);
        entry.beforeValue = entry.securitySensitive ? QStringLiteral("[masked]") : before;
        entry.afterValue = entry.securitySensitive ? QStringLiteral("[masked]") : after;
        if (byKey.contains(k)) {
            const auto &spec = byKey.value(k);
            entry.category = spec.category;
            entry.title = spec.title;
            entry.restartRequirement = spec.restartRequirement;
            entry.securitySensitive = entry.securitySensitive || spec.securitySensitive;
            if (hasNow) entry.validationError = validatePropertyValue(spec, draftProps_.value(k));
            if (k == QStringLiteral("online-mode") && draftProps_.value(k) == QStringLiteral("false"))
                entry.securityNote = QStringLiteral("Disables Xbox Live authentication and allowlist verification.");
            else if (k == QStringLiteral("allow-cheats") && draftProps_.value(k) == QStringLiteral("true"))
                entry.securityNote = QStringLiteral("Enables cheats and permanently disables Xbox achievements on the world.");
        } else {
            entry.category = PropertyCategory::Advanced;
            entry.title = k;
            entry.restartRequirement = RestartRequirement::RestartRequired;
        }
        diff.append(entry);
    }
    std::sort(diff.begin(), diff.end(), [](const PropertyChangeEntry &a, const PropertyChangeEntry &b) {
        if (a.category != b.category) return int(a.category) < int(b.category);
        return a.key < b.key;
    });
    return diff;
}

bool ConfigDraft::hasUnsavedChanges() const
{
    return loaded_ && rawBytes_ != original_.original;
}

int ConfigDraft::dirtyCount(const QList<PropertySpec> &schema) const
{
    if (!hasUnsavedChanges()) return 0;
    const int d = computeDiff(schema).size();
    return d > 0 ? d : 1; // At least 1 when formatting/comment-only raw edit changed
}

QList<PortConflictFinding> checkPortConflicts(const ServerDefinition &target,
                                              const ServerProperties &props,
                                              const QList<ServerProcess *> &allServers,
                                              bool externalHosting,
                                              bool probeSockets)
{
    QList<PortConflictFinding> findings;
    bool ok4 = false, ok6 = false;
    const int port4 = props.value(QStringLiteral("server-port"), QString::number(target.port)).toInt(&ok4);
    const int port6 = props.value(QStringLiteral("server-portv6"), QString::number(target.ipv6Port)).toInt(&ok6);
    if (!ok4 || port4 < 1 || port4 > 65535) {
        findings.append({PortConflictFinding::Severity::ConfirmedActive, QStringLiteral("UDP"), 0,
                         QStringLiteral("server-port"), QStringLiteral("IPv4 UDP port must be between 1 and 65535.")});
    }
    if (!ok6 || port6 < 1 || port6 > 65535) {
        findings.append({PortConflictFinding::Severity::ConfirmedActive, QStringLiteral("UDP"), 0,
                         QStringLiteral("server-portv6"), QStringLiteral("IPv6 UDP port must be between 1 and 65535.")});
    }
    if (ok4 && ok6 && port4 == port6) {
        findings.append({PortConflictFinding::Severity::ConfirmedActive, QStringLiteral("UDP"), port4,
                         QStringLiteral("server-portv6"),
                         QStringLiteral("IPv4 port (%1) and IPv6 port (%2) cannot share the same UDP port.").arg(port4).arg(port6)});
    }

    const QString udpRangeSpec = props.value(QStringLiteral("server-udp-ports"));
    if (!isValidUdpPortSpec(udpRangeSpec)) {
        findings.append({PortConflictFinding::Severity::ConfirmedActive, QStringLiteral("UDP"), 0,
                         QStringLiteral("server-udp-ports"),
                         QStringLiteral("server-udp-ports contains invalid syntax. Expected ports or ranges such as 19132-19134.")});
    }
    const auto targetUdpRanges = expandUdpPorts(udpRangeSpec);
    const auto transport = props.value(QStringLiteral("transport"), QStringLiteral("raknet"));

    // Registered server conflicts (distinguish running vs offline!)
    bool targetRunning = false;
    for (const auto *srv : allServers) {
        if (srv && srv->definition().id == target.id && srv->busy())
            targetRunning = true;
    }

    for (const auto *other : allServers) {
        if (!other) continue;
        const auto &def = other->definition();
        if (def.id == target.id) continue;
        const auto otherProps = readServerProperties(def.directory);
        const int otherPort4 = otherProps.value(QStringLiteral("server-port"), QString::number(def.port)).toInt();
        const int otherPort6 = otherProps.value(QStringLiteral("server-portv6"), QString::number(def.ipv6Port)).toInt();
        const bool otherBusy = other->busy();
        const auto sev = otherBusy ? PortConflictFinding::Severity::ConfirmedActive
                                   : PortConflictFinding::Severity::PotentialOffline;

        const auto checkMatch = [&](int port, const QString &keyName) {
            if (port < 1) return;
            if (port == otherPort4 || port == otherPort6) {
                findings.append({sev, QStringLiteral("UDP"), port, keyName,
                    otherBusy
                        ? QStringLiteral("UDP port %1 is currently in use by running server \"%2\".").arg(port).arg(def.name)
                        : QStringLiteral("Potential conflict: offline server \"%1\" is also configured to use UDP port %2. Both cannot run simultaneously.").arg(def.name).arg(port)});
            }
        };
        if (ok4) checkMatch(port4, QStringLiteral("server-port"));
        if (ok6) checkMatch(port6, QStringLiteral("server-portv6"));

        const auto otherRanges = expandUdpPorts(otherProps.value(QStringLiteral("server-udp-ports")));
        int overlapPort = 0;
        if (!targetUdpRanges.isEmpty() && !otherRanges.isEmpty() && rangesOverlap(targetUdpRanges, otherRanges, &overlapPort)) {
            findings.append({sev, QStringLiteral("UDP"), overlapPort, QStringLiteral("server-udp-ports"),
                otherBusy
                    ? QStringLiteral("NetherNet UDP port %1 overlaps running server \"%2\".").arg(overlapPort).arg(def.name)
                    : QStringLiteral("Potential NetherNet UDP overlap on port %1 with offline server \"%2\".").arg(overlapPort).arg(def.name)});
        }
    }

    // Live UDP socket bind check only when target itself isn't currently occupying those ports
    if (probeSockets && !targetRunning) {
        if (ok4 && port4 >= 1 && port4 <= 65535 && !canBindUdpPort(port4, false)) {
            findings.append({PortConflictFinding::Severity::ConfirmedActive, QStringLiteral("UDP"), port4,
                             QStringLiteral("server-port"),
                             QStringLiteral("Another local process currently holds IPv4 UDP port %1.").arg(port4)});
        }
        if (ok6 && port6 >= 1 && port6 <= 65535 && port6 != port4 && !canBindUdpPort(port6, true)) {
            findings.append({PortConflictFinding::Severity::ConfirmedActive, QStringLiteral("UDP"), port6,
                             QStringLiteral("server-portv6"),
                             QStringLiteral("Another local process currently holds IPv6 UDP port %1.").arg(port6)});
        }
    }

    // NetherNet missing server-public-ip check for explicit external hosting
    if (transport == QStringLiteral("nethernet")) {
        const QString publicIp = props.value(QStringLiteral("server-public-ip")).trimmed();
        if (!isValidLiteralIp(publicIp)) {
            findings.append({PortConflictFinding::Severity::ConfirmedActive, QStringLiteral("UDP"), port4,
                             QStringLiteral("server-public-ip"),
                             QStringLiteral("server-public-ip must be a literal IP address (do not enter a hostname or DuckDNS domain).")});
        } else if (externalHosting && publicIp.isEmpty()) {
            findings.append({PortConflictFinding::Severity::PotentialOffline, QStringLiteral("UDP"), port4,
                             QStringLiteral("server-public-ip"),
                             QStringLiteral("External NetherNet hosting is selected, but server-public-ip is blank. Localhost connections may succeed while external clients fail to connect until your literal public IP is advertised.")});
        }
        if (props.value(QStringLiteral("server-ip")).trimmed() == publicIp && !publicIp.isEmpty()) {
            findings.append({PortConflictFinding::Severity::Info, QStringLiteral("UDP"), port4,
                             QStringLiteral("server-ip"),
                             QStringLiteral("Note: server-ip binds a local network interface, whereas server-public-ip advertises your public NAT address. Only set server-ip if your host directly owns that interface IP.")});
        }
    }

    return findings;
}

QByteArray exportProperties(const ConfigDraft &draft, const QStringList &onlyKeys, bool includeSensitive)
{
    const auto text = QString::fromUtf8(draft.rawBytes());
    const bool hasKeyFilter = !onlyKeys.isEmpty();
    const QSet<QString> allowed(onlyKeys.cbegin(), onlyKeys.cend());

    QStringList out;
    for (const QString &line : text.split('\n')) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith('#') || trimmed.startsWith(';')) {
            if (!hasKeyFilter) out.append(line);
            continue;
        }
        const int eq = line.indexOf('=');
        if (eq <= 0) {
            if (!hasKeyFilter) out.append(line);
            continue;
        }
        const QString propKey = line.left(eq).trimmed();
        if (hasKeyFilter && !allowed.contains(propKey))
            continue;
        if (!includeSensitive && isSensitiveKeyName(propKey))
            continue;
        out.append(line);
    }
    QString joined = out.join('\n');
    if (!joined.endsWith('\n')) joined.append('\n');
    return joined.toUtf8();
}

ImportPlan planImportProperties(const QByteArray &sourceBytes,
                                const ServerDefinition &target,
                                const QString &sourceLoader,
                                const QString &sourceBds)
{
    ImportPlan plan;
    const QString syntaxErr = validateConfig(QStringLiteral("server.properties"), sourceBytes);
    if (!syntaxErr.isEmpty()) {
        plan.error = syntaxErr;
        return plan;
    }
    const QString targetLoader = loaderKeyForServer(target);
    if (!sourceLoader.isEmpty() && sourceLoader != targetLoader) {
        plan.warnings.append(QStringLiteral("Imported properties come from loader \"%1\" while target server uses \"%2\". Review settings before saving.")
                                 .arg(sourceLoader, targetLoader));
    }
    if (!sourceBds.isEmpty() && !target.minecraft.isEmpty() && sourceBds != target.minecraft) {
        plan.warnings.append(QStringLiteral("Imported BDS version (%1) differs from target version (%2).")
                                 .arg(sourceBds, target.minecraft));
    }

    static const QSet<QString> targetBoundKeys{
        QStringLiteral("server-ip"), QStringLiteral("server-public-ip"), QStringLiteral("level-name"),
        QStringLiteral("server-port"), QStringLiteral("server-portv6")
    };

    const auto parsed = properties(sourceBytes);
    for (auto it = parsed.cbegin(); it != parsed.cend(); ++it) {
        if (isSensitiveKeyName(it.key()) || targetBoundKeys.contains(it.key())) {
            plan.skippedProtectedKeys.append(it.key());
            continue;
        }
        plan.proposed.insert(it.key(), it.value());
    }
    return plan;
}

QList<ConfigRevision> loadConfigHistory(const QString &serverRoot)
{
    QList<ConfigRevision> result;
    const QString rel = QStringLiteral(".endstone-manager/config-history.json");
    if (serverRoot.isEmpty() || !pathWithoutLinks(serverRoot, rel))
        return result;
    const QByteArray raw = boundedRead(QDir(serverRoot).filePath(rel), 1024 * 1024);
    if (raw.isEmpty()) return result;
    const QJsonObject root = QJsonDocument::fromJson(raw).object();
    for (const auto &val : root.value(QStringLiteral("revisions")).toArray()) {
        const QJsonObject obj = val.toObject();
        ConfigRevision rev;
        rev.id = obj.value(QStringLiteral("id")).toString();
        rev.timestamp = QDateTime::fromString(obj.value(QStringLiteral("timestamp")).toString(), Qt::ISODate);
        rev.serverId = obj.value(QStringLiteral("serverId")).toString();
        rev.relativeFile = obj.value(QStringLiteral("relativeFile")).toString(QStringLiteral("server.properties"));
        for (const auto &k : obj.value(QStringLiteral("changedKeys")).toArray())
            rev.changedKeys.append(k.toString());
        rev.status = obj.value(QStringLiteral("status")).toString();
        rev.restartStatus = obj.value(QStringLiteral("restartStatus")).toString();
        rev.summary = obj.value(QStringLiteral("summary")).toString();
        if (!rev.id.isEmpty())
            result.append(rev);
    }
    return result;
}

QString recordConfigRevision(const QString &serverRoot,
                             const ServerDefinition &server,
                             const QString &relativeFile,
                             const QStringList &changedKeys,
                             const QByteArray &previousBytes,
                             const QString &status,
                             const QString &restartStatus)
{
    if (serverRoot.isEmpty()) return QStringLiteral("Missing server directory.");
    const QString metaRel = QStringLiteral(".endstone-manager/config-history.json");
    const QString revDirRel = QStringLiteral(".endstone-manager/config-revisions");
    if (!pathWithoutLinks(serverRoot, metaRel) || !pathWithoutLinks(serverRoot, revDirRel))
        return QStringLiteral("Configuration history path contains an unsafe link.");

    QDir rootDir(serverRoot);
    if (!rootDir.mkpath(revDirRel))
        return QStringLiteral("Could not create configuration history directory.");

    const QString revId = QUuid::createUuid().toString(QUuid::Id128).left(12);
    const QString revFileRel = revDirRel + '/' + revId + QStringLiteral(".bak");
    if (!saveBytes(rootDir.filePath(revFileRel), previousBytes))
        return QStringLiteral("Could not persist configuration revision snapshot.");

    QList<ConfigRevision> revisions = loadConfigHistory(serverRoot);
    ConfigRevision entry;
    entry.id = revId;
    entry.timestamp = QDateTime::currentDateTimeUtc();
    entry.serverId = server.id;
    entry.relativeFile = relativeFile;
    entry.changedKeys = changedKeys;
    entry.status = status;
    entry.restartStatus = restartStatus;
    entry.summary = changedKeys.isEmpty()
        ? QStringLiteral("Raw revision (%1)").arg(relativeFile)
        : QStringLiteral("%1 (%2)").arg(relativeFile, changedKeys.join(QStringLiteral(", ")));
    revisions.prepend(entry);

    while (revisions.size() > maxHistoryRevisions) {
        const auto removed = revisions.takeLast();
        QFile::remove(rootDir.filePath(revDirRel + '/' + removed.id + QStringLiteral(".bak")));
    }

    QJsonArray arr;
    for (const auto &rev : revisions) {
        arr.append(QJsonObject{
            {QStringLiteral("id"), rev.id},
            {QStringLiteral("timestamp"), rev.timestamp.toString(Qt::ISODate)},
            {QStringLiteral("serverId"), rev.serverId},
            {QStringLiteral("relativeFile"), rev.relativeFile},
            {QStringLiteral("changedKeys"), QJsonArray::fromStringList(rev.changedKeys)},
            {QStringLiteral("status"), rev.status},
            {QStringLiteral("restartStatus"), rev.restartStatus},
            {QStringLiteral("summary"), rev.summary}
        });
    }
    const QJsonObject rootObj{{QStringLiteral("schemaVersion"), 1}, {QStringLiteral("revisions"), arr}};
    if (!saveBytes(rootDir.filePath(metaRel), QJsonDocument(rootObj).toJson(QJsonDocument::Indented)))
        return QStringLiteral("Could not write configuration history index.");
    return {};
}

QByteArray readConfigRevisionBytes(const QString &serverRoot, const QString &revisionId, QString *error)
{
    static const QRegularExpression validId(QStringLiteral("^[A-Za-z0-9_-]{4,32}$"));
    if (!validId.match(revisionId).hasMatch()) {
        if (error) *error = QStringLiteral("Invalid revision identifier.");
        return {};
    }
    const QString rel = QStringLiteral(".endstone-manager/config-revisions/%1.bak").arg(revisionId);
    if (!pathWithoutLinks(serverRoot, rel)) {
        if (error) *error = QStringLiteral("Revision path is unsafe.");
        return {};
    }
    const QByteArray bytes = boundedRead(QDir(serverRoot).filePath(rel), 2 * 1024 * 1024);
    if (bytes.isEmpty() && !QFileInfo::exists(QDir(serverRoot).filePath(rel))) {
        if (error) *error = QStringLiteral("Revision snapshot file is missing.");
        return {};
    }
    if (error) error->clear();
    return bytes;
}

} // namespace content
