#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

class QTextBrowser;
class QWidget;

namespace updates {

/// Sanitizes untrusted remote Markdown / GitHub release notes so rendering in Qt never
/// executes HTML/JavaScript, loads remote pixels, or links to local files.
QString sanitizeReleaseMarkdown(const QString &rawMarkdown, int maxChars = 65536);

/// Extracts up to maxBullets concise highlight lines for update cards and What's New summaries.
QStringList summarizeReleaseHighlights(const QString &sanitizedMarkdown, int maxBullets = 4);

/// Returns true only for HTTPS URLs pointing to approved project / upstream hosts.
bool isAllowedReleaseLink(const QUrl &url);

/// Creates a safe read-only QTextBrowser configured for sanitized Markdown release notes
/// (no automatic link navigation, no external/local resource loading, allowlisted anchor handling).
QTextBrowser *createSafeReleaseNotesBrowser(QWidget *parent = nullptr);

/// Populates a safe release-notes browser with already-sanitized Markdown (runs sanitize first defensively).
void setSafeReleaseMarkdown(QTextBrowser *browser, const QString &rawMarkdown);

} // namespace updates
