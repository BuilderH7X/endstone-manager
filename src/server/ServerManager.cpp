#include "server/ServerManager.hpp"
#include "content/ContentTransaction.hpp"
#include "services/CompanionInstaller.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpServer>
#include <QUdpSocket>
#include <QUuid>
#include <algorithm>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#endif

namespace {
bool overlap(const QString &a, const QString &b)
{
    return a == b || a.startsWith(b + '/') || b.startsWith(a + '/');
}
}

ServerManager::ServerManager(QString dataDirectory, QObject *parent) : QObject(parent)
{
    directory_ = dataDirectory.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) : dataDirectory;
    if (directory_.isEmpty() || !QDir().mkpath(directory_)) {
        error_ = tr("Cannot create the manager data directory.");
        return;
    }
    lock_ = std::make_unique<QLockFile>(QDir(directory_).filePath("registry.lock"));
    lock_->setStaleLockTime(0);
    if (!lock_->tryLock()) {
        error_ = tr("The server registry is already open in another manager.");
        return;
    }
    QFile file(QDir(directory_).filePath("servers.json"));
    if (!file.exists())
        return;
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) {
        error_ = tr("Cannot read the server registry.");
        return;
    }
    const auto document = QJsonDocument::fromJson(file.readAll());
    const auto root = document.object();
    if (root.value("schemaVersion").toInt() != 1 || !root.value("servers").isArray()) {
        error_ = tr("Server registry is invalid or uses an unsupported schema.");
        return;
    }
    for (const auto &value : root.value("servers").toArray()) {
        const auto entry = ServerDefinition::fromJson(value.toObject());
        if (entry.id.isEmpty() || entry.name.isEmpty() || find(entry.id)
            || !validateDirectory(entry.directory).isEmpty()) {
            error_ = tr("Server registry contains an invalid or duplicate entry.");
            break;
        }
        attach(entry);
    }
    activeId_ = root.value("activeServer").toString();
    if (!find(activeId_) && !servers_.isEmpty())
        activeId_ = servers_.constBegin().key();
    for (auto *server : servers_) {
        if (server)
            installBundledCompanionByDefault(*server);
    }
}

void ServerManager::select(const QString &id)
{
    if (id == activeId_ || !find(id))
        return;
    const auto previous = activeId_;
    activeId_ = id;
    const auto failure = write();
    if (!failure.isEmpty()) {
        activeId_ = previous;
        emit message(failure);
        return;
    }
    emit activeChanged();
}

QString ServerManager::validateDirectory(const QString &directory, const QString &exceptId) const
{
    const auto key = serverPathKey(directory);
    if (key.isEmpty() || QDir(key).isRoot())
        return tr("Choose a dedicated server directory.");
    for (auto *server : servers_)
        if (server->definition().id != exceptId && overlap(key, serverPathKey(server->definition().directory)))
            return tr("This directory overlaps an existing server instance.");
    return {};
}

QString ServerManager::store(ServerDefinition definition, QString *savedId)
{
    if (maintenanceReserved(definition.id)) return tr("An active maintenance operation is using this server.");
    if (!error_.isEmpty())
        return error_;
    definition.directory = canonicalServerPath(definition.directory);
    const auto failure = validateDirectory(definition.directory, definition.id);
    if (!failure.isEmpty())
        return failure;
    if (definition.name.trimmed().isEmpty() || !QFileInfo(definition.directory).isDir()
        || !QFileInfo(definition.executable).isAbsolute() || !QFileInfo(definition.executable).isFile())
        return tr("A name, existing directory and absolute launch executable are required.");
    definition.workingDirectory = definition.directory;
    auto *current = find(definition.id);
    if (current && current->busy() && current->state() != ServerProcess::State::Installing)
        return tr("Stop the server before editing its settings.");
    if (current) {
        const auto old = current->definition();
        current->replaceDefinition(std::move(definition));
        if (const auto error = write(); !error.isEmpty()) {
            current->replaceDefinition(old);
            return error;
        }
        if (savedId) *savedId = old.id;
    } else {
        definition.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        definition.created = QDateTime::currentDateTimeUtc();
        const auto oldActive = activeId_;
        const auto id = definition.id;
        attach(std::move(definition));
        activeId_ = id;
        if (const auto error = write(); !error.isEmpty()) {
            delete servers_.take(id);
            activeId_ = oldActive;
            return error;
        }
        if (savedId) *savedId = id;
        if (auto *created = find(id)) {
            const QString err = installBundledCompanionByDefault(*created);
            if (err.isEmpty() && companionInstalled(created->definition()))
                created->record("MANAGER", tr("Bundled companion bridge installed and SHA-256 verified by default."));
        }
        emit activeChanged();
    }
    emit changed();
    return {};
}

