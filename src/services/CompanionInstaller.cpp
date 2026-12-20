#include "services/CompanionInstaller.hpp"
#include "server/ServerManager.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QtEndian>

namespace {
constexpr qint64 maxDllSize = 16 * 1024 * 1024;
const auto translate = [](const char *text) { return QCoreApplication::translate("CompanionInstaller", text); };

QString key(const ServerDefinition &server)
{
    return QStringLiteral("companion/installed/") + QString::fromLatin1(server.id.toUtf8().toHex());
}

QByteArray readDll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() < 256 || file.size() > maxDllSize) return {};
    return file.read(maxDllSize + 1);
}

QByteArray checksum(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

bool compatibleBinary(const QByteArray &bytes, const QString &sdk)
{
#ifdef Q_OS_WIN
    if (bytes.size() < 256 || !bytes.startsWith("MZ")) return false;
    const auto offset = qFromLittleEndian<quint32>(bytes.constData() + 0x3c);
    if (offset > bytes.size() - 26 || QByteArrayView(bytes).sliced(offset, 4) != QByteArrayView("PE\0\0", 4))
        return false;
    const auto *header = bytes.constData() + offset;
    return qFromLittleEndian<quint16>(header + 4) == 0x8664
        && (qFromLittleEndian<quint16>(header + 22) & 0x2000)
        && bytes.contains("init_endstone_plugin") && bytes.contains("endstone_manager_sdk_" + QString(sdk).replace('.', '_').toLatin1());
#else
    // ELF64 ET_DYN shared object for x86-64 containing verified companion SDK symbol markers.
    if (bytes.size() < 256 || !bytes.startsWith(QByteArrayView("\x7f""ELF\x02", 5))) return false;
    const quint16 elfType = qFromLittleEndian<quint16>(bytes.constData() + 16);
    const quint16 elfMachine = qFromLittleEndian<quint16>(bytes.constData() + 18);
    return elfType == 3 && elfMachine == 0x3E
        && bytes.contains("init_endstone_plugin") && bytes.contains("endstone_manager_sdk_" + QString(sdk).replace('.', '_').toLatin1());
#endif
}

bool cleanDestination(const ServerDefinition &server)
{
    const QFileInfo plugins(QDir(server.directory).filePath("plugins"));
    const QFileInfo file(companionPath(server));
    return !plugins.isSymLink() && !plugins.isJunction() && !file.isSymLink() && !file.isJunction()
        && (!plugins.exists() || serverPathKey(plugins.canonicalFilePath())
            == serverPathKey(QDir(server.directory).filePath("plugins")));
}
}

bool companionSdkSupported(const QString &sdk)
{
    return sdk == QLatin1String(companionSdk) || sdk == QLatin1String(companionSdkNext);
}

QString companionPath(const ServerDefinition &server)
{
    return QDir(server.directory).filePath(QStringLiteral("plugins/") + companionFileName);
}

CompanionInstallation inspectCompanion(const ServerDefinition &server)
{
    using Installation = CompanionInstallation;
    if (!server.leviLamina.isEmpty() || !companionSdkSupported(server.endstone))
        return Installation::UnsupportedRuntime;
    if (!cleanDestination(server)) return Installation::UnsafePath;
    const auto file = companionPath(server);
    if (!QFileInfo::exists(file)) return Installation::Missing;
    const auto bytes = readDll(file);
    if (!compatibleBinary(bytes, server.endstone)) return Installation::Damaged;
    const auto expected = QSettings().value(key(server)).toByteArray();
    if (expected.size() != 64) return Installation::Untrusted;
    return checksum(bytes) == expected ? Installation::Verified : Installation::Damaged;
}

QString companionInstallationStatus(CompanionInstallation installation)
{
    switch (installation) {
    case CompanionInstallation::Missing: return translate("Companion DLL is missing.");
    case CompanionInstallation::Verified: return translate("Verified companion DLL installed.");
    case CompanionInstallation::Untrusted: return translate("Companion DLL has no trusted installation record.");
    case CompanionInstallation::Damaged: return translate("Companion DLL failed checksum, architecture, or SDK validation.");
    case CompanionInstallation::UnsupportedRuntime: return translate("The companion requires the matching Endstone 0.11.17 or 0.11.18 build.");
    case CompanionInstallation::UnsafePath: return translate("Companion files require a regular plugins directory and DLL.");
    }
    return {};
}

bool companionInstalled(const ServerDefinition &server)
{
    return inspectCompanion(server) == CompanionInstallation::Verified;
}

bool companionEnabled(const ServerDefinition &server)
{
    return QSettings().value(key(server) + "/enabled", true).toBool();
}

void setCompanionEnabled(const ServerDefinition &server, bool enabled)
{
    QSettings().setValue(key(server) + "/enabled", enabled);
}

QString installCompanion(ServerProcess &server, const QString &source, const QByteArray &expectedHash)
{
    const auto &def = server.definition();
    if (server.busy()) return translate("Stop the server before installing the companion.");
    if (ServerManager::directoryInUse(def.directory)) return translate("An external process is using the server directory.");
    QLockFile directoryLock(QDir(def.directory).filePath(".endstone-manager.lock"));
    directoryLock.setStaleLockTime(0);
    if (!directoryLock.tryLock()) return translate("The server directory could not be locked.");
    if (!def.leviLamina.isEmpty() || !companionSdkSupported(def.endstone))
        return translate("A matching Endstone companion is required for this runtime.");
    if (QFileInfo(source).fileName() != QLatin1String(companionFileName) || !cleanDestination(def))
        return translate("The companion filename or plugin directory is invalid.");
    const auto bytes = readDll(source);
    const auto digest = checksum(bytes);
    if (!compatibleBinary(bytes, def.endstone) || digest != expectedHash.toLower())
        return translate("The DLL architecture, SDK marker, or trusted SHA-256 did not match.");
    const auto destination = companionPath(def);
    const bool alreadyAtDestination = QFileInfo::exists(destination) && checksum(readDll(destination)) == digest;
    if (QFileInfo::exists(destination) && !alreadyAtDestination && !companionInstalled(def))
        return translate("A different unverified DLL exists at the destination. Move it out of the plugins folder first.");
    if (!QDir(def.directory).mkpath("plugins"))
        return translate("Could not create the plugins directory.");
    if (!alreadyAtDestination) {
        QSaveFile file(destination);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            return file.errorString();
    }
    QSettings settings;
    settings.setValue(key(def), digest);
    settings.sync();
    return settings.status() == QSettings::NoError ? QString{} : translate("Could not save the trusted installation record.");
}

QString removeCompanion(ServerProcess &server)
{
    const auto &def = server.definition();
    if (server.busy()) return translate("Stop the server before removing the companion.");
    if (ServerManager::directoryInUse(def.directory)) return translate("An external process is using the server directory.");
    QLockFile directoryLock(QDir(def.directory).filePath(".endstone-manager.lock"));
    directoryLock.setStaleLockTime(0);
    if (!directoryLock.tryLock()) return translate("The server directory could not be locked.");
    if (!companionInstalled(def)) return translate("No verified companion installation was found.");
    if (!QFile::remove(companionPath(def))) return translate("Could not remove the companion DLL.");
    QSettings settings;
    settings.remove(key(def));
    return {};
}
