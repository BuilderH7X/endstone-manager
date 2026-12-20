#include "services/ReleaseNotesSanitizer.hpp"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QRegularExpression>
#include <QTextBrowser>
#include <QVariant>

namespace updates {
namespace {

class RestrictedReleaseBrowser final : public QTextBrowser {
public:
    explicit RestrictedReleaseBrowser(QWidget *parent = nullptr) : QTextBrowser(parent)
    {
        setReadOnly(true);
        setOpenExternalLinks(false);
        setOpenLinks(false);
        setFrameShape(QFrame::NoFrame);
    }

    QVariant loadResource(int type, const QUrl &) override
    {
        Q_UNUSED(type);
        // Never resolve remote images, stylesheets, or local file:// objects automatically.
        return {};
    }
};

bool isAllowedHost(const QString &hostLower)
{
    static const QStringList allowed = {
        QStringLiteral("github.com"),
        QStringLiteral("builderh7x.github.io"),
        QStringLiteral("www.minecraft.net"),
        QStringLiteral("feedback.minecraft.net"),
        QStringLiteral("pypi.org"),
        QStringLiteral("endstone.dev"),
        QStringLiteral("levimc.org"),
    };
    if (allowed.contains(hostLower))
        return true;
    return hostLower.endsWith(QStringLiteral(".github.io")) && hostLower == QStringLiteral("builderh7x.github.io");
}

} // namespace

bool isAllowedReleaseLink(const QUrl &url)
{
    if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0)
        return false;
    if (!url.userInfo().isEmpty())
        return false;
    return isAllowedHost(url.host().trimmed().toLower());
}

QString sanitizeReleaseMarkdown(const QString &rawMarkdown, int maxChars)
{
    QString text = rawMarkdown;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QChar('\r'), QChar('\n'));
    if (maxChars > 0 && text.size() > maxChars)
        text = text.left(maxChars) + QStringLiteral("\n\n*(truncated for display safety)*");

    // 1. Drop executable or active containers completely (including body).
    static const QRegularExpression activeBlocks(
        QStringLiteral(R"(<(script|style|iframe|object|embed|svg|form)\b[^>]*>[\s\S]*?</\1>)"),
        QRegularExpression::CaseInsensitiveOption);
    text.remove(activeBlocks);

    // 2. Replace Markdown image embeds ![alt](url) with safe caption text only.
    static const QRegularExpression mdImage(QStringLiteral(R"(!\[([^\]]*)\]\([^)]+\))"));
    text.replace(mdImage, QStringLiteral("[Screenshot: \\1]"));

    // 3. Neutralize unsafe Markdown link protocols ([label](javascript:... / file:... / data:...)).
    static const QRegularExpression mdLink(QStringLiteral(R"(\[([^\]]+)\]\(([^)\s]+)(?:\s+"[^"]*")?\))"));
    QString out;
    out.reserve(text.size());
    qsizetype pos = 0;
    auto it = mdLink.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out.append(text.mid(pos, m.capturedStart() - pos));
        const QString label = m.captured(1);
        const QUrl url(m.captured(2).trimmed());
        if (isAllowedReleaseLink(url))
            out.append(QStringLiteral("[%1](%2)").arg(label, url.toString(QUrl::FullyEncoded)));
        else
            out.append(label);
        pos = m.capturedEnd();
    }
    out.append(text.mid(pos));
    text = out;

    // 4. Strip raw HTML tags so QTextDocument never interprets untrusted HTML markup.
    static const QRegularExpression htmlTag(QStringLiteral(R"(</?[A-Za-z][A-Za-z0-9:-]*(?:\s+[^>]*)?>)"));
    text.remove(htmlTag);

    // 5. Strip bare javascript:, vbscript:, file:, data: scheme references.
    static const QRegularExpression unsafeSchemes(
        QStringLiteral(R"(\b(javascript|vbscript|file|data):[^\s)]*)"),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(unsafeSchemes, QStringLiteral("[blocked-link]"));

    // 6. Collapse excessive blank lines cleanly.
    static const QRegularExpression extraBlanks(QStringLiteral(R"(\n{4,})"));
    text.replace(extraBlanks, QStringLiteral("\n\n\n"));
    return text.trimmed();
}

QStringList summarizeReleaseHighlights(const QString &sanitizedMarkdown, int maxBullets)
{
    QStringList highlights;
    const QStringList lines = sanitizedMarkdown.split(QChar('\n'));
    static const QRegularExpression mdDecor(QStringLiteral(R"(\*\*|__|`)"));
    static const QRegularExpression mdLinkText(QStringLiteral(R"(\[([^\]]+)\]\([^)]+\))"));

    for (const QString &rawLine : lines) {
        if (highlights.size() >= maxBullets)
            break;
        QString line = rawLine.trimmed();
        if (line.startsWith(QStringLiteral("- ")) || line.startsWith(QStringLiteral("* "))) {
            line = line.mid(2).trimmed();
        } else {
            continue;
        }
        line.replace(mdLinkText, QStringLiteral("\\1"));
        line.remove(mdDecor);
        line = line.simplified();
        if (line.size() < 8)
            continue;
        if (line.size() > 180)
            line = line.left(177) + QStringLiteral("...");
        highlights.append(line);
    }

    if (highlights.isEmpty()) {
        for (const QString &rawLine : lines) {
            if (highlights.size() >= maxBullets)
                break;
            QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith('#') || line.startsWith('|') || line.startsWith('>'))
                continue;
            line.replace(mdLinkText, QStringLiteral("\\1"));
            line.remove(mdDecor);
            line = line.simplified();
            if (line.size() >= 10)
                highlights.append(line.left(180));
        }
    }
    return highlights;
}

QTextBrowser *createSafeReleaseNotesBrowser(QWidget *parent)
{
    auto *browser = new RestrictedReleaseBrowser(parent);
    QObject::connect(browser, &QTextBrowser::anchorClicked, browser, [](const QUrl &url) {
        if (isAllowedReleaseLink(url))
            QDesktopServices::openUrl(url);
    });
    return browser;
}

void setSafeReleaseMarkdown(QTextBrowser *browser, const QString &rawMarkdown)
{
    if (!browser)
        return;
    const QString clean = sanitizeReleaseMarkdown(rawMarkdown);
    browser->setMarkdown(clean.isEmpty() ? QCoreApplication::translate("UpdateCenter", "No release notes available.") : clean);
}

} // namespace updates
