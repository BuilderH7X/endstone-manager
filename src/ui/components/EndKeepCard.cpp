#include "ui/components/EndKeepCard.hpp"

#include "ui/animations/DialogTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QDesktopServices>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QUrl>
#include <QVBoxLayout>

EndKeepCard::EndKeepCard(QWidget *parent)
    : QFrame(parent), installer_(new endkeep::EndKeepInstaller(this))
{
    setObjectName(QStringLiteral("endKeepRecommendationCard"));
    setAttribute(Qt::WA_StyledBackground, true);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 13, 16, 13);
    outer->setSpacing(7);

    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    auto *title = label(tr("EndKeep v0.7.0 — Incremental World Backups"), "section", this);
    title->setObjectName(QStringLiteral("endKeepTitle"));
    header->addWidget(title);

    kindBadge_ = new StatusBadge(tr("Optional · Third-Party Plugin"), NoticeTone::Info, this);
    kindBadge_->setObjectName(QStringLiteral("endKeepKindBadge"));
    header->addWidget(kindBadge_);

    statusBadge_ = new StatusBadge(tr("No server selected"), NoticeTone::Muted, this);
    statusBadge_->setObjectName(QStringLiteral("endKeepStatusBadge"));
    header->addWidget(statusBadge_);
    header->addStretch();
    outer->addLayout(header);

    summary_ = label(
        tr("An independent Endstone plugin for incremental world backups, scheduled recovery points, verification, and export. "
           "EndKeep manages its own repository separately from Endstone Manager's backups and primarily backs up the active world; "
           "storage savings vary by server and temporary repository data applies."),
        "caption", this);
    summary_->setWordWrap(true);
    outer->addWidget(summary_);

    reason_ = label({}, "caption", this);
    reason_->setObjectName(QStringLiteral("endKeepCompatibilityReason"));
    reason_->setWordWrap(true);
    outer->addWidget(reason_);

    auto *footer = new QVBoxLayout;
    footer->setSpacing(8);

    attribution_ = new QLabel(this);
    attribution_->setObjectName(QStringLiteral("endKeepAttributionLabel"));
    attribution_->setTextFormat(Qt::RichText);
    attribution_->setWordWrap(true);
    attribution_->setOpenExternalLinks(true);
    attribution_->setTextInteractionFlags(Qt::TextBrowserInteraction);
    footer->addWidget(attribution_);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->setSpacing(8);
    buttonRow->addStretch();

    installBtn_ = new ActionButton(tr("Install EndKeep"), QStringLiteral("backups"), true);
    installBtn_->setParent(this);
    installBtn_->setObjectName(QStringLiteral("endKeepInstallButton"));
    connect(installBtn_, &QPushButton::clicked, this, &EndKeepCard::startOptInInstall);

    releaseBtn_ = new ActionButton(tr("View Release"), QStringLiteral("send"));
    releaseBtn_->setParent(this);
    releaseBtn_->setObjectName(QStringLiteral("endKeepViewReleaseButton"));
    connect(releaseBtn_, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QString::fromUtf8(endkeep::kReleaseUrl)));
    });

    learnBtn_ = new ActionButton(tr("Learn More"), QStringLiteral("search"));
    learnBtn_->setParent(this);
    learnBtn_->setObjectName(QStringLiteral("endKeepLearnMoreButton"));
    connect(learnBtn_, &QPushButton::clicked, this, &EndKeepCard::showDetailsDialog);

    buttonRow->addWidget(installBtn_);
    buttonRow->addWidget(releaseBtn_);
    buttonRow->addWidget(learnBtn_);
    footer->addLayout(buttonRow);
    outer->addLayout(footer);

    connect(installer_, &endkeep::EndKeepInstaller::progressChanged, this, [this](const QString &msg) {
        if (reason_) reason_->setText(msg);
        if (statusBadge_) statusBadge_->setBadge(tr("Installing…"), NoticeTone::Info);
        if (installBtn_) installBtn_->setEnabled(false);
    });
    connect(installer_, &endkeep::EndKeepInstaller::finished, this, [this](bool ok, const QString &msg) {
        if (reason_) reason_->setText(msg);
        if (ok) {
            if (statusBadge_) statusBadge_->setBadge(tr("Installed — restart required"), NoticeTone::Warning);
            if (installBtn_) installBtn_->setEnabled(false);
        } else {
            if (statusBadge_) statusBadge_->setBadge(tr("Install failed"), NoticeTone::Error);
            if (installBtn_) installBtn_->setEnabled(compat_.canInstall);
            QMessageBox::warning(this, tr("EndKeep Installation"), msg);
        }
    });

    setAppearance(theme_, true);
}

void EndKeepCard::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (kindBadge_) kindBadge_->setAppearance(theme);
    if (statusBadge_) statusBadge_->setAppearance(theme);
    for (auto *btn : {installBtn_, releaseBtn_, learnBtn_}) {
        if (btn) btn->setAppearance(theme, animated);
    }
    if (attribution_) {
        attribution_->setText(
            QStringLiteral("<a style=\"color:%1; text-decoration:none; font-weight:600;\" href=\"%2\">%3</a>"
                           "<span style=\"color:%4;\"> &nbsp;·&nbsp; %5</span>")
                .arg(theme.accent.name(),
                     QString::fromUtf8(endkeep::kRepositoryUrl),
                     QString::fromUtf8(endkeep::kAttributionLine),
                     theme.muted.name(),
                     QString::fromUtf8(endkeep::kLicenseNotice)));
    }
    update();
}

void EndKeepCard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(theme_.card);
    p.setPen(QPen(theme_.border, 1.0));
    p.drawRoundedRect(bounds, design::radius::lg, design::radius::lg);
}