QString ServerManager::remove(const QString &id)
{
    auto *server = find(id);
    if (!server || server->busy() || maintenanceReserved(id))
        return tr("Stop the server before removing it.");
    const auto oldActive = activeId_;
    servers_.remove(id);
    if (activeId_ == id)
        activeId_ = servers_.isEmpty() ? QString{} : servers_.constBegin().key();
    const auto failure = write();
    if (!failure.isEmpty()) {
        servers_.insert(id, server);
        activeId_ = oldActive;
        return failure;
    }
    server->cancelRetry();
    server->deleteLater();
    emit activeChanged();
    emit changed();
    return {};
}

void ServerManager::attach(ServerDefinition definition)
{
    const auto id = definition.id;
    auto *server = new ServerProcess(std::move(definition), this);
    servers_.insert(id, server);
    server->setLaunchGuard([this, server] { return launchError(*server); });
    connect(server, &ServerProcess::stateChanged, this, &ServerManager::activityChanged);
    connect(&server->companion(), &CompanionConnection::snapshotChanged, this, [this, server] {
        emit gameplayChanged(server);
    });
    connect(server, &ServerProcess::decisionRequired, this, [this, server] { emit decisionRequired(server); });
    connect(server, &ServerProcess::shutdownTimedOut, this, [this, server] { emit shutdownTimedOut(server); });
    connect(server, &ServerProcess::metadataChanged, this, [this] {
        const auto failure = write();
        if (!failure.isEmpty())
            emit message(failure);
    });
}

QString ServerManager::write() const
{
    if (!error_.isEmpty())
        return error_;
    QJsonArray array;
    for (const auto *server : servers_)
        array.append(server->definition().toJson());
    const QJsonDocument document(QJsonObject{{"schemaVersion", 1}, {"activeServer", activeId_}, {"servers", array}});
    const auto bytes = document.toJson();
    QSaveFile file(QDir(directory_).filePath("servers.json"));
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return tr("Cannot save the server registry: %1").arg(file.errorString());
    return {};
}

bool ServerManager::busy() const
{
    return std::ranges::any_of(servers_, [](const ServerProcess *s) { return s->busy(); });
}

bool ServerManager::reserveMaintenance(const QString &id)
{
    if (!find(id) || maintenanceReserved(id)) return false;
    maintenance_.insert(id);
    find(id)->cancelRetry();
    return true;
}

void ServerManager::releaseMaintenance(const QString &id) { maintenance_.remove(id); }

void ServerManager::stopAll()
{
    for (auto *server : servers_)
        server->stop();
}

