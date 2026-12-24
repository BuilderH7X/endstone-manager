#include "services/HttpTransport.hpp"

#include <QRegularExpression>

namespace net {

QString redactCredentials(QString text)
{
    static const QRegularExpression githubTokens(QStringLiteral(R"(\b(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9_]{12,}|github_pat_[A-Za-z0-9_]{20,}\b)"));
    static const QRegularExpression bearerTokens(QStringLiteral(R"((?i)(Authorization\s*:\s*Bearer\s+)[^\s\r\n]+)"));
    static const QRegularExpression apiKeyHeaders(QStringLiteral(R"((?i)(x-api-key\s*:\s*)[^\s\r\n]+)"));
    static const QRegularExpression entityTokens(QStringLiteral(R"((?i)(x-entitytoken\s*:\s*)[^\s\r\n]+)"));
    static const QRegularExpression bcryptKeys(QStringLiteral(R"(\$2[aby]\$\d{2}\$[./A-Za-z0-9]{20,})"));
    static const QRegularExpression urlTokens(QStringLiteral(R"((?i)([?&](?:token|key|api_key|access_token)=)[^&\s]+)"));
    static const QRegularExpression kvSecrets(QStringLiteral(R"((?i)\b((?:password|passwd|secret|token|api[-_]?key|access[-_]?token)\s*[:=]\s*)(?:"[^"]*"|'[^']*'|[^\s,;&\r\n]+))"));
    text.replace(githubTokens, QStringLiteral("[REDACTED_GITHUB_TOKEN]"));
    text.replace(bearerTokens, QStringLiteral("\\1[REDACTED]"));
    text.replace(apiKeyHeaders, QStringLiteral("\\1[REDACTED]"));
    text.replace(entityTokens, QStringLiteral("\\1[REDACTED]"));
    text.replace(bcryptKeys, QStringLiteral("[REDACTED_API_KEY]"));
    text.replace(urlTokens, QStringLiteral("\\1[REDACTED]"));
    text.replace(kvSecrets, QStringLiteral("\\1[REDACTED]"));
    return text;
}

} // namespace net