void EndKeepCard::updateForServer(ServerProcess *server)
{
    if (installer_ && installer_->busy())
        return;
    const auto probe = endkeep::probeServerEnvironment(server);
    compat_ = endkeep::evaluateCompatibility(probe);

    NoticeTone tone = NoticeTone::Muted;
    switch (compat_.status) {
    case endkeep::CompatibilityStatus::Compatible:               tone = NoticeTone::Accent; break;
    case endkeep::CompatibilityStatus::ActiveVerified:           tone = NoticeTone::Accent; break;
    case endkeep::CompatibilityStatus::InstalledRestartRequired: tone = NoticeTone::Warning; break;
    case endkeep::CompatibilityStatus::ServerRunning:            tone = NoticeTone::Warning; break;
    case endkeep::CompatibilityStatus::Incompatible:             tone = NoticeTone::Error; break;
    case endkeep::CompatibilityStatus::NoServer:                 tone = NoticeTone::Muted; break;
    }
    if (statusBadge_) statusBadge_->setBadge(compat_.statusLabel, tone);
    if (reason_) reason_->setText(compat_.reason);
    if (installBtn_) {
        const bool alreadyInstalled = compat_.status == endkeep::CompatibilityStatus::ActiveVerified
            || compat_.status == endkeep::CompatibilityStatus::InstalledRestartRequired;
        installBtn_->setText(alreadyInstalled ? tr("Already Installed") : tr("Install EndKeep"));
        installBtn_->setEnabled(compat_.canInstall && !alreadyInstalled);
        installBtn_->setToolTip(alreadyInstalled
            ? compat_.reason
            : (compat_.canInstall
                ? tr("Download official %1 wheel, verify SHA-256, and install into %2").arg(compat_.assetName, compat_.pythonExecutable)
                : compat_.reason));
    }
}

void EndKeepCard::startOptInInstall()
{
    if (!compat_.canInstall || !installer_ || installer_->busy())
        return;
    const auto answer = QMessageBox::question(
        this,
        tr("Install EndKeep v0.7.0?"),
        tr("Endstone Manager will download the official EndKeep v0.7.0 wheel (%1) and SHA256SUMS over HTTPS, "
           "verify integrity with SHA-256, and install it into your server's dedicated Python environment:\n\n%2\n\n"
           "EndKeep is an independent third-party plugin (%3). Existing Manager backups and server configurations "
           "will not be modified or deleted. The server will NOT be restarted automatically.\n\nProceed?")
            .arg(compat_.assetName, compat_.pythonExecutable, QString::fromLatin1(endkeep::kAttributionLine)),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;
    installer_->start(compat_);
}

void EndKeepCard::showDetailsDialog()
{
    auto *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName(QStringLiteral("endKeepDetailsDialog"));
    dialog->setWindowTitle(tr("About EndKeep v0.7.0"));
    dialog->resize(660, 500);
    dialogs::DialogTransition::attach(dialog, dialogs::Profile::Utility);

    auto *outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(20, 16, 20, 16);
    outer->setSpacing(10);

    outer->addWidget(label(tr("EndKeep v0.7.0 — Incremental World Backups"), "heading", dialog));
    auto *credit = new QLabel(
        QStringLiteral("<a style=\"color:%1; text-decoration:none; font-weight:600;\" href=\"%2\">%3</a>"
                       "<span style=\"color:%4;\"> &nbsp;·&nbsp; %5 &nbsp;·&nbsp; </span>"
                       "<a style=\"color:%1; text-decoration:none; font-weight:600;\" href=\"%6\">Official v0.7.0 Release</a>")
            .arg(theme_.accent.name(),
                 QString::fromUtf8(endkeep::kRepositoryUrl),
                 QString::fromUtf8(endkeep::kAttributionLine),
                 theme_.muted.name(),
                 QString::fromUtf8(endkeep::kLicenseNotice),
                 QString::fromUtf8(endkeep::kReleaseUrl)),
        dialog);
    credit->setTextFormat(Qt::RichText);
    credit->setWordWrap(true);
    credit->setOpenExternalLinks(true);
    credit->setTextInteractionFlags(Qt::TextBrowserInteraction);
    outer->addWidget(credit);

    auto *text = new QPlainTextEdit(dialog);
    text->setObjectName(QStringLiteral("endKeepDetailsText"));
    text->setReadOnly(true);
    text->setPlainText(endkeep::manualInstallInstructions(compat_));
    text->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 8px; }")
        .arg(theme_.inset.name(), theme_.text.name(), theme_.border.name()));
    outer->addWidget(text, 1);

    auto *buttons = new QHBoxLayout;
    auto *openRepo = new ActionButton(tr("Open Repository"), QStringLiteral("send"));
    openRepo->setParent(dialog);
    openRepo->setAppearance(theme_, animated_);
    connect(openRepo, &QPushButton::clicked, dialog, [] {
        QDesktopServices::openUrl(QUrl(QString::fromLatin1(endkeep::kRepositoryUrl)));
    });
    auto *openRel = new ActionButton(tr("View v0.7.0 Release"), QStringLiteral("send"));
    openRel->setParent(dialog);
    openRel->setAppearance(theme_, animated_);
    connect(openRel, &QPushButton::clicked, dialog, [] {
        QDesktopServices::openUrl(QUrl(QString::fromLatin1(endkeep::kReleaseUrl)));
    });
    auto *closeBtn = new ActionButton(tr("Close"), {}, true);
    closeBtn->setParent(dialog);
    closeBtn->setAppearance(theme_, animated_);
    connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::accept);
    buttons->addWidget(openRepo);
    buttons->addWidget(openRel);
    buttons->addStretch();
    buttons->addWidget(closeBtn);
    outer->addLayout(buttons);

    dialog->show();
}
