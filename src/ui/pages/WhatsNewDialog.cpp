#include "ui/pages/WhatsNewDialog.hpp"
#include "services/ReleaseNotesSanitizer.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>

bool WhatsNewDialog::shouldShowOnStartup(const QString &installedVersion)
{
    const auto prefs = updates::UpdatePreferences::load();
    if (!prefs.showWhatsNew || installedVersion.isEmpty())
        return false;
    return prefs.lastSeenVersion != installedVersion;
}

void WhatsNewDialog::markVersionSeen(const QString &installedVersion)
{
    if (installedVersion.isEmpty())
        return;
    auto prefs = updates::UpdatePreferences::load();
    prefs.lastSeenVersion = installedVersion;
    prefs.save();
}

WhatsNewDialog::WhatsNewDialog(
    const updates::ManagerReleaseInfo &release,
    const Theme &theme,
    QWidget *parent,
    const QString &previewScreenshotPath)
    : QDialog(parent), release_(release)
{
    setObjectName(QStringLiteral("whatsNewDialog"));
    dialogs::DialogTransition::attach(this, dialogs::Profile::Utility);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("What's New in %1").arg(release_.version.isEmpty() ? release_.tagName : release_.version));
    resize(740, 620);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    const QString dateStr = release_.publishedAt.isValid()
        ? release_.publishedAt.toString(QStringLiteral("yyyy-MM-dd"))
        : tr("Release preview");
    auto *header = new PageHeader(
        release_.title.isEmpty() ? tr("Endstone Manager %1").arg(release_.tagName) : release_.title,
        tr("Version %1 · Published %2").arg(release_.version, dateStr),
        this);
    header->setContextBadge(
        release_.prerelease ? tr("Preview") : tr("Stable"),
        release_.prerelease ? NoticeTone::Warning : NoticeTone::Accent);
    header->setAppearance(theme);
    root->addWidget(header);

    if (!release_.highlights.isEmpty()) {
        auto *hlCard = panel("card", this);
        auto *hlLay = new QVBoxLayout(hlCard);
        hlLay->setContentsMargins(14, 10, 14, 10);
        hlLay->setSpacing(4);
        auto *hlTitle = label(tr("Highlights"), "section", hlCard);
        hlLay->addWidget(hlTitle);
        for (const QString &bullet : release_.highlights) {
            auto *item = label(QStringLiteral("• ") + bullet, nullptr, hlCard);
            item->setWordWrap(true);
            hlLay->addWidget(item);
        }
        root->addWidget(hlCard);
    }

    if (!previewScreenshotPath.isEmpty() && QFileInfo::exists(previewScreenshotPath)) {
        QPixmap pix(previewScreenshotPath);
        if (!pix.isNull()) {
            screenshotLabel_ = new QLabel(this);
            screenshotLabel_->setAlignment(Qt::AlignCenter);
            screenshotLabel_->setPixmap(pix.scaledToWidth(460, Qt::SmoothTransformation));
            root->addWidget(screenshotLabel_);
        }
    }

    notesBrowser_ = updates::createSafeReleaseNotesBrowser(this);
    notesBrowser_->setObjectName(QStringLiteral("whatsNewNotesBrowser"));
    updates::setSafeReleaseMarkdown(notesBrowser_, release_.rawNotes);
    root->addWidget(notesBrowser_, 1);

    auto *footer = new QHBoxLayout;
    footer->setSpacing(8);
    dontShowCheck_ = new QCheckBox(tr("Do not show automatically after updates"), this);
    dontShowCheck_->setObjectName(QStringLiteral("whatsNewAutoCheckBox"));
    const auto prefs = updates::UpdatePreferences::load();
    dontShowCheck_->setChecked(!prefs.showWhatsNew);
    connect(dontShowCheck_, &QCheckBox::toggled, this, [](bool skip) {
        auto p = updates::UpdatePreferences::load();
        p.showWhatsNew = !skip;
        p.save();
    });
    footer->addWidget(dontShowCheck_);
    footer->addStretch();

    auto *fullBtn = new ActionButton(tr("View full changelog"));
    fullBtn->setObjectName(QStringLiteral("whatsNewChangelogButton"));
    fullBtn->setAppearance(theme, true);
    connect(fullBtn, &QPushButton::clicked, this, [this] {
        if (onViewFullChangelog)
            onViewFullChangelog();
        accept();
    });
    footer->addWidget(fullBtn);

    if (updates::isAllowedReleaseLink(release_.releaseUrl)) {
        auto *ghBtn = new ActionButton(tr("Open GitHub release"));
        ghBtn->setObjectName(QStringLiteral("whatsNewGithubButton"));
        ghBtn->setAppearance(theme, true);
        connect(ghBtn, &QPushButton::clicked, this, [this] {
            QDesktopServices::openUrl(release_.releaseUrl);
        });
        footer->addWidget(ghBtn);
    }

    auto *closeBtn = new ActionButton(tr("Close"), {}, true);
    closeBtn->setObjectName(QStringLiteral("whatsNewCloseButton"));
    closeBtn->setAppearance(theme, true);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    footer->addWidget(closeBtn);
    root->addLayout(footer);

    connect(this, &QDialog::finished, this, [this](int) {
        markVersionSeen(release_.version);
    });
}
