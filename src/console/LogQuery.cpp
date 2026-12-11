#include "console/LogQuery.hpp"

QString LogQuery::prepare()
{
    expression = {};
    if (text.isEmpty() || (!wholeWord && !regex))
        return {};
    if (text.size() > 160)
        return QStringLiteral("Use 160 characters or fewer for regular expressions and whole words.");
    QString pattern = regex ? text : QRegularExpression::escape(text);
    if (wholeWord)
        pattern = QStringLiteral("\\b(?:%1)\\b").arg(pattern);
    // PCRE limits also apply to untrusted regular expressions and long plugin log entries.
    pattern.prepend(QStringLiteral("(*LIMIT_MATCH=1500)(*LIMIT_DEPTH=80)"));
    expression = QRegularExpression(pattern, QRegularExpression::UseUnicodePropertiesOption
        | (sensitive ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption));
    return expression.isValid() ? QString{} : expression.errorString();
}

bool LogQuery::accepts(const LogEntry &entry, const QDateTime &now) const
{
    if (severity >= 0 && static_cast<int>(entry.level) != severity
        && !(severity == static_cast<int>(LogLevel::Error) && entry.level == LogLevel::Fatal)
        && !(severity == static_cast<int>(LogLevel::Debug) && entry.level == LogLevel::Trace))
        return false;
    if (category >= 0 && static_cast<int>(entry.category) != category)
        return false;
    if (!source.isEmpty() && entry.source != source
        && !(source == "MANAGER" && entry.category == LogCategory::Manager))
        return false;
    if (!plugin.isEmpty() && !entry.plugin.contains(plugin, Qt::CaseInsensitive))
        return false;
    if (minutes > 0 && entry.time.secsTo(now) > minutes * 60)
        return false;
    if (text.isEmpty())
        return true;
    if (regex || wholeWord)
        return expression.isValid() && expression.match(entry.message).hasMatch();
    return entry.message.contains(text, sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
}

QList<std::pair<int, int>> LogQuery::positions(const QString &message, int limit) const
{
    QList<std::pair<int, int>> result;
    if (text.isEmpty())
        return result;
    if (regex || wholeWord) {
        if (!expression.isValid())
            return result;
        auto matches = expression.globalMatch(message);
        while (result.size() < limit && matches.hasNext()) {
            const auto match = matches.next();
            if (match.capturedLength() > 0)
                result.append({static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength())});
        }
    } else {
        qsizetype from = 0;
        const auto mode = sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
        while (result.size() < limit && (from = message.indexOf(text, from, mode)) >= 0) {
            result.append({static_cast<int>(from), static_cast<int>(text.size())});
            from += text.size();
        }
    }
    return result;
}