bool ServerManager::directoryInUse(const QString &directory)
{
#ifdef Q_OS_WIN
    const auto root = serverPathKey(directory) + '/';
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            const auto image = QString::fromWCharArray(entry.szExeFile).toLower();
            if (image != "bedrock_server.exe" && image != "bedrock_server_mod.exe" && image != "endstone.exe")
                continue;
            const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (!process)
                continue;
            std::wstring path(32768, L'\0');
            DWORD length = static_cast<DWORD>(path.size());
            if (QueryFullProcessImageNameW(process, 0, path.data(), &length))
                found = serverPathKey(QString::fromWCharArray(path.data(), length)).startsWith(root);
            CloseHandle(process);
        } while (!found && Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
#elif defined(Q_OS_LINUX)
    const auto root = serverPathKey(directory);
    for (const auto &pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool numeric = false;
        pid.toLongLong(&numeric);
        if (!numeric) continue;
        const auto proc = QStringLiteral("/proc/%1/").arg(pid);
        QFile comm(proc + "comm");
        if (!comm.open(QIODevice::ReadOnly)) continue;
        const auto image = comm.read(64).trimmed();
        if (image != "bedrock_server" && image != "endstone") {
            if (!image.startsWith("python")) continue;
            QFile arguments(proc + "cmdline");
            if (!arguments.open(QIODevice::ReadOnly)) continue;
            const auto words = arguments.read(16384).split('\0');
            const auto module = words.indexOf("-m");
            if (module < 0 || words.value(module + 1) != "endstone") continue;
        }
        if (serverPathKey(QFileInfo(proc + "cwd").symLinkTarget()) == root) return true;
    }
    return false;
#else
    Q_UNUSED(directory);
    return false;
#endif
}

QString ServerManager::launchError(const ServerProcess &server) const
{
    if (maintenanceReserved(server.definition().id)) return tr("This server is reserved for maintenance.");
    if (!error_.isEmpty())
        return error_;
    const auto &def = server.definition();
    if (directoryInUse(def.directory))
        return tr("Bedrock Dedicated Server is already running from this directory.");
    if (content::Transaction::needsRecovery(def.directory)) {
        if (const auto error = content::Transaction::recover(def.directory); !error.isEmpty()) return error;
    }
    // Read the actual configuration again because external editors may have changed it.
    const auto properties = readServerProperties(def.directory);
    const int ipv4 = properties.value("server-port", QString::number(def.port)).toInt();
    const int ipv6 = properties.value("server-portv6", QString::number(def.ipv6Port)).toInt();
    const QHostAddress configured(properties.value("server-ip").trimmed());
    const QHostAddress bindV4 = configured.protocol() == QAbstractSocket::IPv4Protocol ? configured : QHostAddress(QHostAddress::AnyIPv4);
    const QHostAddress bindV6 = configured.protocol() == QAbstractSocket::IPv6Protocol ? configured : QHostAddress(QHostAddress::AnyIPv6);
    for (const auto *other : servers_) {
        if (other == &server || !other->running())
            continue;
        const auto &config = other->definition();
        const auto current = readServerProperties(config.directory);
        const QHostAddress otherAddress(current.value("server-ip").trimmed());
        const auto overlapsBind = [&](QAbstractSocket::NetworkLayerProtocol protocol) {
            return configured.protocol() != protocol || otherAddress.protocol() != protocol || configured == otherAddress
                || configured == QHostAddress::AnyIPv4 || otherAddress == QHostAddress::AnyIPv4
                || configured == QHostAddress::AnyIPv6 || otherAddress == QHostAddress::AnyIPv6;
        };
        if ((current.value("server-port", QString::number(config.port)).toInt() == ipv4 && overlapsBind(QAbstractSocket::IPv4Protocol))
            || (current.value("server-portv6", QString::number(config.ipv6Port)).toInt() == ipv6 && overlapsBind(QAbstractSocket::IPv6Protocol)))
            return tr("A running managed server uses one of these ports.");
    }
    QUdpSocket v4, v6;
    if (ipv4 < 1 || ipv4 > 65535 || ipv6 < 1 || ipv6 > 65535
        || !v4.bind(bindV4, static_cast<quint16>(ipv4), QUdpSocket::DontShareAddress)
        || !v6.bind(bindV6, static_cast<quint16>(ipv6), QUdpSocket::DontShareAddress))
        return tr("A configured Bedrock UDP port is invalid or already in use (%1 / %2).").arg(ipv4).arg(ipv6);
    if (properties.value("transport", "nethernet") == "nethernet") {
        QTcpServer tcp;
        if (!tcp.listen(bindV4, static_cast<quint16>(ipv4)))
            return tr("The configured NetherNet TCP port %1 is already in use.").arg(ipv4);
    }
    return {};
}
