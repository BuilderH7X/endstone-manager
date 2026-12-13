#include "server/ServerDefinition.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSaveFile>

QString canonicalServerPath(const QString &path)
{
    if (path.trimmed().isEmpty())
        return {};
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (!canonical.isEmpty())
        return canonical;
    const QDir parent = info.absoluteDir();
    return parent.exists() ? QDir(parent.canonicalPath()).filePath(info.fileName())
                           : QDir::cleanPath(info.absoluteFilePath());
}

QString serverPathKey(const QString &path)
{
    const QString resolved = canonicalServerPath(path);
#ifdef Q_OS_WIN
    return resolved.toCaseFolded();
#else
    return resolved;
#endif
}

QJsonObject ServerDefinition::toJson() const
{
    QJsonObject env;
    for (auto it = environment.cbegin(); it != environment.cend(); ++it)
        env.insert(it.key(), it.value());
    return {{"id", id}, {"name", name}, {"description", description}, {"icon", icon},
            {"directory", directory}, {"endstone", endstone}, {"levilamina", leviLamina}, {"minecraft", minecraft},
            {"executable", executable}, {"arguments", QJsonArray::fromStringList(arguments)},
            {"workingDirectory", workingDirectory}, {"runtime", runtime}, {"address", address}, {"environment", env},
            {"port", port}, {"ipv6Port", ipv6Port}, {"startupSeconds", startupSeconds},
            {"shutdownSeconds", shutdownSeconds}, {"autoRestart", autoRestart},
            {"restartSeconds", restartSeconds}, {"restartLimit", restartLimit},
            {"created", created.toString(Qt::ISODate)}, {"lastStarted", lastStarted.toString(Qt::ISODate)},
            {"crashHistory", QJsonArray::fromStringList(crashHistory)}};
}

ServerDefinition ServerDefinition::fromJson(const QJsonObject &o)
{
    ServerDefinition s;
    s.id = o["id"].toString();
    s.name = o["name"].toString();
    s.description = o["description"].toString();
    s.icon = o["icon"].toString();
    s.directory = o["directory"].toString();
    s.endstone = o["endstone"].toString();
    s.leviLamina = o["levilamina"].toString();
    s.minecraft = o["minecraft"].toString();
    s.executable = o["executable"].toString();
    s.workingDirectory = o["workingDirectory"].toString(s.directory);
    s.runtime = o["runtime"].toString();
    s.address = o["address"].toString();
    for (const auto &arg : o["arguments"].toArray())
        s.arguments.append(arg.toString());
    const auto env = o["environment"].toObject();
    for (auto it = env.begin(); it != env.end(); ++it)
        s.environment.insert(it.key(), it.value().toString());
    s.port = o["port"].toInt(s.port);
    s.ipv6Port = o["ipv6Port"].toInt(s.ipv6Port);
    s.startupSeconds = qBound(1, o["startupSeconds"].toInt(s.startupSeconds), 3600);
    s.shutdownSeconds = qBound(1, o["shutdownSeconds"].toInt(s.shutdownSeconds), 3600);
    s.autoRestart = o["autoRestart"].toBool();
    s.restartSeconds = qBound(1, o["restartSeconds"].toInt(s.restartSeconds), 300);
    s.restartLimit = qBound(1, o["restartLimit"].toInt(s.restartLimit), 10);
    s.created = QDateTime::fromString(o["created"].toString(), Qt::ISODate);
    s.lastStarted = QDateTime::fromString(o["lastStarted"].toString(), Qt::ISODate);
    for (const auto &entry : o["crashHistory"].toArray())
        s.crashHistory.append(entry.toString());
    return s;
}

ServerProperties readServerProperties(const QString &directory)
{
    QFile file(QDir(directory).filePath("server.properties"));
    ServerProperties properties;
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text) || file.size() > 1024 * 1024)
        return properties;
    while (!file.atEnd()) {
        const auto line = QString::fromUtf8(file.readLine()).trimmed();
        const int split = line.indexOf('=');
        if (split > 0 && !line.startsWith('#'))
            properties.insert(line.left(split).trimmed(), line.mid(split + 1));
    }
    return properties;
}

QString writeServerProperties(const QString &directory, const ServerProperties &changes)
{
    const auto path = QDir(directory).filePath("server.properties");
    if (QFileInfo(path).isSymLink())
        return QStringLiteral("Cannot write a linked server.properties file.");
    QFile original(path);
    QStringList lines;
    if (original.exists()) {
        if (!original.open(QIODevice::ReadOnly | QIODevice::Text) || original.size() > 1024 * 1024)
            return QStringLiteral("Could not read existing server.properties.");
        lines = QString::fromUtf8(original.readAll()).split('\n');
        original.close();
    }
    auto remaining = changes;
    for (auto &line : lines) {
        const int equal = line.indexOf('=');
        if (equal <= 0 || line.trimmed().startsWith('#'))
            continue;
        const auto key = line.left(equal).trimmed();
        if (changes.contains(key)) {
            line = key + '=' + changes.value(key);
            remaining.remove(key);
        }
    }
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    for (auto it = remaining.cbegin(); it != remaining.cend(); ++it)
        lines.append(it.key() + '=' + it.value());
    QSaveFile file(path);
    const auto data = (lines.join('\n') + '\n').toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return file.errorString();
    return {};
}

QString checkServerProperties(const ServerProperties &properties)
{
    const int v4 = properties.value("server-port").toInt();
    const int v6 = properties.value("server-portv6").toInt();
    const int players = properties.value("max-players").toInt();
    if (v4 < 1 || v4 > 65535 || v6 < 1 || v6 > 65535 || v4 == v6)
        return QStringLiteral("Enter two different ports between 1 and 65535.");
    if (players < 1 || players > 65535)
        return QStringLiteral("Maximum players must be between 1 and 65535.");
    if (properties.value("online-mode") == "false" && properties.value("allow-list") == "true")
        return QStringLiteral("Enable online mode to use the allowlist.");
    const auto world = properties.value("level-name");
    if (world.trimmed().isEmpty() || world == "." || world == ".." || world.endsWith('.') ||
        world.endsWith(' ') || world.contains(QRegularExpression(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f])"))))
        return QStringLiteral("World name must be a valid directory name.");
    for (const auto &value : properties)
        if (value.contains('\n') || value.contains('\r') || value.contains(QChar(0)))
            return QStringLiteral("Configuration values must fit on one line.");
    return {};
}

QString ServerDefinition::addressWithPort() const
{
    QString host = address.trimmed();
    if (host.isEmpty() || host == "0.0.0.0" || host == "::")
        host = QStringLiteral("127.0.0.1");
    else if (host.contains(':'))
        host = '[' + host + ']';
    return QStringLiteral("%1:%2").arg(host).arg(port);
}

QString versionSummary(const ServerDefinition &server)
{
    if (!server.leviLamina.isEmpty())
        return QStringLiteral("LeviLamina %1 · Minecraft %2")
            .arg(server.leviLamina, server.minecraft.isEmpty() ? QStringLiteral("unknown") : server.minecraft);
    return QStringLiteral("Endstone %1 · Minecraft %2")
        .arg(server.endstone.isEmpty() ? QStringLiteral("unknown") : server.endstone,
             server.minecraft.isEmpty() ? QStringLiteral("unknown") : server.minecraft);
}

QString formatUptime(qint64 seconds)
{
    return QStringLiteral("%1:%2:%3").arg(seconds / 3600, 2, 10, QChar('0'))
        .arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
}
