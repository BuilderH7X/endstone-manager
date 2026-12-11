#include "console/LogExport.hpp"

#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {
QByteArray csvField(QString value)
{
    const auto left = value.trimmed().left(1);
    if (!left.isEmpty() && QStringLiteral("=+-@").contains(left))
        value.prepend(QChar('\''));
    value.replace('"', QStringLiteral("\"\""));
    return '"' + value.toUtf8() + '"';
}
}

QString exportLogs(const QString &destination, const QList<LogPtr> &entries, bool raw,
                   const std::function<bool()> &cancelled)
{
    const QFileInfo info(destination);
    if (!info.isAbsolute() || info.isSymLink() || (info.exists() && !info.isFile()))
        return QStringLiteral("Choose a regular file for export.");
    const auto suffix = info.suffix().toLower();
    if (!QStringList{"txt", "log", "json", "csv"}.contains(suffix))
        return QStringLiteral("Use .txt, .log, .json, or .csv.");
    QSaveFile file(destination);
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    if (suffix == "json")
        file.write("[\n");
    else if (suffix == "csv")
        file.write("timestamp,level,category,source,server,sequence,session,plugin,player,message\r\n");
    bool first = true;
    for (const auto &entry : entries) {
        if (cancelled && cancelled())
            return QStringLiteral("Export cancelled.");
        const auto timestamp = entry->time.toString(Qt::ISODateWithMs);
        const auto level = levelName(entry->level), category = categoryName(entry->category);
        const auto &message = raw ? entry->raw : entry->message;
        QByteArray line;
        if (suffix == "json") {
            if (!first)
                line = ",\n";
            line += QJsonDocument(QJsonObject{
                {"timestamp", timestamp}, {"level", level}, {"category", category}, {"source", entry->source},
                {"server", entry->serverId}, {"sequence", QString::number(entry->sequence)},
                {"session", QString::number(entry->session)}, {"plugin", entry->plugin}, {"player", entry->player},
                {"message", message}}).toJson(QJsonDocument::Compact);
        } else if (suffix == "csv") {
            line = csvField(timestamp) + ',' + csvField(level) + ',' + csvField(category) + ',' + csvField(entry->source)
                + ',' + csvField(entry->serverId) + ',' + QByteArray::number(entry->sequence) + ','
                + QByteArray::number(entry->session) + ',' + csvField(entry->plugin) + ',' + csvField(entry->player)
                + ',' + csvField(message) + "\r\n";
        } else {
            line = raw ? message.toUtf8() : QStringLiteral("[%1] [%2] [%3] %4").arg(timestamp, level, category, message).toUtf8();
            line += '\n';
        }
        if (file.write(line) != line.size())
            return file.errorString();
        first = false;
    }
    if (suffix == "json" && file.write("\n]\n") != 3)
        return file.errorString();
    return file.commit() ? QString{} : file.errorString();
}

QString exportArchive(const QString &source, const QString &destination,
                      const std::function<bool()> &cancelled)
{
    const QFileInfo original(source), target(destination);
    if (!original.isFile() || original.isSymLink() || !target.isAbsolute() || target.isSymLink()
        || original.canonicalFilePath() == target.canonicalFilePath())
        return QStringLiteral("Choose a different regular file for archive export.");
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly))
        return input.errorString();
    QSaveFile output(destination);
    if (!output.open(QIODevice::WriteOnly))
        return output.errorString();
    while (!input.atEnd()) {
        if (cancelled && cancelled())
            return QStringLiteral("Export cancelled.");
        const auto bytes = input.read(128 * 1024);
        if (bytes.isNull() || output.write(bytes) != bytes.size())
            return bytes.isNull() ? input.errorString() : output.errorString();
    }
    return output.commit() ? QString{} : output.errorString();
}
